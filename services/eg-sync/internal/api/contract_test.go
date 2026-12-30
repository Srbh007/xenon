// Purpose: contract tests for architecture.md §5.2 (auth rows and "Encodings
// and limits") that api_test.go does not cover.
package api

import (
	"encoding/json"
	"net/http"
	"sort"
	"strings"
	"testing"
	"time"
)

// wantErr asserts the status and that the body is a JSON {"error": "..."}.
func wantErr(t *testing.T, r resp, status int) {
	t.Helper()
	var m map[string]string
	if r.status != status {
		t.Fatalf("status = %d (%s), want %d", r.status, r.body, status)
	}
	if ct := r.header.Get("Content-Type"); ct != "application/json" {
		t.Fatalf("Content-Type = %q for %d %s", ct, r.status, r.body)
	}
	if err := json.Unmarshal(r.body, &m); err != nil || m["error"] == "" {
		t.Fatalf("error body is not JSON {error}: %q", r.body)
	}
}

func TestRegisterEachRequiredFieldMissing(t *testing.T) {
	e := newEnv(t, light)
	var fields []string
	for f := range regBody("a@x.com", "i") {
		fields = append(fields, f)
	}
	sort.Strings(fields)
	for _, f := range fields {
		t.Run(f, func(t *testing.T) {
			b := regBody("a@x.com", e.invite("a@x.com", time.Hour))
			delete(b, f)
			wantErr(t, e.do("POST", "/v1/auth/register", "", b), 400)
		})
	}
}

// "kdf_params is a JSON object": null is not one.
func TestRegisterNullKDFParams(t *testing.T) {
	e := newEnv(t, light)
	b := regBody("a@x.com", e.invite("a@x.com", time.Hour))
	b["kdf_params"] = json.RawMessage("null")
	wantErr(t, e.do("POST", "/v1/auth/register", "", b), 400)
}

var postRoutes = []string{"register", "prelogin", "login", "refresh", "recover", "rewrap"}

// session returns an access token so rewrap reaches its body checks.
func (e *env) session() string {
	e.t.Helper()
	e.account("s@x.com")
	_, s := e.login("s@x.com", key('L'), "pc")
	return s.AccessToken
}

func TestUnknownFieldOnEveryRoute(t *testing.T) {
	e := newEnv(t, light)
	tok := e.session()
	for _, p := range postRoutes {
		t.Run(p, func(t *testing.T) {
			wantErr(t, e.do("POST", "/v1/auth/"+p, tok, `{"surprise":1}`), 400)
		})
	}
}

func TestBodyOver64KiBOnEveryRoute(t *testing.T) {
	e := newEnv(t, light)
	tok := e.session()
	big := `{"email":"` + strings.Repeat("a", maxJSONBody) + `"}`
	for _, p := range postRoutes {
		t.Run(p, func(t *testing.T) {
			wantErr(t, e.do("POST", "/v1/auth/"+p, tok, big), 413)
		})
	}
}

// The cap is on the body, so a small object followed by 70 KiB of padding is
// also over it.
func TestPaddedBodyOver64KiB(t *testing.T) {
	e := newEnv(t, light)
	wantErr(t, e.do("POST", "/v1/auth/prelogin", "", `{"email":"a@x.com"}`+strings.Repeat(" ", 70<<10)), 413)
}

func TestSecondRegisterSameEmail(t *testing.T) {
	e := newEnv(t, light)
	e.account("a@x.com")
	wantErr(t, e.do("POST", "/v1/auth/register", "", regBody("A@x.com", e.invite("a@x.com", time.Hour))), http.StatusForbidden)
}

func TestPreloginUnknownDefaults(t *testing.T) {
	e := newEnv(t, light)
	a := e.do("POST", "/v1/auth/prelogin", "", map[string]string{"email": "g@x.com"})
	b := e.do("POST", "/v1/auth/prelogin", "", map[string]string{"email": "g@x.com"})
	var o struct {
		Salt   []byte          `json:"kdf_salt"`
		Params json.RawMessage `json:"kdf_params"`
	}
	a.json(t, &o)
	if a.status != 200 || string(a.body) != string(b.body) || len(o.Salt) != 16 || string(o.Params) != params {
		t.Fatalf("prelogin = %d %s / %s", a.status, a.body, b.body)
	}
	wantErr(t, e.do("POST", "/v1/auth/prelogin", "", map[string]string{"email": "nope"}), 400)
}

func TestImmediateReplayRevokesRotatedToken(t *testing.T) {
	e := newEnv(t, light)
	e.account("a@x.com")
	_, s := e.login("a@x.com", key('L'), "pc")
	body := map[string]string{"refresh_token": s.RefreshToken}
	first := e.do("POST", "/v1/auth/refresh", "", body)
	var pair map[string]string
	first.json(t, &pair)
	wantErr(t, e.do("POST", "/v1/auth/refresh", "", body), 401)
	e.clock.add(time.Minute)
	wantErr(t, e.do("POST", "/v1/auth/refresh", "", map[string]string{"refresh_token": pair["refresh_token"]}), 401)
}

func TestErrorBodiesAndRetryAfter(t *testing.T) {
	e := newEnv(t, light)
	e.account("a@x.com")
	wantErr(t, e.do("GET", "/nope", "", nil), 404)
	wantErr(t, e.do("GET", "/v1/auth/login", "", nil), 405)
	wantErr(t, e.do("POST", "/v1/auth/rewrap", "", rewrapBody(key('L'))), 401)

	retry := func(r resp) {
		t.Helper()
		wantErr(t, r, 429)
		if r.header.Get("Retry-After") == "" {
			t.Fatal("429 without Retry-After")
		}
	}
	bad := regBody("z@x.com", "guess")
	wantErr(t, e.do("POST", "/v1/auth/register", "", bad), 403)
	retry(e.do("POST", "/v1/auth/register", "", bad))

	tok := map[string]string{"refresh_token": "garbage"}
	wantErr(t, e.do("POST", "/v1/auth/refresh", "", tok), 401)
	retry(e.do("POST", "/v1/auth/refresh", "", tok))

	r, s := e.login("a@x.com", key('L'), "pc")
	if r.status != 200 {
		t.Fatalf("login = %d", r.status)
	}
	wantErr(t, e.do("POST", "/v1/auth/rewrap", s.AccessToken, rewrapBody(key('W'))), 401)
	retry(e.do("POST", "/v1/auth/rewrap", s.AccessToken, rewrapBody(key('W'))))

	e.srv.limiter = newIPLimiter(0, e.clock.now)
	retry(e.do("POST", "/v1/auth/prelogin", "", map[string]string{"email": "a@x.com"}))
}

func TestHealthDegraded(t *testing.T) {
	e := newEnv(t, light)
	ok := e.do("GET", "/health", "", nil)
	var m map[string]any
	ok.json(t, &m)
	if len(m) != 2 {
		t.Fatalf("health has extra fields: %s", ok.body)
	}
	_ = e.srv.Store.Close()
	r := e.do("GET", "/health", "", nil)
	r.json(t, &m)
	if r.status != 503 || m["status"] != "degraded" {
		t.Fatalf("closed db = %d %s", r.status, r.body)
	}
}
