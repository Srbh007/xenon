# Xenon · Product requirements (prd.md)
Version 1 · 30 Dec 2026 · Owner: Electro Global · Planner: Claude Opus 5.5
Status: Gate 1 approved 30 Dec 2026 (owner approved the plan)
Build 6 (2 Jan 2027, docs/waves/build-6.md): code written in lanes, not yet built on GitHub or installed. Status per feature in §3.10.

## 0. Details that matter (the small things the user feels but doesn't see)
| ID | Detail | Why the user cares | Acceptance criterion |
|---|---|---|---|
| DM1 | A sleeping tab starts waking when the mouse rests on it for 300 ms | The RAM budget isn't felt; tabs seem always ready | Hover 300 ms then click: the page is usable in ≤ 1 s on a normal site |
| DM2 | Profile switcher with type-to-search (Ctrl+Shift+M) | With 50 profiles, no scrolling | Any profile opens in ≤ 2 letters + Enter |
| DM3 | Every profile window has its own colour and name in the title bar | You always know which Gmail you're in, and never mail from the wrong one | The colour and name are visible in every window of that profile |
| DM4 | Pinned tabs, and tabs playing audio or with a call, never sleep | Gmail, WhatsApp and Meet keep working | A pinned tab is still live after 1 hour under memory pressure |
| DM5 | A RAM meter in the toolbar shows "using 0.9 GB · saved 3.2 GB" | Proof the promise holds | It matches the RAM harness within ±10% |
| DM6 | Log in to the EG account on a new PC and everything comes back | No re-setup after a format | 50 profiles restored in ≤ 5 minutes |
| DM7 | Links from other apps open in the right profile (rule per domain, e.g. `*.electroglobal.in` → Office) | No "logged into the wrong Gmail" | A rule-matched link opens in its profile 10/10 times |
| DM8 | Copying a link removes tracking junk (`utm_*`, `fbclid`, `gclid`) | Clean links to share on WhatsApp | The copied URL has no tracking parameters; the page still opens |
| DM9 | A tab with half-typed text never sleeps | No lost form text | A tab with an edited form field is skipped by the budget |
| DM10 | Passwords fill only after you click the field (never silently) | Fake look-alike pages can't grab passwords unseen | No fill without a user click or keypress |
| DM11 | On battery, tabs sleep sooner (2 min instead of 5 from build 6; was 5 instead of 15) | Longer laptop battery | The battery rule applies within 1 minute of unplugging |
| DM12 | Sleeping tabs show a slightly faded icon (only the icon fades; the title text keeps full contrast) | You can see what's live at a glance | The faded state matches the real sleep state |
| DM13 | Ctrl+Shift+T also brings back closed windows and slept tabs, with scroll position | Mistakes are cheap | The last 25 closed items restore with their scroll position |
| DM14 | Viewing saved passwords asks for Windows Hello / PIN first | Someone at your desk can't read them | Show, copy and export all ask Windows Hello first |

## 1. What and for whom
A fast, clean Windows browser for the owner (and the team, if Q1 says so). It runs every site Chrome runs, saves passwords like Brave, keeps up to 50 Chrome-style profiles, blocks ads, and stays near 1 GB of RAM with 15 profiles open.

**How it is made:** we take the useful source code from Helium (its patch set on top of Chromium), change it our way, and build our own browser from that source. We never install or ship the Helium app. Owner, 30 Dec 2026: "We take Helium's code, not install Helium, modify it our way."

**How we know it worked:**
- The owner uses it as the only browser for 2 weeks without going back to Chrome.
- The RAM test passes: 15 profiles open with 5 live tabs uses ≤ 1.0 GB (hard limit 1.3 GB).
- Chrome security fixes reach the owner's PC within 3 days.

## 2. Users and where they use it
- The owner, on a Windows 11 laptop (16 GB RAM, low disk), all day, many Gmail accounts, often in a hurry.
- Maybe the team (Q1): the same build, each with their own EG account.

