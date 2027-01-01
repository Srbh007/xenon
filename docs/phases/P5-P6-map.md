# Phase 5 and 6 maps · Safety, polish, release 1.0 · phone passwords
Status: Map written 30 Dec 2026 → waiting for owner OK (after Phase 3 and 4)

## Phase 5 (F3, F8, F20, F23, F28, F35, F37, F41, F60, DM8)
Waves: W1 features → W2 final audits and release 1.0
| Card | Goal | Files (owner) | Existing? | Wave | Tier | Depends |
|---|---|---|---|---|---|---|
| P5-01 | Per-site Shields switch in the address bar (F37) | browser/eg/patches/shields/site-shields-ui.patch | New | W1 | Fable | P3-07 |
| P5-02 | Clean links on copy (DM8, F41) | browser/eg/patches/shields/clean-links.patch | New | W1 | Sonnet | — |
| P5-03 | Cookie-banner list in the default lists (F35) | browser/eg/resources/filters/** | **Changes existing** | W1 | Haiku | P3-05 |
| P5-04 | Leaked-password check through HIBP k-anonymity (F28) | browser/eg/patches/passwords/leak-check-hibp.patch | New | W1 | Sonnet | P2-04 |
| P5-05 | Profile lock with Windows Hello (F20) | browser/eg/patches/profiles/profile-lock.patch | New | W1 | Fable | P2-03 |
| P5-06 | Temporary self-wiping profile (F23) | browser/eg/patches/profiles/temp-profile.patch | New | W1 | Sonnet | — |
| P5-07 | Vertical tabs switch (F3; use Chromium's own if present) | browser/eg/patches/tabs/vertical-tabs.patch | New | W1 | Sonnet | — |
| P5-08 | Full-page screenshot (F8) | browser/eg/patches/tabs/full-page-screenshot.patch | New | W1 | Sonnet | — |
| P5-09 | Toolbar layout options (F60) | browser/eg/patches/ui/toolbar-layout.patch | New | W1 | Sonnet | P2-16 |
| P5-10 | Prefs fix card for Phase 5 | browser/eg/src/prefs/eg_prefs.{h,cc} | **Changes existing** | W1 | Sonnet | — |
| P5-11 | Series wiring | browser/eg/series | **Changes existing** | W1 | Haiku | W1 cards |
| P5-12 | Full audits 1–7 + fixes (fix cards as found) | audits/*, docs/memory.md | — | W2 | planner + Sonnet | W1 |
| P5-13 | One week of daily use, crash-free; release 1.0 stable | windows/release.json (via make-appcast) | **Changes existing** | W2 | planner | P5-12 |
Gate: all seven audits PASS on their re-run; a week with no crash; the owner's OK for 1.0.
Note P5-05: the profile lock is a UI lock, not encryption. `lock_with_hello` sits in Local State JSON and the profile's files stay readable on disk; it keeps people at this PC out of the profile's windows. Central check: `GetBrowserWindowCreationStatusForProfile()` refuses a window for a locked profile with no window and no fresh unlock, so openers that check the status (extension windows/tabs APIs, app and web-app launches, navigation, `OpenEmptyWindow`, devtools, web auth) fail without a window; the picker, startup and second launches, the tray and Settings-for-profile ask through `profiles::OpenBrowserWindowForProfile()`. `chrome_pages` and `download_crx_util` now check the status too. Not covered, because they need a window of the profile already open: tab drag, tab strip, live tab context, session restore (runs after the unlock). AI callers (glic, actor, AI overlay) are disabled by Helium. An unlock lasts until the profile's first window opens (at most 30 s). Known gaps: background work of a loaded locked profile (extensions, service workers) keeps running without windows; `--app`/`--app-id`, toast and jump-list launches of a locked profile at process start open the picker and keep only the command-line URLs, not the app.

## Phase 6 (F56), only if Q2 = yes
| Card | Goal | Files (owner) | Existing? | Wave | Tier | Depends |
|---|---|---|---|---|---|---|
| P6-01 | Vaultwarden on the VPS behind the nginx edge | infra/server/vaultwarden/deploy.sh, services/eg-config/nginx.conf.j2 | New + **changes existing** | W1 | Sonnet | Q2 |
| P6-02 | Browser password export → Bitwarden import guide and script | scripts/export-to-bitwarden.ps1, docs/guides/phone-passwords.md | New | W1 | Haiku | P6-01 |
Gate: the owner sees the same passwords in the Bitwarden app on the phone.
