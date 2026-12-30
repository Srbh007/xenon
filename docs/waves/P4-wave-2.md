# Phase 4 · Wave 2 plan (vaults API, devices, maintenance, deploy files)
Status: Written 30 Dec 2026 · standing OK · W1 gate green (handoff: docs/waves/P4-wave-1-handoff.md)
Reads: P4-map cards P4-07..P4-10, W1 handoff, architecture §4.2 (vaults, vault_objects, vault_collect, the "Objects, not blobs" note), §5.2 (vault, device and account rows), §7 (server-maintenance job), §5.3 (nginx edge)

## 1. Gaps and caveats
- No domain or VPS (Q3, Q8): P4-10 writes the nginx block, compose service and deploy script, and checks them locally (nginx -t in CI, compose config). Nothing goes live.
- Helium's vault client decides the exact semantics (If-Match / If-None-Match / 412, retention epochs, max_bytes). The builder reads Helium's vault provider code in browser/helium (read-only; grep `ApiSyncVaultProvider`, `kConflict`, `retention`) so the server matches what the browser will send.

## 2. Decisions
- P4W2-D1 (30 Dec, planner): one builder group again (store, router and maintenance share files).
- P4W2-D2 (30 Dec, planner): the W1 handoff MINORs 1, 4 and 5 are fixed in this wave (P4-W1F card). MINOR 2 gets a load test here; MINOR 3 stays accepted.

## 3. Cards
| Card | Files (owner) | Change | Existing? | Group | Depends |
|---|---|---|---|---|---|
| P4-07 | internal/api/vault_routes.go, internal/store/vaults.go, migrations/0002_*.sql only if a column is missing (doc first) | List/create vaults; GET/PUT objects with compare-and-set in one transaction, 412, ETag, max_bytes, 16 MB cap, per-account quota (507), collect | New | G1 (Opus) | W1 |
| P4-08 | internal/api/device_routes.go | List devices (current flag), revoke a device and its tokens, delete account (login_key again; marks deleted, maintenance purges) | New | G1 | W1 |
| P4-09 | cmd/maintenance/main.go | One run: purge accounts deleted > 24 h, expired tokens and invites, objects below min_epoch, SQLite online backup to a file + optional rclone to `EG_BACKUP_REMOTE`, prune old local backups (30 days) | New | G1 | P4-07 |
| P4-10 | services/eg-config/nginx.conf.j2 (our copy), services/eg-config/compose.eg.yml, infra/server/eg-sync/deploy.sh, services/eg-sync/Dockerfile | eg-sync server block (TLS by the existing edge, `X-Forwarded-For` via `$proxy_add_x_forwarded_for`, body size 17m for objects), compose service on the internal network with `EG_SYNC_TRUSTED_PROXY`, distroless image, deploy with backup + health rollback | **Changes existing** + New | G1 | P4-07 |
| P4-W1F | internal/api/auth_routes.go, clientip.go, config.go, .github/workflows/server-test.yml | Handoff items 1 (roll back booking on 503/5xx), 4 (actions by SHA), 5 (IPv4-mapped CIDRs) | Changes existing | G1 | — |
| P4-T | internal/**/*_test.go | Tests: CAS races (two PUTs with one If-Match: one 200, one 412), quota, 413, collect, device revoke kills tokens, delete flow, maintenance on a temp DB, a small flood benchmark for handoff item 2 | New | G1 | all |

## 4. Scope lock
G1: services/eg-sync/**, services/eg-config/nginx.conf.j2 and compose.eg.yml, infra/server/eg-sync/**, .github/workflows/server-test.yml. Read-only: browser/helium/** (vault client). Never edit browser/helium or services/eg-services.

## 5. Contract
Architecture §4.2, §5.2, §6.3, §7 exactly. Any new column, route detail or env var: stop and list it as a plan gap (doc first).

## 6. Gate
gofmt, vet, go test, staticcheck, govulncheck green locally and in CI (-race); `docker compose config` and `nginx -t` pass in CI if Docker is available there; reviewer APPROVE with a security pass. Fix loop ≤ 2 rounds.

## 7. Rollback
Nothing deployed; revert the commit.
