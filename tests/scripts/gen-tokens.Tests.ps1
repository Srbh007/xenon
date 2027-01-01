# Purpose: tests for scripts/gen-tokens.ps1 (P0-7a A2, A3). Stale cases run in a temp root.
. (Join-Path $PSScriptRoot '_helpers.ps1')

Describe 'gen-tokens' {
    It 'real repo: -Check exits 0' {
        (Invoke-Script (Join-Path $RepoRoot 'scripts\gen-tokens.ps1') @('-Check')).Code | Should Be 0
    }
    $files = @('scripts\gen-tokens.ps1', 'design\tokens.json', 'design\tokens.css', 'browser\eg\src\ui\eg_color_tokens.h',
        'browser\eg\patches\ui\webui-look.patch') +
        @(Get-ChildItem -LiteralPath (Join-Path $RepoRoot 'design\fonts') -File | ForEach-Object { "design\fonts\$($_.Name)" })
    foreach ($stale in 'design\tokens.css', 'browser\eg\src\ui\eg_color_tokens.h', 'browser\eg\patches\ui\webui-look.patch') {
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
            # Why accent-2: white text on #010203 still passes the contrast check.
            $new = ([regex]'(?<="accent-2": ")#[0-9A-Fa-f]{6}').Replace($text, '#010203', 1)
            [IO.File]::WriteAllText($json, $new)
            $s = Join-Path $t 'scripts\gen-tokens.ps1'
            (Invoke-Script $s @('-Check')).Code | Should Be 1
            (Invoke-Script $s).Code | Should Be 0
            (Invoke-Script $s @('-Check')).Code | Should Be 0
        } finally { Remove-TempRoot $t }
    }
    It 'header has 17 opaque and 10 translucent colours per theme, and 10 palette constants' {
        $h = [IO.File]::ReadAllText((Join-Path $RepoRoot 'browser\eg\src\ui\eg_color_tokens.h'))
        [regex]::Matches($h, 'SkColor kLight\w+ = SkColorSetRGB').Count | Should Be 17
        [regex]::Matches($h, 'SkColor kDark\w+ = SkColorSetRGB').Count | Should Be 17
        [regex]::Matches($h, 'SkColor kLight\w+ = SkColorSetARGB').Count | Should Be 10
        [regex]::Matches($h, 'SkColor kDark\w+ = SkColorSetARGB').Count | Should Be 10
        [regex]::Matches($h, '(?m)^\s+SkColorSetRGB\(0x[0-9A-F]{2}, 0x[0-9A-F]{2}, 0x[0-9A-F]{2}\),').Count | Should Be 10
    }
    It 'a weak contrast pair fails -Check and names the pair' {
        $t = New-TempRoot $files
        try {
            $json = Join-Path $t 'design\tokens.json'
            $text = [IO.File]::ReadAllText($json).Replace('"text-muted": "#423B5E"', '"text-muted": "#C8C4D6"')
            [IO.File]::WriteAllText($json, $text)
            $r = Invoke-Script (Join-Path $t 'scripts\gen-tokens.ps1') @('-Check')
            $r.Code | Should Be 1
            $r.Text | Should Match 'contrast: light text-muted on bg'
        } finally { Remove-TempRoot $t }
    }
    It 'fonts patch: tokens.css copy and both fonts as data: URIs, no network URL' {
        $p = [IO.File]::ReadAllText((Join-Path $RepoRoot 'browser\eg\patches\ui\webui-look.patch'))
        $p | Should Match '\+\+\+ b/ui/webui/resources/css/eg_tokens\.css'
        [regex]::Matches($p, 'data:font/woff2;base64,').Count | Should Be 2
        $p | Should Not Match 'url\(\s*["'']?https?:'
    }
}
