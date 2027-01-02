# Xenon · How to add a chrome://eg-* page (build 5, B5-D5; build 6 adds eg-newtab and the shared rail)

The WebUI host (`webui/eg-webui-host.patch`) is the only EG patch that edits Chromium's WebUI lists. A page lane never edits a Chromium file for its page: it copies the `profiles` page and adds one line in four places.

## Copy the pattern
Source lives in `browser/eg/src/webui/<page>/` and ships to `chrome/browser/eg/webui/<page>/` as new-file hunks in the page's own patch (`browser/eg/patches/webui/eg-<page>-page.patch`). Copy `browser/eg/src/webui/profiles/`:

| File | What to change |
|---|---|
| `<page>/BUILD.gn` | target name `<page>`, sources, the `resources` dep |
| `<page>/eg_<page>_ui.{h,cc}` | class `Eg<Page>UI` + `Eg<Page>UIConfig`; host from `eg_webui_hosts.h`; `IDR_EG_<PAGE>_EG_<PAGE>_HTML`, `kEg<Page>Resources` |
| `<page>/eg_<page>_page_handler.{h,cc}` | your `eg.mojom.<Page>Handler` (architecture §5.1) |
| `<page>/resources/BUILD.gn` | `grd_prefix = "eg_<page>"`, file lists |
| `<page>/resources/*.ts, .html, .css` | the Lit page; `browser_proxy.ts` makes the one Mojo connection |

Copy these forms exactly:
- Inside `namespace eg::webui` call `::webui::SetupWebUIDataSource(...)` (a bare `webui::` names `eg::webui` and does not compile).
- The config overrides `IsWebUIEnabled()` and returns false for off-the-record and guest profiles (a temporary profile is a real profile: allowed).
- TypeScript imports Lit as `'//resources/lit/v3_0/lit.rollup.js'` in every file, as Chromium 159 pages do.

Rules: the page `.html` links `eg-shared/tokens.css` and `eg-shared/global.css` (served by `AddSharedResources()`); component CSS uses `var(--eg-*)` only (W1); one `Get*()` call on load, events after (W2).

## Add the page shell and rail (build 6, B6-D15)
A page that shows the rail wraps its content in `<eg-page-shell current="<route id>">` (ids `newtab`, `profiles`, `memory`, `shields`, `passwords`, `extensions`, `settings`). Import it as `'/eg-shared/rail/eg_page_shell.js'` (also `eg_rail.js`, `eg_toast.js`; `<eg-toast>` has `show(message, actionLabel?)` → `Promise<boolean>`). In the page's `resources/BUILD.gn`:
```
ts_deps += [ "//chrome/browser/eg/webui/shared/rail:build_ts" ]
ts_path_mappings = [ "/eg-shared/rail/*|" + rebase_path("$root_gen_dir/chrome/browser/eg/webui/shared/rail/tsc/*", target_gen_dir) ]
```
(form confirmed by L6 against 159 side_panel/bookmarks and its offline harness.) The files are served by `AddSharedResources()` at `eg-shared/rail/*` from the pak `eg_shared_rail_resources.pak` (resource ids 7705, size 20). The rail's items come from `eg_rail_routes.ts`, which must equal `src/ui/eg_routes.cc` (`tests/scripts/eg-routes-sync.Tests.ps1`). eg-welcome does not use the shell.

## The new tab page (build 6, B6-D6 to D9)
- Host `eg-newtab` (`kNewTabHost`), URL `chrome://eg-newtab/`; `chrome://newtab` resolves to it for regular profiles (`ui/eg-newtab-url.patch`); incognito and guest keep Chromium's NTP, and the config's `IsWebUIEnabled()` refuses them.
- Handler `eg.mojom.NewTabPageHandler` (factory `NewTabPageHandlerFactory`, page `NewTabPage`): `GetPageData()` once on load, `OnPageDataChanged` after (at most every 2 s).
- Source `browser/eg/src/webui/newtab/` (C++, `webui/eg-newtab-page.patch`), `newtab/resources/` (page, `webui/eg-newtab-resources.patch`) and the Xenon-built bar files `google_bar.*`, `google_apps.ts`, `profile_menu.*` (`webui/eg-newtab-bar.patch`). `grd_prefix = "eg_newtab"`, entry `eg_newtab.html` → `IDR_EG_NEWTAB_EG_NEWTAB_HTML`, map `kEgNewtabResources`, pak `eg_newtab_resources.pak`, resource ids 7665 (size 40).
- Favicons only through `chrome://favicon2/?pageUrl=<url>&allowGoogleServerFallback=0` (no network).

## The four one-line additions (marked `EG-PAGES` in the files)
1. `browser/eg/src/webui/eg_webui_configs.cc`: the `#include`, one `AddWebUIConfig` line and one `RegisterWebUIControllerInterfaceBinder` line.
2. `browser/eg/src/webui/BUILD.gn` (`:host` deps): `"//chrome/browser/eg/webui/<page>"`.
3. `browser/eg/src/webui/eg_webui_paks.gni`: the pak path and the `:resources` dep.
4. Mojo interfaces go in `browser/eg/src/webui/eg_pages.mojom`.

These host files ship in `eg-webui-host.patch` / `eg-mojom.patch`; after editing one, regenerate its new-file hunk so `eg-src-sync` passes. The planner joins the `EG-PAGES` lines of all page lanes when it builds `build/5`.

## Already reserved (no Chromium edit needed)
- Hosts in `eg_webui_hosts.h`: `eg-profiles`, `eg-memory`, `eg-shields`, `eg-welcome`, `eg-account`, and from build 6 `eg-newtab` (`:hosts` visibility `//chrome/browser/*`).
- `tools/gritsettings/resource_ids.spec` entries for `chrome/browser/eg/webui/{profiles,welcome,memory,shields,account}/resources/resources.grd` (20 ids each), the shared grd, and from build 6 `newtab/resources/resources.grd` (7665, 40 ids) and `shared/rail/resources.grd` (7705, 20 ids). Use exactly that folder layout.
- Lit visibility: `//third_party/lit/v3_0:build_ts` lists `//chrome/browser/eg/webui/*` (`webui/eg-webui-visibility.patch`, the one patch that widens a Chromium target's visibility for EG), so a new page's `ts_deps` needs no Chromium edit.
- `browser/eg/src/webui/shared/{tokens,global}.css` are copies of `design/`; `tests/scripts/webui-shared-css.Tests.ps1` fails when they drift.
