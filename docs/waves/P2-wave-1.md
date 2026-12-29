# Phase 2 · Wave 1 plan (passwords and addresses back on)
Status: Written 30 Dec 2026 · standing OK ("complete till the end") · starts while the P1 build runs
Reads: docs/phases/P2-map.md (P2-04, P2-06, P2-07), architecture §3 (removal table), research p0-* (none needed)

## 1. Gaps and caveats
- Helium turns the password manager off with `helium/core/disable-password-manager.patch` (series line 289, policy handler forcing saving off). Switching on its removal (series-remove.txt) may break later patches that expect its changes, so the real test is an apply run.
- The apply run needs the full Chromium tree, so it runs on GitHub: push a branch, then dispatch `patch-context.yml --ref <branch>`. It names the first failing patch.
- Address autofill is off by default via inox `modify-default-prefs`; cards stay off (prd F-list: addresses yes, cards no).
- Nothing here can be compiled locally; the compile proof comes with the next build on main.

## 2. Decisions
- P2W1-D1 (30 Dec, planner): branch `p2/passwords` for the apply checks; merge to main only once the apply run is clean. main builds are 15-30 h, so a branch is not built, only patch-checked.

## 3. Cards
| Card | Files (owner) | Change | Existing? | Group | Depends |
|---|---|---|---|---|---|
| P2-04 | browser/series-remove.txt, browser/eg/patches/passwords/rebase-*.patch (only if needed), browser/eg/series | Uncomment the disable-password-manager removal; fix any later patch that no longer applies by an EG rebase patch | Changes existing | G1 (Opus) | — |
| P2-06 | browser/eg/patches/passwords/autofill-defaults.patch, browser/eg/series | Address autofill on by default, card autofill off | New | G1 | P2-04 |
| P2-07 | none (Chromium 159 default) | OS re-auth (Windows Hello / PIN) before showing, copying or exporting a password; existing Chromium features only | New | G1 | P2-04 |
| P2-04b | browser/series-remove.txt, browser/eg/patches/passwords/** | Bring back the Settings "Autofill and passwords" section that helium/settings/remove-autofill.patch hides (found by G1, 30 Dec) | Changes existing | G1 | P2-04 |
| P2-04a | browser/eg/patches/passwords/password-defaults.patch | inox modify-default-prefs also turns off the offer to save passwords; set it back on (found by G1). After review: Google passkey saving, automated password change and the Google leak check default to off | New | G1 | P2-04 |
P2-07 needs no patch: Chromium 159 already asks for Windows Hello or PIN before reveal, copy and export.
One group: all of them touch browser/eg/series.

- P2W1-D2 (30 Dec, planner): CI fix outside this wave, recorded here because it landed during it. The prepare step in build-stage.yml runs inside `if __name__ == "__main__"`. Without it, the multiprocessing workers in name substitution re-ran the step and unpacked Chromium four times at once.

## 4. Scope lock
G1: browser/series-remove.txt, browser/eg/series, browser/eg/patches/passwords/**. Branch p2/passwords only; never push to main.

## 5. Contract
Prefs (§6.1): Chromium's own `credentials_enable_service`, `autofill.profile_enabled`, `autofill.credit_card_enabled`; no new `eg.*` pref in this wave.

## 6. Gate
patch-context on p2/passwords applies the whole series with no failure; each new patch dry-runs at zero fuzz; reviewer APPROVE; then merge to main and the next main build compiles it. Fix loop ≤ 2 rounds.

## 7. Rollback
Re-comment the removal line and drop the patches from browser/eg/series.
