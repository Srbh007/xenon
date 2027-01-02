# Xenon Windows build (GitHub Actions)

Purpose: how the `browser-build` and `patch-context` workflows build Xenon on free runners.

## Stages
- `.github/workflows/build.yml` (`browser-build`) chains up to 15 jobs, `build-1` ... `build-15`, each a call of `build-stage.yml` on `windows-2025` (x64 only).
- Every stage: checkout (no submodules) -> `scripts/prepare-build-tree.ps1` (composes `browser/out/series`, fills `windows/helium-chromium` from `browser/helium`, adds `browser/eg/patches`) -> moves `windows/` to the workspace root -> helium-windows' `prepare-environment` and `stage` actions, unchanged.
- `build-1` downloads the Chromium tarball, prunes and applies all patches. A failing patch is shown as `First failing patch: <path>` (an error annotation).
- A stage compiles for about 5.5 h, saves the tree as artifact `build-artifact-x86_64`, and outputs `finished=false`; the next stage resumes from it. The stage that finishes packages the installer if it has time left; otherwise the `package` job does.
- Signing: only on `main` and only when all `AZURE_*` secrets are set (helium-windows' package action). Otherwise `package.py` builds an unsigned installer (W2-D3). castLabs EVS/VMP is never used.

## How to run
- GitHub -> Actions -> `browser-build` -> Run workflow (or `gh workflow run build.yml`). It also runs on pushes to `main` that touch `browser/**`, `windows/**` or the prepare/compose scripts.
- Input `eg-flags`: leave off until the patches that declare `enable_eg_adblock`, `enable_eg_sync` and `eg_channel` are in the series, because gn runs with `--fail-on-unused-args`.
- Optional repo variables: `EG_WINSPARKLE_ED_KEY` and `EG_WINSPARKLE_AUTHENTICODE_ORG` (WinSparkle is enabled only when both are set), `HELIUM_BUILD_JOBS`.

## How long
- About 6 h per stage; a full Chromium build is usually 3 to 5 stages (roughly 15 to 30 h of wall time). Stage artifacts are kept 4 days.

## Where the installer lands
- Workflow run page -> Artifacts -> `xenon-installer-x64` (a zip holding `xenon_<version>_x64-installer.exe`), kept 14 days. Signed runs also upload helium-windows' `helium-x86_64` and symbols artifacts.

## Patch context (for writing EG patches)
- Actions -> `patch-context` -> Run workflow, input `paths`: Chromium paths relative to `src/`, one per line or comma separated.
- It fetches, prunes and applies our series (no gn, no compile, about 1 to 2 h) and uploads only those files as artifact `patch-context` (`MISSING.txt` lists paths not found).

## Quick check (does our code compile?)
- `.github/workflows/quick-check.yml` (`quick-check`): one job, at most 330 min. It prepares the tree exactly like `build-1` (prepare-build-tree, biggest drive, Windows SDK, `build.prepare_source` with domain substitution, pinned crates, `gn.write_args` + `gn gen`), then compiles only our code with `autoninja -k 0`, so one run lists every error.
- What it compiles: the object files of every C++ target under `//chrome/browser/eg/`, every eg Rust target and action (mojom) by label, every gn target of the crates in `browser/eg/rust/crates.lock` plus `aho_corasick` and `regex`, and the Chromium files our patches (`browser/eg/series`) edit: their `.obj` files (a `.h` counts through its `.cc`) and, for edited `.ts`/`.grd`/`.mojom` files, the actions that use them plus the sibling `:build_ts` (at most 20; very large graphs are skipped and listed). Ninja adds only the generated headers and deps those need, not the rest of Chromium. Files not in the build are listed in `targets.txt`, not failed. Then `gn check` runs on `//chrome/browser/eg/*` (fatal).
- How long: about 20 min when only our code is compiled (run 53010252104: 19 min, compile 4 min).
- Input `eg-flags` works as in `browser-build`; pushes run without it, as `browser-build` does on `main`.
- Runs on pushes to `p2/**`, `p3/**`, `p4/**`, `p5/**`, `ci/**` and `fix/**` that touch the same paths as `browser-build`, and by hand: Actions -> `quick-check` -> Run workflow, input `ref` (default `main`), or `gh workflow run quick-check.yml -f ref=<branch>`. Never on `main` (that is `browser-build`'s job). A newer push to the same branch cancels the older check.
- Result: artifact `quick-check-log` (`quick-check-tail.txt`: the FAILED and error lines and the end of the ninja log; `targets.txt`: what was built), also shown in the job summary.
