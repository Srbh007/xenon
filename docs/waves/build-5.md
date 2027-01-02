# Build 5: all remaining code in 20 lanes, then one full build

Status: DONE 2 Jan 2027, build 5 green (run 53172487983), merged into main · written 1 Jan 2027 · owner: "use 15-20 lanes and no lanes must rest complete asap", "ok github method" (final build on free GitHub) · base = branch `build/4` (build 4 run 53027311529 compiling)

## Decisions
- B5-D1: Write and audit all remaining code first; gate each lane with quick-check, tester and reviewer; then ONE full build on GitHub (docs/memory.md, 1 Jan).
- B5-D2: 20 lanes start at once. Every lane branches from `build/4` as `p5/<lane>` in worktree `../xenon-wt-<lane>`. quick-check runs on `p5/**`.
- B5-D3: `browser/eg/series`: each lane appends ONE commented block at the end. The planner joins the blocks in lane order when it builds `build/5`.
- B5-D4: `browser/eg/src/prefs/eg_prefs.{h,cc}` and `core/eg-prefs.patch` belong to lane 1 only. Lane 1 registers every architecture §6.1 pref not yet registered and pushes `p5/prefs` within about 1 hour. Other lanes use the §6.1 keys and merge `origin/p5/prefs` before their quick-check.
- B5-D5: The WebUI host (one registry `browser/eg/src/webui/eg_webui_configs.{h,cc}` plus the one hunk in Chromium's WebUI config list) belongs to lane 2, pushed first as `p5/webui-host`. Page lanes (3, 14, 16) merge it and add their config in their own files; the planner joins the registry lines.
- B5-D6: Two lanes never edit the same Chromium file. The table below names the Chromium area each lane owns. If a lane needs a file in another lane's area, it puts its hook in a different file, or stops and reports.
- B5-D8 (1 Jan, owner): finish ALL code, check and audit it locally first; no GitHub until then. When the code goes to GitHub, fix errors in batches, never one at a time: (1) quick-check on `build/5` first (about 40 min), which compiles every file we wrote or patched and lists every error; fix them all together; (2) the full build runs with keep-going (ninja/siso `-k 0`, set from our workflow without editing vendored windows/), so one run reports every remaining compile error; fix them all in one round.
- B5-D7: A lane never waits. If blocked on another lane, it codes against the contract (architecture §4–§6) and merges that lane's branch when it lands.

## Lanes
| # | Branch | Cards | Chromium area it owns |
|---|---|---|---|
| 1 | p5/prefs | §6.1 prefs (P3-15 rest, P5-10, P2-16 prefs), then P3-18 harness scripted mode | chrome/browser/prefs/ |
| 2 | p5/webui-host → p5/profiles-page | WebUI host (B5-D5), then P2-14 eg-profiles | chrome/browser/ui/webui/ config list; eg-profiles resources |
| 3 | p5/welcome | P2-15 eg-welcome + onboarding removal (series-remove) | onboarding / first-run |
| 4 | p5/settings-eg | P2-16 Settings → EG and Appearance | chrome/browser/resources/settings/, settings UI handlers |
| 5 | p5/switcher | P2-17 quick profile switcher Ctrl+Shift+M | accelerators, profile switcher dialog |
| 6 | p5/import | P2-12 import every Chrome profile | chrome/browser/importer/, importer utility |
| 7 | p5/pw-extras | P2-07 re-auth defaults, P5-04 HIBP leak check | components/password_manager/ |
| 8 | p5/shields-net | P3-06 URLLoaderFactory proxy, P3-07 per-site mode | chrome_content_browser_client.cc, net request path |
| 9 | p5/shields-cosmetic | P3-08 cosmetic filters + scriptlets, P3-10 engine tests | renderer injection, tab helpers |
| 10 | p5/ublock-out | P3-09 uBlock removal + rebased dependents (switched on in build/5 only once lane 8 is green) | helium uBlock patches, component setup |
| 11 | p5/memory | P3-11 budget, P3-12 hover-wake, P3-13 battery, P3-14 cache cap | resource_coordinator/, tab lifecycle, disk cache size |
| 12 | p5/toolbar | P3-16 RAM meter + faded sleeping icons, P5-09 toolbar layout | toolbar_view.cc, tab strip icon |
| 13 | p5/omnibox | P5-01 Shields button in the address bar, P5-02 clean links, P5-03 cookie-banner lists | location bar, omnibox copy, resources/filters/ |
| 14 | p5/mem-pages | P3-17 eg-memory and eg-shields pages | their webui resources only |
| 15 | p5/sync-core | P4-11 EgAccountService, P4-12 provider host, P4-13 passwords type | components/sync/, chrome/browser/sync/ |
| 16 | p5/account | P4-14 eg-account page, P4-15 .egbak backup | eg-account resources; backup file code |
| 17 | p5/profile-safety | P5-05 profile lock (Windows Hello), P5-06 temporary profile | profile manager lock, temp-profile cleanup |
| 18 | p5/tabs | P5-07 vertical tabs switch, P5-08 full-page screenshot | tab strip mode pref, capture |
| 19 | p5/new-ui | Build 5 UI from the approved prototype: design/tokens.json + tokens.css (light, dark, system), architecture §5.1 routes, profile picker and new tab restyle, menu bar | design/, profile picker resources, NTP resources, ui/theme-tokens.patch |
| 20 | p5/tests | P2-18, P2-19, P3-19, P4-16 e2e and audit wiring (run after the build) | tests/, scripts/audit.ps1 |

## Gate per lane
1. `powershell -NoProfile -File scripts/run-checks.ps1 -Scope all` and `tests/scripts/run-all.ps1` pass.
2. quick-check green on the lane branch (compiles our code and the Chromium files the lane's patches edit).
3. Sonnet tester, then an independent Opus reviewer: APPROVE. Max 2 fix rounds, then report.

## Integration
`build/5` = `build/4` + lanes in the order 1, 2, then 3–20. Series blocks joined in the same order, then the prefs and WebUI registry lines. quick-check on `build/5`, then the one full build (`gh workflow run build.yml --ref build/5`), then merge into main.

## Not in this build (blocked on the owner)
P4-10 sync server deploy and P6 Vaultwarden need the VPS (Q8) and the domain (Q3). The sync code is built; the account page says sync is not set up until the server exists.
