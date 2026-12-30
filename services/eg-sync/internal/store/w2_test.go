// Purpose: P4 W2 store tests: the backoff booking is released only when the
// row is still exactly what this request wrote (W1 handoff item 1), and the
// maintenance purges touch only what has expired.
package store

import (
	"context"
	"errors"
	"testing"
	"time"
)

func TestReleaseAttemptCompareAndSet(t *testing.T) {
	s, _ := openTemp(t)
	ctx := context.Background()
	policy := func(f int) (time.Duration, int) { return time.Duration(f) * 10 * time.Second, f }
	load := func() (int, int64, bool) {
		var f int
		var n int64
		err := s.db.QueryRowContext(ctx, `SELECT failures, next_allowed_at FROM login_attempts WHERE key = 'k'`).Scan(&f, &n)
		return f, n, err == nil
	}

	// Fresh row: release deletes it.
	b, _, ok, err := s.ReserveAttemptBooked(ctx, "k", 100, policy)
	if err != nil || !ok || b.Existed {
		t.Fatalf("reserve = %+v %v %v", b, ok, err)
	}
	if err := s.ReleaseAttempt(ctx, b); err != nil {
		t.Fatal(err)
	}
	if _, _, found := load(); found {
		t.Fatal("fresh booking not released")
	}

	// Existing row: release restores the previous values.
	s.ReserveAttempt(ctx, "k", 100, policy) // failures 1, next 110
	b, _, _, _ = s.ReserveAttemptBooked(ctx, "k", 200, policy)
	if err := s.ReleaseAttempt(ctx, b); err != nil {
		t.Fatal(err)
	}
	if f, n, _ := load(); f != 1 || n != 110 {
		t.Fatalf("restored = %d %d, want 1 110", f, n)
	}

	// Another request booked in between: release leaves its booking alone.
	b, _, _, _ = s.ReserveAttemptBooked(ctx, "k", 300, policy) // failures 2, next 320
	s.ReserveAttempt(ctx, "k", 400, policy)                    // failures 3, next 430
	if err := s.ReleaseAttempt(ctx, b); err != nil {
		t.Fatal(err)
	}
	if f, n, _ := load(); f != 3 || n != 430 {
		t.Fatalf("after stale release = %d %d, want 3 430", f, n)
	}
}

func TestPurgeExpired(t *testing.T) {
	s, _ := openTemp(t)
	ctx := context.Background()
	seed(t, s, 1000)
	if err := s.CreateInvite(ctx, "old", "o@x.com", 500); err != nil {
		t.Fatal(err)
	}
	if err := s.CreateInvite(ctx, "live", "l@x.com", 5000); err != nil {
		t.Fatal(err)
	}
	if _, err := s.db.ExecContext(ctx, `INSERT INTO login_attempts VALUES ('a', 1, 10), ('b', 1, 99999)`); err != nil {
		t.Fatal(err)
	}
	var tokensBefore int
	_ = s.db.QueryRowContext(ctx, `SELECT COUNT(*) FROM refresh_tokens`).Scan(&tokensBefore)
	if _, err := s.db.ExecContext(ctx, `UPDATE refresh_tokens SET expires_at = 0 WHERE rowid = (SELECT MIN(rowid) FROM refresh_tokens)`); err != nil {
		t.Fatal(err)
	}
	tk, inv, att, err := s.PurgeExpired(ctx, 1000, 100)
	if err != nil || tk != 1 || inv != 1 || att != 1 {
		t.Fatalf("purge = %d %d %d %v, want 1 1 1", tk, inv, att, err)
	}
	var left int
	_ = s.db.QueryRowContext(ctx, `SELECT COUNT(*) FROM refresh_tokens`).Scan(&left)
	if left != tokensBefore-1 {
		t.Fatalf("tokens left %d of %d", left, tokensBefore)
	}
}

func TestOpenExistingChecksSchema(t *testing.T) {
	s, path := openTemp(t)
	ctx := context.Background()
	_ = s.Close()
	st, err := OpenExisting(ctx, path)
	if err != nil {
		t.Fatalf("current schema refused: %v", err)
	}
	if err := st.MarkSchemaForTest(ctx, 999); err != nil {
		t.Fatal(err)
	}
	_ = st.Close()
	if _, err := OpenExisting(ctx, path); !errors.Is(err, ErrSchemaMismatch) {
		t.Fatalf("newer schema = %v, want ErrSchemaMismatch", err)
	}
	if _, err := OpenExisting(ctx, path+".missing"); err == nil {
		t.Fatal("missing file accepted")
	}
}
