# Purpose: tests for scripts/compose-series.ps1 (P0-2 A2, A3), run against a temp copy of browser/.
. (Join-Path $PSScriptRoot '_helpers.ps1')

Describe 'compose-series' {
    $files = 'scripts\compose-series.ps1', 'browser\helium\patches\series', 'browser\series-remove.txt', 'browser\eg\series'
    BeforeEach {
        $t = New-TempRoot $files
        $script = Join-Path $t 'scripts\compose-series.ps1'
        $out = Join-Path $t 'series.out'
        $remove = Join-Path $t 'browser\series-remove.txt'
        $eg = Join-Path $t 'browser\eg\series'
        $first = @(Get-Content (Join-Path $t 'browser\helium\patches\series') | Where-Object { $_ -and $_ -notmatch '#' })[0].Trim()
        # Why: these tests check compose logic, not today's EG patch list, so the temp copy starts with
        # no EG patches and no removals, and the expected count follows Helium's own series (it changes on every sync).
        Set-Content -LiteralPath $eg -Value '# EG patch series (empty in tests)' -Encoding ASCII
        Set-Content -LiteralPath $remove -Value '# removals (empty in tests)' -Encoding ASCII
        $n = @(Get-Content (Join-Path $t 'browser\helium\patches\series') | ForEach-Object { ($_ -replace '#.*$', '').Trim() } | Where-Object { $_ }).Count
    }
    AfterEach { Remove-TempRoot $t }

    It 'clean run exits 0 with final = helium - removed + eg' {
        $r = Invoke-Script $script @('-Out', $out)
        $r.Code | Should Be 0
        $r.Text | Should Match "final:\s+$n"
        @(Get-Content $out).Count | Should Be $n
    }
    It 'removal of a missing patch exits 1' {
        Add-Line $remove 'helium/core/no-such.patch # fake'
        $r = Invoke-Script $script @('-Out', $out)
        $r.Code | Should Be 1
        $r.Text | Should Match 'not in Helium.*no-such'
        Test-Path $out | Should Be $false
    }
    It 'missing eg patch exits 1' {
        Add-Line $eg 'ui/no-such.patch'
        $r = Invoke-Script $script @('-Out', $out)
        $r.Code | Should Be 1
        $r.Text | Should Match 'eg patch file missing.*no-such'
    }
    It 'duplicate eg entry exits 1' {
        $p = Join-Path $t 'browser\eg\patches\ui\a.patch'
        New-Item -ItemType File -Path $p -Force | Out-Null
        Add-Line $eg "ui/a.patch`nui/a.patch"
        $r = Invoke-Script $script @('-Out', $out)
        $r.Code | Should Be 1
        $r.Text | Should Match 'listed twice: eg/ui/a.patch'
    }
    It 'duplicate in the helium series exits 1' {
        Add-Line (Join-Path $t 'browser\helium\patches\series') $first
        $r = Invoke-Script $script @('-Out', $out)
        $r.Code | Should Be 1
        $r.Text | Should Match 'listed twice'
    }
    It 'commented removal line is ignored' {
        Add-Line $remove "# helium/core/no-such.patch # fake`n   # $first"
        $r = Invoke-Script $script @('-Out', $out)
        $r.Code | Should Be 0
        $r.Text | Should Match "final:\s+$n"
    }
    It 'an active removal drops exactly that patch' {
        Add-Line $remove "$first # test"
        $r = Invoke-Script $script @('-Out', $out)
        $r.Code | Should Be 0
        (@(Get-Content $out) -ccontains $first) | Should Be $false
    }
}
