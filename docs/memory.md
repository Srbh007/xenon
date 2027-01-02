# EG Browser · Memory (decisions, gotchas, change log)

## Base versions (30 Dec 2026)
- Helium source: commit c52cabb (29 Dec 2026), Chromium 159.0.8154.112. Helium Windows release 0.23.4.1 (18 Dec 2026).
- Chromiumdash, Windows stable: Chrome 160.0.8195.45 started rolling out on 16 Dec 2026, and 159.0.8154.113 (a 159 security update) shipped on 17 Dec alongside it. Helium 0.23.4.1 is on 159.0.8154.112; on 30 Dec it had been 14 days without 160 (see D15).

## Facts checked in Helium's source (30 Dec 2026)
- `helium/core/disable-password-manager.patch` (series line 289) forces password and passkey saving off through a policy handler. We remove it (D4).
- `flags.gn` has `safe_browsing_mode=0`: there is no Safe Browsing. Covered by D9 (secure DNS + malware lists).
- `inox-patchset/modify-default-prefs.patch` sets address and card autofill off by default.
- `helium/windows/bundle-elevation-service.patch` keeps Chrome's app-bound cookie encryption on Windows. For our build it needs our own elevation service name and CLSID and a system-level install (core/elevation-service-rebrand.patch).
- Memory Saver is on by default (`helium/core/memory-saving-by-default.patch`); tab freezing in `helium/core/infinite-tab-freezing.patch` (components/performance_manager/features.cc).
- Sync: Helium has a custom sync backend (`helium/core/sync/*`, including a provider API). How we plug in is decided in D13 (P0-3).
- Helium's Windows builds are signed through Microsoft Trusted Signing (signing.py: `timestamp.acs.microsoft.com`, `/dlib`).

## Owner's PC (30 Dec 2026)
16 GB RAM, i5-1245U (10 cores, 12 threads), C: has 9 GB free of 237 GB. It can't build Chromium, so builds run on AWS. The low disk drives the profile cache cap (F50).

## Review log
- 30 Dec 2026 · Docs review round 1 (Opus, fresh): REQUEST CHANGES, 4 BLOCKER / 14 MAJOR / 11 MINOR. Fixed: eg_profile_id, sync per-profile (D13), DRM/VMP (D14), Windows build host (D3), the crypto redesign (wrapped key, AAD with version, manifest chunks, recovery key), auth enumeration and timing, Caddy TLS, one RAM metric, cache cap 40 MB, upstream lag (D15), signing eligibility (D16), elevation service rebrand, sleeping contrast, per-page patches, allowlist. Disputed: "Chromium has no Chrome importer": Helium carries Brave's importer patches (accepted by the reviewer).
- 30 Dec 2026 · Docs review round 2: REQUEST CHANGES, 2 MAJOR (recovery route, Lightsail IAM) + 10 MINOR. All fixed.
- 30 Dec 2026 · Docs review round 3: **APPROVE** (Opus, fresh). 2 MINOR fixed right away (G4 route list, 30-day backup lifecycle).

- 30 Dec 2026 · Phase 0 scripts review (Opus, fresh): REQUEST CHANGES, 2 MAJOR (git fetch timeout R7; secret-scan names R5) + 6 MINOR + 5 NIT. Fixed: timeout, wider secret patterns + GitHub/sk- tokens, unreadable-file NOTE, report seconds, CSS named/oklch colours + font shorthand + radius 0, case-sensitive duplicates, LF lock, junction guard, .gitignore. Left for later: @keyframes check.
- 30 Dec 2026 · Phase 0 fix review round 1 (Opus, fresh): **APPROVE**. 3 MINOR fixed right away (sk-/gh_ left boundary, radius 0px/0%, junction check on the target itself). Re-test 44/44, checks 27/27.
- 30 Dec 2026 · Phase 0 tests (Sonnet): 44/44 pass (tests/scripts/run-all.ps1); run-checks all 27/27.

## Decisions log
- 30 Dec 2026 · Owner: build our own browser from Helium's source, not the Helium app (D11).
- 30 Dec 2026 · Owner: fully custom theme with global CSS and changeable colours and options (D12).
- 30 Dec 2026 · Owner approved the phased plan.

