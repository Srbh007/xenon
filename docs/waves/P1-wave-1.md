# Phase 1 · Wave 1 plan (local work, no cloud cost)
Status: Written 30 Dec 2026 → owner OK 30 Dec 2026 → building
Reads: docs/phases/P1-map.md (W1 rows), docs/digests/P1.md, architecture.md §5.3, §6.3, §8

## 1. Gaps and caveats
- MISSING for W1: none. Q3 (domain) is not needed: every domain is an env var with a placeholder (`svc.example.com`).
- P1-01 fetches two public GitHub repos (imputnet/helium-windows, imputnet/helium-services) at HEAD. These are source downloads the owner asked for when choosing Helium's code; they are pinned in upstream.lock.
- helium-services is AGPL-3.0: we self-host it unchanged except config, and EG-NOTES.md says where its source is (AGPL §13).
- P1-05 only writes the deploy script and runs it against nothing (`--dry-run`). A real run needs a VPS (Q8) and the owner's OK. The script must work on any Ubuntu 24.04 VPS with Docker (no cloud-specific calls).

## 2. Decisions
- W1-D1 (30 Dec, planner): the vendored folders keep upstream's layout, so later syncs are a plain copy.
- W1-D2 (30 Dec, planner): the netlog checker reads Chromium's `--log-net-log` JSON and needs no browser build to test (a recorded sample under tests/network/fixtures/).

- W1-D3 (30 Dec, planner, from the P1-01 finding): helium-services ships its own nginx + acme.sh TLS edge on 80/443 with routes /ext/, /ubo/, /dict, /com, /bangs.json, /connectivitycheck. We run it unchanged; our files go in `services/eg-config/` so a re-sync never deletes them. The Caddy card P1-04 is dropped and its files removed. architecture §1, §2, §5.3 changed first.

