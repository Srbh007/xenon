// Package store is eg-sync's only door to SQLite (architecture.md §4.2).
//
// Purpose: open the database with safe settings (WAL, busy timeout, foreign
// keys), apply the embedded migrations once, and expose the small set of
// queries the API needs. Every query is parameterised (rule G2), and every
// multi-step change runs in one transaction so a crash or a race can't leave
// half a change behind.
package store

import (
	"context"
	"crypto/subtle"
	"database/sql"
	"embed"
	"errors"
	"fmt"
	"io/fs"
	"net/url"
	"sort"
	"strconv"
	"strings"
	"time"

	_ "modernc.org/sqlite" // pure-Go driver: no cgo, so it builds on Windows and in a small Linux image
)

//go:embed migrations/*.sql
var migrationFS embed.FS

// Sentinel errors the API layer maps to status codes.
var (
	ErrNotFound   = errors.New("store: not found")
	ErrBadInvite  = errors.New("store: invite invalid, used, expired or for another email")
	ErrEmailTaken = errors.New("store: email already registered")
	ErrBadToken   = errors.New("store: refresh token invalid or expired")
	ErrTokenReuse = errors.New("store: refresh token reused; family revoked")
)

// Store wraps the shared *sql.DB pool.
type Store struct {
	db *sql.DB
}

// Open opens (or creates) the database at path and runs pending migrations.
// Why the DSN pragmas: database/sql opens several connections, and pragmas
// set with Exec would only reach one of them; DSN pragmas run on every new
// connection. _txlock=immediate takes the write lock at BEGIN, so two writers
// never deadlock trying to upgrade a read lock (SQLITE_BUSY mid-transaction).
func Open(ctx context.Context, path string) (*Store, error) {
	s, err := openDB(ctx, path, false)
	if err != nil {
		return nil, err
	}
	if err := s.migrate(ctx); err != nil {
		_ = s.db.Close()
		return nil, err
	}
	return s, nil
}

// ErrSchemaMismatch: the database's schema version isn't the one this
// binary was built for (OpenExisting).
var ErrSchemaMismatch = errors.New("store: schema version differs from this binary")

// OpenExisting opens a database that must already exist at exactly this
// binary's schema version, and never migrates. The maintenance job uses it:
// a job from another image must not change the schema under the running
// server, nor delete rows by rules of another version, nor create an
// empty database at a mistyped path.
func OpenExisting(ctx context.Context, path string) (*Store, error) {
	s, err := openDB(ctx, path, true)
	if err != nil {
		return nil, err
	}
	want, err := SchemaVersion()
	if err != nil {
		_ = s.db.Close()
		return nil, err
	}
	var got sql.NullInt64
	if err := s.db.QueryRowContext(ctx, `SELECT MAX(version) FROM schema_migrations`).Scan(&got); err != nil {
		_ = s.db.Close()
		return nil, fmt.Errorf("%w: read schema_migrations: %v", ErrSchemaMismatch, err)
	}
	if !got.Valid || got.Int64 != int64(want) {
		_ = s.db.Close()
		return nil, fmt.Errorf("%w: database %d, binary %d", ErrSchemaMismatch, got.Int64, want)
	}
	return s, nil
}

// SchemaVersion is the highest embedded migration number.
func SchemaVersion() (int, error) {
	names, err := fs.Glob(migrationFS, "migrations/*.sql")
	if err != nil {
		return 0, fmt.Errorf("list migrations: %w", err)
	}
	maxV := 0
	for _, name := range names {
		num, _, _ := strings.Cut(strings.TrimPrefix(name, "migrations/"), "_")
		v, err := strconv.Atoi(num)
		if err != nil {
			return 0, fmt.Errorf("migration %s: %w", name, err)
		}
		maxV = max(maxV, v)
	}
	return maxV, nil
}

