// Purpose: P4-T tests of the device and account routes (architecture.md
// §5.2): the current flag, revoking a device kills its refresh and access
// tokens at once, account deletion needs the login key and locks the
// account out immediately; plus W1 handoff item 1 (a 503 busy releases the
// backoff booking) and item 2 (a login flood across many emails and IPs
// answers only 401/429, never a 5xx from SQLITE_BUSY).
package api

import (
	"bytes"
	"context"
	"fmt"
	"log/slog"
	"net/http"
	"net/http/httptest"
	"path/filepath"
	"strings"
	"sync"
	"sync/atomic"
	"testing"
	"time"

	"github.com/Srbh007/xenon/services/eg-sync/internal/auth"
	"github.com/Srbh007/xenon/services/eg-sync/internal/store"
)

func TestDevicesListAndRevoke(t *testing.T) {
	e := newEnv(t, light)
	e.account("a@x.com")
	_, pc := e.login("a@x.com", key('L'), "pc")
	_, phone := e.login("a@x.com", key('L'), "phone")

	var list []deviceJSON
	r := e.do("GET", "/v1/devices", pc.AccessToken, nil)
	r.json(t, &list)
	if r.status != 200 || len(list) != 2 {
		t.Fatalf("list = %d %s", r.status, r.body)
	}
	for _, d := range list {
		if d.Current != (d.ID == pc.DeviceID) || d.Platform != "windows" || d.LastSeen == 0 {
			t.Fatalf("device row wrong: %+v (pc %s)", d, pc.DeviceID)
		}
	}

	// Another account can't revoke it, and bad ids are 404.
	e.account("b@x.com")
	_, b := e.login("b@x.com", key('L'), "pc")
	wantErr(t, e.do("DELETE", "/v1/devices/"+phone.DeviceID, b.AccessToken, nil), 404)
	wantErr(t, e.do("DELETE", "/v1/devices/nope", pc.AccessToken, nil), 404)

	if r := e.do("DELETE", "/v1/devices/"+phone.DeviceID, pc.AccessToken, nil); r.status != 204 {
		t.Fatalf("revoke = %d %s", r.status, r.body)
	}
	wantErr(t, e.do("DELETE", "/v1/devices/"+phone.DeviceID, pc.AccessToken, nil), 404) // already revoked
	// Its access token dies now, not in 15 minutes, and so does its refresh token.
	wantErr(t, e.do("GET", "/v1/vaults", phone.AccessToken, nil), 401)
	wantErr(t, e.do("POST", "/v1/auth/refresh", "", map[string]string{"refresh_token": phone.RefreshToken}), 401)
	// The revoking device is untouched and the list shrinks.
	r = e.do("GET", "/v1/devices", pc.AccessToken, nil)
	r.json(t, &list)
	if r.status != 200 || len(list) != 1 || !list[0].Current {
		t.Fatalf("after revoke = %d %s", r.status, r.body)
	}
	if r := e.do("POST", "/v1/auth/refresh", "", map[string]string{"refresh_token": pc.RefreshToken}); r.status != 200 {
		t.Fatalf("own refresh after revoking another = %d", r.status)
	}
}

func TestDeleteAccount(t *testing.T) {
	e := newEnv(t, light)
	tok, acct := e.user("a@x.com")
	e.vault(tok, vaultA)
	e.put(tok, "head", []byte("h"), absent)
	_, other := e.login("a@x.com", key('L'), "phone")

	wantErr(t, e.do("DELETE", "/v1/account", tok, map[string]any{}), 400)
	wantErr(t, e.do("DELETE", "/v1/account", "", map[string]any{"login_key": key('L')}), 401)
	wantErr(t, e.do("DELETE", "/v1/account", tok, map[string]any{"login_key": key('W')}), 401)
	// The wrong key booked a backoff: an immediate retry is 429.
	wantErr(t, e.do("DELETE", "/v1/account", tok, map[string]any{"login_key": key('L')}), 429)
	e.clock.add(2 * time.Second)
	if r := e.do("DELETE", "/v1/account", tok, map[string]any{"login_key": key('L')}); r.status != 204 {
		t.Fatalf("delete = %d %s", r.status, r.body)
	}
	// Locked out at once, on every device and path.
	wantErr(t, e.do("GET", "/v1/vaults", tok, nil), 401)
	wantErr(t, e.do("GET", "/v1/devices", other.AccessToken, nil), 401)
	wantErr(t, e.do("POST", "/v1/auth/refresh", "", map[string]string{"refresh_token": other.RefreshToken}), 401)
	if r, _ := e.login("a@x.com", key('L'), "pc"); r.status != 401 {
		t.Fatalf("login after delete = %d", r.status)
	}

	// Maintenance: not purged before 24 h, purged after; data cascades.
	ctx := context.Background()
	now := e.clock.now()
	if n, err := e.srv.Store.PurgeDeletedAccounts(ctx, now.Add(-24*time.Hour).Unix()); err != nil || n != 0 {
		t.Fatalf("early purge = %d %v", n, err)
	}
	if n, err := e.srv.Store.PurgeDeletedAccounts(ctx, now.Add(time.Second).Unix()); err != nil || n != 1 {
		t.Fatalf("purge = %d %v", n, err)
	}
	if _, err := e.srv.Store.AccountByID(ctx, acct); err != store.ErrNotFound {
		t.Fatalf("account still there: %v", err)
	}
	if vs, err := e.srv.Store.ListVaults(ctx, acct); err != nil || len(vs) != 0 {
		t.Fatalf("vaults left = %v %v", vs, err)
	}
	// The email can be registered again after the purge.
	e.account("a@x.com")
}

