// Package auth holds eg-sync's credential logic (architecture.md §4.2 crypto,
// §5.2 auth rows): the server-side Argon2id hash of the client's login key,
// the fake prelogin salt for unknown emails, and the login backoff policy.
//
// Purpose: keep every secret comparison and every "unknown email must look
// like a known one" rule in one small package that tests can pin down.
package auth

import (
	"context"
	"crypto/hmac"
	"crypto/rand"
	"crypto/sha256"
	"crypto/subtle"
	"encoding/base64"
	"encoding/hex"
	"errors"
	"fmt"
	"strings"
	"sync/atomic"
	"time"

	"golang.org/x/crypto/argon2"
)

// HashParams are the server-side Argon2id costs. They are stored inside each
// hash string, so they can be raised later without breaking old rows.
type HashParams struct {
	MemoryKiB uint32
	Time      uint32
	Threads   uint8
}

// DefaultHashParams follow the OWASP Argon2id minimum (19 MiB, 2 passes).
// Why not the client's 64 MB: login_key is already the output of a 64 MB
// Argon2id on the device plus HKDF (256 bits of entropy), so this second hash
// only has to stop a stolen DB row from being replayed as a login; a heavier
// cost would only make the server easier to overload.
var DefaultHashParams = HashParams{MemoryKiB: 19 * 1024, Time: 2, Threads: 1}

const (
	saltLen = 16
	keyLen  = 32
	// maxConcurrentHashes caps parallel Argon2 runs: each takes MemoryKiB of
	// RAM, so a burst of logins can't push a small VPS out of memory.
	maxConcurrentHashes = 4
)

// ErrBusy is returned when the request's context ends while waiting for a
// hashing slot.
var ErrBusy = errors.New("auth: hasher busy")

// Hasher hashes and verifies login keys. It owns a dummy hash so a login for
// an unknown email runs the same Argon2 work as a real one.
type Hasher struct {
	params HashParams
	dummy  string
	slots  chan struct{}
	// Verifies counts Argon2 verify runs; tests use it to prove the unknown-
	// email path does exactly the same work as the known-email path.
	Verifies atomic.Int64
}

// NewHasher builds a Hasher and its dummy hash (of random bytes nobody knows).
func NewHasher(p HashParams) (*Hasher, error) {
	h := &Hasher{params: p, slots: make(chan struct{}, maxConcurrentHashes)}
	secret := make([]byte, keyLen)
	if _, err := rand.Read(secret); err != nil {
		return nil, fmt.Errorf("dummy secret: %w", err)
	}
	d, err := h.Hash(context.Background(), secret)
	if err != nil {
		return nil, err
	}
	h.dummy = d
	return h, nil
}

// acquire waits for a hashing slot or for ctx to end.
func (h *Hasher) acquire(ctx context.Context) error {
	select {
	case h.slots <- struct{}{}:
		return nil
	case <-ctx.Done():
		return ErrBusy
	}
}

func (h *Hasher) release() { <-h.slots }

// Occupy takes every hashing slot until the returned func is called, so
// Hash and Verify wait and then fail with ErrBusy. Tests use it to drive
// the 503 path; the server never calls it.
func (h *Hasher) Occupy() func() {
	for i := 0; i < cap(h.slots); i++ {
		h.slots <- struct{}{}
	}
	return func() {
		for i := 0; i < cap(h.slots); i++ {
			<-h.slots
		}
	}
}

// Hash returns a PHC string: $argon2id$v=19$m=..,t=..,p=..$salt$hash.
func (h *Hasher) Hash(ctx context.Context, secret []byte) (string, error) {
	salt := make([]byte, saltLen)
	if _, err := rand.Read(salt); err != nil {
		return "", fmt.Errorf("hash salt: %w", err)
	}
	if err := h.acquire(ctx); err != nil {
		return "", err
	}
	defer h.release()
	sum := argon2.IDKey(secret, salt, h.params.Time, h.params.MemoryKiB, h.params.Threads, keyLen)
	b64 := base64.RawStdEncoding
	return fmt.Sprintf("$argon2id$v=%d$m=%d,t=%d,p=%d$%s$%s", argon2.Version,
		h.params.MemoryKiB, h.params.Time, h.params.Threads, b64.EncodeToString(salt), b64.EncodeToString(sum)), nil
}