// openDB opens the pool with the shared pragmas. mustExist adds mode=rw,
// so a missing file is an error instead of a new empty database.
func openDB(ctx context.Context, path string, mustExist bool) (*Store, error) {
	q := url.Values{}
	q.Add("_pragma", "journal_mode(WAL)")
	q.Add("_pragma", "busy_timeout(5000)")
	q.Add("_pragma", "foreign_keys(1)")
	q.Add("_pragma", "synchronous(NORMAL)")
	q.Set("_txlock", "immediate")
	if mustExist {
		q.Set("mode", "rw")
	}
	dsn := "file:" + path + "?" + q.Encode()

	db, err := sql.Open("sqlite", dsn)
	if err != nil {
		return nil, fmt.Errorf("open sqlite: %w", err)
	}
	if err := db.PingContext(ctx); err != nil {
		_ = db.Close()
		return nil, fmt.Errorf("ping sqlite: %w", err)
	}
	return &Store{db: db}, nil
}

// Close releases the pool.
func (s *Store) Close() error { return s.db.Close() }

// Ping lets /health prove the database answers.
func (s *Store) Ping(ctx context.Context) error { return s.db.PingContext(ctx) }

// migrate applies each embedded NNNN_name.sql file once, in number order,
// and records NNNN in schema_migrations (§4.2: version INT PK). The "already
// applied?" check and the apply share one IMMEDIATE transaction, so two
// processes starting together can't both apply the same file, and a failed
// migration leaves the schema at the last good version.
func (s *Store) migrate(ctx context.Context) error {
	if _, err := s.db.ExecContext(ctx, `CREATE TABLE IF NOT EXISTS schema_migrations (
		version INT PRIMARY KEY, applied_at INT NOT NULL)`); err != nil {
		return fmt.Errorf("create schema_migrations: %w", err)
	}
	names, err := fs.Glob(migrationFS, "migrations/*.sql")
	if err != nil {
		return fmt.Errorf("list migrations: %w", err)
	}
	sort.Strings(names)
	for _, name := range names {
		base := strings.TrimPrefix(name, "migrations/")
		num, _, _ := strings.Cut(base, "_")
		version, err := strconv.Atoi(num)
		if err != nil {
			return fmt.Errorf("migration %s: name must start with a number: %w", base, err)
		}
		body, err := migrationFS.ReadFile(name)
		if err != nil {
			return fmt.Errorf("read migration %s: %w", base, err)
		}
		err = s.inTx(ctx, func(tx *sql.Tx) error {
			var n int
			if err := tx.QueryRowContext(ctx, `SELECT COUNT(*) FROM schema_migrations WHERE version = ?`, version).Scan(&n); err != nil {
				return fmt.Errorf("check: %w", err)
			}
			if n > 0 {
				return nil
			}
			if _, err := tx.ExecContext(ctx, string(body)); err != nil {
				return err
			}
			_, err := tx.ExecContext(ctx, `INSERT INTO schema_migrations (version, applied_at) VALUES (?, ?)`, version, time.Now().Unix())
			return err
		})
		if err != nil {
			return fmt.Errorf("apply migration %s: %w", base, err)
		}
	}
	return nil
}

// inTx runs fn in one transaction and commits only if fn returns nil.
func (s *Store) inTx(ctx context.Context, fn func(*sql.Tx) error) error {
	tx, err := s.db.BeginTx(ctx, nil)
	if err != nil {
		return fmt.Errorf("begin: %w", err)
	}
	if err := fn(tx); err != nil {
		_ = tx.Rollback()
		return err
	}
	if err := tx.Commit(); err != nil {
		return fmt.Errorf("commit: %w", err)
	}
	return nil
}

// Account is one row of accounts. Byte fields are the client's ciphertext or
// salts; the server never holds a key that can open them (rule G3).
type Account struct {
	ID                     string
	Email                  string
	AuthHash               string
	KDFSalt                []byte
	KDFParams              string
	WrappedDataKey         []byte
	RecoveryAuthHash       string
	RecoveryWrappedDataKey []byte
	QuotaBytes             int64
	CreatedAt              int64
}

