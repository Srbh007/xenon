# Xenon fonts

Purpose: the two typefaces of the Xenon look (docs/design.md §0 and §1), shipped inside the browser so no page loads a font from the network.

| File | Family | Source | Licence |
|---|---|---|---|
| PlusJakartaSans-Variable.woff2 | Plus Jakarta Sans, weights 200–800 | google/fonts `ofl/plusjakartasans/PlusJakartaSans[wght].ttf` (main, 1 Jan 2027) | SIL OFL 1.1, `OFL-PlusJakartaSans.txt` |
| GeistMono-Variable.woff2 | Geist Mono, weights 100–900 | google/fonts `ofl/geistmono/GeistMono[wght].ttf` (main, 1 Jan 2027) | SIL OFL 1.1, `OFL-GeistMono.txt` |

Neither licence names a Reserved Font Name, so the subset keeps the family names.

How they were made (fontTools 4.69, Latin, Latin-1, Latin Extended-A, general punctuation, euro and rupee signs, arrows, check mark; all OpenType features kept):

```
pyftsubset <font>.ttf --flavor=woff2 --layout-features='*' \
  --unicodes="U+0000-00FF,U+0100-017F,U+0131,U+0152-0153,U+02BB-02BC,U+02C6,U+02DA,U+02DC,U+0304,U+0308,U+0329,U+2000-206F,U+20AC,U+20B9,U+2122,U+2190-2193,U+2212,U+2215,U+2713,U+FEFF,U+FFFD"
```

After changing a file here, run `scripts/gen-tokens.ps1`: it writes them, with their licence text, into `browser/eg/patches/ui/webui-look.patch` as `chrome://resources/css/eg_fonts.css`.
