<#
.SYNOPSIS
  Composes the final patch series: Helium's series, minus series-remove.txt, plus browser/eg/series.
.DESCRIPTION
  -Out <path>  output file; default browser/out/series. eg entries are written as eg/<path>
               and must exist under browser/eg/patches. Exit codes: 0 ok, 1 failure.
#>
param([string]$Out = '')

$ErrorActionPreference = 'Stop'
$Browser = Join-Path (Split-Path -Parent $PSScriptRoot) 'browser'

# Why: series files mix comments and blank lines with patch paths; only the paths count.
function Get-ListEntries {
    param([string]$Path)
    if (-not (Test-Path -LiteralPath $Path)) { throw "Missing file: $Path" }
    foreach ($line in [IO.File]::ReadAllLines($Path)) {
        $entry = ($line -replace '(^|\s)#.*$', '').Trim()
        if ($entry) { $entry }
    }
}

try {
    if (-not $Out) { $Out = Join-Path $Browser 'out\series' }
    # Why: .NET file calls ignore PowerShell's current folder, so make -Out absolute first.
    $Out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Out)

    $helium = @(Get-ListEntries (Join-Path $Browser 'helium\patches\series'))
    $remove = @(Get-ListEntries (Join-Path $Browser 'series-remove.txt'))
    $eg = @(Get-ListEntries (Join-Path $Browser 'eg\series'))
    $errors = @()

    # Why: a removal that matches nothing means upstream renamed the patch and it would slip back in.
    foreach ($r in $remove) {
        if ($helium -cnotcontains $r) { $errors += "series-remove.txt: not in Helium's series: $r" }
    }
    foreach ($e in $eg) {
        $file = Join-Path $Browser ('eg\patches\' + $e)
        if (-not (Test-Path -LiteralPath $file -PathType Leaf)) { $errors += "eg patch file missing: browser/eg/patches/$e" }
    }

    $kept = @($helium | Where-Object { $remove -cnotcontains $_ })
    $final = @($kept) + @($eg | ForEach-Object { "eg/$_" })
    foreach ($dup in @($final | Group-Object -CaseSensitive | Where-Object { $_.Count -gt 1 })) {
        $errors += "patch listed twice: $($dup.Name)"
    }

    if ($errors.Count -gt 0) {
        foreach ($message in $errors) { Write-Host "ERROR: $message" }
        exit 1
    }

    New-Item -ItemType Directory -Path (Split-Path -Parent $Out) -Force | Out-Null
    # Why: patch tools read the series on any OS, so write LF and no BOM.
    [IO.File]::WriteAllText($Out, (($final -join "`n") + "`n"))

    Write-Host "helium:  $($helium.Count)"
    Write-Host "removed: $($helium.Count - $kept.Count)"
    Write-Host "eg:      $($eg.Count)"
    Write-Host "final:   $($final.Count)"
    Write-Host "written: $Out"
    exit 0
}
catch {
    Write-Host "ERROR: $($_.Exception.Message)"
    exit 1
}
