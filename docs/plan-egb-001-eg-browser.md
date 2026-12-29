# EGB-001 · Xenon (Electro Global's browser) · decision doc

Status: Plan written, 30 Dec 2026 → Approved 30 Dec 2026 ("approved, make the phase plan properly")
Owner: Electro Global · Planner: Claude Opus 5.5

## Goal (owner's words, 30 Dec 2026)
"Our own Chrome": Google and Bing search, Gmail and Google accounts working, saved passwords like Brave, Chrome-style profiles (up to 50), no bloat or ads, fast, and **at most about 1 GB RAM even with 15–20 profiles open**. Log in once and all my data comes back.

## 0. Details that matter (brainstorm)
| ID | Detail | Why the owner cares | Acceptance criterion |
|---|---|---|---|
| DM1 | Hovering a sleeping tab for 300 ms starts waking it | Sleeping tabs feel instant, so the RAM budget isn't felt | Given a sleeping tab, when hovered 300 ms then clicked, it is usable within 1 s on a normal site |
| DM2 | Profile switcher with type-to-search (Ctrl+Shift+M, type "off…" → Office) | With 50 profiles, scrolling a list is slow | Given 50 profiles, a typed match opens in ≤ 2 keystrokes + Enter |
| DM3 | Each profile has its own window colour and name in the title bar | You always know which Gmail you're in, and never send from the wrong one | Every profile window shows its colour and name |
| DM4 | Gmail, WhatsApp Web and any pinned tab never sleep | Mail and chat notifications keep arriving | A pinned tab stays live after 1 hour under memory pressure |
| DM5 | RAM meter in the toolbar shows total use and "saved by sleeping" | Proof that the 1 GB promise holds | The meter matches the RAM test harness within ±10% |
| DM6 | Log in to the EG account once on a new PC → all profiles, bookmarks and passwords come back | No re-setup after a format or new laptop | A fresh install restores 50 profiles' data in ≤ 5 minutes |

## Decisions
**D1 · The engine is Chromium, through a fork of Helium. No new engine.**
Why: Gmail, banking and every other site must work exactly as in Chrome, and security fixes must land within about a day. Helium usually ships Chrome's security fixes within about 1 day (checked: 158.0.8127.88, .107 and 159.0.8154.112 each reached Helium the day after Chrome). Major versions can lag longer (D15). A new engine in Rust, Go or any new language would take years and would not run Gmail and banking reliably. Servo (Rust) and Ladybird are not ready for daily banking use.

