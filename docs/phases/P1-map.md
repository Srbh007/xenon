# Phase 1 map · Build pipeline, branding, our own services
Status: Map written 30 Dec 2026 → owner OK 30 Dec 2026 ("Xenon is good and yes use github") → W1 building
Goal: A Xenon installer, built on free GitHub Actions runners from our composed series, that installs, auto-updates from GitHub Releases and talks only to our own services. Unsigned until a certificate is bought (Q6 later).
Features: F1, F2, F4, F5, F6, F9, F10, F11, F12, F22, F38, F39, F40, F42, F43, F62, F63, F64, F65, F66 (most come from Helium unchanged; this phase proves they survive our build)
Waves: W1 (local work, no cloud cost) → W2 (first cloud build) → W3 (smoke tests, first beta)

## MISSING (blocks the cards named)
| Item | Blocks | Who |
|---|---|---|
| Q3 domain (name = Xenon, decided) | P1-10 real values only (placeholders work until then) | owner |
| Public GitHub repo for Xenon (owner makes it, or OKs us making it) | P1-08 first run | owner |
| Q8 VPS provider for eg-services | first real deploy of P1-05 | owner |
| Q6 signing certificate (later) | P1-14 signing step only; the build ships unsigned meanwhile | owner (later) |
| Helium on Chromium 160 (or D15 self-rebase) | P1-07 first build | upstream |
W1 has no MISSING item: it can start on approval.

## Contract (from architecture.md; no new names outside it)
- `browser/upstream.lock` fields + `helium_windows_commit`, `helium_services_commit` (§2)
- Env: `EG_SYNC_DOMAIN`, `EG_SERVICES_DOMAIN`, `EG_SERVICES_PORT`, `EG_FEED_BASE`, `EG_SERVER_HOST`, `EG_SIGNING_PROFILE` (later), `EG_WINSPARKLE_ED_KEY`, `EG_APPCAST_PRIVATE_KEY` (§6.3)
- Paths: eg-services `/ext/`, `/ubo/`, `/dict`, `/com`, `/bangs.json`, `/connectivitycheck` (§5.3); feed `EG_FEED_BASE/stable/appcast.xml`, `/beta/appcast.xml`, Release assets `xenon_<version>_x64-installer.exe`, `windows/release.json` (§5.4)
- Jobs: `upstream-watch`, `browser-build`, `promote-stable` (§7) · Allowlist §8 · Pref `eg.update.channel` (§6.1)

## Cards
| Card | Goal | Files (owner) | Change | Existing? | Wave | Tier | Depends |
|---|---|---|---|---|---|---|---|
| P1-01 | Vendor helium-windows and helium-services; lock their commits | scripts/sync-upstream.ps1, browser/upstream.lock, windows/** (vendored), services/eg-services/** (vendored) | Add `-Repo helium|windows|services` | **Changes existing** (sync-upstream.ps1, upstream.lock) | W1 | Sonnet | P0-2 |
| P1-03 | eg-services runs from our config | services/eg-config/compose.eg.yml, services/eg-config/.env.example, services/eg-config/EG-NOTES.md | Compose override + env for our domain; vendored folder untouched | New | W1 | Sonnet | P1-01 |
| P1-04 | ~~Caddy edge~~ dropped 30 Dec (W1-D3): helium-services' own nginx + acme.sh is the TLS edge | — | — | — | W1 | — | — |
| P1-05 | VPS deploy with backup and auto-rollback | infra/server/deploy.sh, infra/server/README.md | Testing SOP §7 steps, run as a file over scp | New | W1 | Sonnet | P1-03 |
| P1-18 | Network allowlist checker | tests/network/allowlist.json, tests/network/check-netlog.ps1 | Parses a Chromium `--log-net-log` JSON, lists hosts not on the allowlist | New | W1 | GLM 5.3 | — |
| P1-20a | Site list | tests/sites/top30.json | performance.md §4 list as data (url, checks) | New | W1 | Haiku | — |
| P1-06 | Update feed on GitHub Pages | .github/workflows/publish-feed.yml, infra/build/feed-README.md | Publishes appcast.xml for stable and beta to Pages | New | W2 | Sonnet | repo |
| P1-07 | Staged GitHub build (point it at browser/helium, not helium-windows' empty helium-chromium submodule) | .github/workflows/build-steps.yml, .github/workflows/build-stage.yml, infra/build/README.md | helium-windows' chained stages on free runners, fed `browser/out/series` and our flags; cache carried between stages | New (from helium-windows) | W2 | Fable | P1-01, repo |
| P1-16 | Apply-run check | scripts/apply-series.sh | Applies the series to a Chromium tree, names the first failing patch | New | W2 | Sonnet | P1-07 |
| P1-08 | Workflows | .github/workflows/upstream-watch.yml, browser-build.yml, promote-stable.yml | §7 jobs; secrets only on `main` | New (browser-build replaces helium-windows main.yml) | W2 | Sonnet | P1-07 |
| P1-09 | Branding | browser/eg/patches/core/branding.patch, browser/eg/resources/branding/** | Name, icons, about page "days behind Chrome" (F66) | New | W2 | Fable | Q3 |
| P1-10 | Our service endpoints | browser/eg/patches/core/services-endpoints.patch | Helium service origin → `EG_SERVICES_DOMAIN`; updater feed → CDN | New | W2 | Sonnet | Q3, P1-01 |
| P1-11 | Secure DNS default | browser/eg/patches/core/secure-dns-default.patch | Quad9 DoH on by default (F40) | New | W2 | Sonnet | — |
| P1-12 | Elevation service rebrand | browser/eg/patches/core/elevation-service-rebrand.patch, windows/ installer config | Own service name and CLSID; system-level install; UAC on update | New + **changes existing** (windows/ installer files) | W2 | Fable | P1-01 |
| P1-13 | Series wiring | browser/eg/series | Adds P1-09…P1-12 patches in order | **Changes existing** | W2 | Haiku | P1-09…P1-12 |
| P1-14 | Signing switch | windows/signing.py | Code signing skipped when `EG_SIGNING_PROFILE` is empty (now); Ed25519 update signature always; the OV + Azure Key Vault route plugs in later (D16) | **Changes existing** | W2 | Sonnet | P1-01 |
| P1-15 | Appcast and release record | scripts/make-appcast.ps1 | edSignature items, writes windows/release.json | New | W2 | Sonnet | P1-06 |
| P1-17 | Smoke tests on the built browser | tests/e2e/smoke.spec.ts, tests/e2e/playwright.config.ts | Start, Gmail sign-in page loads, a password field fills, DoH on, About version | New | W3 | Sonnet | first build |
| P1-19 | Audit wiring for builds | scripts/audit.ps1 | Audit 3 (a) signtool verify and (c) netlog check; audit 7 quick = top 10 sites | **Changes existing** | W3 | Sonnet | P1-17, P1-18 |
| P1-20b | Site tests | tests/e2e/sites.spec.ts | Runs top30.json checks | New | W3 | Sonnet | P1-20a |

## Gate (per wave)
- W1: run-checks all green; a P1-05 deploy dry run (a real host only after Q8 and the owner's OK); P1-18 test against a recorded netlog sample; reviewer APPROVE.
- W2: the apply run passes over the whole series; the staged build finishes; the Ed25519 signature verifies (signtool verify once Q6 is done); reviewer APPROVE.
- W3: smoke 5/5, top 10 sites pass, audit quick has no FAIL; the owner installs the beta.
Fix loop: at most 2 rounds per card, then one report to the owner.

## Rollback
W1 and W2 change nothing installed. W3: a beta that fails is never promoted; the owner stays on Chrome until stable.
