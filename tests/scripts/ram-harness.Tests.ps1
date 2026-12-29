# Purpose: tests for tests/ram/ram-harness.ps1 (P0-6). Read-only: never starts or stops a browser.
. (Join-Path $PSScriptRoot '_helpers.ps1')

Describe 'ram-harness' {
    $script = Join-Path $RepoRoot 'tests\ram\ram-harness.ps1'
    $t = New-TempRoot @()

    It 'missing browser exits 3 with a message' {
        $r = Invoke-Script $script @('-Browser', 'eg', '-Exe', 'nothere.exe', '-Samples', '1', '-OutDir', $t)
        $r.Code | Should Be 3
        $r.Text | Should Match 'not running'
        @(Get-ChildItem $t).Count | Should Be 0
    }
    It 'contains no process control or AppData reads' {
        [IO.File]::ReadAllText($script) | Should Not Match 'Stop-Process|taskkill|Start-Process|AppData|\.Kill\('
    }
    if (Get-Process chrome -ErrorAction SilentlyContinue) {
        It 'running chrome: JSON and md, total > 0, parts add up' {
            $r = Invoke-Script $script @('-Browser', 'chrome', '-Samples', '1', '-OutDir', $t)
            $r.Code | Should Be 0
            @(Get-ChildItem $t -Filter '*.md').Count | Should Be 1
            $j = Get-Content (Get-ChildItem $t -Filter '*.json').FullName -Raw | ConvertFrom-Json
            ($j.total_mb -gt 0) | Should Be $true
            $sum = ($j.by_type.PSObject.Properties | Measure-Object -Property Value -Sum).Sum
            ([Math]::Abs($sum - $j.total_mb) -le 1) | Should Be $true
        }
    } else { Write-Warning 'chrome is not running: live ram-harness test skipped' }
    Remove-TempRoot $t
}
