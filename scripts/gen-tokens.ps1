# Xenon token generator.
# Purpose: design/tokens.json is the single source; this writes design/tokens.css (EG pages),
# browser/eg/src/ui/eg_color_tokens.h (native toolbar colours) and
# browser/eg/patches/ui/webui-look.patch (tokens.css and the bundled fonts as chrome://resources/css/
# eg_tokens.css and eg_fonts.css, so every WebUI page, Chromium's own included, can use them).
# It also checks every contrast pair in tokens.json in both themes and fails on a weak one.
# Usage: gen-tokens.ps1          write the files
#        gen-tokens.ps1 -Check   write nothing; exit 1 if a file on disk differs or a pair fails
# Keep this file ASCII only: Windows PowerShell 5.1 reads BOM-less scripts as ANSI.
param([switch]$Check)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$utf8 = New-Object System.Text.UTF8Encoding($false)
$t = [IO.File]::ReadAllText((Join-Path $root 'design\tokens.json'), $utf8) | ConvertFrom-Json

# "rgba(0,0,0,.4)" -> "rgba(0, 0, 0, .4)"
function Format-Commas([string]$value) { $value -replace ',\s*', ', ' }

function Get-Declarations($group, [string]$prefix, [string]$indent) {
    foreach ($p in $group.PSObject.Properties) { "$indent--eg-$prefix$($p.Name): $(Format-Commas $p.Value);" }
}

function Get-InlineDeclarations($group, [string]$prefix) {
    (Get-Declarations $group $prefix '') -join ' '
}

function Get-ThemeLines([string]$mode, [string]$indent) {
    foreach ($p in $t.color.$mode.PSObject.Properties) {
        $value = $p.Value
        if ($value -isnot [string]) {
            $value = $value.derived
            if ($p.Name -eq 'accent-hover' -and $mode -eq 'light') {
                "$indent/* Why: hover is derived, so a user-chosen accent always gets a matching hover */"
            }
        }
        "$indent--eg-$($p.Name): $(Format-Commas $value);"
    }
    foreach ($p in $t.shadow.$mode.PSObject.Properties) {
        "$indent--eg-shadow-$($p.Name): $(Format-Commas $p.Value);"
    }
}

# Why: WCAG relative luminance, so the contrast rule in design.md is enforced, not just written down.
function Get-Luminance([string]$hex) {
    $sum = 0.0
    $weights = 0.2126, 0.7152, 0.0722
    for ($i = 0; $i -lt 3; $i++) {
        $v = [Convert]::ToInt32($hex.Substring(1 + 2 * $i, 2), 16) / 255.0
        if ($v -le 0.03928) { $v = $v / 12.92 } else { $v = [Math]::Pow(($v + 0.055) / 1.055, 2.4) }
        $sum += $weights[$i] * $v
    }
    $sum
}

function Get-ContrastFailures {
    foreach ($mode in 'light', 'dark') {
        foreach ($pair in $t.contrast.pairs) {
            $fg = $t.color.$mode.($pair[0]); $bg = $t.color.$mode.($pair[1]); $min = [double]$pair[2]
            if ($fg -notmatch '^#[0-9A-Fa-f]{6}$' -or $bg -notmatch '^#[0-9A-Fa-f]{6}$') {
                "contrast: $mode $($pair[0]) on $($pair[1]): both must be #RRGGBB"
                continue
            }
            $a = Get-Luminance $fg; $b = Get-Luminance $bg
            $ratio = ([Math]::Max($a, $b) + 0.05) / ([Math]::Min($a, $b) + 0.05)
            if ($ratio -lt $min) {
                'contrast: {0} {1} on {2} is {3:N2}:1, needs {4}:1' -f $mode, $pair[0], $pair[1], $ratio, $min
            }
        }
    }
}

