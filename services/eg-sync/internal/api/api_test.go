// Purpose: end-to-end tests of the W1 routes over httptest with a temp DB
// (P4-06): register + invite rules, prelogin salt stability, unknown-email
// parity, login backoff, refresh rotation with family revocation, rewrap
// needing a fresh token plus the login key, and recover limits.
package api

import (
	"bytes"
	"context"
	"encoding/json"
	"io"
	"net/http"
	"net/http/httptest"
	"path/filepath"
	"sort"
	"strings"
	"sync"
	"testing"
	"time"

	"github.com/Srbh007/xenon/services/eg-sync/internal/auth"
	"github.com/Srbh007/xenon/services/eg-sync/internal/store"
)

// clock is a settable time source shared by the server and the test.
type clock struct {
	mu sync.Mutex
	t  time.Time
}

func (c *clock) now() time.Time { c.mu.Lock(); defer c.mu.Unlock(); return c.t }
func (c *clock) add(d time.Duration) {
	c.mu.Lock()
	c.t = c.t.Add(d)
	c.mu.Unlock()
}

type env struct {
	t      *testing.T
	srv    *Server
	ts     *httptest.Server
	clock  *clock
	hasher *auth.Hasher
}

var preSecret = []byte("prelogin-secret-prelogin-secret-0")

func newEnv(t *testing.T, params auth.HashParams) *env {
	t.Helper()
	st, err := store.Open(context.Background(), filepath.Join(t.TempDir(), "api.db"))
	if err != nil {
		t.Fatal(err)
	}
	h, err := auth.NewHasher(params)
	if err != nil {
		t.Fatal(err)
	}
	c := &clock{t: time.Unix(1_800_000_000, 0)}
	s := New(Server{Store: st, Hasher: h, Tokens: auth.NewTokens([]byte("jwt-secret-jwt-secret-jwt-secret-jwt-secret")),
		PreloginSecret: preSecret, Now: c.now, AuthRatePerMin: 100000, Version: "test"})
	ts := httptest.NewServer(s.Handler())
	t.Cleanup(func() { ts.Close(); _ = st.Close() })
	return &env{t: t, srv: s, ts: ts, clock: c, hasher: h}
}

var light = auth.HashParams{MemoryKiB: 1024, Time: 1, Threads: 1}

type resp struct {
	status int
	header http.Header
	body   []byte
}

func (r resp) json(t *testing.T, v any) {
	t.Helper()
	if err := json.Unmarshal(r.body, v); err != nil {
		t.Fatalf("decode %q: %v", r.body, err)
	}
}

func (e *env) do(method, path, bearer string, body any) resp {
	e.t.Helper()
	var rd io.Reader
	switch b := body.(type) {
	case nil:
	case string:
		rd = strings.NewReader(b)
	default:
		buf, err := json.Marshal(b)
		if err != nil {
			e.t.Fatal(err)
		}
		rd = bytes.NewReader(buf)
	}
	req, err := http.NewRequest(method, e.ts.URL+path, rd)
	if err != nil {
		e.t.Fatal(err)
	}
	if bearer != "" {
		req.Header.Set("Authorization", "Bearer "+bearer)
	}
	res, err := e.ts.Client().Do(req)
	if err != nil {
		e.t.Fatal(err)
	}
	defer res.Body.Close()
	b, err := io.ReadAll(res.Body)
	if err != nil {
		e.t.Fatal(err)
	}
	return resp{res.StatusCode, res.Header, b}
}

func key(c byte) []byte  { return bytes.Repeat([]byte{c}, 32) }
func salt(c byte) []byte { return bytes.Repeat([]byte{c}, 16) }

const params = `{"alg":"argon2id","m":65536,"t":3,"p":1}`

func (e *env) invite(email string, ttl time.Duration) string {
	e.t.Helper()
	code, hash, err := auth.NewInviteCode()
	if err != nil {
		e.t.Fatal(err)
	}
	if err := e.srv.Store.CreateInvite(context.Background(), hash, email, e.clock.now().Add(ttl).Unix()); err != nil {
		e.t.Fatal(err)
	}
	return code
}

