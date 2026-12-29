# Phase 3 map · RAM budget and native Shields
Status: Map written 30 Dec 2026 → waiting for owner OK (after Phase 2)
Goal: One built-in ad blocker for all profiles and a 1 GB RAM budget across profiles, proven by the harness on the owner's PC.
Features: F33, F34, F36, F44–F50, DM1, DM4, DM5, DM9, DM11, DM12
Research: docs/research/p0-adblock.md (route: thin binding, cards A1–A10)
Waves: W1 ad-blocker engine → W2 requests, cosmetics and uBlock removal → W3 RAM budget → W4 pages, meter, proof

## MISSING
- P1-16 apply-run output for the 6 `helium/core/ublock-*` removals and the 5 known dependents (architecture §3) blocks P3-09.
- Phase 2 measured RAM baseline of Xenon (harness) blocks the P3-17 budget numbers.

## Contract
Prefs `eg.memory.*`, `eg.shields.*`, `eg.filters.*` (§6.1) · objects TabSleepState, ShieldsSiteSetting, FilterList (§4.1) · pages `chrome://eg-memory`, `eg-shields` + handlers (§5.1) · eg-services `/filters/<id>.txt` (§5.3) · RAM metric (performance.md §1.1)

## Cards
| Card | Goal | Files (owner) | Existing? | Wave | Tier | Depends |
|---|---|---|---|---|---|---|
| P3-01 (A1) | Vendor adblock 0.14 and its crates with gnrt; licence check | browser/eg/patches/shields/vendor-adblock-crates.patch | New (changes Chromium's crates Cargo.toml) | W1 | Fable | — |
| P3-02 (A2) | Copy adblock-cxx (MPL headers kept) | browser/eg/patches/shields/adblock-cxx.patch | New | W1 | Sonnet | P3-01 |
| P3-03 (A3) | EgAdblockEngine on its own task runner | browser/eg/patches/shields/adblock-engine.patch | New | W1 | Fable | P3-02 |
| P3-04 (A4) | EgAdblockService, browser-wide, cached .dat | browser/eg/patches/shields/adblock-service.patch | New | W1 | Fable | P3-03 |
| P3-05 (A5, A9) | List and resource updater from eg-services, sha256, daily ± jitter | browser/eg/patches/shields/filter-list-updater.patch | New | W1 | Sonnet | P3-04 |
| P3-06 (A6) | URLLoaderFactory proxy in the browser process: block, redirect, CSP | browser/eg/patches/shields/request-proxy.patch | New | W2 | Fable | P3-04 |
| P3-07 (A7) | Per-site Shields mode | browser/eg/patches/shields/site-shields-mode.patch | New | W2 | Sonnet | P3-06 |
| P3-08 (A8) | Cosmetic filters + scriptlets (YouTube) | browser/eg/patches/shields/cosmetic-filters.patch | New | W2 | Fable | P3-04 |
| P3-09 | Remove uBlock: switch on the 6 removals and rebase the dependents | browser/series-remove.txt, browser/eg/patches/shields/rebase-*.patch | **Changes existing** | W2 | Sonnet | P3-06, P3-08 |
| P3-10 (A10a) | Engine unit tests + EasyList and YouTube fixtures | browser/eg/patches/shields/adblock-tests.patch | New | W2 | Sonnet | P3-08 |
| P3-11 | Memory budget policy across profiles + never-sleep rules (DM4, DM9) | browser/eg/patches/memory/memory-budget.patch | New | W3 | Fable | P2-01 prefs |
| P3-12 | Hover-wake (DM1) | browser/eg/patches/memory/hover-wake.patch | New | W3 | Sonnet | P3-11 |
| P3-13 | Battery mode (DM11) | browser/eg/patches/memory/battery-mode.patch | New | W3 | Sonnet | P3-11 |
| P3-14 | Cache cap: 40 MB per profile, 2 GB in total | browser/eg/patches/memory/cache-cap.patch | New | W3 | Sonnet | — |
| P3-15 | Prefs for Phase 3 (fix card on the shared prefs file) | browser/eg/src/prefs/eg_prefs.{h,cc} | **Changes existing** | W3 | Sonnet | — |
| P3-16 | RAM meter button + faded sleeping icons (DM5, DM12) | browser/eg/patches/memory/ram-meter.patch | New | W4 | Fable | P3-11 |
| P3-17 | eg-memory and eg-shields pages | browser/eg/resources/webui/{eg-memory,eg-shields}/**, browser/eg/patches/webui/{eg-memory-page,eg-shields-page}.patch | New | W4 | Sonnet | P3-11, P3-07 |
| P3-18 | Harness scripted mode: start EG with N profiles × M tabs in a test user-data folder | tests/ram/ram-harness.ps1 | **Changes existing** | W4 | Sonnet | — |
| P3-19 (A10b) | RAM proof run + audit 5 wiring | tests/ram/scenarios.json, scripts/audit.ps1 | New + **changes existing** | W4 | Sonnet | P3-18 |
| P3-20 | Series wiring per wave | browser/eg/series | **Changes existing** | W1–W4 | Haiku | the wave's cards |

## Gate
Per wave: apply + build green, unit and browser tests, reviewer APPROVE. W4: performance.md §1.1 table passes on the owner's PC (15 profiles ≤ 1.0 GB target, 1.3 GB hard limit); ads blocked on the audit 7 sites; YouTube plays without ads. Fix loop ≤ 2 rounds per card.
Live check: the owner's normal day with the RAM meter showing.

## Rollback
Each W ships to beta only; `eg.shields.enabled` and `eg.memory.budget_enabled` can switch the features off without a new build.
