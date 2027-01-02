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

## Scenario mode (build 6): `-Scenario <id>`

```powershell
powershell -NoProfile -File tests/ram/ram-harness.ps1 -Browser eg -Scenario five-profiles-60 `
  -Exe "$env:LOCALAPPDATA\ElectroGlobal\Xenon\Application\chrome.exe" -UserDataDir $env:TEMP\xenon-ram-b6 -Runs 3
```

The installed Xenon is `%LOCALAPPDATA%\ElectroGlobal\Xenon\Application\chrome.exe`. Its real
profiles are in `%LOCALAPPDATA%\ElectroGlobal\Xenon\User Data`: never pass that folder. The
harness refuses any folder that is, holds or sits inside a real browser profile folder (any
`User Data` folder, Xenon's, Chrome's, Edge's, Brave's), by name, before it touches the disk,
even if `%TEMP%` points somewhere odd. A second copy started with its own `-UserDataDir` is a
separate browser: it never joins the owner's open windows, and only its own processes (by PID)
are measured and stopped. Windows are asked to close first (so the browser releases its files),
then anything left is stopped.

`-Scenario` reads `tests/ram/scenarios.json` and sets profiles, tabs, the gap between tabs,
settle time, runs, pages and browser switches (`-UserDataDir` defaults to a new folder under
`%TEMP%`). It then, for each run, in a fresh folder:

1. makes the pictures of the page set (`pages/make-assets.ps1`, seed 7, about 2 MB, into a temp folder),
2. serves `tests/ram/pages` on `127.0.0.1` (a free port, loopback only; only the page files and
   pictures, everything else is 404),
3. opens one tab every `load_gap_sec` seconds, round-robin over the profiles; tab N of a profile is
   on host `siteN.localhost` (12 hosts = 12 distinct sites; ports alone would be one site, and
   Chromium sends `*.localhost` to 127.0.0.1 itself),
   Each start must finish before the next one (the first shows its window, later ones hand
   their tab over and exit); starting faster makes Chromium show "Xenon is unresponsive.
   Relaunch now?". A start that does not finish in 60 s stops the run (exit 4),
4. waits `settle_sec` (and `login_wait_sec` first for the report-only real-sites scenario),
5. samples the private working set of every process of this run (Task Manager "Memory") and
   the private footprint (commit) next to it, then stops the run and deletes its folder.

The report gives the median of the runs, the split by process type, the shared part (browser,
GPU, utility), the average tab memory per profile (a renderer carries no profile flag, so a
per-profile split is not possible from outside) and the verdict against the target and limit.

| Section of scenarios.json | Verdict |
|---|---|
| `scenarios` | gated: PASS under `target_mb`, WARN under `limit_mb`, FAIL over it (audit 5 runs these) |
| `reported` | `real-sites-reported`: Gmail, YouTube, Drive on TEST accounts you log in to in the temp windows (5 minutes to log in). Report only: one awake Gmail tab alone can be 150-300 MB |
| `probes` | the GPU and floor investigation of docs/performance.md 1.1b, report only |

A pass of `five-profiles-60` proves 800 MB for the synthetic page set only, not for real sites.

| Page (`pages/`) | What it loads |
|---|---|
| `article.html` | a long article with 10 local pictures (about 2 MB) |
| `list.html` | a 5,000-row table built by script |
| `app.html` | about 5 MB of JS objects and a canvas |
| `form.html` | a form with 20 fields (never typed into, so it may sleep) |
| `video.html` | a looping canvas animation in place of a video (no sound) |
| `blur.html` | the prototype's glass panels; `?blur=1` with backdrop blur, `?blur=0` solid |

More options:

| Option | Default | Meaning |
|---|---|---|
| `-Scenario` | none | A scenario id; implies `-Scripted` |
| `-ScenarioFile` | `tests/ram/scenarios.json` | Another scenario file (tests) |
| `-Runs` | from the scenario, else 1 | Fresh runs; the report uses the median |
| `-Gradual` | from the scenario | One start per tab instead of one per profile |
| `-BrowserSwitch` | none | Only `--force-gpu-mem-discardable-limit-mb=N`, `--force-gpu-mem-available-mb=N`, `--disable-gpu-rasterization`, `--disable-features=SpareRendererForSitePerProcess` |
| `-Pages` | from the scenario | The page folder (must be inside the repo) |

### GPU investigation commands (build 6, MISSING-5)

```powershell
$x = "$env:LOCALAPPDATA\ElectroGlobal\Xenon\Application\chrome.exe"
foreach ($id in 'probe-1x1-newtab','probe-5x3','probe-5x3-discard64','probe-5x3-available256','probe-5x3-nospare',
  'probe-5x3-norast','probe-5x3-egmemory-visible','probe-5x3-egmemory-hidden','probe-1x15','probe-5x12-blank',
  'probe-5x1-pages','probe-blur-on','probe-blur-off') {
  powershell -NoProfile -File tests/ram/ram-harness.ps1 -Browser eg -Scenario $id -Exe $x
}
```