## 3. Cards
| Card | Files (owner) | Change | Existing? | Group | Depends |
|---|---|---|---|---|---|
| P1-01 | scripts/sync-upstream.ps1, browser/upstream.lock, tests/scripts/sync-upstream.Tests.ps1, windows/**, services/eg-services/** (vendored) | `-Repo helium|windows|services` | Changes existing | G1 (Sonnet) | — |
| P1-03 | services/eg-config/compose.eg.yml, services/eg-config/.env.example, services/eg-config/EG-NOTES.md | Compose override (memory limits, healthcheck on /connectivitycheck, log limits); env mapping per §5.3; AGPL notice | New | G2 (Sonnet) | P1-01 ✅ |
| P1-04 | — | Dropped (W1-D3) | — | — | — |
| P1-05 | infra/server/deploy.sh, infra/server/README.md | Backup → copy → build → up → /connectivitycheck 60 s → auto-rollback; first-run setup via `bash setup.sh`; `--dry-run` | New | G2 (Sonnet) | P1-03 |
| P1-18 | tests/network/allowlist.json, tests/network/check-netlog.ps1, tests/network/fixtures/sample-netlog.json | Lists hosts in a netlog not on the allowlist; exit 1 on any | New | G4 (GLM 5.3) | — |
| P1-20a | tests/sites/top30.json | performance.md §4 list as data `{url, checks[]}` | New | G3 (Haiku) | — |
Order: G1, G3 and G4 start together (disjoint files). G2 starts after G1 (needs the vendored services). At most 2 heavy builders at once.

## 4. Scope lock
G1: only the P1-01 files. G2: only P1-03 and P1-05 files. G3: only P1-04 and P1-20a files. G4: only P1-18 files. Nothing else may change, including docs.

## 5. Contract (copied from architecture.md)
`EG_SERVICES_DOMAIN` (svc.example.com placeholder) · helium-services paths `/ext/`, `/ubo/`, `/dict`, `/com`, `/bangs.json`, `/connectivitycheck` (§5.3) · allowlist hosts §8, and the must-never-appear list · upstream.lock new fields `helium_windows_repo`, `helium_windows_commit`, `helium_services_repo`, `helium_services_commit` · only 80 and 443 open (the nginx edge).

## 6. Gate
- `tests/scripts/run-all.ps1` green (P1-01 adds cases for windows and services), `scripts/run-checks.ps1 -Scope all` green.
- `docker compose … config` on the override (no image pulls).
- `bash -n infra/server/deploy.sh` and `shellcheck` if present; dry run prints each step.
- P1-18: the fixture with one bad host exits 1 naming it; a clean fixture exits 0.
- Reviewer (fresh Opus): rules R5, R7, R10, G1–G6, W1–W4. Fix loop ≤ 2 rounds per card.

## 7. Rollback
All files are new or script-only; reverting = deleting the new folders and restoring sync-upstream.ps1 from the P0 copy (audits/logs keeps the test log). Nothing is deployed in W1.

## Packets (≤ 25 KB each; this is the whole brief a builder gets)
### Packet G1 · P1-01 · Sonnet
Scope lock: scripts/sync-upstream.ps1, browser/upstream.lock, tests/scripts/sync-upstream.Tests.ps1, windows/**, services/eg-services/**
Excerpts: digest entry for sync-upstream.ps1 (L11-12 params, L48-55 fetch, L62-72 guard + delete, L94 lock write).
Do: add `-Repo` (default `helium`). Per repo: origin (`https://github.com/imputnet/helium`, `…/helium-windows`, `…/helium-services`), target (`browser\helium`, `windows`, `services\eg-services`), a check that the download is that repo (helium: patches/series; windows: a `build.py` or `signing.py`; services: a docker or compose file at the root, verify by listing first), and the lock fields. The delete guard must allow exactly those three targets. Keep the timeout and junction guard. Keep PS 5.1, ASCII, LF, purpose header and *why* comments.
Then run it for `windows` and `services` (network; HEAD), and once more for each to prove it is idempotent.
Rules: R5, R7, R10. Done when: run-all green with new cases (bad -Repo value exits 1; each target guard), both folders vendored without .git, the lock has the 4 new fields.
If the plan is wrong: stop, write one report line, do not edit the plan.

### Packet G2 · P1-03, P1-05 · Sonnet (after G1, rewritten for W1-D3)
Scope lock: services/eg-config/compose.eg.yml, services/eg-config/.env.example, services/eg-config/EG-NOTES.md, infra/server/deploy.sh, infra/server/README.md. Never edit services/eg-services/.
Read: services/eg-services/compose.yml, .env.example, setup.sh, svc/nginx/entrypoint.sh (≤ 60 lines each). Contract: architecture §5.3 (grep -n '### 5.3').
Do: compose.eg.yml is an override used as `docker compose -f ../eg-services/compose.yml -f compose.eg.yml --env-file .env` (check how relative paths resolve and say so): memory limits per service (total ≤ 1 GB on a 2 GB VPS), log rotation, a healthcheck on nginx hitting /connectivitycheck. .env.example: every upstream key with placeholders and a comment mapping it to our names (`SERVICES_HOSTNAME` = EG_SERVICES_DOMAIN, svc.example.com); no real values. EG-NOTES.md: what we run, what we change (nothing inside the vendored folder), AGPL-3.0 §13 note (source = the vendored commit in browser/upstream.lock, link to imputnet/helium-services), that /com is proxied to Helium's component server for now.
deploy.sh: bash, `set -euo pipefail`; needs EG_SERVER_HOST; `--dry-run` prints every step and runs nothing. Steps: ssh check → dated backup of the remote folder + `docker compose config` + volume list → rsync services/eg-services and services/eg-config → on first run only, run `sh setup.sh` (it relies on an alias that bash ignores in scripts; scripts lost their +x on Windows, so restore it) with the env → else `docker compose … build && up -d` → poll https://$SERVICES_HOSTNAME/connectivitycheck for 60 s → on failure restore the backup folder and `up -d` again, exit 1. Every network command has a timeout (ssh ConnectTimeout, curl --max-time).
Rules: R5, R7, R10, G1–G6. Done when: `bash -n` passes; `--dry-run` prints all steps; `docker compose -f … -f … config` passes if docker is present (no image pulls); no secrets in files.

### Packet G3 · P1-20a · Haiku (done 30 Dec; P1-04 part dropped by W1-D3)
Scope lock: tests/sites/top30.json. Done: 30 entries, parses.

### Packet G4 · P1-18 · GLM 5.3
Scope lock: tests/network/allowlist.json, tests/network/check-netlog.ps1, tests/network/fixtures/sample-netlog.json, tests/network/fixtures/bad-netlog.json
Contract: allowlist hosts from architecture §8 with `{host, why, when}`; `must_not_appear` list (update.googleapis.com, *.helium.computer, services.helium.imput.net, Mozilla hosts). Domains as env placeholders.
Do: PS 5.1 script `-NetLog <file> [-Allowlist <file>]`; reads Chromium netlog JSON (`events[]` with `params.host` / `params.url`), collects hosts, prints `PASS`/`FAIL host (count)`, exit 1 on any unknown or must-not host. Wildcards `*.x` supported. Fixtures small (< 20 KB).
Done when: bad fixture exits 1 naming the host; sample exits 0.
