# Xenon · Performance (performance.md)
Version 1 · 30 Dec 2026. Every number here is checked by a script (audits.md). Budgets are never loosened to make a build pass. A miss is fixed, or gets a dated exception in memory.md.

## 1. Budgets
### 1.1 RAM (the main promise; tests/ram/ram-harness.ps1, owner's PC, median of 3 runs)
"RAM" = the sum of the private working set (**Working Set - Private**, Task Manager "Memory") of **every** Xenon process (browser, GPU, network, utility, renderers, extensions). The budget gate, the toolbar meter and the harness all use this same number (architecture §10). The harness also records the private footprint (private commit, what Chromium's Performance Manager uses on Windows) next to it; the verdict uses the private working set (B6-D1).
| Scenario | Target | Hard limit (release blocks) |
|---|---|---|
| 1 profile, new tab page only | ≤ 250 MB | 350 MB |
| 5 profiles open, 3 live tabs, the rest asleep | ≤ 700 MB | 900 MB |
| **5 profiles × 12 tabs (60), awake cap 6, offline page set, one tab every 3 s, 3 min settle (`five-profiles-60`, build 6 R5)** | **≤ 800 MB** | **900 MB** |
| **15 profiles open, 5 live tabs, 40 sleeping** | **≤ 1.0 GB** | **1.3 GB** |
| 20 profiles open, 5 live tabs, 60 sleeping | ≤ 1.3 GB | 1.5 GB |
| Budget kept: 30 minutes of normal use with a 1 GB budget | ≤ 1.1 GB peak (10% spike allowed for ≤ 10 s) | 1.3 GB |
| Cost of one sleeping tab | ≤ 2 MB | 5 MB |
| Cost of one open profile window with every tab asleep (no extension processes) | ≤ 40 MB | 60 MB |

`five-profiles-60` runs on the synthetic offline page set `tests/ram/pages` (article with 2 MB of pictures, 5,000-row list, 5 MB JS app, 20-field form, canvas animation), one host per site (`site1.localhost` … `site12.localhost`), in a temporary user-data folder. A pass proves 800 MB for that set only. `real-sites-reported` (Gmail, YouTube, Drive on test accounts) is reported, never gated: one awake Gmail tab alone can be 150–300 MB. No extensions are installed in the test profiles (MISSING-6).

### 1.1b Measured 2 Jan 2027 on the owner's PC (build 5)
Installed build 5 (`%LOCALAPPDATA%\ElectroGlobal\Xenon\Application\chrome.exe`, 159.0.8154.112), test copies with their own temporary user-data folder (never the owner's profiles), `tests/ram/ram-harness.ps1 -Scenario <id>`, Working Set - Private in MB, median of 5 samples per run. Runs: 3 for the 1-window cases, 1 for the 5-window cases (the PC had 0.4–5 GB of 15.8 GB free while the owner worked, so fewer heavy runs; under memory pressure Windows trims working sets, so the 5-window numbers are if anything low: compare the footprint column, which trimming does not lower). Tabs load one every 1 s (probes) or 3 s (`five-profiles-60`); settle 45 s (probes) or 180 s.

| Case (scenario id) | Total | Browser | GPU | Renderers | Utility | Footprint | Processes |
|---|---|---|---|---|---|---|---|
| (a) 1 window, new tab page (`probe-1x1-newtab`, 3 runs: 148 / 143 / 145) | **145** | 30 | 75 | 31 | 7 | 208 | 7 |
| 5 windows × 1 article tab (`probe-5x1-pages`) | 389 | 59 | 240 | 77 | 10 | 501 | 12 |
| 5 × 12 `about:blank`, all loaded (`probe-5x12-blank`) | 809 | 92 | 177 | 527 | 12 | 1,356 | 66 |
| **5 × 12 page set, all 60 awake (`five-profiles-60`, build 5 has no awake cap)** | **2,142 (FAIL vs 800 / 900)** | 106 | 286 | 1,734 | 14 | 2,865 | 65 |
| (b) 5 windows × 3 tabs of the page set (`probe-5x3`, two separate runs: 977, 930; split from the 930 run) | ~953 | 69 | 258 (262 in the 977 run) | 590 | 11 | 1,130 | 22 |
| (c) = (b) + `--force-gpu-mem-discardable-limit-mb=64` | 929 | 67 | 258 | 592 | 11 | 1,129 | 21 |
| (b) + `--force-gpu-mem-available-mb=256` | 926 | 67 | 248 | 599 | 11 | 1,122 | 21 |
| (b) + spare renderer off (`--disable-features=SpareRendererForSitePerProcess`) | 911 | 67 | 249 | 583 | 11 | 1,101 | 20 |
| (d) = (b) + chrome://eg-memory as the visible tab of window 1 | 975 | 72 | 293 | 597 | 11 | 1,171 | 22 |
| (d) = (b) + chrome://eg-memory as a hidden tab of window 1 | 942 | 69 | 266 | 595 | 11 | 1,141 | 21 |
| (e) = (b) + `--disable-gpu-rasterization` (comparison only, not recommended) | 1,044 | 68 | **379** | 586 | 11 | 1,249 | 21 |
| 1 window × 15 tabs of the page set (`probe-1x15`, 3 runs: 676 / 679 / 681) | 679 | 41 | 168 | 458 | 9 | 871 | 22 |
| Glass page, backdrop blur 32/40 px (`probe-blur-on`, 3 runs: 169 / 171 / 171) | 171 | 29 | 116 | 15 | 8 | 237 | 8 |
| Same page, solid panels (`probe-blur-off`, 3 runs: 139 / 135 / 141) | 139 | 28 | 87 | 15 | 8 | 205 | 7 |

What the numbers say:
- **The floor with every hidden tab asleep (5 × 12)** cannot be forced from outside on build 5 (it has no awake cap and its sleep timers are longer than the run). Its parts are measured: 5 windows with one awake page each = 389 MB; a sleeping (discarded) tab has no renderer, only its browser-side tab (budget ≤ 2 MB, §1.1). So 5 × 12 with 6 awake ≈ 389 + one more awake tab (15–130 MB by page) + 55 × ≤ 2 MB ≈ **0.40–0.63 GB**, under 800 MB, if build 6 really keeps only 6 tabs awake. Every tab awake is 2.1 GB: the awake cap (B6-D13) is what meets the target, not the GPU levers.
- **GPU process**: about 75 MB for one window, and it grows with what the visible tabs show, per window: 5 windows each showing a picture-heavy article = 240 MB; 5 windows of blank tabs = 177 MB; 1 window with the same 15 tabs = 168 MB vs 258 MB in 5 windows (≈ +22 MB per extra window). Run-to-run noise of a 5-window run is about ±25 MB in total (the two (b) runs: 977 and 930). With 1 run each, the discardable limit of 64 MB (GPU 258 → 258), `--force-gpu-mem-available-mb=256` (GPU 248) and spare renderer off (one renderer fewer, total 911) cannot be told apart from that noise. Keep the 64 MB limit (cheap, caps a bad case) but expect little from it.
- **Software rasterization explains the owner's 380–527 MB GPU (MISSING-5, likely cause, not proven)**: with GPU rasterization off, the same 5 × 3 set puts the GPU process at 379 MB (+120 MB), because tiles become bitmaps held in the GPU process. If the owner's `chrome://gpu` shows "Rasterization: Software only" or the GPU is blocklisted, that is the cause; if it says "Hardware accelerated", the cause is the live pages (many windows with video or big images). `chrome://gpu` "GPU memory buffer" and tile numbers were **not read**: reading a browser page needs remote debugging, which the harness refuses on purpose.
- **Glass cost (B6-D14)**: one page with the prototype's backdrop blur costs **+29 MB of GPU** (+32 MB total) over the same page solid, median of 3 runs each. That is over the 10 MB bar, so per D14 L23 records it and the join drops the blur (CSS only).
- An EG page (chrome://eg-memory) visible instead of hidden: about +27 MB of GPU and +33 MB total (one run each).

**"Why 0.6 GB with one profile?"** The number is the sum of **all** Xenon processes, not one profile's. The shared part alone is about 110 MB before any page (case (a): browser 30, GPU 75, utility 7), plus about 30 MB for the new tab page's renderer. Every real page adds its own renderer (15–130 MB each in the page set, more for Gmail or YouTube), and the GPU process grows with the windows and what they show (75 MB → 240–290 MB with five windows of pages). So one profile with a few real tabs, some of them in their own windows, reaches 0.6 GB; build 6 puts hidden tabs to sleep (awake cap 6) and shows the shared part separately (D25).

### 1.2 Speed
| What | Target | How measured |
|---|---|---|
| Cold start to a usable window | ≤ 1.2 s | `tests/perf/startup.ps1`, 5 runs, median |
| Warm start | ≤ 0.5 s | same |
| Profile switch (open a closed profile) | ≤ 400 ms | e2e timer |
| Sleeping tab wake after hover (DM1) | usable ≤ 1 s | e2e on 5 sites |
| Speedometer 3 score | ≥ 97% of Chrome stable on the same PC | median of 3 |
| Page load with Shields (top-30 list) | ≤ Chrome's time | e2e timing |
| Idle CPU with 20 profiles, everything asleep | < 1% | 2 minutes, average |
| Ad-blocker check per request | ≤ 0.1 ms p95 | engine benchmark |
| Login on a new PC, 50 profiles restored (DM6) | ≤ 5 minutes | e2e |

### 1.3 Size and disk
| What | Budget |
|---|---|
| Installer | ≤ 140 MB |
| Disk cache per profile | ≤ 40 MB (`eg.memory.profile_cache_mb`) |
| Disk cache, all profiles together | ≤ 2 GB (`eg.memory.total_cache_mb`) |
| 50 profiles on disk in total (cache + data) | ≤ 6 GB (the owner's laptop has 9 GB free) |

### 1.4 eg-sync server
| What | Budget |
|---|---|
| `GET /v1/vaults/{uuid}/objects/{id}` p95 | ≤ 150 ms |
| `PUT …/objects/{id}` p95 (1 MB object, conditional) | ≤ 400 ms |
| Sync engine RAM per syncing profile (Helium loopback server in memory) | measured in Phase 3; budget set from that |
| Server RAM | ≤ 128 MB |
| Uptime | 99.5% a month |

### 1.5 EG pages (chrome://eg-*)
First paint ≤ 300 ms; ≤ 1 call to the browser on load (one Mojo call returns the whole page's data, rule S6); no polling faster than every 2 s; JS per page ≤ 150 KB.

## 2. Speed rules S1–S9, read for a browser
| # | Rule | How we apply it |
|---|---|---|
| S1 | Minify and compress | EG pages are built with Chromium's WebUI build (minified, packed into the .pak). eg-sync and eg-services send gzip or brotli |
| S2 | Async | EG pages load their data after first paint; the browser never blocks the UI thread on disk or network |
| S3 | Chunked | Big lists (50 profiles × tabs) render in a virtual list |
| S4 | Preload | Hover-wake (DM1) is a preload of the tab |
| S4b | Pre-cache | Filter lists are cached on disk (24 h TTL); installers are immutable on the CDN |
| S5 | Lazy | Profile windows load extensions only when opened |
| S6 | Fewer calls | One Mojo call per page load; sync downloads only namespaces whose version changed |
| S7 | No loops | The budget check runs every 10 s and on each tab switch, never in a tight loop; every retry has a cap and backoff |
| S8 | Low server load | eg-sync serves blobs straight from SQLite with no per-request recompute |
| S9 | Merged crons | One `server-maintenance` cron (architecture §7) |

## 3. Caching table
See architecture.md §9 (one table, one method per row, TTL first, no Redis).

## 4. Top-30 site list (tests/sites/top30.json)
Gmail (2 accounts), Google Drive, Docs, Sheets, Meet (camera, mic, screen share), YouTube (play, ads blocked), WhatsApp Web, Google Account settings, Bing, Outlook web, Zoho Mail, Amazon.in, Flipkart, an HDFC/ICICI/SBI login page (load only, no login), Paytm, IRCTC, GST portal, Income Tax portal, LinkedIn, Instagram, Facebook, X, Netflix (DRM play: best effort, not counted in 30/30 until D14 is done), Spotify web, GitHub, ChatGPT, Claude, Canva, Notion, Electro Global's own site and CRM. The owner can add more.
