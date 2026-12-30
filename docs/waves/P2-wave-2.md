# Phase 2 · Wave 2 plan (profile and theme foundations)
Status: Written 30 Dec 2026 · standing OK · P2 W1 merged (passwords)
Reads: P2-map cards P2-01, P2-02, P2-03, P2-05, P2-20 (the W1 foundations not yet built), architecture §3 (patch table), §4.1 (browser objects), §6.1 (`eg.*` prefs), design/tokens.json

## 1. Gaps and caveats
- These are Chromium C++/mojom patches. Locally we can only prove that they apply (patch-context on a branch); they compile only in a full build on main (15-30 h). So the gate has two steps: apply now, compile with the next main build.
- The first full main build (run 52653067320) is still compiling. These patches merge to main only after it has finished, so one build failure can't hide another.

## 2. Decisions
- P2W2-D1 (30 Dec, planner): branch `p2/foundation`, built in its own git worktree at `../xenon-wt-p2` (rule from memory.md: no `git switch` in the main checkout).
- P2W2-D2 (30 Dec, planner): new C++ lives in `browser/eg/src/**` and is added to the build by one small patch per area (BUILD.gn wiring), so most of our code is plain files, not diffs.

## 3. Cards
| Card | Files (owner) | Change | Existing? | Group | Depends |
|---|---|---|---|---|---|
| P2-01 | browser/eg/src/prefs/eg_prefs.{h,cc}, browser/eg/patches/core/eg-prefs.patch | Register every §6.1 `eg.*` pref of Phase 2 with its default (profile and local-state prefs) | New | G2 (Opus) | — |
| P2-02 | browser/eg/src/webui/eg_pages.mojom, browser/eg/patches/webui/eg-mojom.patch | Mojo interfaces for eg-profiles, eg-welcome and settings-eg (names from §5.1) | New | G2 | — |
| P2-03 | browser/eg/patches/profiles/profile-id.patch | `eg_profile_id` (uuid) on every profile, made once, never changed, kept in the profile attributes | New | G2 | P2-01 |
| P2-05 | browser/eg/src/ui/eg_color_tokens.h, browser/eg/patches/ui/theme-tokens.patch | design/tokens.json → native colour ids through a color mixer; generated header from scripts/gen-tokens.ps1 if that fits | New | G2 | — |
| P2-20 | browser/eg/series | Wire the new patches | Changes existing | G2 | all |

## 4. Scope lock
G2: browser/eg/src/**, browser/eg/patches/{core/eg-prefs,webui/eg-mojom,profiles/profile-id,ui/theme-tokens}.patch, browser/eg/series, and scripts/gen-tokens.ps1 only if P2-05 needs a C++ output (then its test too). Never edit browser/helium/** or windows/**.

## 5. Contract
Pref names and defaults from architecture §6.1 only; colour token names from design/tokens.json; page names from §5.1. A missing name is a plan gap (doc first).

## 6. Gate
patch-context on `p2/foundation` applies the full series with no failure; each patch dry-runs at -F0; repo tests green; reviewer APPROVE (C++ correctness, Chromium conventions, no Google hosts). Compile proof: the first main build after the merge. Fix loop ≤ 2 rounds.

## 7. Rollback
Drop the patch lines from browser/eg/series.
