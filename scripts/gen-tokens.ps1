# Xenon token generator.
# Purpose: design/tokens.json is the single source; this writes design/tokens.css (EG pages)
# and browser/eg/src/ui/eg_color_tokens.h (native toolbar colours).
# Usage: gen-tokens.ps1          write both files
#        gen-tokens.ps1 -Check   write nothing; exit 1 if a file on disk differs
# Keep this file ASCII only: Windows PowerShell 5.1 reads BOM-less scripts as ANSI.
param([switch]$Check)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$utf8 = New-Object System.Text.UTF8Encoding($false)
$t = [IO.File]::ReadAllText((Join-Path $root 'design\tokens.json'), $utf8) | ConvertFrom-Json

# "rgba(0,0,0,.4)" -> "rgba(0, 0, 0, .4)"
function Format-Commas([string]$value) { $value -replace ',\s*', ', ' }

function Get-Declarations($group, [string]$prefix, [string]$indent) {
    foreach ($p in $group.PSObject.Properties) { "$indent--eg-$prefix$($p.Name): $($p.Value);" }
}

function Get-InlineDeclarations($group, [string]$prefix) {
    (Get-Declarations $group $prefix '') -join ' '
}

function Get-ThemeLines([string]$mode, [string]$indent) {
    foreach ($p in $t.color.$mode.PSObject.Properties) {
        $value = $p.Value
        if ($value -isnot [string]) {
            $value = $value.derived
            if ($p.Name -eq 'accent-hover') {
                if ($mode -eq 'light') { "$indent/* Why: hover is derived, so a user-chosen accent always gets a matching hover */" }
            }
        }
        "$indent--eg-$($p.Name): $value;"
    }
    foreach ($p in $t.shadow.$mode.PSObject.Properties) {
        "$indent--eg-shadow-$($p.Name): $(Format-Commas $p.Value);"
    }
}

function New-Css {
    $section = [string][char]0x00A7
    '/* Xenon design tokens.'
    '   Purpose: the only place colours, fonts, sizes, radius, shadows and motion live for every EG page.'
    '   GENERATED from design/tokens.json by scripts/gen-tokens.ps1. Do not edit; edit tokens.json.'
    '   Why: one change (or a Settings > Appearance choice at runtime) restyles every page and the toolbar. */'
    ''
    ':root {'
    '  /* Colours: light (default) */'
    Get-ThemeLines 'light' '  '
    ''
    '  /* Type */'
    "  --eg-font-ui: $($t.font.'family-ui');"
    "  --eg-font-mono: $($t.font.'family-mono');"
    '  --eg-font-scale: 1; /* Why: eg.theme.font_scale sets this (100% = 1) */'
    foreach ($p in $t.font.PSObject.Properties) {
        if ($p.Name -like 'size-*') { "  --eg-$($p.Name): calc($($p.Value) * var(--eg-font-scale));" }
        elseif ($p.Name -notlike 'family-*') { "  --eg-$($p.Name): $($p.Value);" }
    }
    ''
    '  /* Space */'
    Get-Declarations $t.space 'space-' '  '
    ''
    '  /* Density: comfortable (default) */'
    Get-Declarations $t.density.comfortable '' '  '
    ''
    '  /* Radius: normal (default) */'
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
    ''
    '  color-scheme: light dark;'
    '}'
    ''
    '/* Dark mode: system choice, unless the user picked a mode (eg.theme.mode sets data-eg-mode) */'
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
    "   In dark mode the browser writes the lighter shade of the chosen accent (contrast checked, design.md ${section}1). */"
}

# "surface-2" -> "Surface2", "text-muted" -> "TextMuted"
function ConvertTo-PascalCase([string]$name) {
    ($name -split '-' | ForEach-Object { $_.Substring(0, 1).ToUpperInvariant() + $_.Substring(1) }) -join ''
}

function ConvertTo-SkColor([string]$hex) {
    if ($hex -notmatch '^#[0-9A-Fa-f]{6}$') { throw "Not a #RRGGBB colour: '$hex'" }
    $h = $hex.ToUpperInvariant()
    "SkColorSetRGB(0x$($h.Substring(1, 2)), 0x$($h.Substring(3, 2)), 0x$($h.Substring(5, 2)))"
}

function New-Header {
    '// Copyright 2026 Electro Global. All rights reserved.'
    '// Use of this source code is governed by a BSD-style license that can be'
    '// found in the LICENSE file.'
    ''
    '// Xenon colour tokens for native (toolbar) code.'
    '// Purpose: the same light, dark and profile colours the EG pages use, as SkColor constants.'
    '// GENERATED from design/tokens.json by scripts/gen-tokens.ps1. Do not edit; edit tokens.json.'
    '// Derived colours (accent hover) are left out.'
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

$outputs = [ordered]@{
    'design\tokens.css'                   = (@(New-Css) -join "`n") + "`n"
    'browser\eg\src\ui\eg_color_tokens.h' = (@(New-Header) -join "`n") + "`n"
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
