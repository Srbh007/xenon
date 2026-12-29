# Xenon · Audits made easy (audits.md)
Version 1 · 30 Dec 2026. Based on eg-how-to-execute-and-test §8, read for a desktop browser.

## The one command
```powershell
./scripts/audit.ps1 -Level quick     # about 15 minutes: run before every beta
./scripts/audit.ps1 -Level full      # about 90 minutes: run before every stable release
```
It writes **one report**, `audits/<date>-report.md`, with a traffic light per audit:
```
Xenon 0.24.0.1 (Chromium 160.0.8195.45) · 2027-01-08
 1 Static ............ 🟢 PASS  0 errors
 2 CTO review ........ 🟢 PASS  APPROVE (Opus, fresh)
 3 Security .......... 🟢 PASS  signed · 0 unknown hosts · 1 day behind Chrome
 4 Light (axe + page speed) 🟡 WARN  eg-memory contrast 4.3:1 on one label
 5 Performance ....... 🟢 PASS  15 profiles = 0.94 GB (target 1.0)
 6 Design ............ 🟢 PASS
 7 Websites work ..... 🟢 PASS  30/30
Release: BLOCKED until every audit is 🟢 (🟡 needs a fix or a dated exception)
```
A red or yellow line always names the file or site and what to do. The owner only needs to read this one page.

## The seven audits
| # | Audit | In simple words | What runs | Pass | Quick | Full |
|---|---|---|---|---|---|---|
| 1 | **Static** | Is the code clean? | `clang-format --dry-run`, `gn check` on changed patches; `go vet`, `staticcheck`, `gofmt`; ESLint, Stylelint (tokens only), `tsc --noEmit` on pages; `gitleaks` | 0 errors | ✔ | ✔ |
| 2 | **CTO review** | Did we build what the plan says, safely? | Fresh Opus reviewer gets the release diff, plan lines, rule IDs (rules.md), and checks the eg-how-to-execute-and-test §5.2 list | APPROVE, no open BLOCKER/MAJOR | — | ✔ |
| 3 | **Security** | Is it safe to use for Gmail and banking? | (a) `signtool verify /pa /all` on every .exe and .dll; (b) **patch lag**: days from the Chrome stable release (chromiumdash) to our stable release, for both the security fix and the major version (D15); (c) **network check**: 10 minutes idle with `--log-net-log`, every host compared to tests/network/allowlist.json; (d) eg-sync and eg-services: nginx edge TLS grade A, HSTS, only ports 80 (redirect) and 443 public (8081/8082 bound to localhost), rate limits on every auth route, refresh-token reuse detection, `govulncheck`; (e) password store: Windows Hello gate works, no password in logs | All green; lag ≤ 3 days | a, b, c | all |
| 4 | **Light audit (accessibility + page speed)** | Are our own pages fast and usable for everyone? | **axe-core** on every `chrome://eg-*` page, light and dark, through Playwright; a **page-load trace** for each page (first paint, JS size, Mojo calls); contrast check on 3 sample accents. Lighthouse can't open `chrome://` pages, so it runs only if we ever add a real web page | axe: 0 serious or critical; performance.md §1.5 budgets | axe | all |
| 5 | **Performance** | Does it keep the RAM and speed promise? | `tests/ram/ram-harness.ps1` (all scenarios in performance.md §1.1), `tests/perf/startup.ps1`, Speedometer 3 against Chrome, idle CPU, eg-sync load test (k6, 20 users) | Every budget in performance.md | short RAM run + startup | everything, 3 runs |
| 6 | **Design** | Does it look right and match the rules? | Screenshots of every EG page at 800, 1280, 1920 px and 200% zoom, light and dark, plus the toolbar with 3 profile colours → fresh reviewer with the design.md §3 checklist (ui-design-hallmarks) | Every rule met | — | ✔ |
| 7 | **Websites work** | Does every site work like Chrome? | Playwright on tests/sites/top30.json: page loads, login page appears, video plays, camera and mic prompt, upload works, no console crash; ad count before and after Shields | 30/30 | top 10 | top 30 |

SEO audit: does not apply (no public pages; the eg-account page is `noindex`).

## Patch-lag rule (audit 3b)
Lag = days from the first Chrome stable release we don't have (chromiumdash, Windows) to today. ≤ 3 days = PASS. More than 3 days = FAIL once a release exists (`windows/release.json`). Before the first release it is a WARN, because nothing is installed yet; the next upstream sync or a D15 self-rebase is then due.

## Order and rules (same as the company SOP)
1. Run in order 1 → 7. Fix every finding, then **re-run that audit**. An audit passes only on its re-run.
2. Results go into `docs/memory.md` with the date (one line per audit).
3. Never loosen a budget to pass. Fix it, or write a dated exception with an owner and a fix date.
4. After all seven: one click-through by the owner (open profiles, Gmail, save a password, watch the RAM meter).

## What the owner checks by hand (5 minutes)
- [ ] The browser opens, and Gmail is logged in on 2 profiles
- [ ] It saves and fills a password; Windows Hello asks before showing it
- [ ] The RAM meter shows under 1 GB with your usual profiles open
- [ ] A YouTube video plays without ads
- [ ] "About" says "0–3 days behind Chrome"
