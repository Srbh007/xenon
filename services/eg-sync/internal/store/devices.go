// Purpose: device and account rows of architecture.md §5.2: list the
// account's devices, revoke one (its tokens die with it, in the same
// transaction) and mark the account deleted (every device and token revoked
// at once; the maintenance job purges the rows after 24 h).
package store

import (
	"context"
	"database/sql"
	"fmt"
)

// DeviceInfo is one row of the devices list.
type DeviceInfo struct {
	ID       string
	Name     string
	Platform string
	LastSeen int64
}

// ListDevices returns the account's live (not revoked) devices, most
// recently seen first.
func (s *Store) ListDevices(ctx context.Context, accountID string) ([]DeviceInfo, error) {
	rows, err := s.db.QueryContext(ctx, `SELECT id, name, platform, last_seen FROM devices
		WHERE account_id = ? AND revoked_at IS NULL ORDER BY last_seen DESC, id`, accountID)
	if err != nil {
		return nil, fmt.Errorf("list devices: %w", err)
	}
	defer rows.Close()
	out := []DeviceInfo{}
	for rows.Next() {
		var d DeviceInfo
		if err := rows.Scan(&d.ID, &d.Name, &d.Platform, &d.LastSeen); err != nil {
			return nil, fmt.Errorf("scan device: %w", err)
		}
		out = append(out, d)
	}
	if err := rows.Err(); err != nil {
		return nil, fmt.Errorf("list devices rows: %w", err)
	}
	return out, nil
}

// revokeTokensTx expires every refresh token of the matching devices. Rows
// are kept so a replay is still recognised (see revokeFamilyTx).
func revokeTokensTx(ctx context.Context, tx *sql.Tx, where string, args ...any) error {
	_, err := tx.ExecContext(ctx, `UPDATE refresh_tokens SET expires_at = 0, used_at = COALESCE(used_at, ?)
		WHERE device_id IN (SELECT id FROM devices WHERE `+where+`)`, args...)
	if err != nil {
		return fmt.Errorf("revoke tokens: %w", err)
	}
	return nil
}

// RevokeDevice marks deviceID revoked and kills its refresh tokens in one
// transaction. Its access tokens stop working at once too, because
// requireAccess checks DeviceActive. ErrNotFound if the device isn't the
// account's or is already revoked (one answer, so ids can't be probed).
func (s *Store) RevokeDevice(ctx context.Context, accountID, deviceID string, now int64) error {
	return s.inTx(ctx, func(tx *sql.Tx) error {
		res, err := tx.ExecContext(ctx, `UPDATE devices SET revoked_at = ? WHERE id = ? AND account_id = ? AND revoked_at IS NULL`,
			now, deviceID, accountID)
		if err != nil {
			return fmt.Errorf("revoke device: %w", err)
		}
		if n, err := res.RowsAffected(); err != nil {
			return fmt.Errorf("revoke device rows: %w", err)
		} else if n != 1 {
			return ErrNotFound
		}
		return revokeTokensTx(ctx, tx, `id = ?`, now, deviceID)
	})
}

// MarkAccountDeleted sets deleted_at and revokes every device and token of
// the account in one transaction, so the account can't be used from the
// moment the call returns. The data itself is purged by the maintenance job
// (PurgeDeletedAccounts) after 24 h. ErrNotFound if already deleted.
func (s *Store) MarkAccountDeleted(ctx context.Context, accountID string, now int64) error {
	return s.inTx(ctx, func(tx *sql.Tx) error {
		res, err := tx.ExecContext(ctx, `UPDATE accounts SET deleted_at = ? WHERE id = ? AND deleted_at IS NULL`, now, accountID)
		if err != nil {
			return fmt.Errorf("mark deleted: %w", err)
		}
		if n, err := res.RowsAffected(); err != nil {
			return fmt.Errorf("mark deleted rows: %w", err)
		} else if n != 1 {
			return ErrNotFound
		}
		if err := revokeTokensTx(ctx, tx, `account_id = ?`, now, accountID); err != nil {
			return err
		}
		if _, err := tx.ExecContext(ctx, `UPDATE devices SET revoked_at = ? WHERE account_id = ? AND revoked_at IS NULL`, now, accountID); err != nil {
			return fmt.Errorf("revoke devices: %w", err)
		}
		return nil
	})
}
