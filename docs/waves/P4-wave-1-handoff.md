# Phase 4 · Wave 1 handoff (eg-sync core)
Shipped 30 Dec 2026, commit on main. Reviewer APPROVE after 2 rounds; tests 44 top-level Go tests green locally; CI job `server-test`.
- Built: config (`EG_SYNC_*`, `EG_SYNC_TRUSTED_PROXY`), /health, register / prelogin / login / refresh / rewrap / recover, invite CLI (`server invite -email E`), SQLite store with embedded migrations, HS256 access tokens, refresh rotation with family revocation, backoff booked before Argon2, hourly prune.
- Contract added doc-first in architecture §4.2 (`schema_migrations`), §5.2 (register recovery fields, status codes, "Encodings and limits"), §6.3 (`EG_SYNC_TRUSTED_PROXY`).
- Browser card note (P4-11): send refreshes single-flight; two at once give 200 + 429.
Open for W2 (MINOR / NIT, not blocking):
1. Roll back the backoff booking on 503 busy and 5xx paths (auth_routes.go:78, :101).
2. Two writes per auth request under flood: skip the clear write for a fresh row, or keep the counter in memory (W2, with load test).
3. Limiter eviction at 50k buckets can reset an attacker's bucket (botnet scale only): accepted; note in §5.2 if it stays.
4. Pin GitHub actions by commit SHA plus Dependabot.
5. Reject or unmap IPv4-mapped CIDRs in `EG_SYNC_TRUSTED_PROXY`.
Files: services/eg-sync/** (new), .github/workflows/server-test.yml (new), docs/architecture.md, docs/waves/P4-wave-1.md.
