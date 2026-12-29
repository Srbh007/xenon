# Xenon · Rules (rules.md)
Version 1 · 30 Dec 2026. Reviewers cite these IDs. A broken rule is a BLOCKER unless it is marked otherwise.

## Core rules (company)
| ID | Rule |
|---|---|
| R1 | No code without an approved plan and a card file (eg-system-design §5) |
| R2 | Names are a contract: every pref, route, env var, table, job and page is in architecture.md first |
| R3 | One owner per file per wave; edit only the files in your card |
| R4 | Group code by feature; split a file only when it mixes unrelated jobs |
| R5 | No secrets in code, logs or patches; secrets live in GitHub Actions secrets or the server env file (`chmod 600`) |
| R6 | No telemetry, ever. Any new network call needs an entry in architecture.md §8 and tests/network/allowlist.json |
| R7 | Every external call has a timeout; every retry has a cap and backoff; every poll can stop |
| R8 | Errors are handled and logged with context; no empty catch, no ignored error in Go |
| R9 | Each production bug adds a test that fails before the fix |
| R10 | A purpose header on every file, and a *why* comment on every function and non-obvious block |

## Browser (C++ patches)
| ID | Rule |
|---|---|
| B1 | Never edit a file in `browser/helium/`. Remove a Helium patch only through `series-remove.txt` with a reason |
| B2 | One concern per patch; the patch file starts with a header: purpose, features (F-ids), why |
| B3 | Keep patches small and in new files where possible (new `eg/` source files beat big edits to Chromium files), so weekly rebases stay easy |
| B4 | Follow Chromium style (`clang-format`, `gn check`); no new compiler warnings |
| B5 | Never block the UI thread on disk or network; use Chromium task runners |
| B6 | Every new pref is registered with its default from architecture.md §6.1 |
| B7 | Every new page is a WebUI page with CSP (Chromium default) and uses only design/tokens.css + global.css |
| B8 | Security fixes from Chromium are never held back for a feature; a feature that blocks an update is turned off by its flag |
| B9 | Rust code (adblock) builds through Chromium's Rust toolchain; no `unsafe` without a written reason |

## Server (Go: eg-sync)
| ID | Rule |
|---|---|
| G1 | Standard library `net/http`; every handler has a `context` timeout (5 s default) |
| G2 | SQL uses parameters only; no string-built SQL |
| G3 | The server never receives the passphrase or the data key; tests prove a blob can't be read with the server's data alone |
| G4 | Access-token auth on every route except `/health`, `prelogin`, `login`, `register` (invite), `refresh` (refresh token) and `recover` (recovery key). `rewrap` and `DELETE /v1/account` need `login_key` as well as the access token. Rate limits on every auth route |
| G5 | `go vet`, `staticcheck`, `govulncheck` clean; tests with `-race` |
| G6 | Migrations are expand-then-contract; a backup runs before each deploy |

## Pages (TypeScript + Lit)
| ID | Rule |
|---|---|
| W1 | Tokens only (Stylelint: no colour, font-family or raw radius outside tokens.css) |
| W2 | One Mojo call returns the page's data on load; updates come by events, not fast polling |
| W3 | Every list has loading, empty and error states; every control has all states (design.md §2) |
| W4 | Keyboard path and screen reader names on every control (axe: 0 serious issues) |
