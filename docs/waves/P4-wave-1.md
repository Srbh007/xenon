# Phase 4 · Wave 1 plan (Go sync server core)
Status: Written 30 Dec 2026 · standing OK ("complete till the end", "Ok continue and complete our browser") · runs while the P1 build compiles
Reads: docs/phases/P4-map.md (P4-01..P4-06), architecture §4.2, §5.2 (auth, key and health rows), §6.3 (`EG_SYNC_*`), §10 (login flow)

## 1. Gaps and caveats
- Q1 (invites for more than one email) doesn't block W1: invites are rows the owner creates with a CLI flag.
- No domain or VPS yet (Q3, Q8): W1 is local code plus tests only. Nothing is deployed.
- Go 1.27.5 is at `%USERPROFILE%\sdk\go\bin` (zip from go.dev, SHA-256 checked, 30 Dec). Not on PATH; builders call it by full path.
- SQLite driver: `modernc.org/sqlite` (pure Go, no cgo, so it builds on the Windows PC and in a small Linux image).

## 2. Decisions
- P4W1-D1 (30 Dec, planner): one builder group. All six cards share go.mod and the store, so splitting them would mean two owners for one file.
- P4W1-D2 (30 Dec, planner): CI job `server-test.yml` (go vet, staticcheck, govulncheck, `go test -race`) on ubuntu, path filter `services/eg-sync/**`. `-race` needs cgo, so it runs in CI; locally the builder runs `go test` without `-race`.
- P4W1-D3 (30 Dec, planner): the server only ever stores what the browser sends already encrypted (wrapped keys, ciphertext). The password itself never reaches it: login sends an auth hash derived on the device (§10).

## 3. Cards
| Card | Files (owner) | Change | Existing? | Group | Depends |
|---|---|---|---|---|---|
| P4-01 | services/eg-sync/cmd/server/main.go, internal/api/server.go, go.mod, go.sum, .env.example | Config from env (fail fast on missing secrets), /health, read/write/idle timeouts, JSON logs, graceful stop | New | G1 (Opus) | — |
| P4-02 | internal/store/store.go, migrations/0001_init.sql | SQLite (WAL, busy timeout, foreign keys), embedded migrations for every §4.2 table | New | G1 | P4-01 |
| P4-03 | internal/auth/auth.go, internal/api/auth_routes.go | register (invite bound to the email), prelogin (HMAC fake salt for unknown email), login (constant-time compare, dummy verify for unknown email, backoff from login_attempts) | New | G1 | P4-02 |
| P4-04 | internal/auth/tokens.go | Access JWT (short), refresh rotation, family revoked on reuse | New | G1 | P4-03 |
| P4-05 | internal/api/key_routes.go | Rewrap (new wrapped kek after a passphrase change) and recover (recovery-key path) | New | G1 | P4-04 |
| P4-06 | internal/**/*_test.go | Tests: salt stability, unknown-email timing parity, backoff, refresh reuse revokes family, rewrap needs a fresh token | New | G1 | P4-03..05 |
| P4-CI | .github/workflows/server-test.yml | The D2 job | New | planner | P4-01 |

## 4. Scope lock
G1: services/eg-sync/** only. No edits to docs, other services or workflows.

## 5. Contract
Exactly as architecture §4.2 (table and column names), §5.2 (paths, bodies, status codes) and §6.3 (`EG_SYNC_PORT`, `EG_SYNC_DB_PATH`, `EG_SYNC_JWT_SECRET`, `EG_SYNC_PRELOGIN_SECRET` and any other `EG_SYNC_*` listed). A name not in the architecture is a plan error: stop and report.

## 6. Gate
`go vet ./...` and `go test ./...` green locally; CI green (vet, staticcheck, govulncheck, -race); repo `run-all.ps1` and `run-checks.ps1` still green; independent Opus reviewer APPROVE with a security pass (no plaintext or keys on the server, no secrets in code, rule R7 timeouts). Fix loop ≤ 2 rounds.

## 7. Rollback
Nothing deployed; revert the commit.
