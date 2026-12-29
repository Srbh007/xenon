# Purpose: run every test in tests/scripts (Pester 3.x) and print the counts. Exit 1 on any failure.
$ErrorActionPreference = 'Stop'
Import-Module Pester -MaximumVersion 3.99.99
$r = Invoke-Pester -Script $PSScriptRoot -PassThru
Write-Output "PASSED: $($r.PassedCount)  FAILED: $($r.FailedCount)  TOTAL: $($r.TotalCount)"
$r.TestResult | Where-Object { -not $_.Passed } | ForEach-Object { Write-Output "FAIL $($_.Describe) :: $($_.Name) :: $($_.FailureMessage)" }
if ($r.FailedCount -gt 0) { exit 1 }
exit 0
