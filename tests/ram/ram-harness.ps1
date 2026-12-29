<#
.SYNOPSIS
  Measures how much RAM a running browser uses (docs/performance.md 1.1).
.DESCRIPTION
  RAM = sum of the private working set of every process of the browser. This is
  the same number the EG toolbar meter and the RAM budget use (architecture 10),
  so Chrome today and Xenon later can be compared fairly.

  MEASURE MODE ONLY. It reads the process list, command lines and performance
  counters, nothing else. The owner's browser is open with real accounts, so the
  script must never control the browser or look inside its data.

  Exit codes: 0 = report written, 3 = the browser is not running.
.EXAMPLE
  powershell -NoProfile -File tests/ram/ram-harness.ps1 -Browser chrome -Samples 3 -Label "my usual day"
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [ValidateSet('chrome', 'eg')]
    [string]$Browser,
    [string]$Exe,
    [ValidateRange(1, 1000)]
    [int]$Samples = 5,
    [ValidateRange(0, 3600)]
    [int]$IntervalSec = 2,
    [string]$Label = '',
    [string]$OutDir
)

$ErrorActionPreference = 'Stop'

if (-not $OutDir) { $OutDir = Join-Path $PSScriptRoot 'results' }
if (-not $Exe) {
    if ($Browser -eq 'chrome') { $Exe = 'chrome.exe' } else { $Exe = 'eg-browser.exe' }
}
$exeName = [IO.Path]::GetFileName($Exe)
if (-not $exeName.EndsWith('.exe', [StringComparison]::OrdinalIgnoreCase)) { $exeName = "$exeName.exe" }
$processName = [IO.Path]::GetFileNameWithoutExtension($exeName)
$typeNames = 'browser', 'renderer', 'gpu-process', 'utility', 'extension', 'crashpad', 'other'

function Get-BrowserProcess {
    $filter = "Name='{0}'" -f $exeName.Replace("'", "\'")
    $found = @(Get-CimInstance Win32_Process -Filter $filter)
    # A full path means "only this install", e.g. a test build next to a stable one.
    if ([IO.Path]::IsPathRooted($Exe)) { $found = @($found | Where-Object { $_.ExecutablePath -eq $Exe }) }
    return $found
}

function Get-ProcessType([string]$CommandLine) {
    if ($CommandLine -notmatch '--type=([\w-]+)') { return 'browser' }
    switch ($Matches[1]) {
        'renderer' {
            # Extensions run in renderer processes; split them out so their cost is visible.
            if ($CommandLine -match '--extension-process') { return 'extension' }
            return 'renderer'
        }
        'gpu-process' { return 'gpu-process' }
        'utility' { return 'utility' }
        'crashpad-handler' { return 'crashpad' }
        default { return 'other' }
    }
}

# Returns @{ pid = bytes } of private working set, or $null if counters do not work
# (disabled, corrupt, or translated counter names on non-English Windows).
function Get-PrivateWorkingSet {
    $paths = "\Process($processName*)\ID Process", "\Process($processName*)\Working Set - Private"
    try {
        # SilentlyContinue: a tab closing mid-read makes one instance invalid, not the whole read.
        $counters = @((Get-Counter -Counter $paths -ErrorAction SilentlyContinue).CounterSamples)
    }
    catch { return $null }

    $ids = @{}
    $bytes = @{}
    foreach ($c in $counters) {
        # Pair by the path: it keeps the "#n" suffix, InstanceName drops it.
        if ($c.Path -notmatch '\\process\((.+)\)\\([^\\]+)$') { continue }
        if ($Matches[2] -eq 'id process') { $ids[$Matches[1]] = [int]$c.CookedValue }
        else { $bytes[$Matches[1]] = [double]$c.CookedValue }
    }

    $byPid = @{}
    foreach ($instance in $ids.Keys) {
        if ($bytes.ContainsKey($instance)) { $byPid[$ids[$instance]] = $bytes[$instance] }
    }
    if ($byPid.Count -eq 0) { return $null }
    return $byPid
}

