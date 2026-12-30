// Purpose: eg-sync's session tokens (architecture.md §5.2): a short HS256
// access token (15 min) and an opaque refresh token (30 days) that rotates on
// every use. Rotation and family revocation live in store.RotateRefresh; this
// file only mints and parses.
//
// Why HS256 by hand and not a JWT library: one issuer and one verifier (this
// server) share one key, so HS256 is all we need, and ~60 lines of stdlib
// crypto/hmac avoid a dependency and the "alg: none" / algorithm-switch class
// of bugs. The header is compared byte-for-byte to the one we write, so no
// other algorithm can ever be accepted.
package auth

import (
	"crypto/hmac"
	"crypto/rand"
	"crypto/sha256"
	"encoding/base64"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"strings"
	"time"
)

// Token lifetimes from §5.2.
const (
	AccessTTL  = 15 * time.Minute
	RefreshTTL = 30 * 24 * time.Hour
)

// ErrBadAccess covers every reason an access token is refused; callers send
// one 401 without saying which check failed.
var ErrBadAccess = errors.New("auth: bad access token")

var b64url = base64.RawURLEncoding

// jwtHeader is the only header we ever write or accept.
var jwtHeader = b64url.EncodeToString([]byte(`{"alg":"HS256","typ":"JWT"}`))

// Claims are the access token's payload. sub is the account, did the device.
type Claims struct {
	Iss string `json:"iss"`
	Typ string `json:"typ"`
	Sub string `json:"sub"`
	Did string `json:"did"`
	Iat int64  `json:"iat"`
	Exp int64  `json:"exp"`
}

const issuer = "eg-sync"

// Tokens signs and checks access tokens with EG_SYNC_JWT_SECRET.
type Tokens struct {
	key []byte
}

// NewTokens keeps a private copy of the signing key.
func NewTokens(secret []byte) *Tokens {
	return &Tokens{key: append([]byte(nil), secret...)}
}

func (t *Tokens) sign(msg string) string {
	m := hmac.New(sha256.New, t.key)
	m.Write([]byte(msg))
	return b64url.EncodeToString(m.Sum(nil))
}

// IssueAccess mints a 15-minute access token for (account, device).
func (t *Tokens) IssueAccess(accountID, deviceID string, now time.Time) (string, error) {
	c := Claims{Iss: issuer, Typ: "access", Sub: accountID, Did: deviceID, Iat: now.Unix(), Exp: now.Add(AccessTTL).Unix()}
	body, err := json.Marshal(c)
	if err != nil {
		return "", fmt.Errorf("marshal claims: %w", err)
	}
	msg := jwtHeader + "." + b64url.EncodeToString(body)
	return msg + "." + t.sign(msg), nil
}

// ParseAccess checks header, signature (constant time), issuer, type and
// expiry, in that order, and returns the claims.
func (t *Tokens) ParseAccess(tok string, now time.Time) (Claims, error) {
	parts := strings.Split(tok, ".")
	if len(parts) != 3 || parts[0] != jwtHeader {
		return Claims{}, ErrBadAccess
	}
	want := t.sign(parts[0] + "." + parts[1])
	if !hmac.Equal([]byte(want), []byte(parts[2])) {
		return Claims{}, ErrBadAccess
	}
	body, err := b64url.DecodeString(parts[1])
	if err != nil {
		return Claims{}, ErrBadAccess
	}
	var c Claims
	if err := json.Unmarshal(body, &c); err != nil {
		return Claims{}, ErrBadAccess
	}
	if c.Iss != issuer || c.Typ != "access" || c.Sub == "" || c.Did == "" || now.Unix() >= c.Exp {
		return Claims{}, ErrBadAccess
	}
	return c, nil
}

// NewRefresh makes a refresh token "<id>.<secret>". The id is the row's
// primary key (a lookup needs no index on the hash); only SHA-256 of the
// 256-bit secret is stored, which is safe without a slow hash because the
// secret is random, not a password.
func NewRefresh() (token, id, hash string, err error) {
	id, err = NewID()
	if err != nil {
		return "", "", "", err
	}
	secret := make([]byte, 32)
	if _, err := rand.Read(secret); err != nil {
		return "", "", "", fmt.Errorf("refresh secret: %w", err)
	}
	s := b64url.EncodeToString(secret)
	return id + "." + s, id, HashRefreshSecret(s), nil
}

// ParseRefresh splits a presented token into its row id and secret hash.
func ParseRefresh(token string) (id, hash string, ok bool) {
	id, secret, found := strings.Cut(token, ".")
	if !found || len(id) != 36 || len(secret) != 43 {
		return "", "", false
	}
	return id, HashRefreshSecret(secret), true
}

// HashRefreshSecret is the stored form of a refresh secret.
func HashRefreshSecret(secret string) string {
	sum := sha256.Sum256([]byte(secret))
	return hex.EncodeToString(sum[:])
}

// NewID returns a random (v4) UUID string; ids are unguessable so a device
// or token id can't be enumerated.
func NewID() (string, error) {
	var b [16]byte
	if _, err := rand.Read(b[:]); err != nil {
		return "", fmt.Errorf("new id: %w", err)
	}
	b[6] = (b[6] & 0x0f) | 0x40
	b[8] = (b[8] & 0x3f) | 0x80
	h := hex.EncodeToString(b[:])
	return h[0:8] + "-" + h[8:12] + "-" + h[12:16] + "-" + h[16:20] + "-" + h[20:], nil
}

// NewInviteCode returns a fresh invite code and the hash to store. The code
// is shown once to the owner; a DB leak exposes only hashes.
func NewInviteCode() (code, hash string, err error) {
	b := make([]byte, 18)
	if _, err := rand.Read(b); err != nil {
		return "", "", fmt.Errorf("invite code: %w", err)
	}
	code = b64url.EncodeToString(b)
	return code, HashInvite(code), nil
}

// HashInvite is the stored form of an invite code (random, so SHA-256 is
// enough; see NewRefresh).
func HashInvite(code string) string {
	sum := sha256.Sum256([]byte(strings.TrimSpace(code)))
	return hex.EncodeToString(sum[:])
}