function New-Css {
    $section = [string][char]0x00A7
    '/* Xenon design tokens.'
    '   Purpose: the only place colours, fonts, sizes, radius, shadows and motion live for every EG page.'
    '   GENERATED from design/tokens.json by scripts/gen-tokens.ps1. Do not edit; edit tokens.json.'
    '   Why: one change (or a Settings > Appearance choice at runtime) restyles every page and the toolbar.'
    '   The fonts ship with the browser: chrome://resources/css/eg_fonts.css (no network font loads). */'
    ''
    ':root {'
    '  /* Colours: light (default) */'
    Get-ThemeLines 'light' '  '
    ''
    '  /* Type: four sizes (13, 16, 20, 40); xs..xl are the older names of the same steps */'
    "  --eg-font-ui: $($t.font.'family-ui');"
    "  --eg-font-mono: $($t.font.'family-mono');"
    '  --eg-font-scale: 1; /* Why: eg.theme.font_scale sets this (100% = 1) */'
    foreach ($p in $t.font.PSObject.Properties) {
        if ($p.Name -like 'family-*' -or $p.Name -eq 'faces') { continue }
        if ($p.Value -isnot [string] -and $null -ne $p.Value.alias) { "  --eg-$($p.Name): var(--eg-$($p.Value.alias));" }
        elseif ($p.Name -like 'size-*') { "  --eg-$($p.Name): calc($($p.Value) * var(--eg-font-scale));" }
        else { "  --eg-$($p.Name): $($p.Value);" }
    }
    ''
    '  /* Space: 8px grid, 4px half-step for tight icon gaps */'
    Get-Declarations $t.space 'space-' '  '
    ''
    '  /* Density: comfortable (default) */'
    Get-Declarations $t.density.comfortable '' '  '
    ''
    '  /* Radius: normal (default); one radius per nesting level */'
    Get-Declarations $t.radius.normal 'radius-' '  '
    ''
    "  --eg-radius-full: $($t.radius.full);"
    ''
    '  /* Fixed sizes */'
    foreach ($p in $t.size.PSObject.Properties) {
        $name = "size-$($p.Name)"
        if ($p.Name -eq 'focus-ring') { $name = 'focus-ring' }
        "  --eg-${name}: $($p.Value);"
    }
    ''
    "  /* Profile palette (the $($t.color.'profile-palette'.Count) profile colours offered in the picker) */"
    $palette = @($t.color.'profile-palette')
    for ($i = 0; $i -lt $palette.Count; $i += 5) {
        $last = [Math]::Min($i + 5, $palette.Count) - 1
        '  ' + (($i..$last | ForEach-Object { "--eg-profile-$($_ + 1): $($palette[$_]);" }) -join ' ')
    }
    ''
    '  /* Motion and layout */'
    "  --eg-motion-fast: $($t.motion.fast);"
    "  --eg-motion-normal: $($t.motion.normal);"
    "  --eg-ease: $(Format-Commas $t.motion.ease);"
    Get-Declarations $t.layout '' '  '
    '  /* Why derived: the primary button and the active menu item follow a user-chosen accent */'
    '  --eg-accent-gradient: linear-gradient(135deg, var(--eg-accent), var(--eg-accent-2));'
    ''
    '  color-scheme: light dark;'
    '}'
    ''
    '/* Dark mode: system choice ("Match Windows"), unless the user picked a mode (eg.theme.mode sets'
    '   data-eg-mode; the browser also follows it, so prefers-color-scheme already matches on WebUI pages) */'
    '@media (prefers-color-scheme: dark) {'
    '  :root:not([data-eg-mode="light"]) {'
    Get-ThemeLines 'dark' '    '
    '  }'
    '}'
    ':root[data-eg-mode="dark"] {'
    Get-ThemeLines 'dark' '  '
    '}'
    ''
    '/* Density and radius choices (eg.theme.density, eg.theme.radius set these attributes) */'
    ":root[data-eg-density=`"compact`"] { $(Get-InlineDeclarations $t.density.compact '') }"
    ":root[data-eg-radius=`"sharp`"] { $(Get-InlineDeclarations $t.radius.sharp 'radius-') }"
    ":root[data-eg-radius=`"round`"] { $(Get-InlineDeclarations $t.radius.round 'radius-') }"
    ''
    '/* Accent: the browser writes the user''s or profile''s accent inline on :root (style="--eg-accent: ...")'
    '   at page load, so no rebuild is needed when the user changes it. Hover follows through color-mix().'
    "   Text in the accent colour uses --eg-accent-text, which keeps 4.5:1 in both themes (design.md ${section}1). */"
}

# Why a data: URI: our patches go through GNU patch, which cannot carry binary files, and a WebUI
# page must never load a font from the network. The OFL text travels inside the file it licenses.
function New-FontsCss {
    '/* Xenon fonts for every WebUI page: chrome://resources/css/eg_fonts.css.'
    '   GENERATED from design/tokens.json and design/fonts/ by scripts/gen-tokens.ps1. Do not edit.'
    '   Why data: URIs: the fonts ship inside the browser, so no page loads a font from the network. */'
    foreach ($face in $t.font.faces) {
        $licence = [IO.File]::ReadAllText((Join-Path $root "design\fonts\$($face.licence)"), $utf8).Replace("`r`n", "`n").TrimEnd()
        ''
        "/* $($face.family): $($face.file), SIL Open Font License 1.1. Licence text:"
        foreach ($line in $licence.Split("`n")) { ('   ' + $line.Replace('*/', '* /')).TrimEnd() }
        '*/'
        $bytes = [IO.File]::ReadAllBytes((Join-Path $root "design\fonts\$($face.file)"))
        '@font-face {'
        "  font-family: `"$($face.family)`";"
        '  font-style: normal;'
        "  font-weight: $($face.weight);"
        '  font-display: swap;'
        "  src: url(`"data:font/woff2;base64,$([Convert]::ToBase64String($bytes))`") format(`"woff2`");"
        '}'
    }
}

# Why a patch from the generator: the copy in the Chromium tree can never drift from tokens.json.
function New-NewFileHunk([string]$path, [string[]]$lines) {
    '--- /dev/null'
    "+++ b/$path"
    "@@ -0,0 +1,$($lines.Count) @@"
    foreach ($line in $lines) { "+$line" }
}

