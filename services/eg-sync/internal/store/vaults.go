// Purpose: the vault queries of architecture.md §4.2 (vaults, vault_objects,
// vault_collect). Helium's vault is a journal of immutable objects plus one
// head object replaced by a conditional write, so the one rule that matters
// is compare-and-set: the revision check, the quota check and the write run
// in ONE IMMEDIATE transaction (_txlock=immediate), so two devices racing on
// the head can never both win and the head never forks. The server never
// reads object data; it stores opaque ciphertext with a server-made revision.
package store

import (
	"context"
	"crypto/subtle"
	"database/sql"
	"errors"
	"fmt"
)

// Vault errors the API maps to status codes.
var (
	// ErrVaultTaken: the uuid belongs to another account (409).
	ErrVaultTaken = errors.New("store: vault uuid owned by another account")
	// ErrConflict: If-None-Match/If-Match failed (412, Helium's kConflict).
	ErrConflict = errors.New("store: write condition failed")
	// ErrQuota: the write would take the account over quota_bytes (507).
	ErrQuota = errors.New("store: account quota exceeded")
	// ErrVaultLimit: the account already has MaxVaultsPerAccount (507).
	ErrVaultLimit = errors.New("store: vault limit reached")
	// ErrTooLarge: the object is bigger than the reader's max_bytes (413).
	ErrTooLarge = errors.New("store: object larger than max_bytes")
)

// MaxVaultsPerAccount caps vaults (one per profile): 50 profiles + spare.
const MaxVaultsPerAccount = 64

// Vault is one row of vaults.
type Vault struct {
	UUID            string
	Name            string
	WrappedVaultKey []byte
	CreatedAt       int64
}

// ListVaults returns the account's vaults, oldest first.
func (s *Store) ListVaults(ctx context.Context, accountID string) ([]Vault, error) {
	rows, err := s.db.QueryContext(ctx, `SELECT uuid, name, wrapped_vault_key, created_at FROM vaults
		WHERE account_id = ? ORDER BY created_at, uuid`, accountID)
	if err != nil {
		return nil, fmt.Errorf("list vaults: %w", err)
	}
	defer rows.Close()
	out := []Vault{}
	for rows.Next() {
		var v Vault
		if err := rows.Scan(&v.UUID, &v.Name, &v.WrappedVaultKey, &v.CreatedAt); err != nil {
			return nil, fmt.Errorf("scan vault: %w", err)
		}
		out = append(out, v)
	}
	if err := rows.Err(); err != nil {
		return nil, fmt.Errorf("list vaults rows: %w", err)
	}
	return out, nil
}

// CreateVault inserts v for accountID. Helium's provider API says creation is
// idempotent by vault uuid, so a uuid the account already owns returns the
// stored row with created=false (the API answers 200, not 409). A uuid owned
// by another account is ErrVaultTaken.
func (s *Store) CreateVault(ctx context.Context, accountID string, v Vault, now int64) (Vault, bool, error) {
	var (
		out     Vault
		created bool
	)
	err := s.inTx(ctx, func(tx *sql.Tx) error {
		var owner string
		err := tx.QueryRowContext(ctx, `SELECT account_id, uuid, name, wrapped_vault_key, created_at FROM vaults WHERE uuid = ?`, v.UUID).
			Scan(&owner, &out.UUID, &out.Name, &out.WrappedVaultKey, &out.CreatedAt)
		switch {
		case err == nil:
			if subtle.ConstantTimeCompare([]byte(owner), []byte(accountID)) != 1 {
				return ErrVaultTaken
			}
			return nil
		case !errors.Is(err, sql.ErrNoRows):
			return fmt.Errorf("check vault: %w", err)
		}
		var n int
		if err := tx.QueryRowContext(ctx, `SELECT COUNT(*) FROM vaults WHERE account_id = ?`, accountID).Scan(&n); err != nil {
			return fmt.Errorf("count vaults: %w", err)
		}
		if n >= MaxVaultsPerAccount {
			return ErrVaultLimit
		}
		key := v.WrappedVaultKey
		if key == nil {
			key = []byte{} // NOT NULL column; an empty key means "none sent"
		}
		if _, err := tx.ExecContext(ctx, `INSERT INTO vaults (uuid, account_id, name, wrapped_vault_key, created_at) VALUES (?, ?, ?, ?, ?)`,
			v.UUID, accountID, v.Name, key, now); err != nil {
			return fmt.Errorf("insert vault: %w", err)
		}
		out = Vault{UUID: v.UUID, Name: v.Name, WrappedVaultKey: key, CreatedAt: now}
		created = true
		return nil
	})
	if err != nil {
		return Vault{}, false, err
	}
	return out, created, nil
}

