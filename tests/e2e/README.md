# End-to-end tests of Xenon

They drive the **built** browser, never the owner's browsers or AppData. Every run uses a new
user-data folder in `tests/e2e/.tmp/`, removed afterwards.

```powershell
cd tests/e2e
npm ci                          # once; downloads no browser
npx playwright test --list      # works without a build
$env:EG_EXE = '<path to the built Xenon .exe>'
npx playwright test --project=features   # passwords, link rule, import, live theme
npx playwright test --project=a11y       # audit 4
npx playwright test --project=screens    # audit 6 pictures in audits/screens/
npx playwright test --project=sync       # P4-16, also needs EG_SYNC_BIN
```

| Variable | Meaning |
|---|---|
| `EG_EXE` | The built Xenon. Required to run. |
| `EG_SYNC_BIN` | A built `services/eg-sync` server. Without it the sync test is skipped. |
| `EG_E2E_SYNC_PROFILES` | Profiles in the sync test (default 50). |
| `EG_E2E_ALLOW_APPDATA` | `1` lets the import test write a Chrome profile folder (CI runner only). |
| `EG_SCREENS_DIR` | Where the design pictures go. |

- Leave the PC alone while they run: a test clicks the native "Save password" button of the test window.
- A Windows Hello prompt may appear in the password tests. Do not answer it; close it with Cancel.
- The import test needs `EG_E2E_ALLOW_APPDATA=1` and a CI runner with no Chrome data, because the importer reads
  Chrome's real folder. It is always skipped on the owner's PC, so the audit's "E2E features" line shows WARN there.
- The sync test reads the local server's database with `node:sqlite`, so it needs Node 22.13 or newer.
- The page labels the tests look for are in `helpers/pages.ts`.

## Known limits of the re-auth test
The password re-auth test expects Windows' sign-in prompt (CredentialUIBroker.exe) to start after the click. On a runner with no interactive desktop or no Windows Hello / password set up, the prompt never appears, so the test fails there for a real reason, not a flaky one. Run it on a desktop session.
