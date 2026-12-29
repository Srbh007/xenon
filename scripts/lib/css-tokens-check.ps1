# Purpose: enforce design rules 1 and 2 (tokens only; animate only transform/opacity) on EG CSS files.
# Why: Stylelint is not set up yet, and this needs no npm install, so the rules are enforced from day one.
# Output: one "path:line: rule: text" string per finding. Exit code 1 when there is any finding.
param(
    [Parameter(Mandatory = $true)][string[]]$Path,
    [string]$Root = (Get-Location).Path
)
$ErrorActionPreference = 'Stop'

# Why: comments and string contents must not trigger findings; blanking them (keeping newlines) keeps line numbers right.
function Hide-CommentsAndStrings([string]$Css) {
    $pattern = '(?s)/\*.*?(\*/|$)|"(\\.|[^"\\\r\n])*"|''(\\.|[^''\\\r\n])*'''
    return [regex]::Replace($Css, $pattern, {
            param($m)
            $blank = [regex]::Replace($m.Value, '[^\r\n]', ' ')
            # Why: a quoted font name must still count as "a value that is not a token".
            if ($m.Value.StartsWith('/*')) { $blank } else { '""' + $blank.Substring(2) }
        })
}

# Why: commas inside var() or cubic-bezier() do not separate transitions.
function Split-TopLevel([string]$Value) {
    $parts = @(); $depth = 0; $start = 0
    for ($i = 0; $i -lt $Value.Length; $i++) {
        $c = $Value[$i]
        if ($c -eq '(') { $depth++ }
        elseif ($c -eq ')') { $depth-- }
        elseif ($c -eq ',' -and $depth -eq 0) { $parts += $Value.Substring($start, $i - $start); $start = $i + 1 }
    }
    $parts += $Value.Substring($start)
    return $parts
}

# Why: in the shorthand the property can sit anywhere, so drop everything that is timing and see what is left.
function Get-TransitionProperty([string]$Item) {
    $rest = $Item
    while ($rest -match '[\w-]+\([^()]*\)') { $rest = $rest -replace '[\w-]+\([^()]*\)', ' ' }
    $timing = '^(ease|ease-in|ease-out|ease-in-out|linear|step-start|step-end|allow-discrete|normal|-?[\d.]+m?s)$'
    $words = @($rest.Trim() -split '\s+' | Where-Object { $_ -and $_ -notmatch $timing })
    # Why: CSS defaults the property to "all" when it is left out.
    if ($words.Count -eq 0) { return 'all' }
    return $words[0].ToLowerInvariant()
}

# Why: one place for the rules, so every declaration is judged the same way.
function Test-Declaration([string]$Property, [string]$Value) {
    $rules = @()
    $bare = ($Value -replace '!\s*important', '').Trim()
    $wide = '^(inherit|initial|unset|revert|none)$'
    $token = '^(var\(\s*--eg-[\w-]+\s*\)[\s/]*)+$'
    # Why: W1 covers every way to write a colour: hex, the colour functions and the common named colours.
    $named = '(?<![\w-])(black|white|red|green|blue|yellow|orange|purple|pink|gray|grey|silver|maroon|navy|teal|olive|lime|aqua|fuchsia|cyan|magenta|brown|gold|indigo|violet)(?![\w-])'
    $colourProp = '(^|-)(color|background|border|outline|fill|stroke|shadow|caret|accent|decoration)'
    if ($Value -match '#[0-9a-fA-F]{3,8}(?![\w-])' -or $Value -match '(?<![\w-])(rgba?|hsla?|hwb|lab|lch|oklab|oklch|color)\(' -or
        ($Property -match $colourProp -and $Value -match $named)) {
        $rules += 'tokens-only (raw colour)'
    }
    # Why: the font shorthand carries a family too, so it must be a token as a whole.
    if (($Property -eq 'font-family' -or $Property -eq 'font') -and $bare -notmatch $token -and $bare -notmatch $wide) {
        $rules += 'tokens-only (font-family)'
    }
    # Why: a literal 0 (square corners) needs no token; any other value does.
    $radiusOk = '^((var\(\s*--eg-[\w-]+\s*\)|0(px|%)?)[\s/]*)+$'
    if ($Property -match '^border(-[a-z]+)*-radius$' -and $bare -notmatch $radiusOk -and $bare -notmatch $wide) {
        $rules += 'tokens-only (radius)'
    }
    if ($Property -match '^(-webkit-)?transition(-property)?$' -and $bare -notmatch $wide) {
        foreach ($item in (Split-TopLevel $bare)) {
            if ($Property -like '*-property') { $name = $item.Trim().ToLowerInvariant() }
            else { $name = Get-TransitionProperty $item }
            if (@('transform', 'opacity', 'none') -notcontains $name) {
                $rules += "motion (transitions '$name'; only transform or opacity)"
                break
            }
        }
    }
    return $rules
}

$count = 0
$rootFull = (Resolve-Path -LiteralPath $Root).ProviderPath.TrimEnd('\')
foreach ($file in $Path) {
    $full = (Resolve-Path -LiteralPath $file).ProviderPath
    $shown = $full
    if ($full.StartsWith($rootFull + '\', [StringComparison]::OrdinalIgnoreCase)) {
        $shown = $full.Substring($rootFull.Length + 1).Replace('\', '/')
    }
    $raw = [IO.File]::ReadAllText($full, [Text.Encoding]::UTF8)
    $css = Hide-CommentsAndStrings $raw
    $lines = $raw -split "`n"
    # Why: a chunk ending in "{" is a selector (so "#add {" is not a colour); only ";" or "}" chunks are declarations.
    foreach ($m in [regex]::Matches($css, '[^{};]+(?=[;}]|$)')) {
        $decl = [regex]::Match($m.Value, '(?s)^\s*(--[\w-]+|-?[a-zA-Z][\w-]*)\s*:\s*(.*?)\s*$')
        if (-not $decl.Success) { continue }
        $line = $css.Substring(0, $m.Index + $decl.Groups[1].Index).Split("`n").Count
        foreach ($rule in (Test-Declaration $decl.Groups[1].Value.ToLowerInvariant() $decl.Groups[2].Value)) {
            "${shown}:${line}: ${rule}: $($lines[$line - 1].Trim())"
            $count++
        }
    }
}
if ($count -gt 0) { exit 1 }
exit 0
