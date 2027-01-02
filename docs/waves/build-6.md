# Build 6: the prototype for real, Google account per profile, Google search, 60 tabs under 800 MB

Status: PLAN, written 2 Jan 2027, waiting for the owner's OK · base = `main` 4c61eb6 (build 5 green, run 53172487983) · branch `build/6` · worktree `xenon-wt-b6`

## Goal
Build 5 recoloured Chromium's pages and styled our own pages with tokens, but the layouts of the approved prototype (31 Dec 2026), the side rail, the command bar, the Xenon menu bar and the new tab page were never built. Build 6 builds them, fills in the Google account (name, email, photo) of every profile without Chrome sign-in, makes Google the default search engine, and meets a new RAM target: 5 profiles × 12 tabs under 800 MB.

## Owner's words (2 Jan 2027)
- "बहुत अच्छा बना है, बट इसमें 2 इश्यूज ... जैसे गूगल क्रोम में आता है ना कि आईडी बनी आती है, साथ में वो ऑप्शंस आते हैं ... वो नहीं आ रहा है" (the Chrome-style account bar on the new tab page is missing).
- "जैसे डिज़ाइन अपन ने प्लान किया था फॉर द होम स्क्रीन ... नीचे सेंटर में जो वो आता है सर्च टैब, नीचे अपने ... शॉर्टकट्स ... फिर जो मोस्ट ओपन टैब्स है वैसे आने चाहिए थे" (home = prototype NTP with the search box, shortcuts and most visited).
- "by default I need Google search engine only. If you want to change, then you can change."
- "क्रोम प्रोफाइल्स में जो अपनी आईडी है, आईडी का जो वो होता है ना प्रोफाइल इमेज, वो आनी चाहिए।"
- "0.6 GB दिखा हुआ है ... एक प्रोफाइल खुली है उसमें इतना ज़्यादा क्यों" and "इंस्टॉल करते वक्त ... एडमिन एक्सेस ... वैसा क्यों आ रहा है।"
- "i need this as well: and xenon-built bar and we need atleast 5 profiles 60 tabs opened under 800mb of ram"
- "jo profiles import hui h uska email id hi nhi dikh rha h toh m login kaise krunga"
- "ye design and look toh badiya h but jo prototype thaa vaisa toh nhi h?"
- "complete check kro poora plan bnao and also check kuch reh toh nhi gaya, check twice. and then complete the code, use github, check errors first then resolve them and then start build"

