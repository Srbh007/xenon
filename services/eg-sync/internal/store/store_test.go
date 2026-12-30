// Purpose: the store opens with the required pragmas and migrations apply
// exactly once, and refresh reuse revokes the family at the SQL level.
package store

import (
	"context"
	"errors"
	"fmt"
	"path/filepath"
	"sync"
	"testing"
	"time"
)

func openTemp(t *testing.T) (*Store, string) {
	t.Helper()
	path := filepath.Join(t.TempDir(), "t.db")
	s, err := Open(context.Background(), path)
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { _ = s.Close() })
	return s, path
}

func TestOpenPragmasAndMigrations(t *testing.T) {
	s, path := openTemp(t)
	ctx := context.Background()
	tests := []struct {
		pragma, want string
	}{
		{"journal_mode", "wal"},
		{"foreign_keys", "1"},
		{"busy_timeout", "5000"},
	}
	for _, tc := range tests {
		var got string
		if err := s.db.QueryRowContext(ctx, "PRAGMA "+tc.pragma).Scan(&got); err != nil {
			t.Fatal(err)
		}
		if got != tc.want {
			t.Errorf("PRAGMA %s = %q, want %q", tc.pragma, got, tc.want)
		}
	}
	// Re-opening must not re-apply 0001 (it would fail on CREATE TABLE).
	s2, err := Open(ctx, path)
	if err != nil {
		t.Fatalf("second open: %v", err)
	}
	defer s2.Close()
	var n int
	if err := s2.db.QueryRowContext(ctx, `SELECT COUNT(*) FROM schema_migrations`).Scan(&n); err != nil || n != 1 {
		t.Fatalf("schema_migrations rows = %d, err %v", n, err)
	}
	for _, table := range []string{"accounts", "login_attempts", "invites", "devices", "refresh_tokens", "vaults", "vault_objects", "vault_collect"} {
		if err := s2.db.QueryRowContext(ctx, `SELECT COUNT(*) FROM `+table).Scan(&n); err != nil {
			t.Errorf("table %s: %v", table, err)
		}
	}
}

func TestForeignKeysEnforced(t *testing.T) {
	s, _ := openTemp(t)
	_, err := s.db.Exec(`INSERT INTO devices (id, account_id, name, platform, last_seen) VALUES ('d', 'no-such-account', 'n', 'p', 1)`)
	if err == nil {
		t.Fatal("insert with dangling account_id succeeded; foreign keys are off")
	}
}

func TestRotateRefreshReuseRevokesFamily(t *testing.T) {
	s, _ := openTemp(t)
	ctx := context.Background()
	now := time.Now().Unix()
	if err := s.CreateInvite(ctx, "inv", "a@x.com", now+3600); err != nil {
		t.Fatal(err)
	}
	a := Account{ID: "acct", Email: "a@x.com", AuthHash: "h", KDFSalt: []byte("s"), KDFParams: "{}",
		WrappedDataKey: []byte("w"), RecoveryAuthHash: "r", RecoveryWrappedDataKey: []byte("rw")}
	if err := s.Register(ctx, "inv", a, now); err != nil {
		t.Fatal(err)
	}
	if err := s.Register(ctx, "inv", Account{ID: "acct2", Email: "a@x.com"}, now); !errors.Is(err, ErrBadInvite) {
		t.Fatalf("second use of invite: err = %v, want ErrBadInvite", err)
	}
	if err := s.CreateDeviceSession(ctx, Device{ID: "dev", AccountID: "acct", Name: "pc", Platform: "win"},
		RefreshToken{ID: "t1", DeviceID: "dev", FamilyID: "fam", TokenHash: "h1", ExpiresAt: now + 100}, now); err != nil {
		t.Fatal(err)
	}
	steps := []struct {
		name, id, hash, nextID string
		want                   error
	}{
		{"first use rotates", "t1", "h1", "t2", nil},
		{"wrong hash", "t2", "nope", "x", ErrBadToken},
		{"reuse of t1", "t1", "h1", "t3", ErrTokenReuse},
		{"t2 now revoked too", "t2", "h2", "t4", ErrTokenReuse},
	}
	for _, st := range steps {
		_, _, err := s.RotateRefresh(ctx, st.id, st.hash, RefreshToken{ID: st.nextID, TokenHash: "h" + st.nextID[1:], ExpiresAt: now + 100}, now)
		if !errors.Is(err, st.want) && !(st.want == nil && err == nil) {
			t.Fatalf("%s: err = %v, want %v", st.name, err, st.want)
		}
	}
}

// seed makes one account with a device and refresh token t1/h1 in family fam.
func seed(t *testing.T, s *Store, now int64) {
	t.Helper()
	ctx := context.Background()
	if err := s.CreateInvite(ctx, "inv", "a@x.com", now+3600); err != nil {
		t.Fatal(err)
	}
	a := Account{ID: "acct", Email: "a@x.com", AuthHash: "h", KDFSalt: []byte("s"), KDFParams: "{}",
		WrappedDataKey: []byte("w"), RecoveryAuthHash: "r", RecoveryWrappedDataKey: []byte("rw")}
	if err := s.Register(ctx, "inv", a, now); err != nil {
		t.Fatal(err)
	}
	if err := s.CreateDeviceSession(ctx, Device{ID: "dev", AccountID: "acct", Name: "pc", Platform: "win"},
		RefreshToken{ID: "t1", DeviceID: "dev", FamilyID: "fam", TokenHash: "h1", ExpiresAt: now + 100}, now); err != nil {
		t.Fatal(err)
	}
}

