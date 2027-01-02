# Xenon · How to add a chrome://eg-* page (build 5, B5-D5)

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

## The four one-line additions (marked `EG-PAGES` in the files)
1. `browser/eg/src/webui/eg_webui_configs.cc`: the `#include`, one `AddWebUIConfig` line and one `RegisterWebUIControllerInterfaceBinder` line.
2. `browser/eg/src/webui/BUILD.gn` (`:host` deps): `"//chrome/browser/eg/webui/<page>"`.
3. `browser/eg/src/webui/eg_webui_paks.gni`: the pak path and the `:resources` dep.
4. Mojo interfaces go in `browser/eg/src/webui/eg_pages.mojom`.

These host files ship in `eg-webui-host.patch` / `eg-mojom.patch`; after editing one, regenerate its new-file hunk so `eg-src-sync` passes. The planner joins the `EG-PAGES` lines of all page lanes when it builds `build/5`.

## Already reserved (no Chromium edit needed)
- Hosts in `eg_webui_hosts.h`: `eg-profiles`, `eg-memory`, `eg-shields`, `eg-welcome`, `eg-account`.
- `tools/gritsettings/resource_ids.spec` entries for `chrome/browser/eg/webui/{profiles,welcome,memory,shields,account}/resources/resources.grd` (20 ids each) and the shared grd. Use exactly that folder layout.
- Lit visibility: `//third_party/lit/v3_0:build_ts` lists `//chrome/browser/eg/webui/*` (`webui/eg-webui-visibility.patch`, the one patch that widens a Chromium target's visibility for EG), so a new page's `ts_deps` needs no Chromium edit.
- `browser/eg/src/webui/shared/{tokens,global}.css` are copies of `design/`; `tests/scripts/webui-shared-css.Tests.ps1` fails when they drift.