func regBody(email, invite string) map[string]any {
	return map[string]any{"email": email, "invite": invite, "login_key": key('L'), "kdf_salt": salt('S'),
		"kdf_params": json.RawMessage(params), "wrapped_data_key": []byte("wrapped-kek"),
		"recovery_login_key": key('R'), "recovery_wrapped_data_key": []byte("recovery-wrapped-kek")}
}

// account registers email with login key 'L' and recovery key 'R'.
func (e *env) account(email string) {
	e.t.Helper()
	if r := e.do("POST", "/v1/auth/register", "", regBody(email, e.invite(email, time.Hour))); r.status != 200 {
		e.t.Fatalf("register: %d %s", r.status, r.body)
	}
}

type loginOut struct {
	AccessToken    string `json:"access_token"`
	RefreshToken   string `json:"refresh_token"`
	DeviceID       string `json:"device_id"`
	WrappedDataKey []byte `json:"wrapped_data_key"`
}

func (e *env) login(email string, k []byte, device string) (resp, loginOut) {
	e.t.Helper()
	r := e.do("POST", "/v1/auth/login", "", map[string]any{"email": email, "login_key": k, "device_name": device, "platform": "windows"})
	var out loginOut
	if r.status == 200 {
		r.json(e.t, &out)
	}
	return r, out
}

func TestHealth(t *testing.T) {
	e := newEnv(t, light)
	r := e.do("GET", "/health", "", nil)
	var got map[string]string
	r.json(t, &got)
	if r.status != 200 || got["status"] != "ok" || got["version"] != "test" {
		t.Fatalf("health = %d %v", r.status, got)
	}
}

func TestRegister(t *testing.T) {
	e := newEnv(t, light)
	used := e.invite("used@x.com", time.Hour)
	if r := e.do("POST", "/v1/auth/register", "", regBody("used@x.com", used)); r.status != 200 {
		t.Fatalf("setup register: %d %s", r.status, r.body)
	}
	tests := []struct {
		name   string
		body   any
		status int
	}{
		{"good (email case folded)", regBody("New@X.com ", e.invite("new@x.com", time.Hour)), 200},
		{"invite for another email", regBody("other@x.com", e.invite("someone@x.com", time.Hour)), 403},
		{"invite used twice", regBody("used@x.com", used), 403},
		{"expired invite", regBody("late@x.com", e.invite("late@x.com", -time.Second)), 403},
		{"made-up invite", regBody("nobody@x.com", "not-a-real-invite"), 403},
		{"bad salt length", func() any {
			b := regBody("s@x.com", e.invite("s@x.com", time.Hour))
			b["kdf_salt"] = salt('S')[:8]
			return b
		}(), 400},
		{"missing recovery key", func() any {
			b := regBody("m@x.com", e.invite("m@x.com", time.Hour))
			delete(b, "recovery_login_key")
			return b
		}(), 400},
		{"unknown field", func() any { b := regBody("u@x.com", "x"); b["passphrase"] = "nope"; return b }(), 400},
		{"not json", "{", 400},
	}
	for _, tc := range tests {
		t.Run(tc.name, func(t *testing.T) {
			if r := e.do("POST", "/v1/auth/register", "", tc.body); r.status != tc.status {
				t.Fatalf("status = %d (%s), want %d", r.status, r.body, tc.status)
			}
		})
	}
}

func TestRegisterBadInviteBacksOff(t *testing.T) {
	e := newEnv(t, light)
	if r := e.do("POST", "/v1/auth/register", "", regBody("a@x.com", "guess-1")); r.status != 403 {
		t.Fatalf("first guess = %d", r.status)
	}
	if r := e.do("POST", "/v1/auth/register", "", regBody("a@x.com", "guess-2")); r.status != 429 {
		t.Fatalf("immediate second guess = %d, want 429", r.status)
	}
}

