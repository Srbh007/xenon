# Xenon branding sources (P1-09)

Placeholder source art. The first builds keep Helium's binary icons; nothing in this folder is
copied into the Chromium tree yet.

- `product_logo.svg`: placeholder Xenon mark (an "X" on the design accent `#0E7C66`,
  design/tokens.json `color.light.accent`). 256x256 viewBox, same layout as Helium's
  `browser/helium/resources/branding/product_logo.svg`.

## Files a designer must deliver to replace Helium's icons

Helium's lists say where each file lands (`browser/helium/resources/helium_resources.txt`,
`generate_resources.txt`, and `windows/resources/*.txt`):

| File (Helium name) | Size | Used for |
|---|---|---|
| `app_icon/raw.png` | 1024x1024 PNG, transparent corners | app icon; Helium generates 16, 24, 32, 48, 64, 128, 256 px and `app.ico` from it |
| `app_icon/file.png` | 1024x1024 PNG | document/PDF icon (`document.ico`) |
| `product_logo.png` | 128x128 PNG | About page, 100% scale |
| `product_logo_200.png` | 256x256 PNG | About page, 200% scale |
| `product_logo_white.png`, `product_logo_white_200.png` | 128 / 256 px | white variant (dark backgrounds) |
| `product_logo_22_mono.png` | 22x22 PNG, single colour | monochrome tray/menu icon |
| `product_logo.svg` | vector | WebUI logo |
| `product_logo.icon`, `product_logo_color.icon` | Chromium vector-icon text format | toolbar/menu vector icons |

## How the swap will land (later card)

Helium's resource copy runs after all patches (`windows/scripts/source.py` `copy_resources`),
so patches cannot replace these binaries. The swap is a step in `scripts/prepare-build-tree.ps1`
that copies this folder over `windows/helium-chromium/resources/branding/` once real PNGs exist.
Do not commit generated or hand-made binary icons until a designer has approved them.
