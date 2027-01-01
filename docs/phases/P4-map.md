# Phase 4 map · EG account and sync (runs in parallel with Phase 2)
Status: W1–W2 server built; W3 (P4-11..P4-13) written in build 5 lane 15, 1 Jan 2027, waiting for the compile check. Map written 30 Dec 2026 → waiting for owner OK (W1 can start after Phase 1 W1; browser cards after the Phase 1 build)
Goal: Log in once on any PC and every profile's bookmarks, passwords and settings come back, end-to-end encrypted.
Features: F51–F55, DM6 · Decision D13 (native provider host) · Research: docs/research/p0-sync-provider.md
Waves: W1 Go server core → W2 vaults API + ops → W3 browser side → W4 page, backup file, proof

## MISSING
- Q1 (team or self) decides whether invites are issued to more than one email. It doesn't block W1.
- Q3 domain for `EG_SYNC_DOMAIN` blocks P4-10 only.
- ~~Argon2id in the browser~~ (done in build 5 lane 15): Chromium 159 has no Argon2 (checked `//third_party`, BoringSSL at the DEPS pin, `crypto/`, the Rust crates). `sync/argon2.patch` vendors the reference phc-winner-argon2 tag 20190702 (CC0/Apache-2.0, tarball sha256 `daf972a8…442c`, unchanged, built single-threaded) as `//third_party/argon2`.
- chrome://eg-account (P4-14) reaches the account through `eg::account::EgAccountBackend`; `chrome/browser/eg/sync/eg_account_backend_adapter.cc` implements it on EgAccountService and registers it when the first profile's provider host starts the service (no `browser_process_impl.cc` hunk).
- eg-sync's `POST /v1/auth/recover` never returns `recovery_wrapped_data_key`, so a recovery key that only wraps a random KEK can't give it back on a new PC. P4-11 therefore derives the KEK from the recovery secret (crypto step 1 and 5 below, architecture §4.2 updated). No server change is needed.

## Contract
Tables `accounts`, `login_attempts`, `invites`, `devices`, `refresh_tokens`, `vaults`, `vault_objects`, `vault_collect` (§4.2) · routes §5.2 · env §6.3 (`EG_SYNC_*`, `EG_BACKUP_REMOTE*`) · job `server-maintenance` (§7) · prefs `eg.sync.*` (§6.1) · SyncState (§4.1) · crypto steps 1–6 (§4.2)

## Cards
| Card | Goal | Files (owner) | Existing? | Wave | Tier | Depends |
|---|---|---|---|---|---|---|
| P4-01 | Server skeleton: config from env, /health, timeouts, structured logs | services/eg-sync/cmd/server/main.go, services/eg-sync/internal/api/server.go, services/eg-sync/go.mod, services/eg-sync/.env.example | New | W1 | Sonnet | — |
| P4-02 | Store: SQLite, migrations for every §4.2 table | services/eg-sync/internal/store/store.go, services/eg-sync/migrations/0001_init.sql | New | W1 | Sonnet | P4-01 |
| P4-03 | Register (invite tied to the email), prelogin (HMAC fake salt), login (dummy verify, backoff) | services/eg-sync/internal/auth/auth.go, services/eg-sync/internal/api/auth_routes.go | New | W1 | GLM 5.3 | P4-02 |
| P4-04 | Tokens: access JWT, refresh rotation, family reuse revocation | services/eg-sync/internal/auth/tokens.go | New | W1 | Sonnet | P4-03 |
| P4-05 | Rewrap and recover routes | services/eg-sync/internal/api/key_routes.go | New | W1 | Sonnet | P4-04 |
| P4-06 | Auth and token tests (-race), incl. timing, salt, reuse, backoff | services/eg-sync/internal/auth/*_test.go | New | W1 | Sonnet | P4-03…P4-05 |
| P4-07 | Vaults and objects: atomic compare-and-set in one transaction, 412, quota, collect | services/eg-sync/internal/api/vault_routes.go, services/eg-sync/internal/store/vaults.go | New | W2 | Fable | P4-02 |
| P4-08 | Devices and account delete | services/eg-sync/internal/api/device_routes.go | New | W2 | GLM 5.3 | P4-04 |
| P4-09 | Maintenance job (backup, deletions, tokens, epoch collect) | services/eg-sync/cmd/maintenance/main.go | New | W2 | Sonnet | P4-07 |
| P4-10 | Deploy: eg-sync server block in our nginx.conf.j2 copy, VPS deploy, cron | services/eg-config/nginx.conf.j2, services/eg-config/compose.eg.yml, infra/server/eg-sync/deploy.sh | **Changes existing** (eg-config from P1-03) + New | W2 | Sonnet | P1-04, P1-05 |
| P4-11 | EgAccountService: login, keys (Argon2id + HKDF + XChaCha20 via BoringSSL), token storage via OSCrypt | browser/eg/patches/sync/argon2.patch, browser/eg/patches/sync/eg-account-service.patch | New | W3 | Fable | P4-W2, P2-01 |
| P4-12 | kEgNative provider host per profile; vault = eg_profile_id; auto setup after login; restore missing profiles on a new PC | browser/eg/patches/sync/eg-provider-host.patch | New | W3 | Fable | P4-11, P2-03 |
| P4-13 | PASSWORDS in the synced types + integration test | browser/eg/patches/sync/eg-passwords-type.patch | New | W3 | Sonnet | P4-12 |
| P4-14 | eg-account page: login, recovery key, what syncs, devices | browser/eg/resources/webui/eg-account/**, browser/eg/patches/webui/eg-account-page.patch | New | W4 | Sonnet | P4-11, P2-02 |
| P4-15 | Local encrypted backup file (.egbak) | browser/eg/patches/sync/egbak-backup.patch | New | W4 | Sonnet | P4-11 |
| P4-16 | E2E: fresh install → login → 50 profiles restored ≤ 5 min; flag ApiSyncVaultProvider stays off | tests/e2e/sync-restore.spec.ts | New | W4 | Sonnet | P4-12…P4-14 |

## Gate
W1–W2: `go vet`, `staticcheck`, `govulncheck`, tests with `-race` green; security review: the server never sees plaintext or keys; reviewer APPROVE. W3–W4: apply + build, integration tests, P4-16 green. Fix loop ≤ 2 rounds per card.
Live check: the owner logs in on a second Windows account and gets everything back.

## Rollback
Server: database backup before each deploy, auto-rollback on a failed /health. Browser: sync stays off unless the user logs in.
