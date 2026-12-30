# P3-01S · How adblock-rust 0.14 gets into the Chromium 159 Rust build

Spike, 30 Dec 2026, branch `p3/adblock`. No Rust on this PC; the tree was resolved from the crates.io sparse index
(`https://index.crates.io/`) with a small resolver (normal deps, all targets, features as Brave sets them), and all
82 `.crate` files were downloaded from `https://static.crates.io/crates/<n>/<n>-<v>.crate`, sha256-checked against
the index `cksum` (79 run-time crates checked, all match; the 3 build-only ones only measured) and measured unpacked. Chromium's side comes from patch-context run
52732849643 (Cargo.toml, Cargo.lock, gnrt_config.toml of the prepared 159.0.8154.112 tree), cross-checked with the
`chromium/chromium` mirror at tag `159.0.8154.112` (Cargo.lock byte-identical: Helium does not touch it).
Note: `upload-artifact@v4` drops dot-folders, so `chromium_crates_io/.cargo/*` came from the mirror only.

## 1. What we need
- Root set = Brave's `adblock-cxx` (`brave-core/components/brave_shields/core/common/adblock/rs/Cargo.toml`):
  `adblock = 0.14.0` with `default-features = false`, features `full-regex-handling`, `debug-info`, `css-validation`,
  plus `single-thread` on desktop (`single_thread_optimizations`); `cxx 1.0`, `serde_json 1.0`, `thiserror 1.0`.
  0.14.0 is the newest adblock (crates.io API, `MPL-2.0`). Default `embedded-domain-resolver` (the `addr` crate) stays
  off, as in Brave: the C++ side gives the domain resolver.
- adblock 0.14.0 direct deps (index): arrayvec ^0.7, base64 ^0.23, bitflags ^2.13.2, flatbuffers ^25.12.19, idna ^1.0.3,
  itertools ^0.14, memchr ^2.8.3, percent-encoding ^2.1, regex ^1.13.1, rustc-hash ^2.1, seahash ^4.1.0,
  serde ^1.0.229, serde_json ^1.0.154, thiserror ^1.0; optional cssparser ^0.35, selectors ^0.32, precomputed-hash ^0.1.
