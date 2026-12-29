# Phase 1 · Wave 2 plan (first real build on GitHub Actions)
Status: Written 30 Dec 2026 · owner said "complete till the end" (standing OK). Repo: https://github.com/Srbh007/xenon (public, created 30 Dec 2026 with the owner's OK).
Reads: docs/phases/P1-map.md (W2 rows), docs/digests/P1.md, windows/.github/** (helium-windows' CI), architecture §5.4, §6.3, §7.

## 1. Gaps and caveats
- A Chromium build cannot be tried locally (16 GB RAM, 9 GB free disk). Every build check runs on GitHub's free `windows-2025` runners, in about 10 chained stages.
- helium-windows' CI is in `windows/.github/`, but GitHub only runs workflows in the repo-root `.github/`. Composite actions are called by path (`./windows/.github/actions/...`), so check their working directory assumptions.
- helium-windows reads Helium from `windows/helium-chromium` (an empty submodule here). Our prepare step fills it from `browser/helium` and our composed series, so vendored files stay untouched.
- Patches that touch Chromium files (P1-09…P1-12) need the exact post-Helium file text. Card W2-CTX adds a small workflow that prepares the tree and uploads only the named files as an artifact, so patches are written against real context.
- Repo secrets and variables (the WinSparkle Ed25519 key) are persistent settings: they are set only with the owner's OK, as their own step. Until then, builds run unsigned and without update signing (a beta that is installed by hand).
- Helium is on Chromium 159 while stable is 160 (D15). The first build uses the pinned 159 to prove the pipeline. Then we sync to Helium's next release.

## 2. Decisions
- W2-D1 (30 Dec, planner): build vanilla first. The build must succeed with our series = Helium's series (0 removals, 0 EG patches) before any EG patch is added.
- W2-D2 (30 Dec, planner): no edits inside `windows/`. Every difference goes in root workflows, `scripts/prepare-build-tree.ps1`, or `browser/eg/patches/`.
- W2-D3 (30 Dec, planner): signing is skipped when the Azure secrets are absent. helium-windows' package action is used only if it already supports that; otherwise our root workflow packages without the signing step.

- W2-D4 (30 Dec, planner): services-endpoints.patch is written and verified but stays out of the series until a real domain and server exist (Q3, Q8). Until then the beta keeps Helium's own services (extensions, spellcheck, components), which breaks the "must never appear" network rule. That's a dated exception, and audit 3 reports it as WARN.
- W2-D5 (30 Dec, planner, from the G3 finding): Helium's name substitution runs after patches, so the UI says "Helium" unless the substitution itself is rebranded. prepare-build-tree.ps1 rewrites Helium → Xenon in the generated helium-chromium copy, and the build workflow rewrites the installer .nsi in its disposable workspace. Vendored files stay unedited.

- W2-D6 (30 Dec, planner): W2-D1 relaxed. The two vanilla runs failed on runner problems (disk, then Defender locks), not on code. Each build takes 15-30 h, so the next run builds with the 3 EG patches; the patch reporter names any failing patch.

## 3. Cards
| Card | Files (owner) | Change | Existing? | Group | Depends |
|---|---|---|---|---|---|
| P1-07 | .github/workflows/build.yml, .github/workflows/build-stage.yml, scripts/prepare-build-tree.ps1, infra/build/README.md | Staged build on free runners; prepare step copies browser/helium → windows/helium-chromium and swaps in browser/out/series + eg patches + flags.eg.gn | New | G1 (Opus) | P1-01 |
| P1-16 | (inside P1-07's prepare step) | The apply run names the first failing patch | New | G1 | P1-07 |
| W2-CTX | .github/workflows/patch-context.yml | Input: a list of Chromium paths → prepare the tree to the Helium-applied state → upload those files as an artifact | New | G1 | P1-07 |
| P1-08 | .github/workflows/upstream-watch.yml, .github/workflows/promote-stable.yml | §7 jobs; secrets only on main | New | G2 (Sonnet) | — |
| P1-15 | scripts/make-appcast.ps1, tests/scripts/make-appcast.Tests.ps1 | WinSparkle appcast items (version, length, edSignature from a passed-in signature), writes windows/release.json | New | G2 | — |
| P1-06 | .github/workflows/publish-feed.yml | Appcasts to GitHub Pages from release data | New | G2 | P1-15 |
| P1-11 | browser/eg/patches/core/secure-dns-default.patch | Quad9 DoH on by default | New | G3 (after W2-CTX) | W2-CTX |
| P1-09 | browser/eg/patches/core/branding.patch, browser/eg/resources/branding/** | Xenon name and icons, plus "days behind Chrome" on the About page | New | G3 | W2-CTX |
| P1-10 | browser/eg/patches/core/services-endpoints.patch | Service origin → `EG_SERVICES_DOMAIN`, feed → `EG_FEED_BASE` | New | G3 | W2-CTX, Q3 placeholder |
| P1-12 | browser/eg/patches/core/elevation-service-rebrand.patch | Own service name and CLSID | New | G3 | W2-CTX |
| P1-13 | browser/eg/series | Adds the G3 patches | Changes existing | G3 | G3 patches |
| P1-14 | (W2-D3, inside build-stage.yml) | Signing skipped when its secrets are absent | — | G1 | — |

## 4. Scope lock
G1: .github/workflows/{build,build-stage,patch-context}.yml, scripts/prepare-build-tree.ps1, infra/build/README.md. G2: .github/workflows/{upstream-watch,promote-stable,publish-feed}.yml, scripts/make-appcast.ps1, tests/scripts/make-appcast.Tests.ps1. G3: browser/eg/patches/core/*, browser/eg/resources/branding/**, browser/eg/series.

## 5. Contract
`EG_FEED_BASE`, `EG_SERVICES_DOMAIN`, `EG_WINSPARKLE_ED_KEY`, `EG_APPCAST_PRIVATE_KEY`, `EG_SIGNING_PROFILE` (§6.3) · `windows/release.json` `{version, chromium_version, released_at, channel}` · installer `xenon_<version>_x64-installer.exe`, tag `v<version>` (§5.4) · jobs `upstream-watch`, `browser-build`, `promote-stable` (§7).

## 6. Gate
G1: `actionlint` if available, plus a real run of `build.yml` on GitHub (vanilla). It must reach the package step, and the installer must be uploaded as an artifact. G2: Pester tests green, plus actionlint. G3: each patch applies in the patch-context tree, and a second build with the patches passes. A fresh Opus reviewer must APPROVE each group. At most 2 fix rounds per card.

## 7. Rollback
Workflows only: revert the commit. Nothing is installed on any PC until the owner installs the beta by hand.