// ownsVault reports whether vaultUUID exists and belongs to accountID.
func ownsVault(ctx context.Context, q interface {
	QueryRowContext(context.Context, string, ...any) *sql.Row
}, accountID, vaultUUID string) (bool, error) {
	var n int
	err := q.QueryRowContext(ctx, `SELECT COUNT(*) FROM vaults WHERE uuid = ? AND account_id = ?`, vaultUUID, accountID).Scan(&n)
	if err != nil {
		return false, fmt.Errorf("check vault owner: %w", err)
	}
	return n == 1, nil
}

// Object is one stored object as read back.
type Object struct {
	Data     []byte
	Revision string
}

// GetObject returns the object if it is at most maxBytes long. One statement
// reads revision, size and data together (one snapshot, so the revision
// always matches the bytes), and the data column is only loaded when it fits:
// an over-limit read costs no 16 MB copy. Missing object or a vault the
// account doesn't own: ErrNotFound (no difference is shown).
func (s *Store) GetObject(ctx context.Context, accountID, vaultUUID, id string, maxBytes int64) (Object, error) {
	var (
		o    Object
		size int64
		data []byte
	)
	err := s.db.QueryRowContext(ctx, `SELECT o.revision, length(o.data), CASE WHEN length(o.data) <= ? THEN o.data END
		FROM vault_objects o JOIN vaults v ON v.uuid = o.vault_uuid
		WHERE v.account_id = ? AND o.vault_uuid = ? AND o.id = ?`, maxBytes, accountID, vaultUUID, id).
		Scan(&o.Revision, &size, &data)
	if errors.Is(err, sql.ErrNoRows) {
		return Object{}, ErrNotFound
	}
	if err != nil {
		return Object{}, fmt.Errorf("get object: %w", err)
	}
	if size > maxBytes {
		return Object{}, ErrTooLarge
	}
	if data == nil {
		data = []byte{}
	}
	o.Data = data
	return o, nil
}

// PutRequest is one conditional write.
type PutRequest struct {
	AccountID string
	VaultUUID string
	ID        string
	Data      []byte
	// IfMatch nil means "write only if absent" (If-None-Match: *); otherwise
	// the stored revision must equal *IfMatch.
	IfMatch *string
	// RetentionEpoch is set for immutable objects that collect may delete.
	RetentionEpoch *int64
	// NewRevision is the server-made revision stored on success.
	NewRevision string
	// Now is stored as updated_at.
	Now int64
}