function New-LookPatch([string[]]$cssLines, [string[]]$fontLines) {
    '--- a/ui/webui/resources/css/BUILD.gn'
    '+++ b/ui/webui/resources/css/BUILD.gn'
    '@@ -26,6 +26,8 @@ preprocess_if_expr("preprocess") {'
    '   in_files = ['
    '     "action_link.css",'
    '     "chrome_shared.css",'
    '+    "eg_fonts.css",'
    '+    "eg_tokens.css",'
    '     "spinner.css",'
    '     "text_defaults_md.css",'
    '     "text_defaults.css",'
    New-NewFileHunk 'ui/webui/resources/css/eg_fonts.css' $fontLines
    New-NewFileHunk 'ui/webui/resources/css/eg_tokens.css' $cssLines
}

# "surface-2" -> "Surface2", "text-muted" -> "TextMuted"
function ConvertTo-PascalCase([string]$name) {
    ($name -split '-' | ForEach-Object { $_.Substring(0, 1).ToUpperInvariant() + $_.Substring(1) }) -join ''
}

function ConvertTo-SkColor([string]$value) {
    if ($value -match '^#[0-9A-Fa-f]{6}$') {
        $h = $value.ToUpperInvariant()
        return "SkColorSetRGB(0x$($h.Substring(1, 2)), 0x$($h.Substring(3, 2)), 0x$($h.Substring(5, 2)))"
    }
    if ($value -match '^rgba\(\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,\s*([\d.]+)\s*\)$') {
        $a = [int][Math]::Round([double]::Parse($Matches[4], [Globalization.CultureInfo]::InvariantCulture) * 255)
        $parts = $a, [int]$Matches[1], [int]$Matches[2], [int]$Matches[3] | ForEach-Object { '0x{0:X2}' -f $_ }
        return "SkColorSetARGB($($parts -join ', '))"
    }
    throw "Not a #RRGGBB or rgba() colour: '$value'"
}

function New-Header {
    '// Copyright 2026 Electro Global. All rights reserved.'
    '// Use of this source code is governed by a BSD-style license that can be'
    '// found in the LICENSE file.'
    ''
    '// Xenon colour tokens for native (toolbar) code.'
    '// Purpose: the same light, dark and profile colours the EG pages use, as SkColor constants.'
    '// GENERATED from design/tokens.json by scripts/gen-tokens.ps1. Do not edit; edit tokens.json.'
    '// Derived colours (accent hover) are left out; rgba() tokens keep their alpha.'
    ''
    '#ifndef CHROME_BROWSER_EG_UI_EG_COLOR_TOKENS_H_'
    '#define CHROME_BROWSER_EG_UI_EG_COLOR_TOKENS_H_'
    ''
    '#include "third_party/skia/include/core/SkColor.h"'
    ''
    'namespace eg::tokens {'
    foreach ($mode in 'light', 'dark') {
        ''
        foreach ($p in $t.color.$mode.PSObject.Properties) {
            if ($p.Value -is [string]) {
                "inline constexpr SkColor k$(ConvertTo-PascalCase $mode)$(ConvertTo-PascalCase $p.Name) = $(ConvertTo-SkColor $p.Value);"
            }
        }
    }
    ''
    $palette = @($t.color.'profile-palette')
    "inline constexpr SkColor kProfilePalette[$($palette.Count)] = {"
    foreach ($hex in $palette) { "    $(ConvertTo-SkColor $hex)," }
    '};'
    ''
    '}  // namespace eg::tokens'
    ''
    '#endif  // CHROME_BROWSER_EG_UI_EG_COLOR_TOKENS_H_'
}

$failures = @(Get-ContrastFailures)
foreach ($f in $failures) { Write-Output $f }
if ($failures.Count -gt 0) { exit 1 }

$css = @(New-Css)
$fonts = @(New-FontsCss)
$outputs = [ordered]@{
    'design\tokens.css'                      = ($css -join "`n") + "`n"
    'browser\eg\src\ui\eg_color_tokens.h'    = (@(New-Header) -join "`n") + "`n"
    'browser\eg\patches\ui\webui-look.patch' = (@(New-LookPatch $css $fonts) -join "`n") + "`n"
}

$stale = $false
foreach ($relative in $outputs.Keys) {
    $path = Join-Path $root $relative
    if ($Check) {
        # Line endings are ignored so a CRLF checkout does not count as a change.
        $same = (Test-Path $path) -and
            ([IO.File]::ReadAllText($path, $utf8).Replace("`r`n", "`n") -ceq $outputs[$relative])
        if (-not $same) {
            Write-Output "STALE: $relative (run scripts/gen-tokens.ps1)"
            $stale = $true
        }
    }
    else {
        [IO.Directory]::CreateDirectory((Split-Path -Parent $path)) | Out-Null
        [IO.File]::WriteAllText($path, $outputs[$relative], $utf8)
        Write-Output "wrote $relative"
    }
}
if ($stale) { exit 1 }
exit 0
