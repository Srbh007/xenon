# P0-4 · Native ad blocker (adblock-rust): how Brave does it, and our route

Read-only research, 30 Dec 2026. Sources: brave-core `master`, brave/adblock-rust `v0.14.0`, and Chromium's `docs/rust/*` (read through the GitHub mirror `chromium/chromium`).

## 1. Findings

**1.1 Where the engine lives.**
- adblock-rust **0.14.0** is the current tag (`brave/adblock-rust/Cargo.toml`, `version = "0.14.0"`, MPL-2.0).
- Brave wraps it in a small cxx crate, `adblock-cxx`, at `components/brave_shields/core/common/adblock/rs/`:
  - `Cargo.toml:1-19`: `adblock = 0.14.0`, features `full-regex-handling`, `debug-info`, `css-validation`
  - `rs/src/{lib,engine,filter_set,resource_storage,result,convert}.rs`
  - built with Chromium's `rust_static_library` plus `cxx_bindings = ["src/lib.rs"]` (`rs/BUILD.gn:6-32`); desktop builds use the `single_thread_optimizations` feature (lines 34-38).
- The C++ class `AdBlockEngine` (`core/browser/ad_block_engine.h:38-121`) holds `rust::Box<adblock::Engine>` (line 103). It exposes:
  - `ShouldStartRequest`, `GetCspDirectives`, `GetReplaceRules`
  - `UrlCosmeticResources`, `HiddenClassIdSelectors`
  - `Load(dat | FilterSet)` and `Serialize`
  - `UseResources(BraveCoreResourceStorage)`.

