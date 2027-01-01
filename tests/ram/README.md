# RAM harness

Measures how much memory a browser is using right now. It only looks: it does not
open, close or change your browser, and it does not read your pages, cookies or
profile files. The one exception is scripted mode (below), which starts its own
Xenon test copy. It never reads or writes real browser profile folders; only its
own throwaway folder under %TEMP%.

## Record your Chrome baseline (3 steps)

1. Open Chrome with the profiles and tabs you use on a normal day. Wait two minutes.
2. In PowerShell, from the project folder, run this (change the label to describe your setup):

   ```powershell
   powershell -NoProfile -File tests/ram/ram-harness.ps1 -Browser chrome -Label "15 profiles, my usual day"
   ```

3. Send the newest `.md` file from `tests/ram/results/`.

For a fair result, run it 3 times a few minutes apart and send all 3 files. The
targets in `docs/performance.md` use the median of 3 runs.

## How to read the numbers

| Line | Meaning |
|---|---|
| Total RAM | Memory used by all the browser's processes together. This is the number that matters. |
| Lowest / highest | How much it moved while measuring. A big gap means something was loading; run it again. |
| Processes | How many processes the browser is running. |
| Renderer processes | Processes that draw tabs, frames inside pages, and extensions. Not the same as the number of tabs. |
| Profiles seen on the command line | **Not** your number of open profiles. Chrome usually shows only the profile it was started with, so write the real number in `-Label`. |
| browser / renderer / gpu-process / utility / extension / crashpad / other | Where the memory goes: the main program, web pages, graphics, helpers such as networking, extensions, the crash reporter, and the rest. |

Task Manager can show a different number, because it may count shared memory or
group processes differently. Always compare results from this script with each other.

If the `Metric` line says `FALLBACK`, Windows performance counters did not work.
The number is then higher than the real one and must not be compared.

## Options

| Option | Default | Meaning |
|---|---|---|
| `-Browser` | required | `chrome` or `eg` |
| `-Exe` | `chrome.exe` / `eg-browser.exe` | Program name, or a full path to measure only that install |
| `-Samples` | 5 | How many readings to take |
| `-IntervalSec` | 2 | Seconds between readings |
| `-Label` | empty | A note saved in the report |
| `-OutDir` | `tests/ram/results` | Where the `.json` and `.md` files go |

Every running copy of the program is added together, including a second window
started with its own data folder (for example by a test tool). Close those first.

Exit code 0 means a report was written. Exit code 3 means the browser is not running.

## Scripted mode (P3-18): a test Xenon with N profiles x M tabs

```powershell
powershell -NoProfile -File tests/ram/ram-harness.ps1 -Browser eg -Scripted `
  -Exe D:\xenon-test\chrome.exe -UserDataDir $env:TEMP\xenon-ram-15x3 -Profiles 15 -Tabs 3
```

It starts the build once per profile (`--profile-directory="Profile N"`, M tabs each) in
the given user-data folder, waits `-SettleSec`, measures only the processes it started
and their children, then stops exactly those processes by PID and deletes the folder.
A child counts as its own only while its parent is still alive with the recorded start
time and it runs the same exe, so a reused PID never brings in another program.

| Option | Default | Meaning |
|---|---|---|
| `-Exe` | required | Full path to a Xenon build (its ProductName must be `Xenon`; Chrome, Edge and others are refused) |
| `-UserDataDir` | required | A folder inside the temp folder (short 8.3 paths are expanded first); empty, or made by an earlier harness run (marker `.xenon-ram-harness`); no links inside |
| `-Profiles` | 1 | Profiles to open (1 to 50) |
| `-Tabs` | 1 | Tabs per profile (1 to 100) |
| `-Url` | `about:blank` | Tab addresses, used in turn. Only `http`, `https`, `file` and `about` addresses; they follow a `--` on the command line |
| `-LaunchGapSec` | 3 | Seconds between profile starts |
| `-SettleSec` | 30 | Seconds to wait before measuring |
| `-KeepUserData` | off | Keep the test folder after the run |

Exit code 2 means an input was refused and nothing was started. Exit code 4 means the
test build closed on its own before it could be measured.
