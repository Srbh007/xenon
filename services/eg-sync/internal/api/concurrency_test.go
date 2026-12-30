// Purpose: race tests: a burst of parallel wrong logins is throttled by the
// reserve-first backoff; two parallel uses of one refresh token give one
// success and revoke the family; two parallel registers with one invite
// create exactly one account.
package api

import (
	"context"
	"sync"
	"testing"
	"time"
)

// parallel runs fn n times at once and returns the statuses.
func parallel(n int, fn func() int) []int {
	var wg sync.WaitGroup
	out := make([]int, n)
	start := make(chan struct{})
	for i := 0; i < n; i++ {
		wg.Add(1)
		go func(i int) {
			defer wg.Done()
			<-start
			out[i] = fn()
		}(i)
	}
	close(start)
	wg.Wait()
	return out
}

func count(sts []int, want int) int {
	n := 0
	for _, s := range sts {
		if s == want {
			n++
		}
	}
	return n
}

func TestParallelWrongLoginsThrottled(t *testing.T) {
	e := newEnv(t, light)
	e.account("a@x.com")
	before := e.hasher.Verifies.Load()
	sts := parallel(10, func() int { r, _ := e.login("a@x.com", key('W'), "pc"); return r.status })
	if count(sts, 401) != 1 || count(sts, 429) != 9 {
		t.Fatalf("statuses = %v, want one 401 and nine 429", sts)
	}
	if n := e.hasher.Verifies.Load() - before; n != 1 {
		t.Fatalf("argon2 verifies = %d, want 1 (the burst must be stopped before hashing)", n)
	}
}

func TestParallelRefreshOneToken(t *testing.T) {
	e := newEnv(t, light)
	e.account("a@x.com")
	_, s := e.login("a@x.com", key('L'), "pc")
	var mu sync.Mutex
	var winner string
	sts := parallel(2, func() int {
		r := e.do("POST", "/v1/auth/refresh", "", map[string]string{"refresh_token": s.RefreshToken})
		if r.status == 200 {
			var p map[string]string
			r.json(t, &p)
			mu.Lock()
			winner = p["refresh_token"]
			mu.Unlock()
		}
		return r.status
	})
	if count(sts, 200) != 1 {
		t.Fatalf("statuses = %v, want exactly one 200", sts)
	}
	// Whether the loser got 401 (reuse) or 429 (backoff slot taken), a later
	// replay of the spent token must kill the family, winner included.
	e.clock.add(time.Hour)
	if r := e.do("POST", "/v1/auth/refresh", "", map[string]string{"refresh_token": s.RefreshToken}); r.status != 401 {
		t.Fatalf("replay = %d, want 401", r.status)
	}
	e.clock.add(time.Hour)
	if r := e.do("POST", "/v1/auth/refresh", "", map[string]string{"refresh_token": winner}); r.status != 401 {
		t.Fatalf("winner after replay = %d, want 401 (family revoked)", r.status)
	}
}

func TestParallelRegisterOneInvite(t *testing.T) {
	e := newEnv(t, light)
	code := e.invite("a@x.com", time.Hour)
	sts := parallel(2, func() int { return e.do("POST", "/v1/auth/register", "", regBody("a@x.com", code)).status })
	if count(sts, 200) != 1 {
		t.Fatalf("statuses = %v, want exactly one 200", sts)
	}
	if _, err := e.srv.Store.AccountByEmail(context.Background(), "a@x.com"); err != nil {
		t.Fatalf("account missing: %v", err)
	}
}
