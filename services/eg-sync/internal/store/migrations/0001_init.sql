-- Purpose: first schema for eg-sync, exactly the tables and columns of
-- architecture.md §4.2. Applied once by store.migrate and recorded in
-- schema_migrations. Expand-then-contract (rule G6): later changes go in new
-- numbered files, never edits to this one.

CREATE TABLE accounts (
    id                        TEXT PRIMARY KEY,
    email                     TEXT UNIQUE NOT NULL,
    auth_hash                 TEXT NOT NULL,
    kdf_salt                  BLOB NOT NULL,
    kdf_params                TEXT NOT NULL,
    wrapped_data_key          BLOB NOT NULL,
    recovery_auth_hash        TEXT NOT NULL,
    recovery_wrapped_data_key BLOB NOT NULL,
    quota_bytes               INT NOT NULL DEFAULT 524288000,
    created_at                INT NOT NULL,
    deleted_at                INT NULL
);

-- Backoff per IP + email. No hard lock column on purpose: a stranger who
-- knows the email must not be able to lock the owner out.
CREATE TABLE login_attempts (
    key             TEXT PRIMARY KEY,
    failures        INT NOT NULL,
    next_allowed_at INT NOT NULL
);

-- Only the hash of an invite code is stored, so a DB leak can't be used to
-- register. Each invite is bound to one email.
CREATE TABLE invites (
    code_hash  TEXT PRIMARY KEY,
    email      TEXT NOT NULL,
    used_at    INT NULL,
    expires_at INT NOT NULL
);

CREATE TABLE devices (
    id         TEXT PRIMARY KEY,
    account_id TEXT NOT NULL REFERENCES accounts(id) ON DELETE CASCADE,
    name       TEXT NOT NULL,
    platform   TEXT NOT NULL,
    last_seen  INT NOT NULL,
    revoked_at INT NULL
);
CREATE INDEX idx_devices_account_id ON devices(account_id);

CREATE TABLE refresh_tokens (
    id         TEXT PRIMARY KEY,
    device_id  TEXT NOT NULL REFERENCES devices(id) ON DELETE CASCADE,
    family_id  TEXT NOT NULL,
    token_hash TEXT NOT NULL,
    expires_at INT NOT NULL,
    used_at    INT NULL
);
CREATE INDEX idx_refresh_tokens_device_id ON refresh_tokens(device_id);
CREATE INDEX idx_refresh_tokens_family_id ON refresh_tokens(family_id);

CREATE TABLE vaults (
    uuid              TEXT PRIMARY KEY,
    account_id        TEXT NOT NULL REFERENCES accounts(id) ON DELETE CASCADE,
    name              TEXT NOT NULL,
    wrapped_vault_key BLOB NOT NULL,
    created_at        INT NOT NULL
);
CREATE INDEX idx_vaults_account_id ON vaults(account_id);

CREATE TABLE vault_objects (
    vault_uuid      TEXT NOT NULL REFERENCES vaults(uuid) ON DELETE CASCADE,
    id              TEXT NOT NULL,
    revision        TEXT NOT NULL,
    data            BLOB NOT NULL,
    retention_epoch INT NULL,
    updated_at      INT NOT NULL,
    PRIMARY KEY (vault_uuid, id)
);

CREATE TABLE vault_collect (
    vault_uuid TEXT PRIMARY KEY REFERENCES vaults(uuid) ON DELETE CASCADE,
    min_epoch  INT NOT NULL
);