// CreateInvite stores the hash of a new invite code bound to email.
func (s *Store) CreateInvite(ctx context.Context, codeHash, email string, expiresAt int64) error {
	_, err := s.db.ExecContext(ctx, `INSERT INTO invites (code_hash, email, used_at, expires_at) VALUES (?, ?, NULL, ?)`,
		codeHash, email, expiresAt)
	if err != nil {
		return fmt.Errorf("insert invite: %w", err)
	}
	return nil
}

// InviteUsable is a cheap read-only check that lets register refuse a bad
// invite before spending two Argon2 runs on it. Register re-checks inside its
// transaction, so this is an optimisation, not the guard.
func (s *Store) InviteUsable(ctx context.Context, inviteHash, email string, now int64) (bool, error) {
	var n int
	err := s.db.QueryRowContext(ctx, `SELECT COUNT(*) FROM invites
		WHERE code_hash = ? AND email = ? AND used_at IS NULL AND expires_at > ?`, inviteHash, email, now).Scan(&n)
	if err != nil {
		return false, fmt.Errorf("check invite: %w", err)
	}
	return n == 1, nil
}

// Register burns the invite and creates the account in one transaction, so
// an invite can't be spent twice by two racing requests and a failed insert
// never burns it.
func (s *Store) Register(ctx context.Context, inviteHash string, a Account, now int64) error {
	return s.inTx(ctx, func(tx *sql.Tx) error {
		res, err := tx.ExecContext(ctx, `UPDATE invites SET used_at = ?
			WHERE code_hash = ? AND email = ? AND used_at IS NULL AND expires_at > ?`,
			now, inviteHash, a.Email, now)
		if err != nil {
			return fmt.Errorf("use invite: %w", err)
		}
		if n, err := res.RowsAffected(); err != nil {
			return fmt.Errorf("use invite rows: %w", err)
		} else if n != 1 {
			return ErrBadInvite
		}
		var exists int
		if err := tx.QueryRowContext(ctx, `SELECT COUNT(*) FROM accounts WHERE email = ?`, a.Email).Scan(&exists); err != nil {
			return fmt.Errorf("check email: %w", err)
		}
		if exists > 0 {
			return ErrEmailTaken
		}
		_, err = tx.ExecContext(ctx, `INSERT INTO accounts (id, email, auth_hash, kdf_salt, kdf_params, wrapped_data_key,
			recovery_auth_hash, recovery_wrapped_data_key, created_at) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)`,
			a.ID, a.Email, a.AuthHash, a.KDFSalt, a.KDFParams, a.WrappedDataKey, a.RecoveryAuthHash, a.RecoveryWrappedDataKey, now)
		if err != nil {
			return fmt.Errorf("insert account: %w", err)
		}
		return nil
	})
}

const accountCols = `id, email, auth_hash, kdf_salt, kdf_params, wrapped_data_key, recovery_auth_hash,
	recovery_wrapped_data_key, quota_bytes, created_at`

func scanAccount(row *sql.Row) (Account, error) {
	var a Account
	err := row.Scan(&a.ID, &a.Email, &a.AuthHash, &a.KDFSalt, &a.KDFParams, &a.WrappedDataKey,
		&a.RecoveryAuthHash, &a.RecoveryWrappedDataKey, &a.QuotaBytes, &a.CreatedAt)
	if errors.Is(err, sql.ErrNoRows) {
		return Account{}, ErrNotFound
	}
	if err != nil {
		return Account{}, fmt.Errorf("scan account: %w", err)
	}
	return a, nil
}

// AccountByEmail returns a live (not deleted) account.
func (s *Store) AccountByEmail(ctx context.Context, email string) (Account, error) {
	return scanAccount(s.db.QueryRowContext(ctx, `SELECT `+accountCols+` FROM accounts WHERE email = ? AND deleted_at IS NULL`, email))
}

