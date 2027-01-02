# Purpose: tests for scripts/audit.ps1 -Level quick (P0-7b A3, A4). Removes the report and logs it creates.
. (Join-Path $PSScriptRoot '_helpers.ps1')

Describe 'audit quick' {
    $dir = Join-Path $RepoRoot 'audits'
    $before = @(Get-ChildItem $dir -Recurse -File -ErrorAction SilentlyContinue | ForEach-Object { $_.FullName })
    # Why: with EG_EXE set, audit would run the browser tests and this case is about the code checks.
    $oldExe = $env:EG_EXE
    $env:EG_EXE = $null
    try { $r = Invoke-Script (Join-Path $RepoRoot 'scripts\audit.ps1') @('-Level', 'quick') }
    finally { $env:EG_EXE = $oldExe }
    $new = @(Get-ChildItem $dir -Recurse -File -ErrorAction SilentlyContinue | Where-Object { $before -notcontains $_.FullName })

    It 'exits 0' { if ($r.Code -ne 0) { Write-Host $r.Text }; $r.Code | Should Be 0 }
    It 'writes a report with 7 numbered lines' {
        $report = @($new | Where-Object { $_.Name -like '*-report.md' })
        $report.Count | Should Be 1
        $n = @(Get-Content $report[0].FullName -Encoding UTF8 | Where-Object { $_ -match '^ [1-7] ' })
        $n.Count | Should Be 7
    }
    $new | ForEach-Object { Remove-Item -LiteralPath $_.FullName -Force }
}