## 3. Features (every feature we plan; P = phase)
### 3.1 Browsing (core)
| ID | Feature | P |
|---|---|---|
| F1 | Every site works as in Chrome (Gmail, YouTube, Drive, Meet camera and mic, WhatsApp Web, banking). Netflix-type DRM is best effort until VMP signing (D14) | 1 |
| F2 | Tabs, tab groups, tab search, split view (two tabs side by side) | 1 |
| F3 | Vertical tabs (on or off in settings) | 5 |
| F4 | Recent-tab cycling (Ctrl+Tab goes to the last used tab, from Helium) | 1 |
| F5 | Reader mode, picture-in-picture, middle-click autoscroll | 1 |
| F6 | Session restore after a crash or restart, per profile | 1 |
| F7 | Clean new-tab page: search box, quick links, clock. No news, no ads | 2 |
| F8 | Full-page screenshot from the menu | 5 |
| F9 | Page translate (Helium's translate, no Google account needed) | 1 |

### 3.2 Search
| ID | Feature | P |
|---|---|---|
| F10 | Google by default; Bing, DuckDuckGo, Brave Search, Kagi built in | 1 |
| F11 | Quick engine switch: type `b ` for Bing, `g ` for Google, `y ` for YouTube | 1 |
| F12 | Bangs (`!w` Wikipedia, `!a` Amazon), native, from Helium | 1 |
| F13 | Default search engine can differ per profile | 2 |

### 3.3 Profiles
| ID | Feature | P |
|---|---|---|
| F14 | Up to 50 profiles, each with its own cookies, passwords, history, extensions; each has a permanent `eg_profile_id` | 2 |
| F15 | Colour, name and icon per profile; colour in the title bar (DM3) | 2 |
| F16 | Profile manager page `chrome://eg-profiles`: search, groups (Work, Personal, Clients), RAM per profile, open, close, delete | 2 |
| F17 | Quick switcher with search (DM2) | 2 |
| F18 | Link rules per domain → profile (DM7) | 2 |
| F19 | "Open link in profile…" in the right-click menu | 2 |
| F20 | Profile lock with Windows Hello (optional per profile) | 5 |
| F21 | Profiles to open at startup (pick a set) | 2 |
| F22 | Containers inside one profile (from Helium) | 1 |
| F23 | Temporary profile that wipes itself when closed | 5 |

### 3.4 Passwords and autofill
| ID | Feature | P |
|---|---|---|
| F24 | Save and fill passwords, the same password page as Brave and Chrome | 2 |
| F25 | Passkeys | 2 |
| F26 | Strong password generator | 2 |
| F27 | Weak and reused password check (local) | 2 |
| F28 | Leaked password check, private: only the first 5 characters of a hash leave the PC (HaveIBeenPwned) | 5 |
| F29 | Windows Hello before show, copy or export (DM14) | 2 |
| F30 | Import and export CSV; import from every Chrome profile at once | 2 |
| F31 | Addresses autofill (on); cards autofill (off by default, can turn on) | 2 |
| F32 | Fill only after a click (DM10) | 2 |

### 3.5 Shields (ads, trackers, privacy)
| ID | Feature | P |
|---|---|---|
| F33 | Native ad and tracker blocker (Rust), one engine for all profiles | 3 |
| F34 | Filter lists: EasyList, EasyPrivacy, uBlock filters, malware and phishing lists, Indian regional list; updated every 24 h | 3 |
| F35 | Cookie-banner blocking | 5 |
| F36 | YouTube ads blocked (scriptlets) | 3 |
| F37 | Per-site Shields switch in the address bar (on, off, strict) | 5 |
| F38 | Fingerprint protection (from Helium's noise patches) | 1 |
| F39 | HTTPS-only mode, Global Privacy Control, third-party cookies blocked | 1 |
| F40 | Secure DNS by default (Quad9) | 1 |
| F41 | Clean copied links (DM8) | 5 |
| F42 | Notifications and autoplay blocked unless allowed | 1 |
| F43 | Clear data on exit (per profile option) | 1 |

### 3.6 Memory (RAM)
| ID | Feature | P |
|---|---|---|
| F44 | One RAM budget for all profiles (default 750 MB from build 6, was 1 GB; can change, 512 MB to 8 GB) | 3 |
| F45 | Least recently used tab sleeps first, across all profiles | 3 |
| F46 | Never-sleep rules: pinned, audio, call, form text, and a per-tab "keep awake" (DM4, DM9) | 3 |
| F47 | Hover-wake (DM1) | 3 |
| F48 | RAM meter in the toolbar (DM5) and page `chrome://eg-memory` (per profile and tab) | 3 |
| F49 | Battery mode: sleep sooner, lower frame rate on battery (DM11) | 3 |
| F50 | Disk cache cap: 40 MB per profile and 2 GB in total (the owner's disk is low) | 3 |

### 3.7 EG account and sync
| ID | Feature | P |
|---|---|---|
| F51 | EG account: log in once, all profiles' bookmarks, passwords, settings and link rules come back (DM6) | 4 |
| F52 | End-to-end encryption: a random key wrapped by your passphrase, plus a printable 24-word recovery key; the server can't read anything | 4 |
| F53 | Choose what syncs (passwords, bookmarks, history, settings, open tabs) | 4 |
| F54 | Devices list; sign a lost laptop out remotely | 4 |
| F55 | Local encrypted backup file (`.egbak`) for all profiles, saved to any drive | 4 |
| F56 | Passwords on the phone (Vaultwarden + Bitwarden app), only if Q2 = yes | 6 |

### 3.8 Look and settings (custom design)
| ID | Feature | P |
|---|---|---|
| F57 | Settings → Appearance: accent colour, light, dark or system, density (compact or comfortable), corner radius, font size | 2 |
| F58 | Every colour comes from one tokens file; changing a token changes the toolbar and every EG page | 2 |
| F59 | Per-profile accent colour | 2 |
| F60 | Toolbar layout: show or hide buttons (RAM meter, Shields, profiles, downloads) | 5 |
| F61 | All EG options in one place: Settings → EG (memory, shields, profiles, sync, appearance) | 2 |

### 3.9 Updates, safety and trust
| ID | Feature | P |
|---|---|---|
| F62 | Signed installer and auto-update; beta and stable channels | 1 |
| F63 | No telemetry. Crash reports off unless the user turns them on | 1 |
| F64 | Our own services replace Helium's servers (updates, extension downloads, filter lists) | 1 |
| F65 | Chrome Web Store extensions install normally | 1 |
| F66 | "About" shows the Chromium version and days behind Chrome stable | 1 |

### 3.10 Build 6 status (2 Jan 2027; "written" = code in its lane, checked locally, not yet compiled on GitHub or tried on the owner's PC)
| Feature | Build 6 change | Status |
|---|---|---|
| F7 | Own new tab page `chrome://eg-newtab`: greeting with the Google first name, date and time, fakebox search, Google/Bing switch, Shortcuts row (add, edit, drag, remove; max 12), Most visited row (max 8), Profiles / Memory / Shields cards, Xenon-built bar (Gmail, Images, apps grid, profile photo menu) | written |
| F10 | Google is the default for new and unchosen profiles, Bing second; the user can still change it (owner: "by default I need Google search engine only") | written |
| F16 | eg-profiles in the page shell with the rail; Google email and photo per profile; "Open all" per group | written |
| F37 | Shields pill with this tab's blocked count; blocked counter wired and kept per day (week on the NTP and eg-shields) | written |
| F44 | Budget default 750 MB, awake cap 6 tabs across all profiles | written |
| F45 | Checks every 10 s and on each tab switch; unfocused windows sleep after 2 min, hidden tabs after 5 | written |
| F46 | Active tab of every window never sleeps; never-sleep list unchanged | written |
| F47 | Unchanged | done (build 5) |
| F48 | eg-memory shows a "Shared (browser, GPU, network)" line apart from per-profile tabs; awake cap control | written |
| F57–F59 | Unchanged tokens; native views drop blur (solid colours) | written |
| F60 | Xenon menu button, Shields pill and commands button in the toolbar | written |
| F61 | Settings → Xenon: "Use my Google account name and photo" (on by default), search engine segment, Start-up / Privacy / Look and feel cards | written |
| Profiles (F14, F30) | Google name, email and photo per profile read from the profile's own Google cookies (no Chrome sign-in); imported Chrome profiles bring their email and photo from Chrome's local files | written |
| RAM target | 5 profiles × 12 tabs under 800 MB (limit 900 MB), private working set of all Xenon processes, synthetic pages, median of 3 | not measured yet (after install) |

Cookies from Chrome cannot be imported (app-bound encryption): log in once per profile; Xenon opens Google sign-in with the email pre-filled.

## 4. Out of scope (parked, with date)
- Mac, Linux, Android, iPhone builds: parked 30 Dec 2026, revisit after Phase 5.
- Google Chrome Sync and "Sign in to Chrome": not possible (Google blocks it for non-Chrome browsers).
- A built-in VPN, crypto wallet, AI sidebar, rewards, news feed: never (bloat).
- Moving Chrome's logged-in sessions: not possible (Windows encryption); each Gmail is logged in once.

## 5. Acceptance (whole product)
- AC1: the top-30 site list (performance.md §4) works, including logins, uploads, camera and mic. DRM services are best effort (D14).
- AC2: the RAM budget table in performance.md passes on the owner's PC.
- AC3: nothing on the network goes to a host that isn't in architecture.md §8 (network allowlist).
- AC4: each Chrome security release reaches our stable channel within 3 days of its Chrome stable date (chromiumdash), with Helium's release or our own rebase (D15).
- AC5: all seven audits in audits.md pass before each stable release.

## 6. Product type
A desktop app (Windows 11, x64 first, arm64 later) plus a small private backend (eg-sync, eg-services). There are no public web pages, so the SEO standard doesn't apply. The EG account page is `noindex`.

## 7. Open questions
Q1 team or self · Q2 phone passwords · Q3 name · Q4 monthly cloud budget · Q5 "Blood" language. These are tracked in plan-egb-001.
