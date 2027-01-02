# Build 4 plan (four lanes while build 3 compiles)
Status: Written 31 Dec 2026 · owner OK 31 Dec 2026 ("ok go ahead, start the lanes") · build 3 = run 52988060157
Reads: P2-map (P2-08..P2-11, P2-13), P3-map (P3-03..P3-05, P3-15), P1 build workflows, architecture §3, §4.1, §6.1

## 1. Gaps and caveats
- Nothing compiles locally (6 GB free disk). Each full build is about 17 h, so build 4 carries all four lanes at once.
- Until lane 1 lands, a patch is proven only by applying (patch-context); a compile error shows up hours into the full build. Lane 1 is the fix: a quick-check that compiles only our own code.
- The prototype's UI decisions (docs/memory.md, 31 Dec) change docs/design.md first (doc-first rule). Their WebUI pages go in build 5, not here.
- Merge rule: nothing merges to main until build 3 is green. If build 3 fails, its fix rides with build 4.

## 2. Decisions
- B4-D1 (31 Dec, owner): pipeline: write build N+1 while build N compiles.
- B4-D2 (31 Dec, planner): 4 lanes, not 10. CLAUDE.md allows at most 4 parallel phases, and Chromium patches share files.
- B4-D3 (31 Dec, planner): P2-10 (startup set) moves into lane 4 with P2-09 (link rules), because both change startup code. P2-11 goes to lane 3.
- B4-D4 (31 Dec, planner): lane 2 owns `browser/eg/src/prefs/eg_prefs.{h,cc}` and `core/eg-prefs.patch` for this build (P3-15 pulled forward for `eg.shields.*`, `eg.filters.*`). No other lane edits them; a missing pref goes in the lane's report.
- B4-D5 (31 Dec, planner): each lane adds its own lines to `browser/eg/series` in its own commented block at the end; the planner joins the blocks at merge (order: lane 2, lane 3, lane 4).
- B4-D6 (31 Dec, planner, from the lane 2 review): the native blocker reads lists from our own `/filters/` paths (architecture §5.3), static files written by the `filters-mirror` job, not from `/ubo/`. The mirror script and the nginx `location` block are a later server card; until then and until the services domain exists (Q3), the updater fetches nothing.
- B4-D7 (31 Dec, owner: "yes start build 4 in parallel"): build 4 runs on branch `build/4` at the same time as build 3 on main (build.yml concurrency is per branch; signing only on main, nothing is published). `build/4` merges into main only after both builds are green. quick-check also runs on `build/**`.

## 3. Lanes and cards
| Lane | Branch, worktree | Cards | Files (owner) |
|---|---|---|---|
| 1 CI | `ci/quick-check`, ../xenon-wt-ci | QC-1 quick-check workflow | .github/workflows/quick-check.yml (new), infra/build/README.md (one section) |
| 2 Shields | `p3/engine`, ../xenon-wt-shields | P3-03 engine, P3-04 service, P3-05 list updater, P3-15 prefs | browser/eg/src/shields/** except rs/ and resolver/, browser/eg/src/prefs/**, browser/eg/patches/shields/{adblock-engine,adblock-service,filter-list-updater}.patch, browser/eg/patches/core/eg-prefs.patch, browser/eg/resources/filters/** |
| 3 Profiles UI | `p2/profile-ui`, ../xenon-wt-profui | P2-08 colour and name in frame and tab strip, P2-13 default search per profile, P2-11 closed history | browser/eg/src/profiles/**, browser/eg/src/tabs/**, browser/eg/patches/profiles/{profile-color-titlebar,default-search-per-profile}.patch, browser/eg/patches/tabs/closed-history.patch |
| 4 Links | `p2/links`, ../xenon-wt-links | P2-09 link rules and "Open in profile", P2-10 startup set | browser/eg/src/links/**, browser/eg/src/startup/**, browser/eg/patches/profiles/{link-rules,startup-set}.patch |

Every lane may also append its block to browser/eg/series and add tests under tests/scripts/ named for its lane.

## 4. Contract
Pref names and defaults: architecture §6.1 only. Objects: §4.1 (EgProfileMeta, LinkRule, ShieldsSiteSetting, FilterList). Patch names: architecture §3 and the phase maps. New C++ lives in browser/eg/src/<area>/ and reaches the tree as new-file hunks mapping src/X to chrome/browser/eg/X; the eg-src-sync test needs byte-equal copies.

## 5. Gate
Lane: patch-context on the lane branch applies the whole series; repo tests (tests/scripts/run-all.ps1) and scripts/run-checks.ps1 -Scope all green; Sonnet tester report; independent Opus reviewer APPROVE; fix loop at most 2 rounds. Build: quick-check green on the merged branch, then the full build on main.

## 6. Rollback
Drop the lane's block from browser/eg/series; revert the lane's merge commit.
