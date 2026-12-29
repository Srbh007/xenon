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