**D2 · Language for each part. The language does not make the browser fast; the engine does.**
| Part | Language | Why |
|---|---|---|
| Browser changes (passwords, profiles, RAM budget) | C++ (Chromium patches) | Chromium is C++. Any change inside it must be C++ |
| Built-in ad blocker | Rust (Brave's `adblock-rust`) | The fastest open-source blocker; Brave runs it once for all profiles. Chromium already builds Rust |
| Settings and profile pages | TypeScript (Chromium WebUI) | Chromium's own pages use it |
| Sync server (log in once, data comes back) | Go | Small, fast and cheap to run; one binary on a small VPS |
| Build pipeline | Bash/PowerShell + GitHub Actions | Free Windows runners on a public repo, chained stages as helium-windows does |

**D3 · Builds run on GitHub Actions in a public repo (owner, 30 Dec 2026: "yes use github"; no AWS account).** Free GitHub-hosted Windows runners, the build split into about 10 chained stages of ≤ 6 h each with the build cache carried between them, as helium-windows does. Code is GPL-3.0 anyway; secrets stay in GitHub Actions secrets. AWS Amplify was ruled out: it builds websites in small Linux containers. Trade-off: one build may take most of a day (measured on the first build), so the ≤ 3-day security target still holds. Earlier idea, kept for the record: The host type is decided in P0-5: a Windows Server Spot machine (Windows licence cost goes into Q4), or a Linux cross-build with a packaged Windows SDK (Helium's `rbe-win-linux-workers.patch` suggests it builds Windows on Linux workers).
Why: the laptop has 16 GB RAM, an i5-1245U and 9 GB free disk. A Chromium build needs 32–64 GB RAM, 16+ cores and 150+ GB disk. A large EC2 Spot machine runs only during a build (estimate: about 2–3 hours and roughly $5–15 per build, measured in Phase 0).

**D4 · Passwords use Chromium's built-in password manager, the same one Brave shows.**
Why: it needs no extension process, so it adds about 0 MB per profile. We remove Helium's `disable-password-manager.patch` and turn address autofill back on.

**D5 · The ad blocker is native (Rust), not the uBlock extension.**
Why: uBlock runs once per profile (about 50–80 MB each), which is about 1 GB for 15 profiles. A native engine is one copy shared by all profiles (about 30–50 MB in total).

**D6 · One RAM budget across all profiles (default 1 GB).**
When total use goes over the budget, the least recently used tab in any profile sleeps. Pinned tabs never sleep (DM4). A sleeping tab costs about 0 MB.
Honest limit: 1 GB holds about 4–6 live tabs in total. 15 profiles with 5 live tabs: about 0.9–1.3 GB. 20 profiles: about 1.0–1.5 GB (estimates, measured in Phase 3).

**D7 · Sync uses our own EG account and Go server, end-to-end encrypted.**
Why: Google allows Chrome Sync only for Google Chrome (since 15 March 2021). Helium has a custom sync backend (`helium/core/sync/*`). We connect it to our Go server; how it plugs in is decided in D13. The data is encrypted on the PC with a random key that is wrapped by the owner's passphrase, so the server can't read passwords (architecture.md §4.2).

**D8 · Importing from Chrome covers all profiles at once.**
Helium already includes Brave's Chrome importer (`brave/chrome-importer-files.patch`, `brave/custom-importer.patch`); we extend it to read every Chrome profile in one go. Bookmarks, history and settings come over this way. Passwords come from each profile's CSV export (an OS prompt per profile), because Chrome encrypts them on Windows so that other programs can't read them. Logins (cookies) cannot be moved for the same reason, so each Gmail is logged in once by hand.

**D9 · Safety without Google Safe Browsing.**
Helium builds without Safe Browsing (`safe_browsing_mode=0`). We use secure DNS on by default (Quad9, which blocks malware domains) and add malware and phishing filter lists to the native blocker.

**D10 · Licence.** The Helium code is GPL-3.0. Private or company use is fine. If we give the browser to people outside the company, we must publish our changed source.

**D11 · We take Helium's source, not the Helium app (owner, 30 Dec 2026).**
Helium's patch files are copied into `browser/helium/` (read-only) and pinned in `browser/upstream.lock`. Our changes go in `browser/eg/`. Patches we drop are listed in `browser/series-remove.txt` with a reason. We run our own copy of helium-services (eg-services), so the browser never depends on imput's servers. Why: we fully own the code and the servers, and weekly upstream updates still merge cleanly.

**D12 · Fully custom design (owner, 30 Dec 2026).**
Every colour, size and radius lives in `design/tokens.json`. Settings → Appearance changes them at runtime (accent, mode, density, radius, font size, per-profile colour). See design.md.

**D13 · How sync plugs into the browser. DECIDED 30 Dec 2026 (P0-3): option (a), a native provider host.** One browser-wide `EgAccountService` + a thin `kEgNative` host per profile; Helium's engine, vault and crypto stay unchanged; the extension provider flag stays off. Evidence: docs/research/p0-sync-provider.md.
Original question:
Chromium syncs per profile, but F51 promises one EG login for all profiles. Helium's provider is an extension, and an extension process in every profile would break the RAM budget. Options: (a) a browser-level C++ sync service, keyed in Local State, that feeds each profile's sync backend (no extension process; preferred); (b) Helium's provider extension, made event-driven so it doesn't stay in memory. P0-3 reads Helium's provider API and picks one.

**D14 · Netflix and DRM. Researched 30 Dec 2026 (P0-9):** castLabs' free EVS covers only Electron. A custom Chromium needs their paid 3PL route (an audit plus Google's approval; no public price, contact 3pl@castlabs.com). Without it, Netflix gives errors or about 720p and Prime plays in SD. Ships as best effort; the owner decides whether to ask for a quote (Q7). Original note: Widevine comes from Google's component updater, and a browser that isn't VMP-signed (castLabs EVS) gets lower resolution or licence errors on Netflix and similar services. P0-9 checks the cost of VMP signing. Until it's done, DRM is "best effort" and is not in AC1.

**D15 · When Helium is slow, we rebase ourselves.** Helium shipped Chrome security fixes within about a day, but on 30 Dec it was still on 159, two weeks after Chrome 160. Lag is measured from the Chrome stable release date (chromiumdash) to our stable release. If Helium lags a security fix by more than 3 days, or a major version by more than 7, we apply the security fixes on our own build (cherry-picked Chromium fixes). `upstream-watch` raises this automatically.

**D16 · Code signing. Researched 30 Dec 2026 (P0-8):** Microsoft Artifact Signing (formerly Trusted Signing) is **not available to companies in India**. Recommended: an OV certificate from SSL.com with its key in Azure Key Vault Premium (Central India, HSM), signed in CI with AzureSignTool. About $690 in year 1 and about $190 a year after, plus GST. The certificate's O= must be the exact legal company name, because the updater checks it. Waits for the owner's OK (Q6). Original note: Microsoft's Trusted Signing (now Artifact Signing) may not accept a company in India. P0-8 checks this. The fallback is an OV code-signing certificate in a cloud HSM (for example Azure Key Vault or DigiCert KeyLocker).

## Not possible (told to the owner)
- Chrome's "Sign in to Chrome" and Google Sync: Google blocks all non-Chrome browsers.
- 15–50 tabs all live in 1 GB: no browser can do that. The budget works by sleeping tabs.
- Moving Chrome's logged-in sessions: Windows encryption prevents it.

## Open questions (owner)
- Q1. Is it for you only, or for the team too? This decides signing, the update server and the GPL source release.
- Q2. Do you need passwords on your phone? If yes, add Phase 6 (Vaultwarden plus the Bitwarden app).
- Q3. Name: **Xenon** (owner, 30 Dec 2026). Note: a small Windows browser for AI agents also uses the name "Xenon Browser"; fine for team-only use, and recheck before any public release. Domain still open.
- Q4. Answered: no AWS; builds on free GitHub Actions. Only cost left: one small VPS for eg-services and eg-sync (about $5–10 a month), chosen as Q8.
- Q8. Which VPS provider for the server (eg-services now, eg-sync in Phase 4)? Needed before the first real deploy, not before.
- Q6. OK to buy the OV code-signing certificate plus Azure Key Vault (about $690 in year 1, $190 a year after)? (D16)
- Q7. Ask castLabs for a VMP (DRM) quote, or skip HD Netflix? (D14)
- Q5. Which language did you mean by "Blood"? (If it was Zig, Mojo or V: not usable inside Chromium, see D2.)