func TestPreloginSaltStability(t *testing.T) {
	e := newEnv(t, light)
	e.account("known@x.com")
	type out struct {
		KDFSalt   []byte          `json:"kdf_salt"`
		KDFParams json.RawMessage `json:"kdf_params"`
	}
	ask := func(email string) out {
		r := e.do("POST", "/v1/auth/prelogin", "", map[string]string{"email": email})
		if r.status != 200 {
			t.Fatalf("prelogin %s = %d", email, r.status)
		}
		var o out
		r.json(t, &o)
		return o
	}
	known := ask("known@x.com")
	if !bytes.Equal(known.KDFSalt, salt('S')) || string(known.KDFParams) != params {
		t.Fatalf("known account got %+v", known)
	}
	u1, u2 := ask("ghost@x.com"), ask("GHOST@x.com")
	if !bytes.Equal(u1.KDFSalt, u2.KDFSalt) {
		t.Fatal("unknown-email salt changed between asks")
	}
	if !bytes.Equal(u1.KDFSalt, auth.PreloginSalt(preSecret, "ghost@x.com")) {
		t.Fatal("unknown-email salt is not HMAC(prelogin secret, email)")
	}
	if len(u1.KDFSalt) != len(known.KDFSalt) || string(u1.KDFParams) != string(known.KDFParams) {
		t.Fatal("unknown-email answer has a different shape from a real one")
	}
	if bytes.Equal(ask("other-ghost@x.com").KDFSalt, u1.KDFSalt) {
		t.Fatal("two unknown emails share a salt")
	}
}

// TestUnknownEmailParity: a wrong key for a real account and any key for an
// unknown email must give the same status and body and run exactly one
// Argon2 verify each, with similar timing (real server-side params).
func TestUnknownEmailParity(t *testing.T) {
	e := newEnv(t, auth.DefaultHashParams)
	e.account("real@x.com")
	const runs = 7
	measure := func(email string) ([]time.Duration, resp) {
		var ds []time.Duration
		var last resp
		for i := 0; i < runs; i++ {
			e.clock.add(time.Hour) // step past the backoff from the previous try
			before := e.hasher.Verifies.Load()
			start := time.Now()
			last, _ = e.login(email, key('W'), "pc")
			ds = append(ds, time.Since(start))
			if n := e.hasher.Verifies.Load() - before; n != 1 {
				t.Fatalf("%s: argon2 verifies = %d, want 1", email, n)
			}
		}
		sort.Slice(ds, func(i, j int) bool { return ds[i] < ds[j] })
		return ds, last
	}
	known, kr := measure("real@x.com")
	unknown, ur := measure("ghost@x.com")
	if kr.status != 401 || ur.status != 401 || !bytes.Equal(kr.body, ur.body) {
		t.Fatalf("responses differ: %d %s vs %d %s", kr.status, kr.body, ur.status, ur.body)
	}
	km, um := known[runs/2], unknown[runs/2]
	ratio := float64(km) / float64(um)
	if ratio < 0.5 || ratio > 2 {
		t.Fatalf("median timing known=%v unknown=%v (ratio %.2f) not within 2x", km, um, ratio)
	}
}

func TestLoginBackoff(t *testing.T) {
	e := newEnv(t, light)
	e.account("a@x.com")
	steps := []struct {
		name    string
		advance time.Duration
		key     []byte
		status  int
		retry   string
	}{
		{"wrong key", 0, key('W'), 401, ""},
		{"retry at once is held 1 s", 0, key('L'), 429, "1"},
		{"after 1 s, wrong again", time.Second, key('W'), 401, ""},
		{"held 2 s now", time.Second, key('L'), 429, "1"},
		{"after 2 s the right key works", time.Second, key('L'), 200, ""},
		{"success cleared the counter", 0, key('W'), 401, ""},
		{"back to a 1 s wait", 0, key('L'), 429, "1"},
	}
	for _, st := range steps {
		e.clock.add(st.advance)
		r, _ := e.login("a@x.com", st.key, "pc")
		if r.status != st.status {
			t.Fatalf("%s: status = %d (%s), want %d", st.name, r.status, r.body, st.status)
		}
		if st.retry != "" && r.header.Get("Retry-After") != st.retry {
			t.Fatalf("%s: Retry-After = %q, want %q", st.name, r.header.Get("Retry-After"), st.retry)
		}
	}
	// Unknown emails back off the same way, so 429 doesn't reveal existence.
	if r, _ := e.login("ghost@x.com", key('W'), "pc"); r.status != 401 {
		t.Fatalf("ghost first = %d", r.status)
	}
	if r, _ := e.login("ghost@x.com", key('W'), "pc"); r.status != 429 {
		t.Fatalf("ghost second = %d, want 429", r.status)
	}
}

