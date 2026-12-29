# Phase 2 map · Passwords, profiles, theme
Status: Map written 30 Dec 2026 → waiting for owner OK (after Phase 1 W3 is green)
Goal: Brave-style passwords, 50 Chrome-style profiles with colours and quick search, link rules, Chrome import, and the live-changeable theme.
Features: F7, F13–F19, F21, F24–F27, F29–F32, F57–F59, F61, DM2, DM3, DM7, DM10, DM13, DM14
Waves: W1 foundation (shared files with one owner each) → W2 features → W3 pages and tests

## MISSING
None blocks W1. The apply run (P1-16) must show the dependents of `disable-password-manager` and `onboarding-page` before P2-04 and P2-15.

## Contract
Prefs `eg.profiles.<eg_profile_id>`, `eg.link_rules`, `eg.theme.*`, `eg.toolbar.buttons` (§6.1) · objects EgProfileMeta, LinkRule, ThemeSettings (§4.1) · pages `chrome://eg-profiles`, `eg-welcome`, `settings/eg` + handlers `ProfilesPageHandler`, `WelcomePageHandler`, `SettingsEgHandler` (§5.1) · design tokens (design.md §1)

## Shared files: one owner each (rule R3)
`browser/eg/src/prefs/eg_prefs.{h,cc}` → P2-01 only (later waves add prefs through a fix card) · `browser/eg/src/webui/eg_pages.mojom` → P2-02 only · `browser/eg/series` → P2-20 only (last card of each wave)

## Cards
| Card | Goal | Files (owner) | Existing? | Wave | Tier | Depends |
|---|---|---|---|---|---|---|
| P2-01 | Register every Phase 2 pref with its default | browser/eg/src/prefs/eg_prefs.{h,cc}, browser/eg/patches/core/eg-prefs.patch | New | W1 | Fable | P1 build |
| P2-02 | Mojo interfaces for the three pages | browser/eg/src/webui/eg_pages.mojom, browser/eg/patches/webui/eg-mojom.patch | New | W1 | Sonnet | — |
| P2-03 | `eg_profile_id` on every profile, kept for ever | browser/eg/patches/profiles/profile-id.patch | New | W1 | Fable | P2-01 |
| P2-04 | Switch the password manager on (switch on its removal in series-remove + rebase its dependents) | browser/series-remove.txt, browser/eg/patches/passwords/rebase-*.patch (if the apply run needs them) | **Changes existing** | W1 | Sonnet | P1-16 |
| P2-05 | Tokens → native colours | browser/eg/patches/ui/theme-tokens.patch (uses browser/eg/src/ui/eg_color_tokens.h) | New | W1 | Fable | — |
| P2-06 | Address autofill on, cards off | browser/eg/patches/passwords/autofill-defaults.patch | New | W2 | Haiku | P2-04 |
| P2-07 | OS re-auth before show, copy and export; fill on account select (existing Chromium features) | browser/eg/patches/passwords/reauth-defaults.patch | New | W2 | Sonnet | P2-04 |
| P2-08 | Profile colour and name in the frame and tab strip (DM3) | browser/eg/patches/profiles/profile-color-titlebar.patch | New | W2 | Fable | P2-03, P2-05 |
| P2-09 | Link rules: links from other apps open in the matching profile (DM7) + "Open in profile…" menu | browser/eg/patches/profiles/link-rules.patch | New | W2 | Fable | P2-03 |
| P2-10 | Profiles that open at startup | browser/eg/patches/profiles/startup-set.patch | New | W2 | Sonnet | P2-03 |
| P2-11 | Last 25 closed tabs and windows, with scroll position (DM13) | browser/eg/patches/tabs/closed-history.patch | New | W2 | Sonnet | — |
| P2-12 | Import every Chrome profile at once (on Helium's Brave importer) | browser/eg/patches/profiles/chrome-multi-import.patch | New | W2 | Fable | P2-03 |
| P2-13 | Default search per profile (F13) | browser/eg/patches/profiles/default-search-per-profile.patch | New | W2 | Sonnet | P2-01 |
| P2-14 | eg-profiles page: list, search, groups, RAM column placeholder, link-rule editor | browser/eg/resources/webui/eg-profiles/**, browser/eg/patches/webui/eg-profiles-page.patch | New | W3 | Sonnet | P2-02 |
| P2-15 | eg-welcome page (switch on the onboarding removal) | browser/eg/resources/webui/eg-welcome/**, browser/eg/patches/webui/eg-welcome-page.patch, browser/series-remove.txt | New + **changes existing** | W3 | Sonnet | P2-02, P2-12 |
| P2-16 | Settings → EG and Appearance (accent, mode, density, radius, font size, toolbar) | browser/eg/resources/webui/settings-eg/**, browser/eg/patches/webui/settings-eg-section.patch | New | W3 | Sonnet | P2-02, P2-05 |
| P2-17 | Quick profile switcher Ctrl+Shift+M with search (DM2) | browser/eg/patches/profiles/quick-switcher.patch | New | W3 | Fable | P2-03 |
| P2-18 | E2E: passwords (save, fill, re-auth, export), link rule, import of 3 test profiles, live theme change | tests/e2e/passwords.spec.ts, tests/e2e/profiles.spec.ts, tests/e2e/theme.spec.ts | New | W3 | Sonnet | P2-14…P2-17 |
| P2-19 | Audit wiring: axe on the pages (audit 4) + screenshots for the design review (audit 6) | scripts/audit.ps1, tests/e2e/a11y.spec.ts, tests/e2e/screens.spec.ts | **Changes existing** + New | W3 | Sonnet | P2-14…P2-16 |
| P2-20 | Series wiring (one per wave) | browser/eg/series | **Changes existing** | W1–W3 | Haiku | the wave's patch cards |

## Gate
Per wave: apply run + build green; browser unit tests for the touched parts; reviewer APPROVE. W3 also: P2-18 green, audits 1–4 and 6 PASS. Fix loop ≤ 2 rounds per card.
Live check: the owner saves a password, switches between 50 profiles with search, changes the accent colour, and a link from WhatsApp opens in the right profile.

## Rollback
Beta only until W3 is green; a failed beta is never promoted.