// AccountByID returns a live (not deleted) account.
func (s *Store) AccountByID(ctx context.Context, id string) (Account, error) {
	return scanAccount(s.db.QueryRowContext(ctx, `SELECT `+accountCols+` FROM accounts WHERE id = ? AND deleted_at IS NULL`, id))
}

// Device is one row of devices.
type Device struct {
	ID        string
	AccountID string
	Name      string
	Platform  string
}

// RefreshToken is one row of refresh_tokens. TokenHash is SHA-256 of the
// secret half; the secret itself is never stored.
type RefreshToken struct {
	ID        string
	DeviceID  string
	FamilyID  string
	TokenHash string
	ExpiresAt int64
}

// CreateDeviceSession adds a device and its first refresh token together, so
// a login never leaves a device without a token or a token without a device.
func (s *Store) CreateDeviceSession(ctx context.Context, d Device, t RefreshToken, now int64) error {
	return s.inTx(ctx, func(tx *sql.Tx) error {
		if _, err := tx.ExecContext(ctx, `INSERT INTO devices (id, account_id, name, platform, last_seen) VALUES (?, ?, ?, ?, ?)`,
			d.ID, d.AccountID, d.Name, d.Platform, now); err != nil {
			return fmt.Errorf("insert device: %w", err)
		}
		return insertRefresh(ctx, tx, t)
	})
}

func insertRefresh(ctx context.Context, tx *sql.Tx, t RefreshToken) error {
	_, err := tx.ExecContext(ctx, `INSERT INTO refresh_tokens (id, device_id, family_id, token_hash, expires_at) VALUES (?, ?, ?, ?, ?)`,
		t.ID, t.DeviceID, t.FamilyID, t.TokenHash, t.ExpiresAt)
	if err != nil {
		return fmt.Errorf("insert refresh token: %w", err)
	}
	return nil
}

// RotateRefresh spends the presented refresh token and stores next in the
// same family, in one transaction. A token that was already spent means it
// leaked (the real owner and a thief both hold it), so the whole family is
// revoked and ErrTokenReuse is returned. next.DeviceID and next.FamilyID are
// filled from the old row. Returns the account and device the token belongs to.
func (s *Store) RotateRefresh(ctx context.Context, id, presentedHash string, next RefreshToken, now int64) (accountID, deviceID string, err error) {
	reused := false
	err = s.inTx(ctx, func(tx *sql.Tx) error {
		var (
			storedHash, familyID string
			expiresAt            int64
			usedAt, revokedAt    sql.NullInt64
			deletedAt            sql.NullInt64
		)
		row := tx.QueryRowContext(ctx, `SELECT t.token_hash, t.family_id, t.expires_at, t.used_at, t.device_id,
			d.account_id, d.revoked_at, a.deleted_at FROM refresh_tokens t JOIN devices d ON d.id = t.device_id
			JOIN accounts a ON a.id = d.account_id WHERE t.id = ?`, id)
		if err := row.Scan(&storedHash, &familyID, &expiresAt, &usedAt, &deviceID, &accountID, &revokedAt, &deletedAt); err != nil {
			if errors.Is(err, sql.ErrNoRows) {
				return ErrBadToken
			}
			return fmt.Errorf("load refresh token: %w", err)
		}
		// Constant-time: the id half is only a lookup key; the hash
		// comparison is the secret check.
		if subtle.ConstantTimeCompare([]byte(storedHash), []byte(presentedHash)) != 1 {
			return ErrBadToken
		}
		if usedAt.Valid {
			// Return nil so the revocation commits; the caller still gets
			// ErrTokenReuse through the flag.
			reused = true
			return revokeFamilyTx(ctx, tx, familyID, now)
		}
		// A deleted account can't refresh, even with an unspent token.
		if expiresAt <= now || revokedAt.Valid || deletedAt.Valid {
			return ErrBadToken
		}
		if _, err := tx.ExecContext(ctx, `UPDATE refresh_tokens SET used_at = ? WHERE id = ?`, now, id); err != nil {
			return fmt.Errorf("spend refresh token: %w", err)
		}
		if _, err := tx.ExecContext(ctx, `UPDATE devices SET last_seen = ? WHERE id = ?`, now, deviceID); err != nil {
			return fmt.Errorf("touch device: %w", err)
		}
		next.DeviceID, next.FamilyID = deviceID, familyID
		return insertRefresh(ctx, tx, next)
	})
	if err != nil {
		return "", "", err
	}
	if reused {
		return "", "", ErrTokenReuse
	}
	return accountID, deviceID, nil
}

