# Xenon · start here

Our own fast, clean Windows browser. It's built from Chromium plus Helium's source code (we take the code, we don't install Helium), changed our way.

## What it will do
- Every site works like in Chrome: Gmail, YouTube, banking, WhatsApp Web, Meet.
- Passwords are saved like in Brave, and Windows Hello asks before they're shown.
- Up to 50 Chrome-style profiles, each with its own colour and a quick search switcher.
- Ads and trackers are blocked by one built-in engine shared by all profiles.
- **About 1 GB of RAM with 15 profiles open:** unused tabs sleep and wake when you hover over them.
- Log in to your EG account on a new PC and everything comes back, encrypted so only you can read it.
- Colours, dark mode, density, corners and font size can all be changed in Settings → Appearance.

## Where things are
| I want to… | Open |
|---|---|
| See every feature | docs/prd.md |
| See the plan and the phase we're in | docs/plans/egb-001-implementation.md and docs/task.md |
| See how it's built (folders, data, routes, settings) | docs/architecture.md |
| Change colours or fonts | design/tokens.json (or Settings → Appearance in the browser) |
| See the RAM and speed promises | docs/performance.md |
| Run the audits | docs/audits.md → `./scripts/audit.ps1 -Level quick` |
| See why a decision was made | docs/plan-egb-001-eg-browser.md and docs/memory.md |

## How a release reaches your PC
Helium update → our patches applied → built on GitHub Actions (not on the laptop) → tests and audits → signed → beta → 24 hours later stable → your browser updates itself.