func TestParallelRotateOneToken(t *testing.T) {
	s, _ := openTemp(t)
	ctx := context.Background()
	now := time.Now().Unix()
	seed(t, s, now)
	errs := make([]error, 2)
	var wg sync.WaitGroup
	for i := range errs {
		wg.Add(1)
		go func(i int) {
			defer wg.Done()
			_, _, errs[i] = s.RotateRefresh(ctx, "t1", "h1", RefreshToken{ID: fmt.Sprintf("n%d", i), TokenHash: fmt.Sprintf("hn%d", i), ExpiresAt: now + 100}, now)
		}(i)
	}
	wg.Wait()
	ok, reuse := 0, 0
	for _, err := range errs {
		switch {
		case err == nil:
			ok++
		case errors.Is(err, ErrTokenReuse):
			reuse++
		default:
			t.Fatalf("unexpected err %v", err)
		}
	}
	if ok != 1 || reuse != 1 {
		t.Fatalf("ok=%d reuse=%d, want 1 and 1", ok, reuse)
	}
	for i := 0; i < 2; i++ {
		if _, _, err := s.RotateRefresh(ctx, fmt.Sprintf("n%d", i), fmt.Sprintf("hn%d", i), RefreshToken{ID: "z" + fmt.Sprint(i), TokenHash: "x", ExpiresAt: now + 100}, now); err == nil {
			t.Fatalf("token n%d still works after the family was revoked", i)
		}
	}
}

func TestParallelRegisterOneInviteStore(t *testing.T) {
	s, _ := openTemp(t)
	ctx := context.Background()
	now := time.Now().Unix()
	if err := s.CreateInvite(ctx, "inv", "a@x.com", now+3600); err != nil {
		t.Fatal(err)
	}
	errs := make([]error, 4)
	var wg sync.WaitGroup
	for i := range errs {
		wg.Add(1)
		go func(i int) {
			defer wg.Done()
			errs[i] = s.Register(ctx, "inv", Account{ID: fmt.Sprintf("acct%d", i), Email: "a@x.com", AuthHash: "h",
				KDFSalt: []byte("s"), KDFParams: "{}", WrappedDataKey: []byte("w"), RecoveryAuthHash: "r", RecoveryWrappedDataKey: []byte("rw")}, now)
		}(i)
	}
	wg.Wait()
	okCount := 0
	for _, err := range errs {
		if err == nil {
			okCount++
		} else if !errors.Is(err, ErrBadInvite) {
			t.Fatalf("unexpected err %v", err)
		}
	}
	var n int
	if err := s.db.QueryRow(`SELECT COUNT(*) FROM accounts`).Scan(&n); err != nil || okCount != 1 || n != 1 {
		t.Fatalf("ok=%d accounts=%d err=%v, want 1 and 1", okCount, n, err)
	}
}

func TestDeletedAccountCannotRefresh(t *testing.T) {
	s, _ := openTemp(t)
	ctx := context.Background()
	now := time.Now().Unix()
	seed(t, s, now)
	if _, err := s.db.Exec(`UPDATE accounts SET deleted_at = ? WHERE id = 'acct'`, now); err != nil {
		t.Fatal(err)
	}
	if _, _, err := s.RotateRefresh(ctx, "t1", "h1", RefreshToken{ID: "t2", TokenHash: "h2", ExpiresAt: now + 100}, now); !errors.Is(err, ErrBadToken) {
		t.Fatalf("err = %v, want ErrBadToken", err)
	}
}

func TestReserveAndPruneAttempts(t *testing.T) {
	s, _ := openTemp(t)
	ctx := context.Background()
	policy := func(f int) (time.Duration, int) { return time.Duration(f) * 10 * time.Second, f }
	steps := []struct {
		at     int64
		ok     bool
		waitSe int64
	}{
		{1000, true, 0},  // books failure 1, next = 1010
		{1005, false, 5}, // still waiting
		{1010, true, 0},  // books failure 2, next = 1030
		{1029, false, 1},
	}
	for i, st := range steps {
		wait, ok, err := s.ReserveAttempt(ctx, "k", st.at, policy)
		if err != nil || ok != st.ok || int64(wait/time.Second) != st.waitSe {
			t.Fatalf("step %d: wait=%v ok=%v err=%v, want ok=%v wait=%ds", i, wait, ok, err, st.ok, st.waitSe)
		}
	}
	if _, _, err := s.ReserveAttempt(ctx, "old", 0, policy); err != nil { // next = 10
		t.Fatal(err)
	}
	n, err := s.PruneAttempts(ctx, 1000)
	if err != nil || n != 1 {
		t.Fatalf("pruned %d rows (err %v), want 1 (only the stale one)", n, err)
	}
	if err := s.ClearAttempts(ctx, "k"); err != nil {
		t.Fatal(err)
	}
	if _, ok, _ := s.ReserveAttempt(ctx, "k", 1029, policy); !ok {
		t.Fatal("clear did not reset the wait")
	}
}