**1.2 The network hook.**
- Brave does **not** put the engine in the network service. It sits in the **browser process**, behind a proxy on the URLLoaderFactory:
  - `browser/net/brave_proxying_url_loader_factory.cc` (installed through `ContentBrowserClient::WillCreateURLLoaderFactory`, the same seam Chromium's webRequest uses)
  - this calls `brave_request_handler_impl.cc`, then the helper `OnBeforeURLRequest_AdBlockTPPreWork` (`brave_ad_block_tp_network_delegate_helper.cc:459`)
  - the helper looks up the engine and calls `engine_wrapper->ShouldStartRequest(...)` (lines 232, 352, 450)
  - matching runs on the service's own `SequencedTaskRunner` (`ad_block_service.h:98,142,244`), not on the UI thread.
- Separate helpers add CSP injection (`brave_ad_block_csp_network_delegate_helper.cc`) and `$replace` (`ad_block_engine.h:58-64`).
- **Our architecture §3 says "adblock-rust in the network service". It should say "browser process, URLLoaderFactory proxy", as Brave does.** In the network service it would have no access to the profile's Shields settings, and it would need its own update path. This is a doc-first change.

**1.3 Cosmetic filtering and YouTube.**
- `components/cosmetic_filters/`:
  - Renderer: `cosmetic_filters_js_render_frame_observer` + `cosmetic_filters_js_handler`.
  - At document start, the renderer asks the browser over mojo (`browser/cosmetic_filters_resources.h:23-51`, a self-owned receiver) for `UrlCosmeticResources(url)`: hide selectors, procedural filters and **scriptlets**. It asks `HiddenClassIdSelectors` for generic class and id rules as the DOM grows.
  - Scriptlets are injected into the page's main world before page scripts run.
- YouTube ads are blocked mostly by uBO scriptlets (`json-prune`, `set-constant`, `trusted-replace-*` and others) from the "uBlock filters" list, not by network rules. adblock-rust runs them from a resource bundle: `brave/adblock-resources` (MPL-2.0 repo; its scriptlets come from uBO's GPL-3.0 `scriptlets.js`).
- YouTube breaks often, so the lists and resources must update daily (our `FilterList` with sha256, §4.1).

**1.4 One engine for all profiles? Yes.**
- `AdBlockService` is a browser-wide singleton: `g_brave_browser_process->ad_block_service()` (`browser/brave_browser_process.h:99`), built with **Local State** (`ad_block_service.h:139,235`), not profile prefs.
- Per-profile and per-site Shields settings are checked in the request handler, before the engine is asked.
- This matches D5: one engine, plus a shared resource store (Brave reports about 2 MB extra saved on desktop by sharing resources between engine instances).

**1.5 Licences.**

| Component | Licence | Notes |
|---|---|---|
| adblock-rust | MPL-2.0 (`gh api …/license`) | |
| brave-core | MPL-2.0 | |
| adblock-resources | MPL-2.0 | it carries uBO scriptlets, which are GPL-3.0 |
| Helium and our build | GPL-3.0 (D10) | |

- MPL-2.0 §3.3 lets MPL code be combined into a GPL-3.0 "Larger Work", as long as the files do not carry the "Incompatible With Secondary Licenses" notice. None of these files carry it.
- MPL is file-level copyleft: copied Brave files keep their MPL header, and changes to those files stay MPL.
- **Compatible.** Add both to `about:credits` and the LICENSE notices.

**1.6 Memory.**
- Brave reports a **75% cut, about 45 MB saved**, with adblock-rust's FlatBuffers storage (brave.com/privacy-updates/36-adblock-memory-reduction, shipped in Brave 1.85/1.86), for about 100k default filters. That implies roughly **15 MB** for the default set, down from about 60 MB (derived; the post gives no absolute numbers).
- EasyList + EasyPrivacy + uBO filters / privacy / badware / unbreak is about 120–150k rules. **Estimate: 15–30 MB, plus 2–5 MB** of resources and the cosmetic cache, once per browser.
- D5's "30–50 MB" stays a safe upper bound. Measure in Phase 3, after the per-profile uBlock (about 50–80 MB each) is removed.

**1.7 Chromium's Rust support** (`docs/rust/README.md`, `cxx.md`, `ffi.md`).
- `cxx` is "the current recommendation for C++/Rust" (`cxx.md:3`). Crubit is planned for later.
- Third-party crates go in `//third_party/rust` through `gnrt` (`README.md:114`, `third_party/rust/README-importing-new-crates.md`). First-party crates live outside it and depend on it (`README.md:128-129`).
- `rust_static_library` + `cxx_bindings` is the standard target (`README.md:91`).

## 2. Lift brave_shields, or write a thin binding?

- **Lifting all of `components/brave_shields`: not feasible.** `core/browser/BUILD.gn:66-77` pulls in brave_component_updater, p3a/p3a_utils, brave content_settings, https_upgrade_exceptions, query_filter and webcompat. The content and browser layers also need ephemeral storage, Brave's ContentBrowserClient and brave_browser_process. It is about 80 files plus a large set of indirect dependencies.
- **Thin binding: feasible and small.** Copy:
  - the **6-file `adblock-cxx` crate** (MPL, unchanged)
  - **`AdBlockEngine` + `AdBlockEngineWrapper`** (≈ 4 files)
  - the **cosmetic_filters renderer and browser files** (≈ 6 files), with Brave dependencies replaced by our `eg.shields` prefs.
- Then write our own service, list updater and URLLoaderFactory proxy.

## 3. Recommendation: thin binding, about 10 cards

| # | Card | Files (new unless noted) |
|---|---|---|
| A1 | Vendor `adblock 0.14` + its dependencies with gnrt; check licences | `third_party/rust/chromium_crates_io/Cargo.toml` (existing), `third_party/rust/adblock/v0_14/` |
| A2 | Copy the `adblock-cxx` crate, with MPL headers kept | `components/eg_shields/core/adblock/rs/*` |
| A3 | `EgAdblockEngine` (from `ad_block_engine.*`), on its own task runner | `components/eg_shields/core/eg_adblock_engine.{h,cc}` |
| A4 | `EgAdblockService`: browser-wide; Local State `eg.filters.lists`; loads and serialises (cached .dat) | `chrome/browser/eg/shields/eg_adblock_service.*`, `browser_process_impl.cc` (existing) |
| A5 | List updater: eg-services HTTPS, sha256 checked, keeps the old list on a bad hash, daily | `chrome/browser/eg/shields/eg_filter_list_updater.*` |
| A6 | URLLoaderFactory proxy + request handler (block, redirect, CSP) | `chrome/browser/eg/shields/eg_proxying_url_loader_factory.*`, `chrome_content_browser_client.cc` (existing) |
| A7 | Per-site Shields mode (standard/strict/off) check before the engine | `eg_shields_settings.*` (profile prefs `eg.shields.sites`) |
| A8 | Cosmetic filters: mojo + renderer observer + scriptlet injection | `components/eg_cosmetic_filters/{browser,renderer,common}/*` |
| A9 | Resources bundle (scriptlets, redirects) through the updater | reuses A5 + resource storage |
| A10 | Tests: unit tests (match), browser tests (EasyList fixture, YouTube scriptlet fixture), a RAM test with 15 profiles | `chrome/browser/eg/shields/*_browsertest.cc` |

These cards become patches as `shields/native-adblock.patch` split by concern: `-rust-deps`, `-engine`, `-network-hook`, `-cosmetic` (R3).

## 4. Open risks
1. **YouTube breakage happens weekly.** We depend on fresh uBO scriptlets and lists, so the updater (A5) has to be reliable. If it is late, YouTube ads come back.
2. **A proxy on every request** adds a small IPC hop and a lookup. Brave ships this at scale, but `about:tracing` must check that page-load time does not regress.
3. **Some uBO syntax is still unsupported** in adblock-rust (`$replace`, as noted at `ad_block_engine.h:85-86`, and some procedural operators), so a few uBO rules are skipped.
4. **gnrt vendoring adds about 15 crates** (regex, flatbuffers, idna, …). Some may clash with versions Chromium already has. Check in A1.
5. **Helium patch interaction.** Removing the `ublock-*` patches (architecture §3) must not leave orphan prefs, and `helium/core/ublock-dns-uncloaking.patch` loses CNAME uncloaking. adblock-rust can do CNAME checks only if we pass it resolved aliases, so that is a later card.
6. **MPL compliance.** Keep the headers in copied files and list them in `about:credits`.
