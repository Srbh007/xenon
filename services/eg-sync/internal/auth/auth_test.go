// Purpose: unit tests for the credential helpers (P4-06): prelogin salt
// stability, hash/verify including the dummy path, backoff policies and the
// hand-rolled HS256 access token.
package auth

import (
	"bytes"
	"context"
	"encoding/base64"
	"strings"
	"testing"
	"time"
)

var testParams = HashParams{MemoryKiB: 1024, Time: 1, Threads: 1}

func TestPreloginSaltStable(t *testing.T) {
	s1 := []byte("0123456789abcdef0123456789abcdef")
	s2 := []byte("fedcba9876543210fedcba9876543210")
	a := PreloginSalt(s1, "a@x.com")
	tests := []struct {
		name  string
		got   []byte
		equal bool
	}{
		{"same secret same email", PreloginSalt(s1, "a@x.com"), true},
		{"other email", PreloginSalt(s1, "b@x.com"), false},
		{"other secret", PreloginSalt(s2, "a@x.com"), false},
	}
	for _, tc := range tests {
		t.Run(tc.name, func(t *testing.T) {
			if len(tc.got) != KDFSaltLen {
				t.Fatalf("len = %d, want %d", len(tc.got), KDFSaltLen)
			}
			if bytes.Equal(a, tc.got) != tc.equal {
				t.Fatalf("equal = %v, want %v", !tc.equal, tc.equal)
			}
		})
	}
}

func TestHashVerify(t *testing.T) {
	h, err := NewHasher(testParams)
	if err != nil {
		t.Fatal(err)
	}
	ctx := context.Background()
	key := []byte("0123456789abcdef0123456789abcdef")
	enc, err := h.Hash(ctx, key)
	if err != nil {
		t.Fatal(err)
	}
	if !strings.HasPrefix(enc, "$argon2id$v=19$m=1024,t=1,p=1$") {
		t.Fatalf("unexpected encoding %q", enc)
	}
	tests := []struct {
		name    string
		encoded string
		found   bool
		secret  []byte
		want    bool
	}{
		{"right key", enc, true, key, true},
		{"wrong key", enc, true, []byte("wrong-key-wrong-key-wrong-key-xx"), false},
		{"unknown email never passes", enc, false, key, false},
		{"corrupt stored hash", "$argon2id$garbage", true, key, false},
	}
	for _, tc := range tests {
		t.Run(tc.name, func(t *testing.T) {
			before := h.Verifies.Load()
			got, err := h.Verify(ctx, tc.encoded, tc.found, tc.secret)
			if err != nil {
				t.Fatal(err)
			}
			if got != tc.want {
				t.Fatalf("Verify = %v, want %v", got, tc.want)
			}
			if n := h.Verifies.Load() - before; n != 1 {
				t.Fatalf("argon2 runs = %d, want exactly 1 on every path", n)
			}
		})
	}
}

func TestHasherHonoursContext(t *testing.T) {
	h, err := NewHasher(testParams)
	if err != nil {
		t.Fatal(err)
	}
	for i := 0; i < maxConcurrentHashes; i++ {
		h.slots <- struct{}{} // fill every slot
	}
	ctx, cancel := context.WithTimeout(context.Background(), 10*time.Millisecond)
	defer cancel()
	if _, err := h.Hash(ctx, []byte("x")); err != ErrBusy {
		t.Fatalf("err = %v, want ErrBusy", err)
	}
}

func TestLoginBackoff(t *testing.T) {
	tests := []struct {
		failures int
		want     time.Duration
	}{
		{0, 0}, {1, time.Second}, {2, 2 * time.Second}, {3, 4 * time.Second},
		{10, 512 * time.Second}, {11, 15 * time.Minute}, {50, 15 * time.Minute},
	}
	for _, tc := range tests {
		if got, _ := LoginBackoff(tc.failures); got != tc.want {
			t.Errorf("LoginBackoff(%d) = %v, want %v", tc.failures, got, tc.want)
		}
	}
}

func TestRecoverLimit(t *testing.T) {
	tests := []struct {
		failures  int
		wait      time.Duration
		nextCount int
	}{
		{1, 0, 1}, {2, 0, 2}, {3, time.Hour, 0},
	}
	for _, tc := range tests {
		w, n := RecoverLimit(tc.failures)
		if w != tc.wait || n != tc.nextCount {
			t.Errorf("RecoverLimit(%d) = %v,%d want %v,%d", tc.failures, w, n, tc.wait, tc.nextCount)
		}
	}
}

func TestAccessToken(t *testing.T) {
	tk := NewTokens([]byte("jwt-secret-jwt-secret-jwt-secret-1"))
	other := NewTokens([]byte("another-secret-another-secret-xx2"))
	now := time.Unix(1_800_000_000, 0)
	good, err := tk.IssueAccess("acct", "dev", now)
	if err != nil {
		t.Fatal(err)
	}
	foreign, _ := other.IssueAccess("acct", "dev", now)
	parts := strings.Split(good, ".")
	noneHdr := base64.RawURLEncoding.EncodeToString([]byte(`{"alg":"none","typ":"JWT"}`))
	tampered := parts[0] + "." + base64.RawURLEncoding.EncodeToString([]byte(`{"iss":"eg-sync","typ":"access","sub":"evil","did":"dev","iat":1,"exp":9999999999}`)) + "." + parts[2]

	tests := []struct {
		name string
		tok  string
		at   time.Time
		ok   bool
	}{
		{"valid", good, now, true},
		{"just before expiry", good, now.Add(AccessTTL - time.Second), true},
		{"expired", good, now.Add(AccessTTL), false},
		{"signed by other key", foreign, now, false},
		{"alg none", noneHdr + "." + parts[1] + ".", now, false},
		{"tampered claims", tampered, now, false},
		{"garbage", "a.b", now, false},
	}
	for _, tc := range tests {
		t.Run(tc.name, func(t *testing.T) {
			c, err := tk.ParseAccess(tc.tok, tc.at)
			if (err == nil) != tc.ok {
				t.Fatalf("err = %v, want ok=%v", err, tc.ok)
			}
			if tc.ok && (c.Sub != "acct" || c.Did != "dev") {
				t.Fatalf("claims = %+v", c)
			}
		})
	}
}

func TestRefreshTokenRoundTrip(t *testing.T) {
	tok, id, hash, err := NewRefresh()
	if err != nil {
		t.Fatal(err)
	}
	gid, ghash, ok := ParseRefresh(tok)
	if !ok || gid != id || ghash != hash {
		t.Fatalf("ParseRefresh = %q %q %v", gid, ghash, ok)
	}
	for _, bad := range []string{"", "nodot", id + ".short", "x." + strings.Repeat("a", 43)} {
		if _, _, ok := ParseRefresh(bad); ok {
			t.Errorf("ParseRefresh(%q) accepted", bad)
		}
	}
}