- Closure: **79 crates** at run time (incl. proc-macros) **+ 3 build-script-only** (selectors' `build.rs` needs
  `phf_codegen`; flatbuffers' `build.rs` needs `rustc_version` → `semver`) = **82**.
- Cross-check: Brave's own `third_party/rust/chromium_crates_io/Cargo.lock` closure of `adblock-cxx` has the same
  set (94 entries; the extra are cxx-build/clap tools, rand's chacha/getrandom and windows-sys, which gnrt stubs).

## 2. Against Chromium 159
**52 of 82 are already vendored** with a semver-compatible version, and every requirement of adblock is met by the
locked version (e.g. bitflags 2.13.2, memchr 2.8.3, regex 1.13.1, serde 1.0.229, serde_json 1.0.154, base64 0.23.1,
itertools 0.14.0, aho-corasick 1.1.5, hashbrown 0.17.1, indexmap 2.14.2, smallvec 1.16.4, syn 2.0.119/3.0.9,
cxx + cxxbridge-macro 1.0.205, the whole icu4x 2.4 family, zerovec/yoke/zerofrom, zmij, foldhash, log, either).
Cargo keeps these locked versions when one crate is added (no bumps of Chromium crates).
Helium adds no Rust crates (`grep -rln chromium_crates_io browser/helium/patches` → none; `drm-consent.patch:640`
only adds a `+third_party/rust/cxx` DEPS line). Helium's `pruning.list` removes binary test files from 39 vendor paths.

**30 new crates** (KB = unpacked .crate contents):

| Crate | Version | Chromium has | Licence | KB |
|---|---|---|---|---|
| adblock | 0.14.0 | no | MPL-2.0 | 670 |
| selectors | 0.32.0 | no | MPL-2.0 | 320 |
| cssparser / cssparser-macros | 0.35.0 / 0.6.1 | no | MPL-2.0 | 237 / 24 |
| dtoa-short / dtoa | 0.3.5 / 1.0.11 | no | MPL-2.0 / MIT OR Apache-2.0 | 24 / 70 |
| servo_arc | 0.4.3 | no | MIT OR Apache-2.0 | 59 |
| derive_more / derive_more-impl | 2.1.1 | no | MIT | 777 / 530 |
| flatbuffers | 25.12.19 | no | Apache-2.0 | 110 |
| idna / idna_adapter | 1.1.0 / 1.2.2 | no (icu4x deps it uses: yes) | MIT OR Apache-2.0 | 943 / 34 |
| percent-encoding | 2.3.2 | no | MIT OR Apache-2.0 | 35 |
| utf_types | 1.0.0 | no | Apache-2.0 OR MIT | 95 |
| arrayvec | 0.7.9 | no | MIT OR Apache-2.0 | 136 |
| rustc-hash | 2.1.5 | no | Apache-2.0 OR MIT | 47 |
| seahash | 4.1.0 | no | MIT | 66 |
| thiserror / thiserror-impl | 1.0.69 | 2.0.21 only (major differs) | MIT OR Apache-2.0 | 90 / 80 |
| phf / phf_shared / phf_macros / phf_generator | 0.11.3 | no | MIT | 85 / 46 / 58 / 48 |
| rand / rand_core | 0.8.8 / 0.6.4 | rand_core 0.10.1 only | MIT OR Apache-2.0 | 327 / 77 |
| new_debug_unreachable | 1.0.6 | no | MIT | 5 |
| precomputed-hash | 0.1.1 | no | MIT | 3 |
| phf_codegen (build) | 0.11.3 | no | MIT | 46 |
| rustc_version / semver (build) | 0.4.1 / 1.0.28 | no | MIT OR Apache-2.0 | 44 / 131 |

Totals for the 30: **5.33 MB, 778 files, ~143k lines**; 3.59 MB / 473 files without `tests/`, `benches/`,
`examples/` (largest single file: `idna-1.1.0/tests/IdnaTestV2.txt`, 776 KB). One binary file:
`seahash-4.1.0/logo.png`. Licences are all MIT/Apache/Zlib-style except 5 MPL-2.0 (file-level copyleft, as
adblock-cxx itself; keep headers). Build scripts needing gnrt config: selectors (`build_script_outputs =
["ascii_case_insensitive_html_attributes.rs"]`), flatbuffers (rustc_version probe), thiserror 1 (nightly probe).
Brave's `gnrt_config.toml` already has working entries for all of them (`[crate.selectors]`, `[crate.flatbuffers]`
with `allow_unstable_features = ["trusted_len"]`, `[crate.thiserror-impl]` with an epoch-suffixed `output_name`).

## 3. How Chromium's own tooling behaves (`chromium/chromium@159.0.8154.112`)
- `third_party/rust/README-importing-new-crates.md:51-72`: add to `chromium_crates_io/Cargo.toml`, then
  `tools/crates/run_gnrt.py vendor` (downloads, applies `chromium_crates_io/patches/`), then `run_gnrt.py gen`
  (writes `third_party/rust/<crate>/<epoch>/BUILD.gn` + `README.chromium`), then `git add -f .../vendor`.
- `tools/crates/gnrt/vendor.rs:404-475`: each crate is fetched from `crates.io/api/v1/crates/<n>/<v>/download`
  with **no checksum check**; `remove_checksums_from_lock` (line 89) strips checksums from Cargo.lock and every
  crate gets an empty `.cargo-checksum.json`. Crates needed only for other targets become placeholders
  (`removed_Cargo.toml.hbs`). `remove_vendored_files` (config) can drop tests.
- `chromium_crates_io/.cargo/config.toml` sets `global-min-publish-age = "14 days"`; `offline-config.toml` points
  crates-io at `vendor/`, so `gnrt gen` and every GN build work fully offline once `vendor/` is filled.
- `tools/crates/run_gnrt.py:23-36`: gnrt is built with `cargo --locked run` from `third_party/rust-toolchain`
  (the tarball has `third_party/rust-toolchain/bin/cargo.exe`, 34 MB, rustc 1.101.0 per `VERSION`: patch-context run 52733730300); gnrt's own deps come from crates.io at that moment.
- Brave runs a second, parallel tree (`//brave/third_party/rust/chromium_crates_io`, gnrt repointed by
  `patches/tools-crates-gnrt-lib-paths.rs.patch`) and commits `vendor/` into brave-core git. We have no tree
  of our own, only patches, so that exact route is not open to us.

## 4. Route (a): crate sources as `--- /dev/null` hunks
- One `shields/rust-crates-vendor.patch`: ~5.6 MB (5.33 MB + `+` prefixes and headers), or ~3.8 MB with tests,
  benches and examples dropped; logo.png must be dropped (GNU patch, used by `scripts/source.py`, cannot add
  binaries). Plus ~4k lines of gnrt output (BUILD.gn, README.chromium, Cargo.toml/lock, gnrt_config.toml).
- Git/GitHub: far under the 50 MB warning / 100 MB refusal per file. Repo grows ~1.5 MB compressed per adblock bump.
- Review: ~90-143k lines nobody can read; a reviewer cannot tell the hunks equal crates.io without re-downloading.
- Pros: fully offline, nothing fetched at build time, `patch-context` shows the crates for free.
- Cons: huge noisy diffs, every version bump rewrites MBs, patch apply time grows, hand-edited sources possible.

## 5. Route (b): pinned fetch at prepare time + gnrt output as a patch
- `browser/eg/rust/crates.lock`: 30 lines `name version sha256` (sha256 = crates.io index `cksum`).
- `scripts/vendor-eg-crates.ps1 -Src <src>`: for each line download the `.crate` from static.crates.io, check
  sha256 (fail hard on mismatch), unpack to `third_party/rust/chromium_crates_io/vendor/<name>-v<epoch>/`
  (gnrt's dir naming, e.g. `adblock-v0_14`, `thiserror-v1`), write `{"files":{}}` `.cargo-checksum.json` as gnrt
  does, delete tests/benches/binaries as `remove_vendored_files` would. ~6.3 MB download, seconds of work.
- Hook: right after the "Prepare source and apply patches" step in `build-stage.yml` (skipped when a stage
  resumes from artifact, which already carries the tree) and the same step in `patch-context.yml`.
  Order is free: BUILD.gn only reference paths; `gn gen` is the first reader.
- gnrt output as a normal EG patch `shields/rust-crates.patch` (Cargo.toml line, Cargo.lock entries,
  `gnrt_config.toml` entries copied from Brave, 30 `third_party/rust/<crate>/<epoch>/{BUILD.gn,README.chromium}`).
  Made once (and on each adblock bump) by a `gnrt-gen` workflow: prepared tree as in patch-context → apply the
  Cargo.toml edit → `python tools/crates/run_gnrt.py vendor` (online) → `run_gnrt.py gen` → upload
  `diff -ruN` of `third_party/rust` excluding `vendor/` and the list of new vendor dirs (→ crates.lock, with sha256
  computed in the job and checked against the index).
- Reproducibility: exact versions + sha256; crates.io files are immutable (yank does not delete). Stronger than
  gnrt itself, which checks nothing. Supply chain: only 30 crates, 28 in Brave's own lock (not idna_adapter/utf_types: Brave patches idna) and in its browser
  process; publish age: all over 14 days except adblock 0.14.0 (22 Dec 2026), so gnrt needs `CARGO_RESOLVER_INCOMPATIBLE_PUBLISH_AGE=allow` until 5 Jan 2027 (correction, P3-01a); adding them to `supply-chain/audits.toml` is optional for a fork.
- Offline: needs static.crates.io during prepare. Fallback: the job uploads the 30 `.crate` files as one release
  asset (`rust-crates-<lockhash>.tar`, ~6.3 MB) and the script tries it first; local builds use the same script.
- Cost: one script (~80 lines), one workflow (~100 lines), two 3-line workflow edits, a ~4k-line generated patch.

## 6. Recommendation: route (b)
Same build result as Brave, ~40 reviewable lines instead of ~140k unreadable ones, adblock bumps become a
lockfile + regenerated gnrt patch, and the sha256 pin makes it stricter than Chromium's own `gnrt vendor`.
Route (a) buys only "no network at prepare time", which the release-asset fallback also gives.
Build adblock-cxx as first-party code, not a gnrt crate: copy the 6 `.rs` files to
`chrome/browser/eg/shields/rs/` (MPL headers kept) with `rust_static_library` + `cxx_bindings`, deps
`//third_party/rust/adblock/v0_14:lib`, `cxx/v1`, `serde_json/v1`, `thiserror/v1` (Brave's `rs/BUILD.gn:6-38`).
Chromium's Cargo.toml then gets only `adblock = { version = "0.14.0", default-features = false, features =
["full-regex-handling", "debug-info", "css-validation", "single-thread"] }`.

## 7. Next cards
| Card | Files (owner) | Change | Existing? |
|---|---|---|---|
| P3-01a | .github/workflows/gnrt-gen.yml | Prepared tree → Cargo.toml edit → gnrt vendor + gen → artifact: patch, crates.lock, `.crate` tar | New |
| P3-01b | scripts/vendor-eg-crates.ps1, browser/eg/rust/crates.lock | Fetch, sha256-check, unpack, strip; release-asset fallback | New |
| P3-01c | .github/workflows/build-stage.yml, .github/workflows/patch-context.yml | Call P3-01b after the patch step | Existing |
| P3-01d | browser/eg/patches/shields/rust-crates.patch, browser/eg/series | gnrt output from P3-01a (gnrt_config entries from Brave) | New |
| P3-02 | browser/eg/patches/shields/native-adblock.patch (chrome/browser/eg/shields/rs/*) | adblock-cxx copy + BUILD.gn + one deps edge so CI compiles it | New |
Gate for P3-01a-d: a `gn gen` + `ninja third_party/rust/adblock/v0_14:lib` in a main build.
Risks: gnrt may want a newer cargo than the tarball's (fallback: rustup stable on the runner, CI only);
`gen` may ask for extra `gnrt_config` keys on Windows targets (copy Brave's).