## Decisions
- B6-D1 (method, as B5-D1/D8): write and audit all code locally first; every lane is gated by local checks, a Sonnet tester and an independent Opus reviewer (max 2 fix rounds); then ONE GitHub quick-check on `build/6` (compiles every EG object and every Chromium file our patches edit, gn check, WebUI lint), fix ALL its errors in one batch, re-run until green, then ONE full build with `-k 0`, fix all remaining errors in one batch.
- B6-D2 (lanes): 23 lanes. Each lane branches from `build/6` as `p6/<name>` in worktree `../xenon-wt-6-<name>`. At most 20 builders at once: L1 contracts and L23 docs step 1 go first (about 1 h), L2–L19 start at the same time and code against the contract below (B5-D7: a lane never waits); L20–L22 start as the first slots free. No pushes to GitHub until the join (owner, 1 Jan: "github p jao hi mat").
- B6-D3 (series): L1 writes the whole build 6 block of `browser/eg/series` at once (every new patch line, in the order below, commented `# pending L<n>`). A lane never edits the series; the join uncomments the lines of lanes that landed.
- B6-D4 (shared files): `eg_prefs.{h,cc}`, `eg_pages.mojom`, `eg_webui_hosts.h`, `eg_webui_configs.cc`, `webui/BUILD.gn`, `eg_webui_paks.gni`, the Chromium hunks of `eg-webui-host.patch` (resource_ids.spec, `//chrome/browser:core` deps) and `eg-prefs.patch`/`eg-mojom.patch` belong to L1 only. L1 adds every build 6 line up front (new page registry lines, pak lines, resource ids, :core deps, prefs, mojom), so no other lane touches them. A lane that needs one more line reports it; L1 or the join adds it.
- B6-D5 (new-file hunks): a lane edits `browser/eg/src/**` and its own patches only. New-file hunks are regenerated from src with `scratchpad/b5fix/sync_all.py <repo>` (and by hand for `browser/eg/resources/webui/settings-eg/*`); a merge conflict inside a new-file hunk is resolved by re-running the generator, never by hand. A lane that creates new src files adds their new-file hunks to ITS OWN patch (listed in the lane table).
- B6-D6 (new tab page, R1): our own WebUI `chrome://eg-newtab/` (host `eg-newtab`). `NewTabURLDetails::ForProfile()` in `chrome/browser/search/search.cc` returns it for regular profiles (after Helium's `always-use-better-ntp.patch`); incognito and guest keep Chromium's incognito/guest NTP. `eg-newtab` counts as the NTP for the omnibox (empty address, focus on open), in `IsNTPURL`/`IsNewTabPageOrigin`-style checks (L3 lists every caller it changes).
- B6-D7 (two rows, R1): Chromium's MostVisitedSites shows either custom links or most visited, never both, so we do not reuse `MostVisitedHandler`. Row 1 "Shortcuts" = our own per-profile list pref `eg.ntp.shortcuts` (add, edit, drag to reorder, remove; max 12). Row 2 "Most visited" = `history::TopSites` (max 8, URLs already in row 1 left out, remove = `TopSites::AddBlockedUrl`, undo = `RemoveBlockedUrl`). Favicons come from the local favicon database through `FaviconSource` (`chrome::FaviconUrlFormat::kFavicon2`, `allowGoogleServerFallback=0`: no network).
- B6-D8 (fakebox, R1): the NTP search box does not search by itself. On focus or first key it calls `FocusOmnibox(text)`: the browser focuses the omnibox of that tab, puts the typed text in it and opens the suggestions, so the default engine, suggestions and bangs work exactly as in the omnibox. The Google/Bing switch next to the box sets the profile's default engine (`SetSearchEngine`).
- B6-D9 (Xenon-built bar, R1): top right of the NTP: "Gmail" (https://mail.google.com/mail/), "Images" (https://www.google.com/imghp), an apps-grid button opening a 3-column grid of Google app links (Gmail, Drive, YouTube, Maps, Calendar, Photos, Meet, Docs, Sheets, Slides, Translate, News; letter tiles in our tokens, no Google icons or network fetch), and the profile photo in a 2 px ring of the profile colour. Clicking the photo opens a menu: name, email, "Switch profile", "Passwords", "Settings", "Add Google account" (https://accounts.google.com/AddSession). No Google API key, no Chrome sign-in.
- B6-D10 (Google account, R2): a per-profile `EgGoogleAccountService` (KeyedService, created with the profile) reads `https://accounts.google.com/ListAccounts?json=standard&source=ChromiumBrowser` from the browser process with the profile's own cookies (`credentials_mode=kInclude`, `site_for_cookies` and `request_initiator` = accounts.google.com, so the cookies are first-party). It runs (a) when a Google session cookie (`SID` or `__Secure-3PSID` on `.google.com`) is added, seen through the profile's `CookieManager` change listener, and (b) at most once a day per profile when such a cookie exists. No polling, no request when the profile has no Google cookie, no request when `eg.google_account.enabled` is off. The first signed-in account of the reply (entry index 0) is the profile's account: JSON entry `[2]` name, `[3]` email, `[4]` photo URL; any missing field is left empty (MISSING-1). The photo is downloaded from `lh3.googleusercontent.com` (size suffix replaced by `=s256-c`), decoded in the sandboxed image decoder (`data_decoder::DecodeImageIsolated`), and set with Helium's custom avatar API: pref `profile.using_custom_avatar` = true and `profile.using_default_avatar` = false first, then `ProfileAttributesEntry::SetCustomAvatarPicture(image)` (Helium's `ShouldUpdateCustomAvatarPicture` needs the custom flag first). It never replaces a photo the user picked (`avatar_source == "user"`: set when Helium's settings avatar picker writes a custom avatar while our source is not "google"). The name is set with `SetLocalProfileName` only while the profile still has a default name (`IsUsingDefaultName()`), so an imported or renamed profile keeps its name. Email, name and photo URL live in EgProfileMeta (keys below). Setting "Use my Google account name and photo" in Settings → Xenon, ON by default (owner). The photo then shows in the picker, the profile menu and the toolbar avatar by itself (Helium's custom avatar path), and in the NTP bar and eg-profiles through `GetAvatarDataUrl()`.
- B6-D11 (imported emails, R3): the importer reads each Chrome profile's `user_name` (email) and `gaia_name` from Chrome's Local State `profile.info_cache` itself (Helium's reader returns only {id, name}) and stores them as `google_email`/`google_name`. On the first start of build 6 a one-time backfill (Local State `eg.import.email_backfill_done`) fills them in for profiles already imported (matched by `imported_from`), reading Chrome's Local State read-only. The first time an imported profile opens with an email but no Google session cookie, one tab opens `https://accounts.google.com/ServiceLogin?Email=<email>&continue=https%3A%2F%2Fmail.google.com%2Fmail%2F` (email pre-filled; `signin_prompted` set, never again). Cookies are never imported (Chrome app-bound encryption): the user logs in once per profile.
- B6-D12 (search, R4): an EG patch after Helium's `engine-defaults.patch`: the fallback default `duckduckgo.id` → `break_stuff_google.id` (Helium's renamed Google, id 1) in `template_url_prepopulate_data.cc`, and the ZZ list order in `regional_settings.json` becomes Google, Bing, DuckDuckGo, then Helium's rest. Existing profiles whose default is still the prepopulated DuckDuckGo and that never chose an engine (no choice-screen timestamp, default not user-set) switch to Google once (`eg.search.google_default_done`). If Helium's choice screen shows (force-eu-search-features makes every region a choice region), Google is listed first; L9 checks whether it shows at all and reports.
- B6-D13 (memory, R5): default budget 750 MB (`eg.memory.budget_mb`), awake cap 6 across all profiles (`eg.memory.awake_cap`; the active tab of every window counts, only hidden tabs can sleep), tabs in a window that is not the focused one sleep after 2 min (`eg.memory.unfocused_sleep_min`), other hidden tabs after 5 min (`eg.memory.idle_sleep_min` default 15→5) and 2 on battery (`eg.memory.battery_sleep_min` 5→2), `kMinHiddenForBudget` 1 min → 30 s, checks every 10 s (`kCheckInterval` 30→10 s) and on every tab switch or window focus change (debounced 1 s). Session restore and bulk-opened background tabs start asleep: Chromium's background tab loading policy loads at most `awake_cap` restored tabs, the rest stay unloaded until clicked; a background tab opened while `awake_cap` is reached sleeps as soon as its first load finishes. GPU: `--force-gpu-mem-discardable-limit-mb=64` is appended to the browser command line before the GPU process starts (only if not already set). The never-sleep list is unchanged (audio, calls, forms, notifications, keep-awake; pinned per `eg.memory.never_sleep_pinned`). Existing installs get the new defaults automatically because none of these prefs is user-set unless changed on the Memory page.
- B6-D14 (glass, R8): no backdrop blur in native views (frame, toolbar, menus, palette): same colours, solid. WebUI pages keep blur only where the prototype uses `.g1`/`.g3` (rail, popovers); L12 measures the GPU cost of one eg page with and without blur; if it is over 10 MB, L23 records it and the blur is dropped in the join (a CSS-only change in `design/global.css`).
- B6-D15 (rail, R7): one shared Lit element `<eg-rail>` (`/eg-shared/rail/eg_rail.js`) on every chrome://eg-* page and on eg-newtab, left of the page, the routes of architecture §5.1 with `in_menu` (Home, Profiles, Memory, Shields, Passwords, Extensions, Settings), current page highlighted. Websites never show it (it is page content, not browser chrome). Chromium's own pages (Settings, Password Manager, Extensions) keep their own left menus, restyled by CSS to look like the rail (L18); injecting our rail into them is not done (their layouts and tests would break).
- B6-D16 (Chromium pages, R7): Password Manager and Extensions stay Chromium's pages with every control; we restyle with CSS only (cards, radius, spacing, fonts, colours per the prototype PASSWORDS/EXTENSIONS pages). A full Xenon page would lose controls (passkeys, checkup, export, developer mode, site access) and is not feasible in this build.
- B6-D17 (command bar, R8): Ctrl+K opens the Xenon command palette, a views dialog (no renderer: ~0 MB when closed, no WebUI process), built like the quick switcher (`switcher/eg_quick_switcher.cc`, reusing `eg_switcher_match`). It lists pages (routes), profiles (switch), open tabs of every window (search by title or host), and actions: Free memory now, Shields on/off for this site, New profile, Light/Dark theme, Settings. Ctrl+K no longer focuses the omnibox search (Ctrl+E still does). Prototype shortcuts that clash are changed: "Switch profile" shows Ctrl+Shift+M (the quick switcher, DM2), "Free memory now" and Shields get no key (Ctrl+Shift+M and Ctrl+Shift+P are taken: DM2 and Chromium's system print).
- B6-D18 (toolbar, R8): the Xenon menu button (next to Extensions) opens the Xenon menu bar: a views bubble under the toolbar with one horizontal, scrollable row of pills (routes with `in_menu`, then "Free memory" and the theme toggle), as design.md §6. A Shields pill right of the address bar shows this tab's blocked count and opens the page info bubble on its Shields row (`eg.toolbar.buttons` id `shields`). A commands button (Ctrl+K) sits left of Extensions. Toolbar and tab strip spacing follows the prototype (40 px controls, 8 px grid, pill address bar).
- B6-D19 (Shields week, R6): the blocked counter also keeps a per-profile daily total `eg.shields.daily_blocked` (dict "YYYY-MM-DD" → count, last 8 days kept, written at most once a minute and at shutdown). The NTP card and eg-shields show the last 7 days and the week total. Prototype figures "data saved" and "load time saved" are not shown: we do not measure them (design rule 6, real facts only).
- B6-D20 (flags, R9): `browser/flags.eg.gn` loses its three args (nothing declares `enable_eg_adblock`, `enable_eg_sync`, `eg_channel`; the ad blocker and sync are always built). The file stays with a comment; the `eg-flags` input stays false. Architecture §6.2 says so.
- B6-D21 (installer prompt, R9): Xenon installs per user (AppData\Local\ElectroGlobal\Xenon, checked on the owner's PC 2 Jan 2027) and the installer's manifest is `asInvoker`, so it does not ask for admin rights itself. The prompt the owner saw is almost certainly SmartScreen ("Windows protected your PC" / unknown publisher), shown because the installer is unsigned and new. Only a code-signing certificate (Q6) removes it. If the owner confirms a yellow UAC box instead, that is a separate bug to chase. Docs only.
- B6-D22 (RAM proof): after install, L12's harness runs `five-profiles-60` on a test copy with its own temporary user-data-dir (never the owner's real profiles): median of 3, target 800 MB, limit 900 MB.

## MISSING and unknowns
- MISSING-1: the ListAccounts JSON layout (`[2]` name, `[3]` email, `[4]` photo) is not documented by Google. Chromium's own binary proto (`google_apis/gaia/list_accounts_response_lite.proto`) names field 3 `display_email` and reserves 2 and 4, which fits, but it is unverified. The parser accepts a missing or non-string field and keeps the rest; with no email the service does nothing. First real check: on the owner's PC after install (L7 logs the field count with `VLOG(1)`, no personal data in logs).
- MISSING-2: whether Google answers `ListAccounts?json=standard` to a non-Chrome user agent with cookies only (it did for Chromium forks historically). If it refuses, the fallback is the user's own photo (Helium's avatar picker) and the email from import; the NTP bar shows initials.
- MISSING-3: `ServiceLogin?Email=` pre-fill is a long-standing Google parameter but not documented; if Google drops it, the sign-in page opens without the email (harmless).
- MISSING-4: which code paths treat a URL as "the NTP" in 159 (omnibox empty address, focus on new tab, `chrome://newtab` rewrite, tab strip title, session restore) — L3 reads each caller in the 159 source and lists what it changed; a caller that casts the WebUI to `NewTabPageUI` must not see `eg-newtab`.
- MISSING-5: the owner's GPU process measured 380–527 MB. Cause not known yet. L12 measures on the installed build 5 with a test user-data-dir: GPU private working set with 1 window vs 5, with and without `--force-gpu-mem-discardable-limit-mb=64`, with an eg page with blur vs without, and with `chrome://gpu` tile memory numbers. Ambient light is plain CSS gradients (cheap); native views have no blur.
- MISSING-6: realistic extensions. The RAM target is measured without extensions (fresh test profiles). Each extension with a background page adds a process per profile; the owner's real profiles may have some. Reported, not hidden.
- Open owner items carried over (not blocking): Q3 domain, Q6 certificate, Q8 VPS, castLabs DRM, crash reporter branding (chrome_crash_reporter_client_win.cc), e2e tests not run (no node_modules).

## Owner questions answered by this build
- "Why 0.6 GB with one profile open?" Working answer, confirmed by L12's numbers: the fixed part of any Chromium browser (browser process ~120–150 MB, GPU process 250–500 MB on the owner's PC, network and utility ~60 MB) plus the new tab renderer; the GPU process is the largest share and is what B6-D13's GPU limit targets. L23 writes the measured split into performance.md §1.1.
- "Why the admin prompt at install?" B6-D21.

## Lanes
Paths under `browser/eg/` unless they start with `docs/`, `tests/`, `design/` or `browser/flags`. "src/X" ships as `chrome/browser/eg/X`. Y = file exists, N = new.

| # | Lane | Branch / worktree | Files owned (Existing?) | Patches owned | Depends on |
|---|---|---|---|---|---|
| L1 | contracts | p6/contracts · ../xenon-wt-6-contracts | src/prefs/eg_prefs.h Y, src/prefs/eg_prefs.cc Y, src/webui/eg_pages.mojom Y, src/webui/eg_webui_hosts.h Y, src/webui/eg_webui_configs.cc Y, src/webui/BUILD.gn Y, src/webui/eg_webui_paks.gni Y, series Y | core/eg-prefs.patch Y, webui/eg-mojom.patch Y, webui/eg-webui-host.patch Y (Chromium hunks: resource_ids.spec, //chrome/browser:core deps) | none (first) |
| L2 | ntp-core | p6/ntp-core · ../xenon-wt-6-ntp-core | src/webui/newtab/BUILD.gn N, eg_newtab_ui.{h,cc} N, eg_newtab_page_handler.{h,cc} N, eg_ntp_shortcuts.{h,cc} N, eg_ntp_shortcuts_unittest.cc N | webui/eg-newtab-page.patch N | L1 contract; L7 `:avatar`, L14 `GetDailyBlocked` (code against contract) |
| L3 | ntp-url | p6/ntp-url · ../xenon-wt-6-ntp-url | src/webui/newtab_url/BUILD.gn N, eg_newtab_url.{h,cc} N | ui/eg-newtab-url.patch N (chrome/browser/search/search.cc and the NTP callers L3 finds) | L1 (host) |
| L4 | ntp-page | p6/ntp-page · ../xenon-wt-6-ntp-page | src/webui/newtab/resources/BUILD.gn N, eg_newtab.html N, app.{ts,html.ts,css} N, browser_proxy.ts N, tile_row.{ts,html.ts,css} N, shortcut_dialog.{ts,html.ts,css} N | webui/eg-newtab-resources.patch N | L1 mojom, L6 rail, L5 file names (contract) |
| L5 | ntp-bar | p6/ntp-bar · ../xenon-wt-6-ntp-bar | src/webui/newtab/resources/google_bar.{ts,html.ts,css} N, google_apps.ts N, profile_menu.{ts,html.ts,css} N | webui/eg-newtab-bar.patch N | L1 mojom |
| L6 | rail | p6/rail · ../xenon-wt-6-rail | src/webui/shared/rail/BUILD.gn N, eg_rail.{ts,html.ts,css} N, eg_toast.{ts,html.ts,css} N, eg_rail_routes.ts N; src/webui/shared/BUILD.gn Y, eg_webui_shared.{h,cc} Y; tests/scripts/eg-routes-sync.Tests.ps1 N | webui/eg-rail.patch N (new files under shared/rail); shared/ edits regenerate in eg-webui-host.patch | L1 (resource id) |
| L7 | google-account | p6/google-account · ../xenon-wt-6-google-account | src/google_account/BUILD.gn N, eg_google_account_service.{h,cc} N, eg_google_account_service_factory.{h,cc} N, eg_list_accounts_parser.{h,cc} N, eg_google_account_meta.{h,cc} N, eg_google_account_avatar.{h,cc} N, eg_google_account_unittest.cc N; tests/network/allowlist.json Y | profiles/google-account.patch N (new files + chrome/browser/profiles/chrome_browser_main_extra_parts_profiles.cc one hunk) | L1 prefs |
| L8 | import-email | p6/import-email · ../xenon-wt-6-import-email | src/importer/eg_chrome_sources.{h,cc} Y, eg_chrome_import.cc Y, eg_chrome_email_backfill.{h,cc} N, eg_chrome_import_unittest.cc Y, importer/BUILD.gn Y; src/startup/eg_startup_profiles.cc Y, startup/BUILD.gn Y; src/webui/welcome/eg_welcome_page_handler.cc Y | profiles/chrome-multi-import.patch Y, profiles/startup-set.patch Y (src hunks only) | L1 prefs+mojom, L7 `:meta` (contract) |
| L9 | search-default | p6/search-default · ../xenon-wt-6-search-default | src/search/BUILD.gn N, eg_search_default.{h,cc} N, eg_search_default_unittest.cc N | search/google-default.patch N (template_url_prepopulate_data.cc, regional_settings.json, one hook L9 picks in template URL service load) | L1 prefs |
| L10 | memory-policy | p6/memory-policy · ../xenon-wt-6-memory-policy | src/memory/eg_memory_policy.{h,cc} Y, eg_memory_budget.{h,cc} Y, eg_memory_budget_unittest.cc Y, memory/BUILD.gn Y | memory/memory-budget.patch Y | L1 prefs |
| L11 | memory-startup | p6/memory-startup · ../xenon-wt-6-memory-startup | src/memory_startup/BUILD.gn N, eg_gpu_switches.{h,cc} N, eg_restore_policy.{h,cc} N, eg_memory_startup_unittest.cc N | memory/gpu-limits.patch N, memory/lazy-restore.patch N | L1 prefs |
| L12 | ram-harness | p6/ram-harness · ../xenon-wt-6-ram-harness | tests/ram/ram-harness.ps1 Y, tests/ram/scenarios.json Y, tests/ram/README.md Y, tests/ram/pages/* N, tests/scripts/ram-harness.Tests.ps1 Y, docs/performance.md Y | none | none (measures build 5 now, build 6 after install) |
| L13 | memory-page | p6/memory-page · ../xenon-wt-6-memory-page | src/webui/memory/eg_memory_page_handler.{h,cc} Y, eg_memory_source.{h,cc} Y, memory/BUILD.gn (webui) Y, memory/resources/{app.ts,app.html.ts,app.css N,eg_memory.html,BUILD.gn,browser_proxy.ts} | webui/eg-memory-page.patch Y | L1 mojom+prefs, L6 rail |
| L14 | shields-wire | p6/shields-wire · ../xenon-wt-6-shields-wire | src/shields_ui/eg_shields_blocked_count.{h,cc} Y, eg_shields_page_info_row.cc Y, eg_shields_button.{h,cc} N, shields_ui/BUILD.gn Y; src/shields/net/eg_shields_blocked_counter.{h,cc} Y, eg_shields_url_loader_factory.cc Y, eg_shields_daily.{h,cc} N, eg_shields_daily_unittest.cc N, shields/net/BUILD.gn Y | shields/site-shields-ui.patch Y, shields/request-proxy.patch Y (src hunks only) | L1 prefs |
| L15 | shields-page | p6/shields-page · ../xenon-wt-6-shields-page | src/webui/shields/eg_shields_page_handler.{h,cc} Y, eg_shields_stats.{h,cc} Y, eg_shields_page_handler_unittest.cc Y, shields/BUILD.gn (webui) Y, shields/resources/{app.ts,app.html.ts,app.css N,eg_shields.html,BUILD.gn,browser_proxy.ts} | webui/eg-shields-page.patch Y | L1, L6, L14 contract |
| L16 | profiles-page | p6/profiles-page · ../xenon-wt-6-profiles-page | src/webui/profiles/eg_profiles_page_handler.{h,cc} Y, profiles/BUILD.gn Y, profiles/resources/{eg_profiles_app.ts,.html.ts,.css,eg_profiles.html,BUILD.gn} Y | webui/eg-profiles-page.patch Y | L1, L6, L7 contract |
| L17 | account-settings | p6/account-settings · ../xenon-wt-6-account-settings | src/webui/account/resources/{eg_account_app.html.ts,eg_account.css,eg_account.html} Y; resources/webui/settings-eg/{eg_page.html.ts,eg_page.ts,eg_browser_proxy.ts} Y; src/settings/settings_eg_handler.{h,cc} Y, settings/BUILD.gn Y | webui/eg-account-page.patch Y, webui/settings-eg-section.patch Y | L1 prefs, L6 rail (account page only) |
| L18 | chromium-look | p6/chromium-look · ../xenon-wt-6-chromium-look | none in src | ui/chromium-pages-look.patch N (CSS only: password_manager, extensions, settings menu) | none |
| L19 | picker | p6/picker · ../xenon-wt-6-picker | src/profiles/eg_profile_email.{h,cc} N (reads google_email for Chromium UI), profiles/BUILD.gn Y | ui/picker-layout.patch N (profile_picker_main_view.{ts,html.ts,css}, profile_card.{html.ts,css}, profile_picker_handler.cc, profile_menu_view.cc), ui/picker-ntp-look.patch Y, profiles/profile-color-titlebar.patch Y (src hunk of profiles/BUILD.gn only) | L1, L7 `:meta` contract |
| L20 | toolbar | p6/toolbar · ../xenon-wt-6-toolbar | src/toolbar/eg_xenon_menu_button.{h,cc} N, eg_menu_bar_bubble.{h,cc} N, toolbar/BUILD.gn Y | ui/xenon-toolbar.patch N (toolbar_view.{h,cc}, toolbar BUILD.gn) | L14 `EgShieldsButton`, L21 `IDC_EG_COMMAND_PALETTE` (contract) |
| L21 | palette | p6/palette · ../xenon-wt-6-palette | src/palette/BUILD.gn N, eg_command_palette.{h,cc} N, eg_palette_commands.{h,cc} N, eg_palette_commands_unittest.cc N | ui/command-palette.patch N (chrome_command_ids.h, accelerator_table.cc, browser_command_controller.cc, chrome/browser/ui/BUILD.gn, browser_shortcut_metadata.cc, chrome_dll.rc if Ctrl+K is there) | L1 |
| L22 | tabstrip | p6/tabstrip · ../xenon-wt-6-tabstrip | none in src | ui/tabstrip-look.patch N (layout constants / tab style; files L22 picks, not toolbar_view.*) | none |
| L23 | docs | p6/docs · ../xenon-wt-6-docs | docs/architecture.md Y, docs/design.md Y, docs/webui-pages.md Y, docs/prd.md Y, browser/flags.eg.gn Y | none | step 1 first hour; step 2 at the join |

The join (planner) owns `docs/memory.md`, the series uncommenting, and the final regeneration of new-file hunks.

## Contract (frozen; a change goes through this file and architecture.md first)
### Hosts, routes, resource ids (L1)
- `eg_webui_hosts.h`: `inline constexpr char kNewTabHost[] = "eg-newtab";` URL `chrome://eg-newtab/`. `:hosts` visibility widened to `"//chrome/browser/*"` (L3's search target and L19 need it).
- Registry (L1, EG-PAGES lines): `#include "chrome/browser/eg/webui/newtab/eg_newtab_ui.h"`, `map.AddWebUIConfig(std::make_unique<EgNewTabUIConfig>());`, `content::RegisterWebUIControllerInterfaceBinder<eg::mojom::NewTabPageHandlerFactory, EgNewTabUI>(map);` (namespace `eg::webui`), `:host` dep `"//chrome/browser/eg/webui/newtab"`, paks `"$root_gen_dir/chrome/eg_newtab_resources.pak"` + `"//chrome/browser/eg/webui/newtab/resources:resources"`, shared rail pak `"$root_gen_dir/chrome/eg_shared_rail_resources.pak"` + `"//chrome/browser/eg/webui/shared/rail:resources"`.
- resource_ids.spec: `<(SHARED_INTERMEDIATE_DIR)/chrome/browser/eg/webui/newtab/resources/resources.grd` includes 7665 size 40; `<(SHARED_INTERMEDIATE_DIR)/chrome/browser/eg/webui/shared/rail/resources.grd` includes 7705 size 10 (after account 7645+20).
- `//chrome/browser:core` deps hunk (one hunk, L1) gains: `"//chrome/browser/eg/google_account"`, `"//chrome/browser/eg/search"`, `"//chrome/browser/eg/memory_startup"` (each lane confirms which target compiles its hook file and reports if it is not :core; L1 then moves the line).
- Architecture §5.1 route `newtab` becomes: served from `chrome://eg-newtab` (EG), handler `eg.mojom.NewTabPageHandler`.

### Prefs (L1 registers; defaults exact)
| Key | Type | Default | Scope | Owner of the logic |
|---|---|---|---|---|
| `eg.memory.budget_mb` | int | **750** (was 1024) | Local State | L10 |
| `eg.memory.idle_sleep_min` | int | **5** (was 15) | Local State | L10 |
| `eg.memory.battery_sleep_min` | int | **2** (was 5) | Local State | L10 |
| `eg.memory.awake_cap` | int 2–30 | 6 | Local State | L10, L11, L13 |
| `eg.memory.unfocused_sleep_min` | int 1–60 | 2 | Local State | L10 |
| `eg.import.email_backfill_done` | bool | false | Local State | L8 |
| `eg.ntp.shortcuts` | list of {`title` string ≤ 100, `url` string} | [] (max 12) | Profile | L2 |
| `eg.google_account.enabled` | bool | true | Profile | L7, L17 |
| `eg.shields.daily_blocked` | dict "YYYY-MM-DD" → int | {} (8 days kept) | Profile | L14 |
| `eg.search.google_default_done` | bool | false | Profile | L9 |
C++ names in `eg::pref_names`: `kMemoryAwakeCap`, `kMemoryUnfocusedSleepMin`, `kImportEmailBackfillDone`, `kNtpShortcuts`, `kGoogleAccountEnabled`, `kShieldsDailyBlocked`, `kSearchGoogleDefaultDone`; constants `kMemoryAwakeCapDefault = 6`, `kMemoryAwakeCapMin = 2`, `kMemoryAwakeCapMax = 30`, `kMemoryUnfocusedSleepMinDefault = 2`, `kNtpShortcutsMax = 12`, and the changed `kMemoryBudgetMbDefault = 750`, `kMemoryIdleSleepMinDefault = 5`, `kMemoryBatterySleepMinDefault = 2`.

### EgProfileMeta keys (in Local State `eg.profiles.<eg_profile_id>`; header `chrome/browser/eg/google_account/eg_google_account_meta.h`, target `//chrome/browser/eg/google_account:meta`, deps //base, //components/prefs, //chrome/browser/eg/prefs only)
`kGoogleEmailKey = "google_email"`, `kGoogleNameKey = "google_name"`, `kGooglePhotoUrlKey = "google_photo_url"`, `kGoogleCheckedAtKey = "google_checked_at"` (double, ms since epoch), `kAvatarSourceKey = "avatar_source"` ("google", "user" or absent), `kSigninPromptedKey = "signin_prompted"` (bool).
```
namespace eg::google_account {
struct GoogleAccountMeta { std::string email, name, photo_url, avatar_source; base::Time checked_at; bool signin_prompted = false; };
GoogleAccountMeta ReadGoogleAccountMeta(const PrefService& local_state, std::string_view eg_profile_id);
// Writes email/name only when `email` is not empty; keeps the other keys.
void WriteGoogleIdentity(PrefService& local_state, std::string_view eg_profile_id, std::string_view email, std::string_view name);
}
```
`//chrome/browser/eg/google_account:avatar`: `std::string GetAvatarDataUrl(const base::FilePath& profile_path, int size_px);` (PNG data URL of the profile's current avatar via ProfileAttributesStorage, empty when none; UI thread). `//chrome/browser/eg/google_account`: `class EgGoogleAccountService : public KeyedService` with `static EgGoogleAccountService* Get(Profile*)`, `void RefreshNow()`, observer `OnGoogleAccountChanged()`; `bool HasGoogleSession() const`.

### Mojo (L1 adds to `eg_pages.mojom`, module `eg.mojom`)
```
// ProfileInfo gains:
  string email;            // google_email, or ""
  string avatar_data_url;  // 64 px PNG data URL, or ""
  bool is_open;
  uint32 memory_mb;        // 0 when closed or unknown
// ChromeProfileSource gains:
  string email;
// MemoryPageData gains:
  uint32 awake_cap; uint32 awake_tab_count; uint32 idle_sleep_min; uint32 battery_sleep_min; bool never_sleep_pinned;
// MemoryPageHandler gains:
  SetBudgetMb(uint32 mb) => (bool success);
  SetAwakeCap(uint32 cap) => (bool success);
  SetIdleSleepMin(uint32 minutes) => (bool success);
  SetNeverSleepPinned(bool never) => (bool success);
// ProfilesPageHandler gains:
  OpenProfilePicker();
  CloseProfile(string eg_profile_id);   // closes every window of that profile
// ShieldsPageData gains:
  array<uint32> last_7_days;   // oldest first, today last
  uint32 week_total;
  bool https_only;                 // Chromium pref https_only_mode_enabled
  bool block_third_party_cookies;  // Chromium cookie controls mode
  bool block_scripts;              // default JavaScript content setting = block
// ShieldsPageHandler gains:
  SetHttpsOnly(bool on) => (bool success);
  SetBlockThirdPartyCookies(bool on) => (bool success);
  SetBlockScripts(bool on) => (bool success);
  SetFilterListEnabled(string id, bool enabled) => (bool success);
// ---- chrome://eg-newtab ----
struct NtpTile { string title; string url; };
struct NtpProfile { string eg_profile_id; string name; string email; string color; string avatar_data_url; bool is_open; };
struct NtpEngine { string id; string name; };   // id "google" | "bing" | other keyword
struct NewTabPageData {
  NtpProfile me; array<NtpProfile> open_profiles; uint32 profile_count;
  uint32 memory_total_mb; uint32 memory_budget_mb; bool memory_available;
  array<uint32> shields_last_7_days; uint32 shields_week_total;
  array<NtpTile> shortcuts; array<NtpTile> most_visited;
  string engine_id; array<NtpEngine> engines; bool google_signed_in;
};
interface NewTabPageHandlerFactory { CreateNewTabPageHandler(pending_remote<NewTabPage> page, pending_receiver<NewTabPageHandler> handler); };
interface NewTabPageHandler {
  GetPageData() => (NewTabPageData data);
  AddShortcut(string title, string url) => (bool success);
  UpdateShortcut(string old_url, string title, string url) => (bool success);
  RemoveShortcut(string url) => (bool success);
  MoveShortcut(string url, uint32 new_index) => (bool success);
  RemoveMostVisited(string url);
  UndoRemoveMostVisited(string url);
  SetSearchEngine(string engine_id) => (bool success);
  FocusOmnibox(string text);
  FreeMemoryNow() => (uint32 tabs_slept);
  OpenProfilePicker();
  OpenProfile(string eg_profile_id);
};
interface NewTabPage { OnPageDataChanged(NewTabPageData data); };
```
Rules: one `GetPageData()` on load; events after (W2); page pushes at most every 2 s; URLs checked in C++ (http/https only for shortcuts, `GURL::is_valid()`).

### Shared WebUI (L6)
- Element `<eg-rail current="newtab|profiles|memory|shields|passwords|extensions|settings">`, `<eg-toast>` with `show(message: string)`. Import specifiers `'/eg-shared/rail/eg_rail.js'`, `'/eg-shared/rail/eg_toast.js'`; served by `AddSharedResources()` at `eg-shared/rail/*`.
- A page's resources/BUILD.gn adds `ts_deps += [ "//chrome/browser/eg/webui/shared/rail:build_ts" ]` and `ts_path_mappings = [ "/eg-shared/rail/*|" + rebase_path("$root_gen_dir/chrome/browser/eg/webui/shared/rail/tsc/*", target_gen_dir) ]` (L6 confirms the exact form in the offline harness and sends it to L4, L13, L15, L16, L17 within its first 2 hours).
- Rail items come from `eg_rail_routes.ts` (same ids, urls, labels, icons and order as `src/ui/eg_routes.cc`; `tests/scripts/eg-routes-sync.Tests.ps1` fails on drift).
- NTP files fixed now (L4 lists them in resources/BUILD.gn): `google_bar.{ts,html.ts,css}`, `google_apps.ts`, `profile_menu.{ts,html.ts,css}` (L5); elements `<eg-google-bar>` (properties `me: NtpProfile`, `signedIn: boolean`) and `<eg-profile-menu>`. `grd_prefix = "eg_newtab"`, entry `eg_newtab.html` → `IDR_EG_NEWTAB_EG_NEWTAB_HTML`, map `kEgNewtabResources`.

### Shields (L14)
```
// chrome/browser/eg/shields_ui/eg_shields_blocked_count.h — new target :blocked_count (deps //base, //content/public/browser only; no views)
class BlockedCountObserver : public base::CheckedObserver { public: virtual void OnBlockedCountChanged(content::WebContents* web_contents) = 0; };
void AddBlockedCountObserver(BlockedCountObserver*); void RemoveBlockedCountObserver(BlockedCountObserver*);
void NotifyBlockedCountChanged(content::WebContents* web_contents);   // UI thread; coalesced to at most 4 per second per tab
// chrome/browser/eg/shields/net/eg_shields_blocked_counter.h
void InstallBlockedCountProvider();                 // idempotent; called once from MaybeProxyURLLoaderFactory
std::vector<uint32_t> GetDailyBlocked(const Profile* profile, int days);   // oldest first, today last
uint32_t GetWeekBlocked(const Profile* profile);
// chrome/browser/eg/shields_ui/eg_shields_button.h — new target :button (public_deps :blocked_count and the
// //chrome/browser/ui/views/toolbar:toolbar_button leaf only, as ram_meter:button does; never :toolbar or :impl: cycle)
class EgShieldsButton : public ToolbarButton, public BlockedCountObserver {
 public:
  explicit EgShieldsButton(PressedCallback callback);   // L20 passes a callback that opens page info
  void SetWebContents(content::WebContents* web_contents);   // L20 calls it on every active tab change
};
```

### Commands (L21) and toolbar (L20)
- `#define IDC_EG_COMMAND_PALETTE 40901` (after `IDC_EG_QUICK_PROFILE_SWITCHER 40900`), accelerator Ctrl+K (`ui::VKEY_K, ui::EF_PLATFORM_ACCELERATOR`) replacing `IDC_FOCUS_SEARCH` on Ctrl+K only. `void eg::palette::ShowCommandPalette(Browser* browser);` in `//chrome/browser/eg/palette`.
- `class EgXenonMenuButton : public ToolbarButton` (`//chrome/browser/eg/toolbar:menu`), opens `eg::toolbar::ShowMenuBarBubble(views::View* anchor, Browser* browser)`.
- Memory: `eg::memory::EgMemoryPolicy::FreeMemoryNow()` (exists), theme: Local State `eg.theme.mode`.

### Google endpoints (L7; also in architecture §8 and tests/network/allowlist.json)
`accounts.google.com` (`/ListAccounts`, `/ServiceLogin` opened as a tab once) and `lh3.googleusercontent.com` (profile photo): only for a profile with a Google session cookie and `eg.google_account.enabled` on; at most once a day plus after a sign-in. Network annotation `eg_google_account_list` and `eg_google_account_photo`, cookies included only for ListAccounts; the photo request sends no cookies.

## Series order (build 6 block, written by L1; each after the patch it builds on)
```
# Build 6 (docs/waves/build-6.md). Lines stay commented until the join lands the lane.
search/google-default.patch            # L9  after helium/core/search/engine-defaults.patch
profiles/google-account.patch          # L7
webui/eg-rail.patch                    # L6
webui/eg-newtab-page.patch             # L2
webui/eg-newtab-resources.patch        # L4
webui/eg-newtab-bar.patch              # L5
ui/eg-newtab-url.patch                 # L3  after helium/ui/always-use-better-ntp.patch
memory/gpu-limits.patch                # L11
memory/lazy-restore.patch              # L11
ui/picker-layout.patch                 # L19 after ui/picker-ntp-look.patch
ui/chromium-pages-look.patch           # L18
ui/command-palette.patch               # L21 after profiles/quick-switcher.patch
ui/xenon-toolbar.patch                 # L20 after memory/ram-meter.patch + ui/toolbar-layout.patch
ui/tabstrip-look.patch                 # L22
```
Existing patches that change (src hunks or regenerated): core/eg-prefs, core/eg-unit-tests, profiles/profile-color-titlebar, ui/toolbar-layout, webui/eg-welcome-page, webui/eg-mojom, webui/eg-webui-host, webui/eg-memory-page, webui/eg-shields-page, webui/eg-profiles-page, webui/eg-account-page, webui/settings-eg-section, memory/memory-budget, shields/request-proxy, shields/site-shields-ui, profiles/chrome-multi-import, profiles/startup-set, ui/picker-ntp-look. Their position does not change.

## Per-lane gate (every lane, before it reports done)
1. `powershell -NoProfile -File scripts/run-checks.ps1 -Scope all` and `powershell -NoProfile -File tests/scripts/run-all.ps1`: 0 failures (eg-src-sync proves new-file hunks equal src).
2. `python scratchpad/b5join/applycheck.py <worktree>`: every hunk of every patch the lane touched applies at -F0 on 159 + Helium.
3. WebUI lanes: the offline harness (copy of `scratchpad/wui/h`, setup.sh pointed at the lane's worktree and pages): `tsc` 0 errors, webui-eslint 0, stylelint 0.
4. C++ lanes: read every Chromium 159 API they call in the 159 source (cache `scratchpad/gnaudit/cache`, `scratchpad/b6/`) and list them in the report; `python scratchpad/gnaudit/tools/audit.py <worktree>` and `cycles.py` clean for their targets.
5. Sonnet tester: runs 1–4 plus the lane's unit tests by reading (no local Chromium build), returns counts and file:line. Independent Opus reviewer (fresh context, gets `git diff build/6..p6/<lane>` and the lane's brief only): APPROVE. Max 2 fix rounds; then the lane reports its open items and stops.

## Join plan
1. Order: L1, L23 step 1, L6, L7, L14, then L2–L5, L8–L13, L15–L22 (any order), then L23 step 2.
2. The join merges each `p6/<lane>` into `build/6`, uncomments its series lines, re-runs `sync_all.py` and the settings-eg hunk generator, then applycheck, run-checks, run-all and the lint harness on the whole tree.
3. Shared files at the join: `eg_pages.mojom`, prefs, hosts, registry, paks, resource ids, :core deps and series belong to L1's content; any extra line a lane asked for is added by the join in the same style. `design/global.css` and tokens: unchanged in build 6 unless D14's blur measurement says drop blur (join, CSS only, `gen-tokens.ps1 -Check` after).
4. Join review: one independent Opus reviewer on the whole diff `main..build/6` for cross-lane contract mismatches (names in the contract above), then one fix round.
5. GitHub quick-check: push `build/6`, `gh workflow run quick-check.yml --ref build/6 -f ref=build/6`. Collect EVERY error (C++, gn check, webui lint, grit), fix all in one batch, re-run. Expect 3–5 rounds as in build 5.
6. Full build: `gh workflow run build.yml --ref build/6` (`-k 0` already set by build-stage.yml). Fix every remaining error in one batch, re-run from the failed stage.
7. Owner installs; L12's RAM proof (below); merge into `main` with `[skip ci]`; memory.md line.

## RAM proof (after install, never on the owner's real profiles)
`powershell -NoProfile -File tests/ram/ram-harness.ps1 -Browser eg -Scripted -Scenario five-profiles-60 -Exe "<installed chrome.exe>" -UserDataDir $env:TEMP\xenon-ram-b6 -Runs 3`: makes 5 fresh profiles in that temporary folder, opens 12 tabs per profile from `tests/ram/pages/` served on 127.0.0.1 (about one tab every 3 s), settles 3 minutes, measures the private working set of every Xenon process, median of 3 runs. Pass: ≤ 800 MB target (limit 900). It also writes the GPU, browser and renderer split for performance.md. The folder is deleted after the run.

## Rollback
Each lane is one branch; a failed lane is dropped from the join by leaving its series lines commented and not merging its branch (its src files are unused then; L1's registry line for eg-newtab needs L2+L4 together: if either is dropped, the join also drops the newtab registry, paks and L3, and the NTP stays Chromium's). After release, the previous installer (build 5, sha256 c793fefa…) reinstalls over it; prefs added in build 6 are ignored by build 5.

## Time estimate
Lanes: 3–6 h each in parallel (L2, L7, L10, L20, L21 are the longest), with tester and review about 8–10 h wall clock. Join and join review: 3 h. Quick-check rounds: about 4 × 1 h. Full build on GitHub: about 20 h (3 of 15 stages as build 5). RAM proof and install: 1 h. Total about 2 days.

## Gaps found (checked against prd.md features and the prototype)
| Gap | Where | Proposal |
|---|---|---|
| Prototype shows `xenon://` addresses (card B5-UI-ROUTES) | omnibox display, BrowserURLHandler | Deferred: owner did not ask in build 6; touches omnibox formatting and URL rewrite (risky next to L3's NTP work). Next build |
| Prototype picker "Open all of Business" (open a group) | picker | Deferred for the picker (Chromium's picker has no groups); L16 adds "Open all" per group on eg-profiles |
| Prototype Shields defaults: HTTPS upgrade, block fingerprinting, cross-site cookies, cookie banners, forget me, block scripts | eg-shields | L15: HTTPS-only (Chromium pref), third-party cookies (Chromium cookie controls), block scripts (JavaScript default content setting), cookie banners (the easylist-cookie list switch). Fingerprinting: L15 links Helium's noise setting if it has a pref, else shows "always on". "Forget me when I close a site": deferred (needs per-site clear-on-exit UI) |
| Prototype Shields popover per-site toggles (HTTPS, fingerprinting, cookies, scripts) | page info | Deferred: Chromium's page info already has cookies and JavaScript rows; L14 adds the "Shields settings for every site" link to our row |
| Prototype Passwords "Make a strong password" panel, vault lock | password manager | Deferred: Chromium generates passwords in forms; the lock is Windows Hello on show/copy (DM14). CSS restyle only (D16) |
| Prototype "data saved", "load time saved" | NTP, eg-shields | Not shown (D19, rule 6) |
| F7 "clock" on the new tab | NTP | The greeting line shows the date and, in L4, the time (hh:mm, updates each minute) |
| Prototype tab strip "Search open tabs" button | tab strip | Chromium's tab search button stays (Helium keeps it); the palette also searches tabs |
| Toast | EG pages | L6 `<eg-toast>`; native views have none (not needed) |
| Rail on Chromium pages | settings, passwords, extensions | Not done (D15); their menus restyled by L18 |
| Profile menu (toolbar avatar popover) email + "Passwords" shortcut | profile_menu_view.cc | L19 adds the email under the name; Chromium's menu already has manage profiles, add, guest and the other profiles |
| Settings cards Start-up / Privacy / Look and feel | settings-eg | L17 builds them in settings-eg as links/toggles to existing prefs (picker at start, restore, secure DNS, suggestions, clear on exit link, vertical tabs = Helium layout pref, compact = eg.theme.density, memory meter = eg.toolbar.buttons) |
| Crash reporter branding (chrome_crash_reporter_client_win.cc) | branding.patch | Deferred (carried open item; crash reports are off by default) |
| e2e tests not run (no node_modules) | tests/e2e | Deferred: run after install with the owner (needs the built browser) |
| Netlog allowlist for Google endpoints | tests/network/allowlist.json | L7 (contract above) |

## Self-check (pass 1 and pass 2 done 2 Jan 2027)
| Requirement or prototype element | Lane |
|---|---|
| R1 NTP greeting, date, "You are in <profile>" | L4 |
| R1 big search box, engine picker Google/Bing, Enter hint | L4 (UI), L2 (`SetSearchEngine`) |
| R1 fakebox hands focus and text to the omnibox | L2 (`FocusOmnibox`), L3 (NTP recognised by omnibox code), L4 (calls it) |
| R1 cards Profiles / Memory / Shields this week | L4 (UI), L2 (data), L14 (weekly counts), L10 (memory) |
| R1 "No ads, sponsored tiles or news feed" footer | L4 |
| R1 shortcuts row: add, edit, drag reorder, remove, per profile | L2 (`eg.ntp.shortcuts`), L4 (row + dialog) |
| R1 most visited row with remove (and undo) | L2 (TopSites), L4 |
| R1 Xenon bar: Gmail, Images, apps grid (12 apps), photo ring in profile colour, menu (name, email, switch, passwords, settings, add Google account) | L5 (UI), L2 (data), L7 (photo) |
| R1 ForProfile → chrome://eg-newtab, IsNTPURL, omnibox focus check | L3 |
| R1 incognito and guest NTP unchanged | L3 (ForProfile order), L2 (`IsWebUIEnabled`) |
| R1 favicons kFavicon2, no network | L2 |
| R2 ListAccounts with profile cookies, parse [2][3][4], degrade | L7 |
| R2 photo download =s256-c, set custom avatar (prefs + SetCustomAvatarPicture) | L7 |
| R2 name only if default name (decided D10) | L7 |
| R2 email in profile meta | L7 (`:meta`) |
| R2 setting ON by default in Settings | L1 (pref), L17 (toggle), L7 (reads it) |
| R2 once a day + after sign-in cookie, no polling | L7 |
| R2 fallback: user picks a photo (Helium's avatar picker) | existing Helium UI; L7 marks `avatar_source=user` and never overwrites |
| R2 shown in picker, profile menu, toolbar avatar, NTP bar, eg-profiles | Helium path (picker, menu, toolbar), L19 (email in picker/menu), L5 + L2 (NTP), L16 (eg-profiles) |
| R3 read user_name + gaia_name from Chrome Local State | L8 |
| R3 email under name on picker card and eg-profiles | L19, L16 |
| R3 first open without Google session → sign-in with email pre-filled, once | L7 (`signin_prompted`) |
| R3 backfill for already imported profiles on first start | L8 (`eg.import.email_backfill_done`) |
| R3 cookies cannot be imported: doc note | L23 |
| R4 Google default, Bing second, all regions | L9 |
| R4 existing profiles without explicit choice → Google | L9 (`eg.search.google_default_done`) |
| R4 Helium choice screen / force-eu interaction checked | L9 |
| R5 budget 750, awake cap 6, unfocused 2 min, hidden 5 / battery 2, 30 s min hidden, 10 s checks + on tab switch | L1 (defaults), L10 |
| R5 lazy session restore and bulk background tabs asleep | L11 (restore cap), L10 (sleep after first load over the cap) |
| R5 GPU discardable limit 64 MB | L11 |
| R5 GPU 380–527 MB investigation, effects cost | L12 (measure), L23 (doc) |
| R5 never-sleep list unchanged | L10 |
| R5 harness pages, scenario five-profiles-60 (800/900), gradual load, 3 min settle | L12 |
| R5 Memory page awake cap control (+ budget slider, sleep-after, never-sleep rows) | L13 (UI + handler), L1 (mojom) |
| R6 SetBlockedCountProvider wired once at startup | L14 (`InstallBlockedCountProvider` from MaybeProxyURLLoaderFactory: no Chromium file edit) |
| R6 refresh of the open row / icon on new blocks | L14 (observer; page info row and `EgShieldsButton`) |
| R6 NTP card weekly totals, persisted counter | L14 (`eg.shields.daily_blocked`), L2, L4 |
| R7 side rail on every Xenon page, hidden on websites | L6 (element), L4, L13, L15, L16, L17 (use it) |
| R7 eg-profiles layout | L16 |
| R7 eg-memory layout | L13 |
| R7 eg-shields layout | L15 |
| R7 eg-account + settings-eg layout | L17 |
| R7 password manager + extensions restyle, every control kept (decided CSS, D16) | L18 |
| R8 tab strip look (group pill, tab shape, spacing) | L22 (profile name pill exists: profile-color-titlebar) |
| R8 toolbar shape and spacing, pill address bar | L20 |
| R8 Shields pill with count | L14 (view), L20 (placement) |
| R8 commands button + Ctrl+K palette (pages, profiles, tabs, actions) | L21 (palette), L20 (button) |
| R8 Xenon menu button + horizontal menu bar | L20 |
| R8 RAM meter, profile avatar pill | exists (ram-meter, Helium avatar); L20 keeps spacing |
| R8 picker "Who's using Xenon?", cards with photo, email, status, search, add profile, guest, show at startup | L19 |
| R8 ambient light behind picker and NTP | L19 (picker CSS), L4 (NTP CSS) |
| R8 no native blur; WebUI glass cost checked | D14, L12 |
| R9 flags.eg.gn decision | L23 (D20) |
| R9 installer admin/SmartScreen doc | L23 (D21) |
| R9 docs: architecture, design, webui-pages, performance, prd status | L23, L12 (performance.md) |
| Prototype popovers: profile | Chromium profile menu + L19 email |
| Prototype popovers: Shields | existing page info row + L14 link |
| Prototype popovers: extensions | Chromium's extensions menu (colours from build 5) |
| Prototype popovers: palette | L21 |
| Prototype toast | L6 |
| Prototype extensions page (Web Store button, toggle, pin, remove) | L18 (Chromium page restyle keeps all) |
| Prototype settings (theme seg, search engine seg, import from Chrome, about) | L17 |
| Prototype website view: rail hidden | D15 (rail is page content) |
| Owner question: 0.6 GB single profile | L12 numbers, L23 performance.md |

Pass 2 found and fixed: (1) L4 and L5 sharing the newtab resources patch → separate patches; (2) the rail new files in L1's patch → own patch `webui/eg-rail.patch`; (3) palette shortcut clashes (D17); (4) the newtab registry lines depend on two lanes → rollback note; (5) L3 needs `:hosts` visibility → widened in the contract; (6) `avatar_source=user` detection so the Google photo never overwrites a user photo.
