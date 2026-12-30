// Purpose: the queries of the server-maintenance job (architecture.md §7):
// an online backup, the 24 h account purge, expired tokens, invites and old
// login_attempts, and objects below their vault's collected min_epoch. Large
// deletes run in batches, each its own short transaction, so the live server
// is never locked out of the database for long (busy_timeout is 5 s).
package store

import (
	"context"
	"database/sql"
	"fmt"
)

// deleteBatch caps the rows one maintenance transaction deletes.
const deleteBatch = 500

// deleteInBatches runs a DELETE ... WHERE rowid IN (SELECT rowid ... LIMIT n)
// until it removes nothing, and returns the total.
func (s *Store) deleteInBatches(ctx context.Context, table, where string, args ...any) (int64, error) {
	var total int64
	q := `DELETE FROM ` + table + ` WHERE rowid IN (SELECT rowid FROM ` + table + ` WHERE ` + where + ` LIMIT ?)`
	for {
		if err := ctx.Err(); err != nil {
			return total, err
		}
		var n int64
		err := s.inTx(ctx, func(tx *sql.Tx) error {
			res, err := tx.ExecContext(ctx, q, append(append([]any{}, args...), deleteBatch)...)
			if err != nil {
				return err
			}
			n, err = res.RowsAffected()
			return err
		})
		if err != nil {
			return total, fmt.Errorf("delete from %s: %w", table, err)
		}
		total += n
		if n < deleteBatch {
			return total, nil
		}
	}
}

// PurgeDeletedAccounts removes accounts marked deleted before cutoff. The
// foreign keys cascade to devices, tokens, vaults, objects and collect rows.
// Vault objects go first, in batches, so the final account delete is small.
func (s *Store) PurgeDeletedAccounts(ctx context.Context, cutoff int64) (int64, error) {
	if _, err := s.deleteInBatches(ctx, "vault_objects",
		`vault_uuid IN (SELECT v.uuid FROM vaults v JOIN accounts a ON a.id = v.account_id
			WHERE a.deleted_at IS NOT NULL AND a.deleted_at < ?)`, cutoff); err != nil {
		return 0, err
	}
	return s.deleteInBatches(ctx, "accounts", `deleted_at IS NOT NULL AND deleted_at < ?`, cutoff)
}

// PurgeExpired deletes refresh tokens and invites whose expiry has passed
// (revoked tokens have expires_at = 0) and login_attempts rows whose wait
// ended before attemptsCutoff.
func (s *Store) PurgeExpired(ctx context.Context, now, attemptsCutoff int64) (tokens, invites, attempts int64, err error) {
	if tokens, err = s.deleteInBatches(ctx, "refresh_tokens", `expires_at < ?`, now); err != nil {
		return
	}
	if invites, err = s.deleteInBatches(ctx, "invites", `expires_at < ?`, now); err != nil {
		return
	}
	attempts, err = s.deleteInBatches(ctx, "login_attempts", `next_allowed_at < ?`, attemptsCutoff)
	return
}

// CollectObjects deletes objects whose retention_epoch is below their
// vault's min_epoch. Objects without an epoch (head, key envelope) stay.
func (s *Store) CollectObjects(ctx context.Context) (int64, error) {
	return s.deleteInBatches(ctx, "vault_objects",
		`retention_epoch IS NOT NULL AND retention_epoch <
			(SELECT c.min_epoch FROM vault_collect c WHERE c.vault_uuid = vault_objects.vault_uuid)`)
}

// BackupTo writes a consistent copy of the live database to path with
// VACUUM INTO, which reads one snapshot while the server keeps writing (an
// online backup). path must not exist yet.
func (s *Store) BackupTo(ctx context.Context, path string) error {
	if _, err := s.db.ExecContext(ctx, `VACUUM INTO ?`, path); err != nil {
		return fmt.Errorf("vacuum into: %w", err)
	}
	return nil
}

// CheckFile opens the SQLite file at path read-only and runs PRAGMA
// quick_check, returning its first line ("ok" when the file is sound). It is
// used on a fresh backup, so a corrupt copy is caught the day it is made.
func CheckFile(ctx context.Context, path string) (string, error) {
	db, err := sql.Open("sqlite", "file:"+path+"?mode=ro")
	if err != nil {
		return "", fmt.Errorf("open backup: %w", err)
	}
	defer db.Close()
	var res string
	if err := db.QueryRowContext(ctx, `PRAGMA quick_check`).Scan(&res); err != nil {
		return "", fmt.Errorf("quick_check: %w", err)
	}
	return res, nil
}
