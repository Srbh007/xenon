# Purpose: the side rail's items (browser/eg/src/webui/shared/rail/eg_rail_routes.ts) must be the
# in_menu routes of browser/eg/src/ui/eg_routes.cc (architecture 5.1, R2): same ids, urls, labels,
# icons and order, each icon with a path. On a failure, edit both files together.
. (Join-Path $PSScriptRoot '_helpers.ps1')

# Returns the in_menu routes of eg_routes.cc as "id|url|label|icon" strings, in order.
function Get-CcMenuRoutes([string]$Text) {
    $re = '\{\s*"([^"]*)",\s*"([^"]*)",\s*"([^"]*)",\s*"([^"]*)",\s*"([^"]*)",\s*(true|false)\s*\}'
    $out = @()
    foreach ($m in [regex]::Matches($Text, $re)) {
        if ($m.Groups[6].Value -eq 'true') {
            $out += ($m.Groups[1].Value, $m.Groups[2].Value, $m.Groups[4].Value, $m.Groups[5].Value) -join '|'
        }
    }
    return $out
}

# Returns the RAIL_ROUTES entries of eg_rail_routes.ts as "id|url|label|icon" strings, in order.
function Get-TsRailRoutes([string]$Text) {
    $block = [regex]::Match($Text, '(?s)RAIL_ROUTES[^=]*=\s*\[(.*?)\];')
    if (-not $block.Success) { return @() }
    $re = "\{id: '([^']*)', url: '([^']*)', label: '([^']*)', icon: '([^']*)'\}"
    $out = @()
    foreach ($m in [regex]::Matches($block.Groups[1].Value, $re)) {
        $out += ($m.Groups[1].Value, $m.Groups[2].Value, $m.Groups[3].Value, $m.Groups[4].Value) -join '|'
    }
    return $out
}

# Returns one problem string per difference (empty when in sync).
function Get-RouteSyncProblems([string]$CcText, [string]$TsText) {
    $cc = @(Get-CcMenuRoutes $CcText)
    $ts = @(Get-TsRailRoutes $TsText)
    $problems = @()
    # Why count: an entry the regexes miss would otherwise be skipped silently.
    $ccAll = [regex]::Matches($CcText, '\{\s*"').Count
    $ccParsed = [regex]::Matches($CcText, '\{\s*"([^"]*)",\s*"([^"]*)",\s*"([^"]*)",\s*"([^"]*)",\s*"([^"]*)",\s*(true|false)\s*\}').Count
    if ($ccAll -ne $ccParsed) { $problems += "eg_routes.cc: $ccAll route entries, $ccParsed parsed" }
    $tsBlock = [regex]::Match($TsText, '(?s)RAIL_ROUTES[^=]*=\s*\[(.*?)\];').Groups[1].Value
    $tsAll = [regex]::Matches($tsBlock, '\{\s*id:').Count
    if ($tsAll -ne $ts.Count) { $problems += "eg_rail_routes.ts: $tsAll RAIL_ROUTES entries, $($ts.Count) parsed" }
    if ($cc.Count -eq 0) { $problems += 'eg_routes.cc: no in_menu routes found' }
    if ($ts.Count -eq 0) { $problems += 'eg_rail_routes.ts: no RAIL_ROUTES entries found' }
    $n = [Math]::Max($cc.Count, $ts.Count)
    for ($i = 0; $i -lt $n; $i++) {
        $want = if ($i -lt $cc.Count) { $cc[$i] } else { '(none)' }
        $have = if ($i -lt $ts.Count) { $ts[$i] } else { '(none)' }
        if ($want -ne $have) { $problems += "item ${i}: eg_routes.cc has $want, eg_rail_routes.ts has $have" }
    }
    $paths = [regex]::Match($TsText, '(?s)RAIL_ICON_PATHS[^=]*=\s*\{(.*?)\};').Groups[1].Value
    foreach ($icon in @($ts | ForEach-Object { ($_ -split '\|')[3] } | Select-Object -Unique)) {
        if ($paths -notmatch "(?m)^\s*$([regex]::Escape($icon)):\s*'") { $problems += "icon $icon has no path in RAIL_ICON_PATHS" }
    }
    return $problems
}

Describe 'eg-routes-sync' {
    $ccFile = Join-Path $RepoRoot 'browser\eg\src\ui\eg_routes.cc'
    $tsFile = Join-Path $RepoRoot 'browser\eg\src\webui\shared\rail\eg_rail_routes.ts'
    $cc = [IO.File]::ReadAllText($ccFile)
    $ts = [IO.File]::ReadAllText($tsFile)

    It 'rail items equal the in_menu routes of eg_routes.cc' {
        (@(Get-RouteSyncProblems $cc $ts) -join '; ') | Should Be ''
    }
    It 'finds the seven menu routes' {
        @(Get-CcMenuRoutes $cc).Count | Should Be 7
    }
    It 'a changed label is reported' {
        $bad = $ts.Replace("label: 'Memory'", "label: 'RAM'")
        (@(Get-RouteSyncProblems $cc $bad) -join '; ') | Should Match 'item 2: .*memory\|chrome://eg-memory\|RAM\|chip'
    }
    It 'a route dropped from the menu is reported' {
        $bad = $cc.Replace('"Shields", "Shields", "shield", true', '"Shields", "Shields", "shield", false')
        (@(Get-RouteSyncProblems $bad $ts) -join '; ') | Should Match 'item 3: eg_routes.cc has passwords'
    }
    It 'an entry in another format is reported' {
        $bad = $ts.Replace("{id: 'memory', url:", "{id: 'memory',  url:")
        (@(Get-RouteSyncProblems $cc $bad) -join '; ') | Should Match 'eg_rail_routes.ts: 7 RAIL_ROUTES entries, 6 parsed'
    }
    It 'an icon without a path is reported' {
        $bad = $ts.Replace("  home: 'M3", "  house: 'M3")
        (@(Get-RouteSyncProblems $cc $bad) -join '; ') | Should Match 'icon home has no path'
    }
}
