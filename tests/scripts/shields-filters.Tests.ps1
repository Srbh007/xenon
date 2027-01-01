# Purpose: lane 2 (P3-03..P3-05, P3-15) checks. The default filter lists in browser/eg/resources/filters/lists.json
# must equal kDefaultFilterLists in eg_prefs.h, every eg.shields.* and eg.filters.* pref of architecture section 6.1
# must be registered, and the Build 4 lane 2 patches must be in browser/eg/series.
. (Join-Path $PSScriptRoot '_helpers.ps1')

$listsJson = Join-Path $RepoRoot 'browser\eg\resources\filters\lists.json'
$prefsH = Join-Path $RepoRoot 'browser\eg\src\prefs\eg_prefs.h'
$prefsCc = Join-Path $RepoRoot 'browser\eg\src\prefs\eg_prefs.cc'

# Returns @{id; url} objects from the kDefaultFilterLists table, in order.
function Get-CppDefaultLists([string]$Header) {
    $text = [IO.File]::ReadAllText($Header)
    $m = [regex]::Match($text, 'kDefaultFilterLists\[\]\s*=\s*\{(.*?)\};', 'Singleline')
    if (-not $m.Success) { return @() }
    return @([regex]::Matches($m.Groups[1].Value, '\{\s*"([^"]+)"\s*,\s*"([^"]+)"\s*\}') |
            ForEach-Object { New-Object psobject -Property @{ id = $_.Groups[1].Value; url = $_.Groups[2].Value } })
}

Describe 'shields-filters' {
    It 'lists.json has the five default lists (P5-03 adds easylist-cookie) with eg-services https urls' {
        $j = [IO.File]::ReadAllText($listsJson) | ConvertFrom-Json
        (@($j.lists | ForEach-Object { $_.id }) -join ',') | Should Be 'easylist,easyprivacy,ublock-filters,ublock-unbreak,easylist-cookie'
        foreach ($l in $j.lists) {
            $l.url | Should Match ('^https://[^/]+/filters/' + [regex]::Escape($l.id) + '\.txt$')
            $l.enabled | Should Be $true
            $l.sha256 | Should Be ''
            $l.size_kb | Should Be 0
        }
    }
    It 'kDefaultFilterLists in eg_prefs.h equals lists.json' {
        $j = [IO.File]::ReadAllText($listsJson) | ConvertFrom-Json
        $want = @($j.lists | ForEach-Object { "$($_.id) $($_.url)" }) -join '; '
        $have = @(Get-CppDefaultLists $prefsH | ForEach-Object { "$($_.id) $($_.url)" }) -join '; '
        $have | Should Be $want
    }
    It 'no Helium or Google host in the default lists' {
        foreach ($l in @(Get-CppDefaultLists $prefsH)) {
            $l.url | Should Not Match 'helium|google|gstatic|gvt1'
        }
    }
    It 'every eg.shields.* and eg.filters.* pref of architecture 6.1 is declared and registered' {
        $arch = [IO.File]::ReadAllText((Join-Path $RepoRoot 'docs\architecture.md'))
        $names = @([regex]::Matches($arch, '\|\s*`(eg\.(?:shields|filters)\.[a-z_]+)`\s*\|') | ForEach-Object { $_.Groups[1].Value } | Sort-Object -Unique)
        $names.Count | Should Be 5
        $h = [IO.File]::ReadAllText($prefsH)
        $cc = [IO.File]::ReadAllText($prefsCc)
        foreach ($n in $names) {
            $m = [regex]::Match($h, 'inline constexpr char (k\w+)\[\] = "' + [regex]::Escape($n) + '";')
            $m.Success | Should Be $true
            $cc | Should Match ('Register\w+Pref\(\s*' + $m.Groups[1].Value + '\b')
        }
    }
    It 'the lane 2 patches are in browser/eg/series and exist' {
        $series = @(Get-Content -LiteralPath (Join-Path $RepoRoot 'browser\eg\series') | Where-Object { $_ -and -not $_.StartsWith('#') })
        foreach ($p in 'shields/adblock-engine.patch', 'shields/filter-list-updater.patch', 'shields/adblock-service.patch') {
            ($series -contains $p) | Should Be $true
            (Test-Path -LiteralPath (Join-Path $RepoRoot "browser\eg\patches\$p")) | Should Be $true
        }
        # Why: adblock-cxx ships shields/BUILD.gn, which names the new sources.
        $series.IndexOf('shields/adblock-cxx.patch') | Should BeLessThan $series.IndexOf('shields/adblock-engine.patch')
    }
}
