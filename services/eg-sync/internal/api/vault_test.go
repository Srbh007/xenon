// Purpose: P4-T tests of the vault routes (architecture.md §5.2) against
// what Helium's vault client expects: idempotent create, compare-and-set
// writes (two racing PUTs with one If-Match: one 200, one 412), ETag and
// If-Match round trip, max_bytes and the 16 MiB cap (413), quota (507),
// collect, and no access to another account's vault.
package api

import (
	"bytes"
	"context"
	"encoding/json"
	"fmt"
	"io"
	"net/http"
	"strings"
	"testing"

	"github.com/Srbh007/xenon/services/eg-sync/internal/store"
)

const vaultA = "0f8fad5b-d9cb-469f-a165-70867728950e"

// raw sends body as bytes with extra headers.
func (e *env) raw(method, path, bearer string, body []byte, hdr map[string]string) resp {
	e.t.Helper()
	var rd io.Reader
	if body != nil {
		rd = bytes.NewReader(body)
	}
	req, err := http.NewRequest(method, e.ts.URL+path, rd)
	if err != nil {
		e.t.Fatal(err)
	}
	if bearer != "" {
		req.Header.Set("Authorization", "Bearer "+bearer)
	}
	for k, v := range hdr {
		req.Header.Set(k, v)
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

// user registers email and returns an access token and the account id.
func (e *env) user(email string) (token, accountID string) {
	e.t.Helper()
	e.account(email)
	_, s := e.login(email, key('L'), "pc")
	a, err := e.srv.Store.AccountByEmail(context.Background(), email)
	if err != nil {
		e.t.Fatal(err)
	}
	return s.AccessToken, a.ID
}

func (e *env) vault(tok, uuid string) {
	e.t.Helper()
	if r := e.do("POST", "/v1/vaults", tok, map[string]any{"uuid": uuid, "name": "Work"}); r.status != 201 {
		e.t.Fatalf("create vault: %d %s", r.status, r.body)
	}
}

func objPath(id string) string { return "/v1/vaults/" + vaultA + "/objects/" + id }

func (e *env) put(tok, id string, data []byte, hdr map[string]string) resp {
	e.t.Helper()
	return e.raw("PUT", objPath(id), tok, data, hdr)
}

func revOf(t *testing.T, r resp) string {
	t.Helper()
	var m map[string]string
	r.json(t, &m)
	if m["revision"] == "" || r.header.Get("ETag") != `"`+m["revision"]+`"` {
		t.Fatalf("revision %q, ETag %q", m["revision"], r.header.Get("ETag"))
	}
	return m["revision"]
}

var absent = map[string]string{"If-None-Match": "*"}

func TestVaultCreateListIdempotent(t *testing.T) {
	e := newEnv(t, light)
	tok, _ := e.user("a@x.com")
	e.vault(tok, vaultA)
	// Same uuid again from the owner: 200, not 409 (Helium: idempotent by uuid).
	r := e.do("POST", "/v1/vaults", tok, map[string]any{"uuid": vaultA, "name": "Other"})
	var v vaultJSON
	r.json(t, &v)
	if r.status != 200 || v.Name != "Work" {
		t.Fatalf("repeat create = %d %s", r.status, r.body)
	}
	// Another account: 409.
	other, _ := e.user("b@x.com")
	wantErr(t, e.do("POST", "/v1/vaults", other, map[string]any{"uuid": vaultA, "name": "x"}), 409)
	// Bad uuid (uppercase), empty or control-char name, unknown field: 400.
	for _, body := range []map[string]any{
		{"uuid": strings.ToUpper(vaultA), "name": "x"},
		{"uuid": vaultA, "name": ""},
		{"uuid": vaultA, "name": "a\nb"},
		{"uuid": vaultA, "name": strings.Repeat("n", 129)},
		{"uuid": vaultA, "name": "x", "extra": 1},
	} {
		wantErr(t, e.do("POST", "/v1/vaults", tok, body), 400)
	}
	var list []vaultJSON
	r = e.do("GET", "/v1/vaults", tok, nil)
	r.json(t, &list)
	if r.status != 200 || len(list) != 1 || list[0].UUID != vaultA {
		t.Fatalf("list = %d %s", r.status, r.body)
	}
	r = e.do("GET", "/v1/vaults", other, nil)
	if r.status != 200 || strings.TrimSpace(string(r.body)) != "[]" {
		t.Fatalf("other's list = %d %s", r.status, r.body)
	}
	wantErr(t, e.do("GET", "/v1/vaults", "", nil), 401)
}

func TestObjectConditionalWrites(t *testing.T) {
	e := newEnv(t, light)
	tok, _ := e.user("a@x.com")
	e.vault(tok, vaultA)

	wantErr(t, e.raw("GET", objPath("head"), tok, nil, nil), 404)
	wantErr(t, e.put(tok, "head", []byte("v1"), nil), 428)
	wantErr(t, e.put(tok, "head", []byte("v1"), map[string]string{"If-None-Match": "*", "If-Match": `"x"`}), 400)
	wantErr(t, e.put(tok, "head", []byte("v1"), map[string]string{"If-None-Match": `"abc"`}), 400)
	wantErr(t, e.put(tok, "head", []byte("v1"), map[string]string{"If-Match": "*"}), 400)
	// If-Match on a missing object: condition failed.
	wantErr(t, e.put(tok, "head", []byte("v1"), map[string]string{"If-Match": `"nope"`}), 412)

	r := e.put(tok, "head", []byte("v1"), absent)
	if r.status != 200 {
		t.Fatalf("create = %d %s", r.status, r.body)
	}
	rev1 := revOf(t, r)
	wantErr(t, e.put(tok, "head", []byte("v1b"), absent), 412) // exists now

	g := e.raw("GET", objPath("head"), tok, nil, nil)
	if g.status != 200 || string(g.body) != "v1" || g.header.Get("ETag") != `"`+rev1+`"` ||
		g.header.Get("Content-Type") != "application/octet-stream" || g.header.Get("Cache-Control") != "no-store" {
		t.Fatalf("get = %d %q %v", g.status, g.body, g.header)
	}
	// Replace with the quoted ETag; then the old revision, bare, is stale.
	r = e.put(tok, "head", []byte("v2"), map[string]string{"If-Match": g.header.Get("ETag")})
	if r.status != 200 {
		t.Fatalf("replace = %d %s", r.status, r.body)
	}
	rev2 := revOf(t, r)
	if rev2 == rev1 {
		t.Fatal("revision did not change")
	}
	wantErr(t, e.put(tok, "head", []byte("v3"), map[string]string{"If-Match": rev1}), 412)
	r = e.put(tok, "head", []byte("v3"), map[string]string{"If-Match": rev2}) // bare form works too
	if r.status != 200 {
		t.Fatalf("bare If-Match = %d %s", r.status, r.body)
	}
	// Bad ids and vaults are 404; a bad epoch is 400.
	wantErr(t, e.put(tok, strings.Repeat("a", 65), []byte("x"), absent), 404)
	wantErr(t, e.put(tok, "a%20b", []byte("x"), absent), 404)
	wantErr(t, e.raw("PUT", "/v1/vaults/"+strings.Replace(vaultA, "0", "1", 1)+"/objects/x", tok, []byte("x"), absent), 404)
	wantErr(t, e.put(tok, "c1", []byte("x"), map[string]string{"If-None-Match": "*", "X-Retention-Epoch": "-1"}), 400)
	wantErr(t, e.put(tok, "c1", []byte("x"), map[string]string{"If-None-Match": "*", "X-Retention-Epoch": "2147483648"}), 400)
	if r := e.put(tok, "c1", []byte("x"), map[string]string{"If-None-Match": "*", "X-Retention-Epoch": "2147483647"}); r.status != 200 {
		t.Fatalf("max epoch = %d %s", r.status, r.body)
	}
}

// Two writers race on the head with the same If-Match: exactly one wins and
// the other gets kConflict; the stored head is the winner's.
func TestObjectCASRace(t *testing.T) {
	e := newEnv(t, light)
	tok, _ := e.user("a@x.com")
	e.vault(tok, vaultA)
	rev := revOf(t, e.put(tok, "head", []byte("base"), absent))
	for round := 0; round < 5; round++ {
		bodies := make(chan string, 16)
		sts := parallel(16, func() int {
			r := e.put(tok, "head", []byte("x"), map[string]string{"If-Match": `"` + rev + `"`})
			if r.status == 200 {
				var m map[string]string
				_ = json.Unmarshal(r.body, &m)
				bodies <- m["revision"]
			}
			return r.status
		})
		if count(sts, 200) != 1 || count(sts, 412) != 15 {
			t.Fatalf("round %d statuses = %v, want one 200 and fifteen 412", round, sts)
		}
		close(bodies)
		rev = <-bodies
		if g := e.raw("GET", objPath("head"), tok, nil, nil); g.header.Get("ETag") != `"`+rev+`"` {
			t.Fatalf("stored head is not the winner's: %v", g.header.Get("ETag"))
		}
	}
	// Racing creates of one immutable object: one 200, the rest 412.
	sts := parallel(16, func() int { return e.put(tok, "deadbeef", []byte("c"), absent).status })
	if count(sts, 200) != 1 || count(sts, 412) != 15 {
		t.Fatalf("create race = %v", sts)
	}
}

func TestObjectSizeLimits(t *testing.T) {
	e := newEnv(t, light)
	tok, acct := e.user("a@x.com")
	e.vault(tok, vaultA)
	if err := e.srv.Store.SetQuota(context.Background(), acct, 64<<20); err != nil {
		t.Fatal(err)
	}
	big := bytes.Repeat([]byte{7}, maxObjectBytes)
	if r := e.put(tok, "big", big, absent); r.status != 200 {
		t.Fatalf("16 MiB exactly = %d %s", r.status, r.body)
	}
	wantErr(t, e.put(tok, "big2", append(big, 1), absent), 413)
	if r := e.raw("GET", objPath("big"), tok, nil, nil); r.status != 200 || len(r.body) != maxObjectBytes {
		t.Fatalf("get big = %d len %d", r.status, len(r.body))
	}
	wantErr(t, e.raw("GET", objPath("big")+"?max_bytes=100", tok, nil, nil), 413)
	wantErr(t, e.raw("GET", objPath("big")+"?max_bytes=-1", tok, nil, nil), 400)
	wantErr(t, e.raw("GET", objPath("big")+"?max_bytes=x", tok, nil, nil), 400)
	e.put(tok, "small", []byte("12345"), absent)
	if r := e.raw("GET", objPath("small")+"?max_bytes=5", tok, nil, nil); r.status != 200 || string(r.body) != "12345" {
		t.Fatalf("exact max_bytes = %d %q", r.status, r.body)
	}
}

func TestQuotaAndCollect(t *testing.T) {
	e := newEnv(t, light)
	tok, acct := e.user("a@x.com")
	e.vault(tok, vaultA)
	ctx := context.Background()
	if err := e.srv.Store.SetQuota(ctx, acct, 100); err != nil {
		t.Fatal(err)
	}
	epoch := func(n string) map[string]string {
		return map[string]string{"If-None-Match": "*", "X-Retention-Epoch": n}
	}
	if r := e.put(tok, "c1", bytes.Repeat([]byte{1}, 60), epoch("1")); r.status != 200 {
		t.Fatalf("c1 = %d", r.status)
	}
	wantErr(t, e.put(tok, "c2", bytes.Repeat([]byte{1}, 41), epoch("2")), 507)
	if r := e.put(tok, "c2", bytes.Repeat([]byte{1}, 40), epoch("2")); r.status != 200 { // exactly at quota
		t.Fatalf("c2 at quota = %d %s", r.status, r.body)
	}
	// A replace that doesn't grow is allowed even at quota.
	rev := e.raw("GET", objPath("c2"), tok, nil, nil).header.Get("ETag")
	if r := e.put(tok, "c2", bytes.Repeat([]byte{2}, 40), map[string]string{"If-Match": rev}); r.status != 200 {
		t.Fatalf("same-size replace at quota = %d %s", r.status, r.body)
	}

	// Collect epoch 2: c1 (epoch 1) is purged by maintenance, but until then
	// it still counts toward the quota (review item 2).
	wantErr(t, e.do("POST", "/v1/vaults/"+vaultA+"/collect", tok, map[string]any{}), 400)
	wantErr(t, e.do("POST", "/v1/vaults/"+vaultA+"/collect", tok, map[string]any{"min_epoch": -1}), 400)
	wantErr(t, e.do("POST", "/v1/vaults/"+vaultA+"/collect", tok, map[string]any{"min_epoch": int64(1) << 31}), 400)
	if r := e.do("POST", "/v1/vaults/"+vaultA+"/collect", tok, map[string]any{"min_epoch": 2}); r.status != 204 {
		t.Fatalf("collect = %d %s", r.status, r.body)
	}
	// A lower floor later doesn't undo it (MAX).
	if r := e.do("POST", "/v1/vaults/"+vaultA+"/collect", tok, map[string]any{"min_epoch": 1}); r.status != 204 {
		t.Fatalf("collect lower = %d", r.status)
	}
	// The old bypass: replacing the collected c1 with a bigger object must not
	// subtract a size that was never counted. 40 + 61 > 100.
	rev1 := e.raw("GET", objPath("c1"), tok, nil, nil).header.Get("ETag")
	wantErr(t, e.put(tok, "c1", bytes.Repeat([]byte{3}, 61), map[string]string{"If-Match": rev1}), 507)
	wantErr(t, e.put(tok, "c3", bytes.Repeat([]byte{1}, 1), epoch("3")), 507) // full until collected
	n, err := e.srv.Store.CollectObjects(ctx)
	if err != nil || n != 1 {
		t.Fatalf("collect objects = %d %v, want 1 (c1)", n, err)
	}
	wantErr(t, e.raw("GET", objPath("c1"), tok, nil, nil), 404)
	if r := e.put(tok, "c3", bytes.Repeat([]byte{1}, 60), epoch("3")); r.status != 200 { // 40 + 60
		t.Fatalf("after collect c3 = %d %s", r.status, r.body)
	}
	wantErr(t, e.put(tok, "head", []byte("h"), absent), 507)
}

// Review item 8: at most 64 vaults per account; the 65th is 507 "vault limit",
// and an existing uuid still answers 200 at the cap.
func TestVaultLimit(t *testing.T) {
	e := newEnv(t, light)
	tok, _ := e.user("a@x.com")
	for i := 0; i < store.MaxVaultsPerAccount; i++ {
		e.vault(tok, fmt.Sprintf("00000000-0000-4000-8000-%012x", i))
	}
	r := e.do("POST", "/v1/vaults", tok, map[string]any{"uuid": "00000000-0000-4000-8000-0000000000ff", "name": "x"})
	wantErr(t, r, 507)
	if !strings.Contains(string(r.body), "vault limit") {
		t.Fatalf("body = %s", r.body)
	}
	if r := e.do("POST", "/v1/vaults", tok, map[string]any{"uuid": "00000000-0000-4000-8000-000000000000", "name": "x"}); r.status != 200 {
		t.Fatalf("existing uuid at the cap = %d", r.status)
	}
}

// oneByteReader hands out one byte per Read, like a slow client.
type oneByteReader struct{ r io.Reader }

func (o oneByteReader) Read(p []byte) (int, error) {
	if len(p) > 1 {
		p = p[:1]
	}
	return o.r.Read(p)
}

// Review item 4: one allocation of Content-Length+1 when the length is
// known; capped at 16 MiB + 1 when it isn't.
func TestReadObjectBody(t *testing.T) {
	full := bytes.Repeat([]byte{9}, maxObjectBytes)
	for _, tc := range []struct {
		name    string
		data    []byte
		cl      int64
		tooBig  bool
		wantCap int
	}{
		{"known exact max", full, maxObjectBytes, false, maxObjectBytes + 1},
		{"known small", []byte("abc"), 3, false, 4},
		{"empty", nil, 0, false, 1},
		{"unknown max", full, -1, false, maxObjectBytes + 1},
		{"unknown over", append(full, 1), -1, true, 0},
		{"lying length over", append(full, 1, 2), 10, true, 0},
	} {
		got, tooBig, err := readObjectBody(bytes.NewReader(tc.data), tc.cl)
		if err != nil || tooBig != tc.tooBig {
			t.Fatalf("%s: tooBig %v err %v", tc.name, tooBig, err)
		}
		if tc.tooBig {
			continue
		}
		if !bytes.Equal(got, tc.data) && !(len(got) == 0 && len(tc.data) == 0) {
			t.Fatalf("%s: data differs (len %d)", tc.name, len(got))
		}
		if cap(got) > tc.wantCap {
			t.Fatalf("%s: cap %d, want at most %d", tc.name, cap(got), tc.wantCap)
		}
	}
	got, tooBig, err := readObjectBody(oneByteReader{strings.NewReader("hello")}, -1)
	if err != nil || tooBig || string(got) != "hello" {
		t.Fatalf("slow reader = %q %v %v", got, tooBig, err)
	}
}

func TestOtherAccountCantTouchVault(t *testing.T) {
	e := newEnv(t, light)
	tok, _ := e.user("a@x.com")
	e.vault(tok, vaultA)
	e.put(tok, "head", []byte("secret"), absent)
	other, _ := e.user("b@x.com")
	wantErr(t, e.raw("GET", objPath("head"), other, nil, nil), 404)
	wantErr(t, e.put(other, "head2", []byte("x"), absent), 404)
	wantErr(t, e.do("POST", "/v1/vaults/"+vaultA+"/collect", other, map[string]any{"min_epoch": 5}), 404)
	wantErr(t, e.raw("GET", objPath("head"), "", nil, nil), 401)
	wantErr(t, e.put("", "head", []byte("x"), absent), 401)
}