// W1 handoff item 1: a 503 (hasher busy) must not leave a failure booked.
func TestBusyReleasesBooking(t *testing.T) {
	e := newEnv(t, light)
	e.srv.HandlerTimeout = 300 * time.Millisecond
	e.account("a@x.com")
	free := e.hasher.Occupy()
	r, _ := e.login("a@x.com", key('L'), "pc")
	free()
	if r.status != 503 || r.header.Get("Retry-After") == "" {
		t.Fatalf("busy login = %d %s", r.status, r.body)
	}
	// Without the release this would be 429 for 1 s.
	if r, _ := e.login("a@x.com", key('L'), "pc"); r.status != 200 {
		t.Fatalf("login right after a 503 = %d %s", r.status, r.body)
	}
}

// W1 handoff item 2 (load test): a flood of wrong logins across many emails
// and client IPs. Every answer must be 401, 429 or 503 busy; a 500 would
// mean an overloaded SQLite surfaced as a server error.
func TestLoginFloodNoServerErrors(t *testing.T) {
	st, err := store.Open(context.Background(), filepath.Join(t.TempDir(), "flood.db"))
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { _ = st.Close() })
	h, err := auth.NewHasher(light)
	if err != nil {
		t.Fatal(err)
	}
	s := New(Server{Store: st, Hasher: h, Tokens: auth.NewTokens([]byte("jwt-secret-jwt-secret-jwt-secret-jwt-secret")),
		PreloginSecret: preSecret, AuthRatePerMin: 1 << 30})
	handler := s.Handler()
	const n = 400
	var seq atomic.Int64
	start := time.Now()
	sts := parallel(n, func() int {
		i := seq.Add(1)
		body := fmt.Sprintf(`{"email":"u%d@x.com","login_key":"%s","device_name":"pc","platform":"windows"}`,
			i%40, "V1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1dXV1c=")
		req := httptest.NewRequest("POST", "/v1/auth/login", strings.NewReader(body))
		req.RemoteAddr = fmt.Sprintf("10.0.%d.%d:1234", i%7, i%250+1)
		rec := httptest.NewRecorder()
		handler.ServeHTTP(rec, req)
		return rec.Code
	})
	// 503 (busy, Retry-After) is allowed when the runner is slow (-race):
	// the deadline passed while SQLite was serialising writers. 500 never is.
	c401, c429, c503 := count(sts, http.StatusUnauthorized), count(sts, http.StatusTooManyRequests), count(sts, http.StatusServiceUnavailable)
	if c401+c429+c503 != n || c401 == 0 {
		t.Fatalf("flood statuses: %d x401, %d x429, %d x503, others in %v", c401, c429, c503, sts)
	}
	t.Logf("flood: %d x401, %d x429, %d x503", c401, c429, c503)
	t.Logf("flood: %d logins in %v (%.0f req/s)", n, time.Since(start), float64(n)/time.Since(start).Seconds())
}

// Review item 5: the access log names the route pattern, never the path
// (vault uuids, object digests, device ids).
func TestAccessLogRouteNotPath(t *testing.T) {
	e := newEnv(t, light)
	var buf syncBuffer
	e.srv.Log = slog.New(slog.NewJSONHandler(&buf, nil))
	tok, _ := e.user("a@x.com")
	e.vault(tok, vaultA)
	e.put(tok, "deadbeef", []byte("x"), absent)
	e.do("GET", "/nope/"+vaultA, "", nil)
	out := buf.String()
	if strings.Contains(out, vaultA) || strings.Contains(out, "deadbeef") {
		t.Fatalf("log holds ids: %s", out)
	}
	for _, want := range []string{`"route":"PUT /v1/vaults/{uuid}/objects/{id}"`, `"route":"unmatched"`} {
		if !strings.Contains(out, want) {
			t.Fatalf("log lacks %s: %s", want, out)
		}
	}
}

type syncBuffer struct {
	mu sync.Mutex
	b  bytes.Buffer
}

func (s *syncBuffer) Write(p []byte) (int, error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	return s.b.Write(p)
}
func (s *syncBuffer) String() string { s.mu.Lock(); defer s.mu.Unlock(); return s.b.String() }

type codeErr int

func (c codeErr) Error() string { return "sqlite" }
func (c codeErr) Code() int     { return int(c) }

func TestInternalErrorBusyIs503(t *testing.T) {
	s := New(Server{})
	ctx, cancel := context.WithCancel(context.Background())
	cancel()
	for _, tc := range []struct {
		name string
		r    *http.Request
		err  error
		want int
	}{
		{"deadline passed", httptest.NewRequest("GET", "/", nil).WithContext(ctx), fmt.Errorf("x"), 503},
		{"sqlite busy", httptest.NewRequest("GET", "/", nil), fmt.Errorf("begin: %w", codeErr(5)), 503},
		{"sqlite busy_snapshot", httptest.NewRequest("GET", "/", nil), codeErr(517), 503},
		{"other sqlite", httptest.NewRequest("GET", "/", nil), codeErr(19), 500},
		{"plain", httptest.NewRequest("GET", "/", nil), fmt.Errorf("boom"), 500},
	} {
		rec := httptest.NewRecorder()
		s.internalError(rec, tc.r, tc.err)
		if rec.Code != tc.want || (tc.want == 503 && rec.Header().Get("Retry-After") != "1") {
			t.Fatalf("%s = %d %v", tc.name, rec.Code, rec.Header())
		}
	}
}
