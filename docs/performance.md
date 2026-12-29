# Xenon · Performance (performance.md)
Version 1 · 30 Dec 2026. Every number here is checked by a script (audits.md). Budgets are never loosened to make a build pass. A miss is fixed, or gets a dated exception in memory.md.

## 1. Budgets
### 1.1 RAM (the main promise; tests/ram/ram-harness.ps1, owner's PC, median of 3 runs)
"RAM" = the sum of the private working set of **every** Xenon process (browser, GPU, network, utility, renderers, extensions). The budget logic, the toolbar meter and the harness all use this same number (architecture §10).
| Scenario | Target | Hard limit (release blocks) |
|---|---|---|
| 1 profile, new tab page only | ≤ 250 MB | 350 MB |
| 5 profiles open, 3 live tabs, the rest asleep | ≤ 700 MB | 900 MB |
| **15 profiles open, 5 live tabs, 40 sleeping** | **≤ 1.0 GB** | **1.3 GB** |
| 20 profiles open, 5 live tabs, 60 sleeping | ≤ 1.3 GB | 1.5 GB |
| Budget kept: 30 minutes of normal use with a 1 GB budget | ≤ 1.1 GB peak (10% spike allowed for ≤ 10 s) | 1.3 GB |
| Cost of one sleeping tab | ≤ 2 MB | 5 MB |
| Cost of one open profile window with every tab asleep (no extension processes) | ≤ 40 MB | 60 MB |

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