function Get-Sample {
    $processes = @(Get-BrowserProcess)
    if ($processes.Count -eq 0) { return $null }

    $memory = Get-PrivateWorkingSet
    $usedFallback = $null -eq $memory
    if ($usedFallback) {
        $memory = @{}
        foreach ($p in @(Get-Process -Name $processName -ErrorAction SilentlyContinue)) {
            $memory[[int]$p.Id] = [double]$p.PrivateMemorySize64
        }
    }

    $byType = [ordered]@{}
    foreach ($t in $typeNames) { $byType[$t] = 0.0 }
    $count = 0
    $renderers = 0
    $profiles = @{}
    $exePath = $null

    foreach ($p in $processes) {
        $id = [int]$p.ProcessId
        # No reading = the process ended between the two queries; leave it out.
        if (-not $memory.ContainsKey($id)) { continue }
        $commandLine = [string]$p.CommandLine
        $type = Get-ProcessType $commandLine
        $byType[$type] += $memory[$id] / 1MB
        $count++
        if ($commandLine -match '--type=renderer') { $renderers++ }
        if ($type -eq 'browser') {
            if (-not $exePath) { $exePath = $p.ExecutablePath }
            # Only the number of distinct values is reported, never the values.
            if ($commandLine -match '--profile-directory=(?:"([^"]+)"|([^"]+?)(?="|\s--|\s*$))') {
                $profiles["$($Matches[1])$($Matches[2])"] = $true
            }
        }
    }

    $total = 0.0
    foreach ($t in $typeNames) {
        $total += $byType[$t]
        $byType[$t] = [Math]::Round($byType[$t], 1)
    }

    return [pscustomobject]@{
        TotalMb      = [Math]::Round($total, 1)
        ByType       = $byType
        Count        = $count
        Renderers    = $renderers
        Profiles     = $profiles.Count
        ExePath      = $exePath
        UsedFallback = $usedFallback
    }
}

$taken = @()
for ($i = 1; $i -le $Samples; $i++) {
    $sample = Get-Sample
    if ($null -eq $sample) {
        Write-Host "$exeName is not running. Open the browser the way you normally use it, then run this again."
        exit 3
    }
    $taken += $sample
    if ($i -lt $Samples) { Start-Sleep -Seconds $IntervalSec }
}

# Median, not average: one short spike (a page loading) must not move the result.
$sorted = @($taken | Sort-Object TotalMb)
$low = $sorted[[int][Math]::Floor(($sorted.Count - 1) / 2)]
$high = $sorted[[int][Math]::Floor($sorted.Count / 2)]
$median = [Math]::Round(($low.TotalMb + $high.TotalMb) / 2, 1)
# The breakdown comes from one real sample, so its parts add up to total_mb.
$typical = $low

$metric = 'Working Set - Private (performance counter)'
if (@($taken | Where-Object { $_.UsedFallback }).Count -gt 0) {
    $metric = 'FALLBACK PrivateMemorySize64 (counters unavailable): higher than the real number, do not compare'
}
$profilesOpen = 'unknown'
if ($typical.Profiles -gt 0) { $profilesOpen = $typical.Profiles }

$now = Get-Date
$report = [ordered]@{
    browser         = $Browser
    exe             = $typical.ExePath
    label           = $Label
    timestamp       = $now.ToString('yyyy-MM-ddTHH:mm:sszzz')
    metric          = $metric
    process_count   = $typical.Count
    renderer_count  = $typical.Renderers
    profiles_open   = $profilesOpen
    total_mb        = $typical.TotalMb
    by_type         = $typical.ByType
    samples         = $taken.Count
    median_total_mb = $median
    min_mb          = $sorted[0].TotalMb
    max_mb          = $sorted[$sorted.Count - 1].TotalMb
}

$lines = @(
    "# RAM report: $Browser",
    '',
    "Label: $Label",
    "Time: $($report.timestamp)",
    "Program: $($report.exe)",
    "Metric: $metric",
    '',
    '| What | Value |',
    '|---|---|',
    "| Total RAM (median of $($taken.Count)) | $median MB |",
    "| Lowest / highest | $($report.min_mb) / $($report.max_mb) MB |",
    "| Processes | $($report.process_count) |",
    "| Renderer processes (tabs, frames, extensions) | $($report.renderer_count) |",
    "| Profiles seen on the command line (not the number of open profiles) | $profilesOpen |",
    '',
    "| Process type | MB (sample with $($typical.TotalMb) MB) |",
    '|---|---|'
)
foreach ($t in $typeNames) { $lines += "| $t | $($typical.ByType[$t]) |" }

$outPath = (New-Item -ItemType Directory -Force -Path $OutDir).FullName
$baseName = Join-Path $outPath ('{0}-{1}' -f $now.ToString('yyyyMMdd-HHmmss'), $Browser)
$utf8 = New-Object Text.UTF8Encoding($false)
[IO.File]::WriteAllText("$baseName.json", (ConvertTo-Json $report -Depth 4), $utf8)
[IO.File]::WriteAllText("$baseName.md", ($lines -join "`r`n") + "`r`n", $utf8)

$lines | ForEach-Object { Write-Host $_ }
Write-Host ''
Write-Host "Saved: $baseName.json"
Write-Host "Saved: $baseName.md"
exit 0
