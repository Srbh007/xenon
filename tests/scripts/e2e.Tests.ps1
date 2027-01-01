# Purpose: checks of the e2e wiring that need no built browser (P2-18, P2-19, P3-19, P4-16).
. (Join-Path $PSScriptRoot '_helpers.ps1')

Describe 'e2e wiring' {
    $e2e = Join-Path $RepoRoot 'tests\e2e'

    It 'has every spec of the cards' {
        foreach ($name in 'passwords', 'profiles', 'theme', 'a11y', 'screens', 'sync-restore') {
            Test-Path -LiteralPath (Join-Path $e2e "$name.spec.ts") | Should Be $true
        }
    }
    It 'has RAM scenarios with a target at or under the limit' {
        $plan = Get-Content -LiteralPath (Join-Path $RepoRoot 'tests\ram\scenarios.json') -Raw -Encoding UTF8 | ConvertFrom-Json
        $plan.scenarios.Count | Should Be 5
        @($plan.scenarios | Where-Object { $_.target_mb -gt $_.limit_mb }).Count | Should Be 0
        @($plan.scenarios | Where-Object { $_.quick }).Count | Should BeGreaterThan 0
    }
    It 'starts the browser with a throwaway user-data folder only' {
        $code = Get-Content -LiteralPath (Join-Path $e2e 'helpers\xenon.ts') -Raw
        $code | Should Match 'EG_EXE'
        $code | Should Match '--user-data-dir='
    }
    # Why: a wrong EG_EXE must turn the browser audits red, never silently NOT YET.
    It 'audit quick fails when EG_EXE names no file' {
        $dir = Join-Path $RepoRoot 'audits'
        $before = @(Get-ChildItem $dir -Recurse -File -ErrorAction SilentlyContinue | ForEach-Object { $_.FullName })
        $old = $env:EG_EXE
        $env:EG_EXE = Join-Path $RepoRoot 'no-such-xenon.exe'
        try { $r = Invoke-Script (Join-Path $RepoRoot 'scripts\audit.ps1') @('-Level', 'quick') }
        finally { $env:EG_EXE = $old }
        @(Get-ChildItem $dir -Recurse -File -ErrorAction SilentlyContinue | Where-Object { $before -notcontains $_.FullName }) |
            ForEach-Object { Remove-Item -LiteralPath $_.FullName -Force }
        $r.Code | Should Be 1
        $r.Text | Should Match 'EG_EXE does not name a file'
    }
}