func TestLoginReturnsSession(t *testing.T) {
	e := newEnv(t, light)
	e.account("a@x.com")
	r, out := e.login("a@x.com", key('L'), "pc")
	if r.status != 200 || out.AccessToken == "" || out.RefreshToken == "" || out.DeviceID == "" ||
		string(out.WrappedDataKey) != "wrapped-kek" {
		t.Fatalf("login = %d %+v", r.status, out)
	}
	if strings.Contains(string(r.body), "auth_hash") || r.header.Get("Cache-Control") != "no-store" {
		t.Fatalf("login response leaks or is cacheable: %s", r.body)
	}
}

func TestRefreshRotationAndReuse(t *testing.T) {
	e := newEnv(t, light)
	e.account("a@x.com")
	_, s := e.login("a@x.com", key('L'), "pc")
	refresh := func(tok string) (int, map[string]string) {
		r := e.do("POST", "/v1/auth/refresh", "", map[string]string{"refresh_token": tok})
		var out map[string]string
		if r.status == 200 {
			r.json(t, &out)
		}
		return r.status, out
	}
	st, p1 := refresh(s.RefreshToken)
	if st != 200 || p1["refresh_token"] == s.RefreshToken || p1["access_token"] == "" {
		t.Fatalf("first refresh = %d %v", st, p1)
	}
	st, p2 := refresh(p1["refresh_token"])
	if st != 200 {
		t.Fatalf("second refresh = %d", st)
	}
	// Replay the first token: the whole family dies, including p2's token.
	if st, _ := refresh(s.RefreshToken); st != 401 {
		t.Fatalf("reuse = %d, want 401", st)
	}
	e.clock.add(time.Hour) // past any backoff
	if st, _ := refresh(p2["refresh_token"]); st != 401 {
		t.Fatalf("newest token after reuse = %d, want 401 (family revoked)", st)
	}
	if st, _ := refresh("garbage"); st != 401 {
		t.Fatalf("garbage = %d", st)
	}
	// Expired refresh token.
	_, s2 := e.login("a@x.com", key('L'), "pc2")
	e.clock.add(auth.RefreshTTL + time.Second)
	if st, _ := refresh(s2.RefreshToken); st != 401 {
		t.Fatalf("expired refresh = %d, want 401", st)
	}
}

func rewrapBody(current []byte) map[string]any {
	return map[string]any{"login_key": current, "new_login_key": key('N'), "new_kdf_salt": salt('T'),
		"new_kdf_params": json.RawMessage(params), "new_wrapped_data_key": []byte("new-wrapped-kek")}
}

func TestRewrapNeedsFreshTokenAndLoginKey(t *testing.T) {
	e := newEnv(t, light)
	e.account("a@x.com")
	_, pc := e.login("a@x.com", key('L'), "pc")
	_, laptop := e.login("a@x.com", key('L'), "laptop")

	tests := []struct {
		name   string
		bearer string
		body   any
		status int
	}{
		{"no token", "", rewrapBody(key('L')), 401},
		{"bad token", "x.y.z", rewrapBody(key('L')), 401},
		{"refresh token as bearer", pc.RefreshToken, rewrapBody(key('L')), 401},
		{"wrong login key", pc.AccessToken, rewrapBody(key('W')), 401},
	}
	for _, tc := range tests {
		t.Run(tc.name, func(t *testing.T) {
			e.clock.add(5 * time.Second) // past the 1 s backoff from a wrong key
			if r := e.do("POST", "/v1/auth/rewrap", tc.bearer, tc.body); r.status != tc.status {
				t.Fatalf("status = %d (%s), want %d", r.status, r.body, tc.status)
			}
		})
	}

	// A stale access token (older than 15 min) is refused even with the key.
	e.clock.add(auth.AccessTTL)
	if r := e.do("POST", "/v1/auth/rewrap", pc.AccessToken, rewrapBody(key('L'))); r.status != 401 {
		t.Fatalf("expired access token = %d, want 401", r.status)
	}
	// Fresh token via refresh, then success.
	r := e.do("POST", "/v1/auth/refresh", "", map[string]string{"refresh_token": pc.RefreshToken})
	var pair map[string]string
	r.json(t, &pair)
	if r := e.do("POST", "/v1/auth/rewrap", pair["access_token"], rewrapBody(key('L'))); r.status != 204 {
		t.Fatalf("rewrap = %d %s", r.status, r.body)
	}
	// Old key is dead, new key works and returns the new wrapped key.
	e.clock.add(time.Minute)
	if r, _ := e.login("a@x.com", key('L'), "x"); r.status != 401 {
		t.Fatalf("old key after rewrap = %d", r.status)
	}
	e.clock.add(time.Minute)
	if r, out := e.login("a@x.com", key('N'), "x"); r.status != 200 || string(out.WrappedDataKey) != "new-wrapped-kek" {
		t.Fatalf("new key = %d %+v", r.status, out)
	}
	// The other device's family is revoked; this device's survives.
	if r := e.do("POST", "/v1/auth/refresh", "", map[string]string{"refresh_token": laptop.RefreshToken}); r.status != 401 {
		t.Fatalf("other device refresh after rewrap = %d, want 401", r.status)
	}
	if r := e.do("POST", "/v1/auth/refresh", "", map[string]string{"refresh_token": pair["refresh_token"]}); r.status != 200 {
		t.Fatalf("own device refresh after rewrap = %d, want 200", r.status)
	}
}

