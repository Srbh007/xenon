# Purpose: tests for scripts/gen-tokens.ps1 (P0-7a A2, A3). Stale cases run in a temp root.
. (Join-Path $PSScriptRoot '_helpers.ps1')

Describe 'gen-tokens' {
    It 'real repo: -Check exits 0' {
        (Invoke-Script (Join-Path $RepoRoot 'scripts\gen-tokens.ps1') @('-Check')).Code | Should Be 0
    }
    $files = 'scripts\gen-tokens.ps1', 'design\tokens.json', 'design\tokens.css', 'browser\eg\src\ui\eg_color_tokens.h'
    foreach ($stale in 'design\tokens.css', 'browser\eg\src\ui\eg_color_tokens.h') {
        It "stale $stale : -Check exits 1 and writes nothing" {
            $t = New-TempRoot $files
            try {
                $f = Join-Path $t $stale
                Add-Line $f '/* edited */'
                $before = [IO.File]::ReadAllText($f)
                $r = Invoke-Script (Join-Path $t 'scripts\gen-tokens.ps1') @('-Check')
                $r.Code | Should Be 1
                $r.Text | Should Match 'STALE'
                [IO.File]::ReadAllText($f) | Should BeExactly $before
            } finally { Remove-TempRoot $t }
        }
    }
    It 'changed colour in tokens.json: -Check exits 1, regenerate then exits 0' {
        $t = New-TempRoot $files
        try {
            $json = Join-Path $t 'design\tokens.json'
            $text = [IO.File]::ReadAllText($json)
            $new = ([regex]'#[0-9A-Fa-f]{6}').Replace($text, '#010203', 1)
            [IO.File]::WriteAllText($json, $new)
            $s = Join-Path $t 'scripts\gen-tokens.ps1'
            (Invoke-Script $s @('-Check')).Code | Should Be 1
            (Invoke-Script $s).Code | Should Be 0
            (Invoke-Script $s @('-Check')).Code | Should Be 0
        } finally { Remove-TempRoot $t }
    }
    It 'header has 13 light, 13 dark and 10 palette constants' {
        $h = [IO.File]::ReadAllText((Join-Path $RepoRoot 'browser\eg\src\ui\eg_color_tokens.h'))
        [regex]::Matches($h, 'SkColor kLight\w+ = SkColorSetRGB').Count | Should Be 13
        [regex]::Matches($h, 'SkColor kDark\w+ = SkColorSetRGB').Count | Should Be 13
        [regex]::Matches($h, '(?m)^\s+SkColorSetRGB\(0x[0-9A-F]{2}, 0x[0-9A-F]{2}, 0x[0-9A-F]{2}\),').Count | Should Be 10
    }
}