// revokeFamilyTx expires every token of a family. Rows are kept (not
// deleted) so a later replay of any of them is still recognised as reuse.
func revokeFamilyTx(ctx context.Context, tx *sql.Tx, familyID string, now int64) error {
	_, err := tx.ExecContext(ctx, `UPDATE refresh_tokens SET expires_at = 0, used_at = COALESCE(used_at, ?) WHERE family_id = ?`, now, familyID)
	if err != nil {
		return fmt.Errorf("revoke family: %w", err)
	}
	return nil
}

// DeviceActive reports whether deviceID belongs to accountID and isn't
// revoked. Access tokens are checked against it so a revoked device loses
// access at once, not 15 minutes later.
func (s *Store) DeviceActive(ctx context.Context, deviceID, accountID string) (bool, error) {
	var n int
	err := s.db.QueryRowContext(ctx, `SELECT COUNT(*) FROM devices d JOIN accounts a ON a.id = d.account_id
		WHERE d.id = ? AND d.account_id = ? AND d.revoked_at IS NULL AND a.deleted_at IS NULL`, deviceID, accountID).Scan(&n)
	if err != nil {
		return false, fmt.Errorf("check device: %w", err)
	}
	return n == 1, nil
}

// NewKeys is what a passphrase change (rewrap) or a recovery writes: the
// re-hashed login key plus the client's new salt, params and wrapped key.
type NewKeys struct {
	AuthHash       string
	KDFSalt        []byte
	KDFParams      string
	WrappedDataKey []byte
}

// ReplaceKeys swaps the login secret and wrapped key and revokes refresh
// tokens in one transaction. keepDeviceID's tokens survive (the device that
// changed the passphrase); pass "" to revoke every device (recovery).
func (s *Store) ReplaceKeys(ctx context.Context, accountID string, k NewKeys, keepDeviceID string, now int64) error {
	return s.inTx(ctx, func(tx *sql.Tx) error {
		res, err := tx.ExecContext(ctx, `UPDATE accounts SET auth_hash = ?, kdf_salt = ?, kdf_params = ?, wrapped_data_key = ?
			WHERE id = ? AND deleted_at IS NULL`, k.AuthHash, k.KDFSalt, k.KDFParams, k.WrappedDataKey, accountID)
		if err != nil {
			return fmt.Errorf("update keys: %w", err)
		}
		if n, err := res.RowsAffected(); err != nil {
			return fmt.Errorf("update keys rows: %w", err)
		} else if n != 1 {
			return ErrNotFound
		}
		_, err = tx.ExecContext(ctx, `UPDATE refresh_tokens SET expires_at = 0, used_at = COALESCE(used_at, ?)
			WHERE device_id IN (SELECT id FROM devices WHERE account_id = ? AND id != ?)`, now, accountID, keepDeviceID)
		if err != nil {
			return fmt.Errorf("revoke other devices: %w", err)
		}
		return nil
	})
}

// ReserveAttempt is ReserveAttemptBooked without the booking, for callers
// that never need to undo it.
func (s *Store) ReserveAttempt(ctx context.Context, key string, now int64, policy func(failures int) (wait time.Duration, newFailures int)) (time.Duration, bool, error) {
	_, wait, ok, err := s.ReserveAttemptBooked(ctx, key, now, policy)
	return wait, ok, err
}

// Booking is what ReserveAttemptBooked wrote, so ReleaseAttempt can put the
// row back exactly as it was.
type Booking struct {
	Key          string
	Existed      bool
	PrevFailures int
	PrevNext     int64
	Failures     int
	Next         int64
}