- 30 Dec 2026 · D13 decided from P0-3: native provider host (one EgAccountService, kEgNative host per profile). Contract changed doc-first: vaults/objects API replaces namespace blobs.
- 30 Dec 2026 · Adblock route from P0-4: thin binding to adblock-rust (Brave's adblock-cxx copied, MPL-2.0); requests checked in the browser process.
- 30 Dec 2026 · P0-8: Microsoft Artifact Signing not open to India → OV cert + Azure Key Vault HSM (owner Q6). P0-9: castLabs 3PL needed for HD DRM (owner Q7); translate is on-device.
- 30 Dec 2026 · Planner: onboarding removal moved to Phase 2 (with eg-welcome), so no phase disagrees.

- 30 Dec 2026 · Owner answers: Q1 = only the owner and the team (invites for a few team emails). Q5 = "Blood" is Anomaly's new Rust-like language (pre-alpha, Dec 2026): not used, since Chromium is C++ and Rust. Q6 = buy the signing certificate later; build unsigned first (team-only installs, SmartScreen warning once; updates still checked by Ed25519). Q7 = no castLabs for now; Netflix stays best effort. Q4 = no AWS account wanted; asked whether AWS Amplify can build it (answer: no) → build host still open. Q3 = owner wants a name in the Helium / neon-purple style; candidates offered.

## Audit results
(none yet)

## Token lines per role
- Phase 0 · research 2 Opus auditors ≈ 155k + 154k · build 4× Sonnet (earlier) · test Sonnet ≈ 102k · review Opus ≈ 112k + re-review ≈ 72k · planner Opus (main).

- 30 Dec 2026 · lesson: a builder switched the shared checkout to p2/passwords while the planner committed a CI fix, so the fix landed on the branch and build 52633090224 ran without it. Rule from now: branch work runs in its own git worktree (`git worktree add`), never `git switch` in the main checkout. P2 wave 1 merged to main after review APPROVE (MINORs fixed) and a clean apply run (52638656560). Tests 83/83, checks 37/37.
- 30 Dec 2026 · owner said "Yes, both": repo settings done (Pages build_type=workflow at https://srbh007.github.io/xenon/, Actions may create PRs with read default token, label `blocker`). Go install via winget (GoLang.Go 1.27.5) stopped at the Windows admin prompt (1602), so the owner runs it.
- 30 Dec 2026 · P4 W1 eg-sync core: Opus builder, Sonnet tester (found 2 contract bugs), Opus security reviewer REQUEST CHANGES (trusted proxy MAJOR) then APPROVE. Go tests 44 ok, staticcheck/govulncheck clean, checks 37/37.
- 30 Dec 2026 · P4 W2 eg-sync vaults/devices/maintenance/deploy files: Opus builder, Opus security reviewer REQUEST CHANGES (nginx buffering DoS, quota bypass, memory) then APPROVE. Go tests 64+ ok, CI -race and deploy-config green. Merged to main.
- 30 Dec 2026 · owner: "complete the build first, then we fix the changes". Build 52653067320 runs to the installer untouched; no merge into main until it ends. p2/foundation and p3/adblock then go into one next build. Stage 1 reached ninja [28094/76755].
- 31 Dec 2026 · FIRST FULL BUILD DONE: run 52653067320 success in 3 build stages + package (~17.5 h). Installer xenon_0.23.4.1_x64-installer.exe, 129793123 bytes, sha256 cf3304c61bd9ec11645ac9653d478cba71e9be52a4b10af81370546408d0bf55, ProductName Xenon, Electro Global, unsigned. Then merged p2/foundation + p3/adblock (gnrt push trigger dropped, src copies added for eg-src-sync); run-all 108/108, run-checks 40/40; push started build 52817885222.
- 31 Dec 2026 · build 52817885222 failed stage 2: rand_core 0.6 (new crate) has unsafe, gnrt gave allow_unsafe=false. Fixed by flipping Chromium's [crate.rand_core] in gnrt-gen (a second section is a TOML duplicate), patch regenerated by gnrt-gen 52878788101; restart = build 52881451340. Lesson: any push touching browser/** starts a full build; run gnrt-gen on a side branch and push config + patch together.
- 31 Dec 2026 · build 52881451340 failed stage 3: aho-corasick (Chromium's, now shipped because regex left the test group) has unsafe SIMD code; gnrt-gen flips Chromium's [crate.aho-corasick] to allow_unsafe=true; patch regenerated by gnrt-gen 52982594423. Checked the other allow_unsafe=false crates' sources: none need unsafe. Lesson: dispatch gnrt-gen with allow-young-crates=true while adblock 0.14.0 is under 14 days old.
- 31 Dec 2026 · Owner UI decisions (prototype https://claude.ai/artifact/GP8CMrrsi2UArEJ9TXfznT): dark violet glass look, 4 type sizes (13/16/20/40), 8px grid, ambient light in the profile colour; Chrome-style profile picker at start; Xenon side rail only on Xenon pages, hidden on websites; a Xenon menu button next to Extensions opens a horizontal scrollable bar of all Xenon pages and settings; no separate passwords button in the toolbar; Chrome Web Store installs (F65) needed; several Google accounts per profile. Apply in the UI waves; update docs/design.md then.
- 31 Dec 2026 · Owner UI feedback on the prototype: padding was missing in the tab strip and the Xenon menu bar (cause: a button reset `.x button{padding:0}` outweighed `.btn`/`.tab`; fixed with `:where()`), fonts not premium (now Plus Jakarta Sans, Geist Mono for codes), and only a dark theme existed. Now one token block (CSS variables only: colour, type, space, radius, depth, motion) with dark and light themes plus "Match Windows", and one ROUTES object (xenon:// pages: path, title, menu label, icon) with data objects for profiles, tabs, extensions and shortcuts. Contrast checked: every text token ≥ 4.5:1 in both themes; default accent deepened to #7C3AED (white text 5.7:1). Build 5 turns this token set into design/tokens.json and tokens.css and its routes into architecture §5.1 (doc first).
- 1 Jan 2027 · Build 4 (lanes: quick-check, shields engine/service/updater, profile colour, link rules + startup set) runs on branch `build/4` (run 53027311529) in parallel with build 3 on main (B4-D7). Quick-check (20-45 min, compiles our eg code, the Chromium files our patches edit, and gn check) caught two compile errors that a full build would have hit hours in: `base::Value::Dict` (159 has `base::DictValue`) and `base/containers/contains.h` (gone in 159). Combined quick-check on build/4 green (run 53027312147). Open item: branding.patch edits chrome_crash_reporter_client.cc, which Windows does not build (the _win.cc is the one), so crash reports still say the old product name.
- 1 Jan 2027 · Build 3 green (run 52988060157, main 231c2af, 3 of 15 stages, finished 05:43 UTC). Installer dist/build-52988060157/xenon_0.23.4.1_x64-installer.exe, 129820710 bytes, sha256 f31caa86afee0ff1e1166825874e2ce84e378ff997b8758d169537d6a8de43bc, ProductName Xenon, CompanyName Electro Global, unsigned. Adds the adblock-rust crates and adblock-cxx binding (no blocking yet).
- 1 Jan 2027 · Owner decisions: (1) write and audit all remaining code first, gated by quick-check, then ONE full build (no full build per wave); up to 12 parallel lanes. (2) Final full build on one rented AWS EC2 Windows machine, 64 cores (c7i.16xlarge class, est. $5.8/h, about 5-6 h, est. Rs 3,000-3,400 incl. disk). Owner opens the AWS account and adds the card; the machine is stopped when idle and terminated after the build. This is the only AWS use.
- 1 Jan 2027 · Owner changed (2): AWS declined, "ok github method". The final full build runs on free GitHub Actions; the finished browser arrives about a day later than with AWS.
- 1 Jan 2027 · Owner: "github p jao hi mat" — no pushes and no GitHub workflows (quick-check, patch-context) until every phase is written and audited locally; then push and do the one full build. Lanes verify Chromium 159 APIs and hunk context by reading 159 sources. Build 4 (already running) is left to finish. Lane 15 vendors reference argon2 (P4-map MISSING note).
- 1 Jan 2027 · Build 4 green (run 53027311529, branch build/4 e4fa899). Installer dist/build-53027311529/xenon_0.23.4.1_x64-installer.exe, 130227951 bytes, sha256 c4a51074da3842c925674ab2c1fa3181cedc5159d644fc76adec15cbf75a7aee, not signed.
- 1 Jan 2027 · Build 5 join: 20 lanes merged on build/5, each approved by an independent reviewer; join review fixed a gtest fixture clash; filter list URLs are paths joined with the services origin (empty until Q3, updates off, bundled lists still block). Local: run-checks 45/0, run-all 134/0, 1030 hunks apply at -F0 (generate-i18n.mts not checkable offline).
- 1 Jan 2027 · Build 5 quick-check rounds (B5-D8): (1) gn: lit visibility for chrome/browser/eg/webui/* (eg-webui-visibility.patch); (2) gn assert_no_deps //chrome/* from components: HIBP leak check moved to components/password_manager/core/browser/leak_detection/eg; (3) grit attribute, stylelint duplicate selectors (NTP, picker), webui-eslint Lit rules, unsafe buffers, missing includes; (4) 6 C++ errors (includes, u16 literal, ambiguous ReplaceStringPlaceholders); (5) green, run 53166264304.
- 1 Jan 2027 · Owner: welcome page "Use Xenon's online services" stays ON by default.
- 2 Jan 2027 · Build 5 green (run 53172487983, build/5 dd60c8a, 3 of 15 stages, about 20 h). Installer dist/build-53172487983/xenon_0.23.4.1_x64-installer.exe, 123988390 bytes, sha256 c793fefa81c1ff9d41daf704fea32f4f34fa301b2db4f1eb4f0790360234c474, ProductName Xenon, CompanyName Electro Global, not signed. Merged into main with [skip ci]. Not yet installed or tried by hand; e2e tests not run (no node_modules). Open: Shields blocked count not wired (SetBlockedCountProvider never called); flags.eg.gn args undeclared (eg-flags input must stay false); Q3 domain, Q6 certificate, Q8 VPS, castLabs DRM.