// PutObject runs the compare-and-set write. Inside one IMMEDIATE
// transaction: the vault must be the account's (else ErrNotFound), the
// condition must hold (else ErrConflict), and a write that grows the
// account's stored bytes past quota_bytes is refused (ErrQuota). A write
// that keeps or shrinks the size is always allowed, so an account that is
// over quota (after a quota cut) can still replace its head and collect.
// Objects below their vault's collected min_epoch still count until the
// maintenance job deletes them (within a day).
func (s *Store) PutObject(ctx context.Context, p PutRequest) error {
	return s.inTx(ctx, func(tx *sql.Tx) error {
		ok, err := ownsVault(ctx, tx, p.AccountID, p.VaultUUID)
		if err != nil {
			return err
		}
		if !ok {
			return ErrNotFound
		}
		var (
			curRev  string
			curSize int64
			exists  = true
		)
		err = tx.QueryRowContext(ctx, `SELECT revision, length(data) FROM vault_objects WHERE vault_uuid = ? AND id = ?`,
			p.VaultUUID, p.ID).Scan(&curRev, &curSize)
		if errors.Is(err, sql.ErrNoRows) {
			exists = false
		} else if err != nil {
			return fmt.Errorf("load object: %w", err)
		}
		switch {
		case p.IfMatch == nil && exists:
			return ErrConflict
		case p.IfMatch != nil && (!exists || subtle.ConstantTimeCompare([]byte(curRev), []byte(*p.IfMatch)) != 1):
			return ErrConflict
		}
		newSize := int64(len(p.Data))
		if newSize > curSize {
			var quota, used int64
			if err := tx.QueryRowContext(ctx, `SELECT quota_bytes FROM accounts WHERE id = ?`, p.AccountID).Scan(&quota); err != nil {
				return fmt.Errorf("load quota: %w", err)
			}
			// length() of a BLOB reads only the record header, not the
			// overflow pages, so this sum is cheap even for big objects.
			// Every row counts, collected or not: the old size is
			// subtracted below, so it must have been added here too (an
			// uncounted row would let a replace grow usage for free).
			if err := tx.QueryRowContext(ctx, `SELECT COALESCE(SUM(length(o.data)), 0)
				FROM vault_objects o JOIN vaults v ON v.uuid = o.vault_uuid
				WHERE v.account_id = ?`, p.AccountID).Scan(&used); err != nil {
				return fmt.Errorf("sum usage: %w", err)
			}
			if used-curSize+newSize > quota {
				return ErrQuota
			}
		}
		var epoch any
		if p.RetentionEpoch != nil {
			epoch = *p.RetentionEpoch
		}
		_, err = tx.ExecContext(ctx, `INSERT INTO vault_objects (vault_uuid, id, revision, data, retention_epoch, updated_at)
			VALUES (?, ?, ?, ?, ?, ?)
			ON CONFLICT(vault_uuid, id) DO UPDATE SET revision = excluded.revision, data = excluded.data,
				retention_epoch = excluded.retention_epoch, updated_at = excluded.updated_at`,
			p.VaultUUID, p.ID, p.NewRevision, p.Data, epoch, p.Now)
		if err != nil {
			return fmt.Errorf("write object: %w", err)
		}
		return nil
	})
}

// Collect records minEpoch for the vault. The stored value only moves up
// (MAX), so a late request from a device that is behind can't undo a newer
// device's floor; the maintenance job deletes objects whose retention_epoch
// is below it. Objects without an epoch (the head, the key envelope) are
// never collected. A vault the account doesn't own: ErrNotFound.
func (s *Store) Collect(ctx context.Context, accountID, vaultUUID string, minEpoch int64) error {
	return s.inTx(ctx, func(tx *sql.Tx) error {
		ok, err := ownsVault(ctx, tx, accountID, vaultUUID)
		if err != nil {
			return err
		}
		if !ok {
			return ErrNotFound
		}
		_, err = tx.ExecContext(ctx, `INSERT INTO vault_collect (vault_uuid, min_epoch) VALUES (?, ?)
			ON CONFLICT(vault_uuid) DO UPDATE SET min_epoch = MAX(min_epoch, excluded.min_epoch)`, vaultUUID, minEpoch)
		if err != nil {
			return fmt.Errorf("save collect: %w", err)
		}
		return nil
	})
}

// SetQuota sets the account's quota_bytes (owner tool and tests; the
// default is the column's 500 MB).
func (s *Store) SetQuota(ctx context.Context, accountID string, bytes int64) error {
	if _, err := s.db.ExecContext(ctx, `UPDATE accounts SET quota_bytes = ? WHERE id = ?`, bytes, accountID); err != nil {
		return fmt.Errorf("set quota: %w", err)
	}
	return nil
}

// MarkSchemaForTest records a schema_migrations row for version, so tests
// can make a database look newer than the binary. Not used by the server.
func (s *Store) MarkSchemaForTest(ctx context.Context, version int) error {
	if _, err := s.db.ExecContext(ctx, `INSERT INTO schema_migrations (version, applied_at) VALUES (?, 0)`, version); err != nil {
		return fmt.Errorf("mark schema: %w", err)
	}
	return nil
}