// ReserveAttemptBooked is the backoff gate for key, in one IMMEDIATE
// transaction (_txlock=immediate) so parallel requests are serialised: if
// key is still waiting it returns the wait and ok=false; otherwise it books
// this attempt as a failure now (failures+1, next_allowed_at from policy)
// and returns ok=true with the booking. The caller clears the row on
// success, or releases the booking when the server (not the guess) failed.
func (s *Store) ReserveAttemptBooked(ctx context.Context, key string, now int64, policy func(failures int) (wait time.Duration, newFailures int)) (Booking, time.Duration, bool, error) {
	var (
		b    = Booking{Key: key}
		wait time.Duration
		ok   bool
	)
	err := s.inTx(ctx, func(tx *sql.Tx) error {
		err := tx.QueryRowContext(ctx, `SELECT failures, next_allowed_at FROM login_attempts WHERE key = ?`, key).Scan(&b.PrevFailures, &b.PrevNext)
		switch {
		case err == nil:
			b.Existed = true
		case !errors.Is(err, sql.ErrNoRows):
			return fmt.Errorf("load attempts: %w", err)
		}
		if now < b.PrevNext {
			wait = time.Duration(b.PrevNext-now) * time.Second
			return nil
		}
		d, stored := policy(b.PrevFailures + 1)
		b.Failures, b.Next = stored, now+int64(d/time.Second)
		_, err = tx.ExecContext(ctx, `INSERT INTO login_attempts (key, failures, next_allowed_at) VALUES (?, ?, ?)
			ON CONFLICT(key) DO UPDATE SET failures = excluded.failures, next_allowed_at = excluded.next_allowed_at`,
			key, b.Failures, b.Next)
		if err != nil {
			return fmt.Errorf("save attempts: %w", err)
		}
		ok = true
		return nil
	})
	if err != nil {
		return Booking{}, 0, false, err
	}
	return b, wait, ok, nil
}

// ReleaseAttempt undoes b when the request failed on the server's side (503
// busy, 500) before a guess was checked, so an overloaded server doesn't
// push honest users into backoff (W1 handoff item 1). It is a
// compare-and-set: if another request booked the key since, the row is left
// alone, because undoing that request's booking would hand out a free try.
func (s *Store) ReleaseAttempt(ctx context.Context, b Booking) error {
	var err error
	if b.Existed {
		_, err = s.db.ExecContext(ctx, `UPDATE login_attempts SET failures = ?, next_allowed_at = ?
			WHERE key = ? AND failures = ? AND next_allowed_at = ?`, b.PrevFailures, b.PrevNext, b.Key, b.Failures, b.Next)
	} else {
		_, err = s.db.ExecContext(ctx, `DELETE FROM login_attempts WHERE key = ? AND failures = ? AND next_allowed_at = ?`,
			b.Key, b.Failures, b.Next)
	}
	if err != nil {
		return fmt.Errorf("release attempt: %w", err)
	}
	return nil
}

// PruneAttempts deletes rows whose wait ended before cutoff. They no longer
// slow anyone, and keeping them would let the table grow with every IP and
// email ever tried.
func (s *Store) PruneAttempts(ctx context.Context, cutoff int64) (int64, error) {
	res, err := s.db.ExecContext(ctx, `DELETE FROM login_attempts WHERE next_allowed_at < ?`, cutoff)
	if err != nil {
		return 0, fmt.Errorf("prune attempts: %w", err)
	}
	n, err := res.RowsAffected()
	if err != nil {
		return 0, fmt.Errorf("prune attempts rows: %w", err)
	}
	return n, nil
}

// ClearAttempts forgets key's failures after a success.
func (s *Store) ClearAttempts(ctx context.Context, key string) error {
	if _, err := s.db.ExecContext(ctx, `DELETE FROM login_attempts WHERE key = ?`, key); err != nil {
		return fmt.Errorf("clear attempts: %w", err)
	}
	return nil
}
