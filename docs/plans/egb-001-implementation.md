# EGB-001 · Xenon · implementation index
Status: Plan written 30 Dec 2026 → **Approved 30 Dec 2026** (owner: "approved, make the phase plan properly, build it completely") → Phase 0 docs done → Phase 0 cloud build waits for Q4 (budget)
Goal: Our own Chromium browser built from Helium's source (not the Helium app), with Brave-style passwords, 50 Chrome-style profiles, a native ad blocker, a 1 GB RAM budget across profiles, our own encrypted sync, and a fully custom theme.
Docs: prd.md (F1–F66, DM1–DM14) · architecture.md · design.md · performance.md · rules.md · audits.md · plan-egb-001-eg-browser.md (D1–D16)

## Contract
Every name lives in architecture.md: prefs §6.1, build flags §6.2, env vars §6.3, pages and Mojo handlers §5.1, eg-sync routes §5.2, eg-services paths §5.3, update feed §5.4, tables §4.2, jobs §7, network allowlist §8. Cards may use only those names.

## MISSING (blocks approval of the phase concerned)
| Item | Blocks | Closed by |
|---|---|---|
| Q2 phone passwords, Q3 domain, Q8 VPS provider (Q1 team, Q3 name Xenon, Q4 no AWS answered 30 Dec) | Phases 1 W2 deploy, 6 | owner |
| A public GitHub repo for Xenon, made by the owner (or with the owner's OK) | Phase 1 W2 build | owner |
| Q6: owner OK to buy the OV certificate + Azure Key Vault (D16 researched) | Phase 1 signing | owner |
| Q7: castLabs VMP quote, or skip HD DRM (D14 researched) | F1 DRM | owner |

## Start order and parallel map
`P0 → P1 → (P2 ∥ P4) → P3 → P5 → (P6 if Q2)`
- P2 (browser patches) and P4 (Go server, the three `sync/eg-*` patches) touch disjoint files, so they run in parallel. Their browser patches go into one batched Chromium build.
- One Chromium build at a time (cost), so the browser cards of a wave are batched into one build.
- Builders: Fable for Chromium C++ cards (hard, at most 2 at once); Sonnet, GLM 5.3 or Kimi 3.1 for Go, pages, scripts. Tester Sonnet. Reviewer Opus, fresh. Card files `plans/egb-001/<card>.md` are written before each phase's build.

---

## Phase 0 · Research and setup
Wave W0 (small work, so the tasks are listed here):
| Task | Files | Owner | Status |
|---|---|---|---|
| P0-1 Docs set | docs/*.md, design/* | Planner | ✅ done 30 Dec |
| P0-2 Vendor Helium source + lock | browser/helium/, browser/upstream.lock, scripts/sync-upstream.ps1, scripts/compose-series.ps1 | Sonnet | ✅ built; in test and review |
| P0-3 Read the sync provider API | docs/research/p0-sync-provider.md | Opus auditor (read-only) | ✅ done 30 Dec → D13 = native provider host |
| P0-4 adblock spike | docs/research/p0-adblock.md | Opus auditor (read-only) | ✅ done 30 Dec → thin binding, cards A1–A10 |
| P0-5 First cloud build of the vanilla source: time and cost | moved to Phase 1 W2 (P1-07, GitHub Actions) | — | moved 30 Dec |
| P0-6 Chrome RAM baseline on the owner's PC (15 profiles) | tests/ram/ram-harness.ps1, docs/research/p0-chrome-baseline.md | Sonnet | ✅ harness built; owner runs the baseline |
| P0-7 Test and audit scripts skeleton | scripts/run-checks.ps1, scripts/audit.ps1, scripts/gen-tokens.ps1 | Sonnet | ✅ built; in test and review |
| P0-8 Signing eligibility | docs/research/p0-signing.md | Opus auditor | ✅ done 30 Dec → OV + Azure Key Vault (Q6) |
| P0-9 DRM, hosts, translate, WinSparkle | docs/research/p0-drm-hosts.md | Opus auditor | ✅ done 30 Dec → allowlist updated; translate is on-device; WinSparkle confirmed |
Gate: MISSING empty; the build cost and Chrome baseline are recorded; the reviewer APPROVEs the scripts.

## Phase 1 · Build pipeline, branding, our own services (F1, F2, F4, F5, F6, F9, F10, F11, F12, F22, F38, F39, F40, F42, F43, F62, F63, F64, F65, F66)
| File | Change | Existing? |
|---|---|---|
| .github/workflows/browser-build.yml + build-steps.yml + build-stage.yml (repo root) | helium-windows' staged build on free runners, fed our composed series | **Changes existing** (moved from helium-windows) |
| windows/signing.py | Skip code signing until a certificate exists (Q6 later); keep the Ed25519 update signature | **Changes existing** |
| browser/eg/patches/core/branding.patch | Name, icons, about page with "days behind Chrome" (F66) | New |
| browser/eg/patches/core/services-endpoints.patch | Helium service URLs → eg-services and our CDN (F64) | New |
| browser/eg/patches/core/elevation-service-rebrand.patch | Own elevation service name and CLSID; system-level install; UAC for updates | New |
| browser/eg/patches/core/secure-dns-default.patch | Quad9 secure DNS on by default (F40) | New |
| services/eg-services/ (vendored) + services/eg-config/ | helium-services (AGPL-3.0) run unchanged in Docker, its nginx is the TLS edge; our override and env beside it | New |
| infra/server/ | eg-services deploy on a VPS with auto-rollback | New |
Gate: an installer from CI (unsigned until Q6) installs on the owner's PC; version N+1 auto-updates it; audits 1, 3, 7 quick pass.
Live check: the browser opens, with Gmail logged in.

## Phase 2 · Passwords, profiles, theme (F7, F13, F14, F15, F16, F17, F18, F19, F21, F24, F25, F26, F27, F29, F30, F31, F32, F57, F58, F59, F61, DM2, DM3, DM7, DM10, DM13, DM14)
| File | Change | Existing? |
|---|---|---|
| browser/series-remove.txt | Switch on the removal of helium/core/disable-password-manager.patch and helium/core/onboarding-page.patch (with eg-welcome) | **Changes existing** |
| browser/eg/patches/passwords/{autofill-defaults,reauth-defaults}.patch | F31; F29, F32 through Chromium's existing OS re-auth and fill-on-account-select | New |
| browser/eg/patches/profiles/{profile-id,profile-color-titlebar,link-rules,startup-set}.patch | eg_profile_id, F15, F18, F19, F21 | New |
| browser/eg/patches/tabs/closed-history.patch | DM13 | New |
| browser/eg/patches/webui/{eg-profiles-page,eg-welcome-page,settings-eg-section}.patch | One registration patch per page | New |
| browser/eg/patches/ui/theme-tokens.patch + scripts/gen-tokens.ps1 output | Tokens → native colours + pages (F57, F58) | New |
| browser/eg/resources/webui/eg-profiles/, eg-welcome/ | Pages (design.md §4) | New |
| browser/eg/patches/profiles/chrome-multi-import.patch | All Chrome profiles at once, building on Helium's Brave importer patches; password CSV per profile (F30) | New |
Gate: browser unit tests for the touched parts; e2e: save, fill, edit and export a password, the Hello gate, a link rule, importing 3 test Chrome profiles, a theme change applied live; audits 1–4, 6.
Live check: the owner saves a password, switches between 50 profiles with search, and changes the accent colour.

## Phase 3 · RAM and Shields (F33, F34, F36, F44, F45, F46, F47, F48, F49, F50, DM1, DM4, DM5, DM9, DM11, DM12)
| File | Change | Existing? |
|---|---|---|
| browser/series-remove.txt | Add the 6 `helium/core/ublock-*` patches | **Changes existing** |
| browser/eg/patches/shields/native-adblock.patch | adblock-rust, one engine for all profiles | New |
| browser/eg/patches/memory/{memory-budget,hover-wake,battery-mode,cache-cap,ram-meter}.patch | F44–F50 | New |
| browser/eg/patches/webui/{eg-memory-page,eg-shields-page}.patch | Page registration | New |
| browser/eg/resources/webui/eg-memory/, eg-shields/ | Pages | New |
| tests/ram/ram-harness.ps1 | All scenarios in performance.md §1.1 | **Changes existing** (from P0-6) |
Gate: the performance.md §1.1 table passes (15 profiles ≤ 1.0 GB target, 1.3 GB hard limit); audit 5 full; audit 7 shows ads blocked.
Live check: the owner's normal day with the RAM meter visible.

## Phase 4 · EG account and sync (F51, F52, F53, F54, F55, DM6), parallel with Phase 2
| File | Change | Existing? |
|---|---|---|
| services/eg-sync/ (cmd/server, internal/{auth,store,api}, migrations/) | Go server, architecture §4.2 and §5.2 | New |
| browser/eg/patches/sync/{eg-account-service,eg-provider-host,eg-passwords-type}.patch | Native provider host (D13): one EG login for all profiles; Helium's vault encrypts every object | New |
| browser/eg/patches/webui/eg-account-page.patch | Page registration | New |
| browser/eg/resources/webui/eg-account/ | Login, devices, backup file | New |
| infra/server/eg-sync/ + services/eg-config/nginx.conf.j2 (sync server block) | Deploy, `server-maintenance` cron, off-server backup, auto-rollback | New (eg-config: **changes existing** from Phase 1) |
Gate: Go tests with `-race` (auth, wrong passphrase, unknown-email timing and salt, two devices at once, refresh-token reuse, 412 conditional-write conflict, atomic head compare-and-set under concurrent writers, epoch collect, passphrase change, recovery-key recover route, login backoff without lockout, the extension provider flag stays off); e2e: fresh install → login → 50 profiles restored in ≤ 5 minutes; security review proves the server can't read any blob.
Live check: the owner logs in on a second Windows account and gets everything back.

## Phase 5 · Safety and polish (F3, F8, F20, F23, F28, F35, F37, F41, F60, DM8)
Per-site Shields, cookie banners, clean links, vertical tabs, profile lock, temporary profile, leaked-password check, toolbar layout. Gate: all seven audits full (audits.md). Then 1 week of daily use with no crash, then release 1.0 stable.

## Phase 6 · Phone passwords (F56), only if Q2 = yes
Vaultwarden on the VPS, the Bitwarden app, and browser export → Bitwarden.

## Weekly upkeep (from Phase 1 on)
A Helium release triggers `upstream-watch` → PR → `browser-build` on GitHub Actions → smoke tests (start, Gmail login, password fill, a short RAM run) → audit quick → beta → 24 h → `promote-stable`. Target: a Chrome security fix reaches the owner's PC in ≤ 3 days.

## Rollback
- Chromium profiles can't safely move back to an older version, so rollback = roll forward: N+1 with the fix within hours. Stable lags beta by 24 h.
- Every release keeps its installer and git tag as a GitHub Release.
- eg-sync and eg-services: a database backup before each deploy; auto-rollback when `/health` fails (testing SOP §7).

## Budgets
Card ≤ 80 lines · code read ≤ 60 lines and 3 ranges · builder reply ≤ 30 lines · ≤ 3 fix rounds per card, then ask the owner · one token line per role in memory.md after each phase.

**Approval:** Phase 1 started 30 Dec 2026 after the owner chose Xenon and GitHub builds. Phases 2–6 are approved one at a time, each after the previous phase's gate.