// Verify checks secret against encoded. When found is false (unknown email)
// it verifies against the dummy hash and always returns false, so both paths
// cost one Argon2 run and look the same from outside.
func (h *Hasher) Verify(ctx context.Context, encoded string, found bool, secret []byte) (bool, error) {
	if !found {
		encoded = h.dummy
	}
	p, salt, want, err := parsePHC(encoded)
	if err != nil {
		// A corrupt stored hash: still burn the dummy's work so timing holds.
		p, salt, want, _ = parsePHC(h.dummy)
		found = false
	}
	if err := h.acquire(ctx); err != nil {
		return false, err
	}
	defer h.release()
	h.Verifies.Add(1)
	got := argon2.IDKey(secret, salt, p.Time, p.MemoryKiB, p.Threads, uint32(len(want)))
	ok := subtle.ConstantTimeCompare(got, want) == 1
	return ok && found, nil
}

// parsePHC reads the string Hash writes.
func parsePHC(s string) (HashParams, []byte, []byte, error) {
	parts := strings.Split(s, "$")
	if len(parts) != 6 || parts[1] != "argon2id" {
		return HashParams{}, nil, nil, errors.New("auth: bad hash format")
	}
	var v int
	if _, err := fmt.Sscanf(parts[2], "v=%d", &v); err != nil || v != argon2.Version {
		return HashParams{}, nil, nil, errors.New("auth: bad hash version")
	}
	var p HashParams
	if _, err := fmt.Sscanf(parts[3], "m=%d,t=%d,p=%d", &p.MemoryKiB, &p.Time, &p.Threads); err != nil {
		return HashParams{}, nil, nil, errors.New("auth: bad hash params")
	}
	b64 := base64.RawStdEncoding
	salt, err := b64.DecodeString(parts[4])
	if err != nil {
		return HashParams{}, nil, nil, errors.New("auth: bad hash salt")
	}
	sum, err := b64.DecodeString(parts[5])
	if err != nil || len(sum) == 0 {
		return HashParams{}, nil, nil, errors.New("auth: bad hash sum")
	}
	return p, salt, sum, nil
}

// KDFSaltLen is the client KDF salt length eg-sync accepts at register. The
// fake prelogin salt has the same length, so a salt's size can't tell an
// unknown email from a known one.
const KDFSaltLen = 16

// DefaultKDFParams is what prelogin returns for an unknown email. It matches
// the client's sign-up KDF (§4.2: Argon2id, 64 MB, 3 passes) so the answer
// looks like a real account's.
const DefaultKDFParams = `{"alg":"argon2id","m":65536,"t":3,"p":1}`

// PreloginSalt is HMAC(EG_SYNC_PRELOGIN_SECRET, email) cut to KDFSaltLen:
// stable for repeat asks (so asking twice can't reveal it's fake) and
// unguessable without the server secret.
func PreloginSalt(secret []byte, email string) []byte {
	m := hmac.New(sha256.New, secret)
	m.Write([]byte("eg-sync prelogin salt\x00"))
	m.Write([]byte(email))
	return m.Sum(nil)[:KDFSaltLen]
}

// NormalizeEmail trims and lower-cases, so "A@x.com " and "a@x.com" are one
// account, one invite and one backoff bucket.
func NormalizeEmail(e string) string { return strings.ToLower(strings.TrimSpace(e)) }

// ValidEmail is a light shape check; real proof of ownership is the invite.
func ValidEmail(e string) bool {
	at := strings.IndexByte(e, '@')
	return len(e) >= 3 && len(e) <= 254 && at > 0 && at < len(e)-1 && !strings.ContainsAny(e, " \t\r\n")
}

// AttemptKey is the login_attempts key for (scope, ip, subject). It's keyed
// with a server secret so the table never holds raw IPs or emails, and the
// scope keeps login, recover and other buckets apart.
func AttemptKey(secret []byte, scope, ip, subject string) string {
	m := hmac.New(sha256.New, secret)
	m.Write([]byte("eg-sync attempts\x00" + scope + "\x00" + ip + "\x00" + subject))
	return hex.EncodeToString(m.Sum(nil))
}

// LoginBackoff is the §4.2 policy: 1 s, 2 s, 4 s … capped at 15 min. It never
// locks the account, only slows this IP + email.
func LoginBackoff(failures int) (time.Duration, int) {
	const maxWait = 15 * time.Minute
	if failures < 1 {
		return 0, 0
	}
	if failures > 11 { // 2^10 s > 15 min already; stop shifting
		return maxWait, failures
	}
	w := time.Second << (failures - 1)
	if w > maxWait {
		w = maxWait
	}
	return w, failures
}

// RecoverLimit is the §5.2 recover policy: 3 tries, then wait an hour and
// start counting again. Recovery is rare, so a stricter rule costs nothing.
func RecoverLimit(failures int) (time.Duration, int) {
	if failures >= 3 {
		return time.Hour, 0
	}
	return 0, failures
}
