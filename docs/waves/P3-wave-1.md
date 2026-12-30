# Phase 3 · Wave 1 plan (ad-block engine)
Status: Written 30 Dec 2026 · standing OK · starts with a spike (P3-01S) because the crate route decides every later card
Reads: P3-map W1 cards (P3-01..P3-05, P3-20), docs/research/p0-adblock.md §2-4, architecture §3, §4.1 (FilterList), §5.3 (`/filters`), §6.1 (`eg.filters.*`, `eg.shields.*`)

## 1. Gaps and caveats
- Chromium builds Rust only from crates vendored under `third_party/rust/chromium_crates_io/vendor/` with gnrt-made BUILD.gn files. adblock 0.14 needs about 15 crates Chromium may not have (research risk 4).
- A patch that adds whole crate sources could be tens of MB. Too big for the repo is a real risk.
- Nothing compiles locally; the spike works from patch-context output and crates.io metadata.

## 2. Decisions
- P3W1-D1 (30 Dec, planner): spike first (P3-01S), then the planner picks the crate route and writes the rest of the cards' packets.
- P3W1-D2 (30 Dec, planner): branch `p3/adblock` in worktree `../xenon-wt-p3`, from main.
- P3W1-D3 (30 Dec, planner, from the spike docs/research/p3-crates-spike.md on p3/adblock): route (b). 82 crates needed, 52 already in Chromium 159 at compatible versions, 30 new (5.33 MB). The new crates are fetched at prepare time from crates.io using `browser/eg/rust/crates.lock` (name, version, sha256), with a GitHub release mirror for offline builds; gnrt's BUILD.gn and the Cargo.toml/lock edits go in `shields/rust-crates.patch`, made once by a `gnrt-gen` workflow. adblock-cxx is our own code under chrome/browser/eg/shields/rs/. 5 new crates are MPL-2.0: headers kept, listed in about:credits.

## 3. Cards (W1)
| Card | Files (owner) | Change | Existing? | Group | Depends |
|---|---|---|---|---|---|
| P3-01S | docs/research/p3-crates-spike.md | Which adblock 0.14 deps Chromium 159 already vendors (name, version), which are new, their licences and total source size; two routes costed: (a) crate sources as patch hunks, (b) `cargo vendor` from a pinned Cargo.lock with checksums during prepare-build-tree, plus gnrt BUILD.gn as patches; recommendation | New | G3 (Opus) | — |
| P3-01a | .github/workflows/gnrt-gen.yml | One-off job on a prepared tree: add `adblock` to Cargo.toml, run gnrt with the tree's cargo, upload the generated BUILD.gn/README files and the Cargo.toml/lock/gnrt_config diff | New | G3 | P3-01S |
| P3-01b | scripts/vendor-eg-crates.ps1, browser/eg/rust/crates.lock, tests/scripts/vendor-eg-crates.Tests.ps1 | Download each crate (timeout, retry), check sha256, unpack into chromium_crates_io/vendor/<name>-<ver>; refuse on mismatch; mirror URL fallback | New | G3 | P3-01S |
| P3-01c | .github/workflows/build-stage.yml, .github/workflows/patch-context.yml | Run the script after the patch step | Changes existing | G3 | P3-01b |
| P3-01d | browser/eg/patches/shields/rust-crates.patch, browser/eg/series | gnrt output as a patch | New | G3 | P3-01a |
| P3-02 | browser/eg/patches/shields/adblock-cxx.patch | adblock-cxx (MPL headers kept) as chrome/browser/eg/shields/rs/, plus one deps edge so a main build compiles it | New | G3 | P3-01d |
| P3-03..P3-05 | per the P3 map | after P3-02 compiles | New | G3 | P3-02 |

## 4. Scope lock
Spike: docs/research/p3-crates-spike.md only. P3-01a..P3-02: the files in their rows, branch p3/adblock only.

## 5. Contract
As P3-map. Nothing new until the spike's route is chosen.

## 6. Gate
Spike: numbers with sources (file paths in the patch-context tree, crates.io versions). Then the normal wave gate: apply run, reviewer APPROVE, compile in a main build.

## 7. Rollback
Drop the shields patch lines from browser/eg/series.