func recoverBody(email string, rk []byte) map[string]any {
	b := rewrapBody(nil)
	delete(b, "login_key")
	b["email"], b["recovery_login_key"] = email, rk
	return b
}

func TestRecover(t *testing.T) {
	e := newEnv(t, light)
	e.account("a@x.com")
	_, pc := e.login("a@x.com", key('L'), "pc")

	for i := 1; i <= 3; i++ {
		if r := e.do("POST", "/v1/auth/recover", "", recoverBody("a@x.com", key('W'))); r.status != 401 {
			t.Fatalf("wrong recovery key try %d = %d", i, r.status)
		}
	}
	r := e.do("POST", "/v1/auth/recover", "", recoverBody("a@x.com", key('R')))
	if r.status != 429 || r.header.Get("Retry-After") != "3600" {
		t.Fatalf("4th try = %d Retry-After %q, want 429 3600", r.status, r.header.Get("Retry-After"))
	}
	// Unknown email: same 401 and one dummy verify.
	before := e.hasher.Verifies.Load()
	if r := e.do("POST", "/v1/auth/recover", "", recoverBody("ghost@x.com", key('R'))); r.status != 401 {
		t.Fatalf("unknown email = %d", r.status)
	}
	if e.hasher.Verifies.Load()-before != 1 {
		t.Fatal("unknown-email recover skipped the dummy verify")
	}

	e.clock.add(time.Hour)
	if r := e.do("POST", "/v1/auth/recover", "", recoverBody("a@x.com", key('R'))); r.status != 204 {
		t.Fatalf("recover = %d %s", r.status, r.body)
	}
	if r := e.do("POST", "/v1/auth/refresh", "", map[string]string{"refresh_token": pc.RefreshToken}); r.status != 401 {
		t.Fatalf("refresh after recover = %d, want 401 (all families revoked)", r.status)
	}
	if r, out := e.login("a@x.com", key('N'), "pc"); r.status != 200 || string(out.WrappedDataKey) != "new-wrapped-kek" {
		t.Fatalf("login with new key = %d", r.status)
	}
}

func TestBodyLimitAndUnknownRoute(t *testing.T) {
	e := newEnv(t, light)
	big := `{"email":"` + strings.Repeat("a", maxJSONBody) + `"}`
	if r := e.do("POST", "/v1/auth/prelogin", "", big); r.status != 413 {
		t.Fatalf("big body = %d, want 413", r.status)
	}
	if r := e.do("GET", "/v1/auth/login", "", nil); r.status != 405 {
		t.Fatalf("wrong method = %d, want 405", r.status)
	}
	if r := e.do("GET", "/nope", "", nil); r.status != 404 || !strings.Contains(string(r.body), "error") {
		t.Fatalf("unknown route = %d %s", r.status, r.body)
	}
}

func TestIPRateLimit(t *testing.T) {
	e := newEnv(t, light)
	e.srv.limiter = newIPLimiter(2, e.clock.now)
	for i, want := range []int{200, 200, 429} {
		if r := e.do("POST", "/v1/auth/prelogin", "", map[string]string{"email": "a@x.com"}); r.status != want {
			t.Fatalf("request %d = %d, want %d", i, r.status, want)
		}
	}
}
