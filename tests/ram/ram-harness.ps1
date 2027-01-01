<#
.SYNOPSIS
  Measures how much RAM a running browser uses (docs/performance.md 1.1).
.DESCRIPTION
  RAM = sum of the private working set of every process of the browser. This is
  the same number the EG toolbar meter and the RAM budget use (architecture 10),
  so Chrome today and Xenon later can be compared fairly.

  Measure mode (default): reads the process list, command lines and performance
  counters, nothing else. The owner's browser is open with real accounts, so
  this mode never controls a browser or looks inside its data.

  Scripted mode (-Scripted, P3-18): starts one Xenon build with N profiles x M
  tabs in a throwaway user-data folder, measures only the processes it started
  (and their children), then stops exactly those processes by PID. Safety:
  - -Exe must be a full path to an exe whose ProductName is "Xenon"; any other
    browser (Chrome, Edge, ...) is refused, so the owner's browsers never start.
  - -UserDataDir must sit under the Windows temp folder (8.3 names expanded),
    must not be or contain a link, and must be empty or carry this harness's
    marker file. It never reads or writes real browser profile folders; only
    its own throwaway folder under %TEMP%.
  - -Url accepts only http, https, file and about addresses; they follow a
    "--" so no address can act as a switch.
  - Nothing is stopped by name; only PIDs this run started and their children
    (same exe, parent still alive with the recorded creation time), so a reused
    PID or another open Xenon is never touched.

  Exit codes: 0 = report written, 2 = scripted input refused (nothing started),
  3 = the browser is not running, 4 = the scripted build exited on its own.
.EXAMPLE
  powershell -NoProfile -File tests/ram/ram-harness.ps1 -Browser chrome -Samples 3 -Label "my usual day"
.EXAMPLE
  powershell -NoProfile -File tests/ram/ram-harness.ps1 -Browser eg -Scripted -Exe D:\xenon\chrome.exe -UserDataDir $env:TEMP\xenon-ram-1 -Profiles 15 -Tabs 3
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
    [string]$OutDir,
    # Scripted mode (P3-18).
    [switch]$Scripted,
    [string]$UserDataDir,
    [ValidateRange(1, 50)]
    [int]$Profiles = 1,
    [ValidateRange(1, 100)]
    [int]$Tabs = 1,
    [string[]]$Url = @('about:blank'),
    [ValidateRange(0, 60)]
    [int]$LaunchGapSec = 3,
    [ValidateRange(0, 3600)]
    [int]$SettleSec = 30,
    [switch]$KeepUserData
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

# Scripted mode: pid -> creation time of every process this run started or
# that descends from one. Empty in measure mode.
$script:Ours = @{}
$script:RunStart = Get-Date
$markerName = '.xenon-ram-harness'

function Stop-Refused([string]$Why) {
    Write-Host "Refused: $Why. Nothing was started."
    exit 2
}

# Full path with 8.3 parts (such as PROGRA~1) expanded; the missing tail is kept as given.
function Get-LongPath([string]$Path) {
    if (-not ('EgHarness.Native' -as [type])) {
        Add-Type -Namespace EgHarness -Name Native -MemberDefinition @'
[DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
public static extern uint GetLongPathName(string shortPath, System.Text.StringBuilder longPath, uint size);
'@
    }
    $full = [IO.Path]::GetFullPath($Path).TrimEnd('\')
    $head = $full
    $tail = ''
    while ($head -and -not (Test-Path -LiteralPath $head)) {
        $tail = '\' + (Split-Path -Leaf $head) + $tail
        $head = Split-Path -Parent $head
    }
    if (-not $head) { return $full }
    $sb = New-Object Text.StringBuilder 1024
    $n = [EgHarness.Native]::GetLongPathName($head, $sb, 1024)
    if ($n -eq 0 -or $n -ge 1024) { return $full }
    return $sb.ToString().TrimEnd('\') + $tail
}

# True when any folder or file inside $Dir is a junction or symlink. Walks with
# .NET and never descends into a link.
function Test-LinkInside([string]$Dir) {
    foreach ($e in [IO.Directory]::GetFileSystemEntries($Dir)) {
        $attr = [IO.File]::GetAttributes($e)
        if ($attr -band [IO.FileAttributes]::ReparsePoint) { return $true }
        if (($attr -band [IO.FileAttributes]::Directory) -and (Test-LinkInside $e)) { return $true }
    }
    return $false
}

# Only http, https, file and about addresses; nothing that could be read as a
# switch or break the quoting (no leading '-', no quote, space or trailing '\').
# A file address must point inside one of $FileRoots (after '..' and 8.3 names
# are resolved), so a tab can never open a real profile's files.
function Test-SafeUrl([string]$Value, [string[]]$FileRoots) {
    if ($Value -notmatch '^(?:(?:https?|file)://[^\s"]+|about:[a-z-]+)$') { return $false }
    if ($Value.EndsWith('\')) { return $false }
    if ($Value -notmatch '^file://') { return $true }
    try {
        $uri = [Uri]$Value
        if (-not $uri.IsFile -or $uri.IsUnc) { return $false }
        $local = Get-LongPath ([Uri]::UnescapeDataString($uri.LocalPath))
    }
    catch { return $false }
    foreach ($root in $FileRoots) {
        $r = (Get-LongPath $root) + '\'
        if ($local.StartsWith($r, [StringComparison]::OrdinalIgnoreCase)) { return $true }
    }
    return $false
}

# True when $Path or a folder above it (up to $Stop) is a junction or symlink.
function Test-LinkOnPath([string]$Path, [string]$Stop) {
    $p = $Path
    while ($p -and $p.Length -ge $Stop.Length) {
        if (Test-Path -LiteralPath $p) {
            $item = Get-Item -LiteralPath $p -Force
            if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) { return $true }
        }
        $p = Split-Path -Parent $p
    }
    return $false
}

function Assert-ScriptedInput {
    if ($Browser -ne 'eg') { Stop-Refused '-Scripted starts only a Xenon build (-Browser eg)' }
    if (-not $Exe -or -not [IO.Path]::IsPathRooted($Exe)) { Stop-Refused '-Exe must be a full path to a Xenon build' }
    if (-not (Test-Path -LiteralPath $Exe -PathType Leaf)) { Stop-Refused "-Exe not found: $Exe" }
    $product = [Diagnostics.FileVersionInfo]::GetVersionInfo($Exe).ProductName
    if ($product -ne 'Xenon') { Stop-Refused "-Exe is not a Xenon build (ProductName '$product')" }
    $fileRoots = @([IO.Path]::GetTempPath(), (Split-Path -Parent (Split-Path -Parent $PSScriptRoot)))
    foreach ($u in $Url) {
        if (-not (Test-SafeUrl $u $fileRoots)) {
            Stop-Refused "-Url '$u' is not an http, https or about address, or a file address inside the temp folder or the repo"
        }
    }

    if (-not $UserDataDir -or -not [IO.Path]::IsPathRooted($UserDataDir)) { Stop-Refused '-UserDataDir must be a full path' }
    $temp = (Get-LongPath ([IO.Path]::GetTempPath())) + '\'
    $dir = Get-LongPath $UserDataDir
    if (-not $dir.StartsWith($temp, [StringComparison]::OrdinalIgnoreCase) -or $dir.Length -le $temp.Length) {
        Stop-Refused "-UserDataDir must be a folder inside the temp folder ($temp)"
    }
    # Any error while looking (access denied, a file vanishing) refuses the run.
    $problem = $null
    try {
        if (Test-LinkOnPath $dir $temp.TrimEnd('\')) { $problem = '-UserDataDir or a folder above it is a link' }
        elseif (Test-Path -LiteralPath $dir) {
            if (-not (Test-Path -LiteralPath $dir -PathType Container)) { $problem = '-UserDataDir is a file' }
            else {
                $items = @(Get-ChildItem -LiteralPath $dir -Force -ErrorAction Stop)
                $marked = Test-Path -LiteralPath (Join-Path $dir $markerName) -PathType Leaf
                if ($items.Count -gt 0 -and -not $marked) { $problem = '-UserDataDir is not empty and was not made by this harness' }
                elseif (Test-LinkInside $dir) { $problem = '-UserDataDir contains a link' }
            }
        }
    }
    catch { $problem = "-UserDataDir could not be checked ($($_.Exception.Message))" }
    if ($problem) { Stop-Refused $problem }
    return $dir
}

# Adds to $Ours (pid -> creation time) every process in $All whose parent is
# in $Ours AND still alive in $All with the recorded creation time (so a freed,
# reused PID adopts nothing) AND that runs $ExePath. Pure: tested on its own.
function Add-OwnChildren([object[]]$All, [hashtable]$Ours, [string]$ExePath) {
    $live = @{}
    foreach ($p in $All) { $live[[int]$p.ProcessId] = $p.CreationDate }
    $added = $true
    while ($added) {
        $added = $false
        foreach ($p in $All) {
            $id = [int]$p.ProcessId
            $parent = [int]$p.ParentProcessId
            if ($Ours.ContainsKey($id) -or -not $Ours.ContainsKey($parent)) { continue }
            if (-not $live.ContainsKey($parent) -or $live[$parent] -ne $Ours[$parent]) { continue }
            if ($p.CreationDate -lt $Ours[$parent]) { continue }
            if (-not [string]::Equals([string]$p.ExecutablePath, $ExePath, [StringComparison]::OrdinalIgnoreCase)) { continue }
            $Ours[$id] = $p.CreationDate
            $added = $true
        }
    }
}

# Called often so a short-lived middle process is not missed.
function Update-Ours {
    $all = @(Get-CimInstance Win32_Process)
    Add-OwnChildren $all $script:Ours $script:ExeLong
    return $all
}

# Stops only processes this run started, each checked by PID and creation time.
function Stop-Ours {
    [void](Update-Ours)
    foreach ($id in @($script:Ours.Keys)) {
        $p = Get-CimInstance Win32_Process -Filter "ProcessId=$id"
        if ($null -eq $p -or $p.CreationDate -ne $script:Ours[$id]) { continue }
        Stop-Process -Id $id -Force -ErrorAction SilentlyContinue
    }
    for ($i = 0; $i -lt 20; $i++) {
        $left = @($script:Ours.Keys | Where-Object {
                $p = Get-CimInstance Win32_Process -Filter "ProcessId=$_"
                $null -ne $p -and $p.CreationDate -eq $script:Ours[$_]
            })
        if ($left.Count -eq 0) { return }
        Start-Sleep -Milliseconds 500
    }
    Write-Warning "Processes still running after stop: $($left -join ', ')"
}

function Get-BrowserProcess {
    if ($Scripted) {
        $all = Update-Ours
        return @($all | Where-Object {
                $script:Ours.ContainsKey([int]$_.ProcessId) -and $_.CreationDate -eq $script:Ours[[int]$_.ProcessId]
            })
    }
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

function Get-AllSamples {
    $result = @()
    for ($i = 1; $i -le $Samples; $i++) {
        $sample = Get-Sample
        if ($null -eq $sample) { return $null }
        $result += $sample
        if ($i -lt $Samples) { Start-Sleep -Seconds $IntervalSec }
    }
    return , $result
}

function Wait-Updating([int]$Seconds) {
    $until = (Get-Date).AddSeconds($Seconds)
    do {
        [void](Update-Ours)
        $ms = [Math]::Min(2000, [Math]::Max(0, ($until - (Get-Date)).TotalMilliseconds))
        if ($ms -gt 0) { Start-Sleep -Milliseconds $ms }
    } while ((Get-Date) -lt $until)
}

if ($Scripted) {
    $dataDir = Assert-ScriptedInput
    $script:ExeLong = Get-LongPath $Exe
    New-Item -ItemType Directory -Force -Path $dataDir | Out-Null
    [IO.File]::WriteAllText((Join-Path $dataDir $markerName), "Made by tests/ram/ram-harness.ps1. Safe to delete.`r`n")
    $tabArgs = @()
    for ($t = 0; $t -lt $Tabs; $t++) { $tabArgs += '"' + $Url[$t % $Url.Count] + '"' }
    $taken = $null
    try {
        for ($n = 1; $n -le $Profiles; $n++) {
            # The first start owns the user-data folder; later starts hand their
            # profile and tabs to it and exit (Chromium's process singleton).
            $procArgs = @("--user-data-dir=`"$dataDir`"", "--profile-directory=`"Profile $n`"",
                '--no-first-run', '--no-default-browser-check', '--') + $tabArgs
            $proc = Start-Process -FilePath $script:ExeLong -ArgumentList ($procArgs -join ' ') -PassThru
            $cim = Get-CimInstance Win32_Process -Filter "ProcessId=$($proc.Id)"
            if ($null -ne $cim) { $script:Ours[[int]$proc.Id] = $cim.CreationDate }
            if ($n -lt $Profiles) { Wait-Updating $LaunchGapSec }
        }
        Wait-Updating $SettleSec
        $taken = Get-AllSamples
    }
    finally {
        Stop-Ours
        if (-not $KeepUserData -and (Test-Path -LiteralPath (Join-Path $dataDir $markerName))) {
            # Rescan first: a link inside would let a recursive delete reach
            # outside the test folder, so then the folder is left in place.
            if (Test-LinkInside $dataDir) { Write-Warning "Left in place (contains a link): $dataDir" }
            else {
                for ($i = 0; $i -lt 10; $i++) {
                    try { [IO.Directory]::Delete($dataDir, $true) } catch { }
                    if (-not (Test-Path -LiteralPath $dataDir)) { break }
                    Start-Sleep -Milliseconds 500
                }
            }
        }
    }
    if ($null -eq $taken) {
        Write-Host "The Xenon build exited on its own before it could be measured."
        exit 4
    }
}
else {
    $taken = Get-AllSamples
    if ($null -eq $taken) {
        Write-Host "$exeName is not running. Open the browser the way you normally use it, then run this again."
        exit 3
    }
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
if ($Scripted) { $profilesOpen = $Profiles }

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
    mode            = $(if ($Scripted) { 'scripted' } else { 'measure' })
}
if ($Scripted) {
    $report['tabs_per_profile'] = $Tabs
    $report['settle_sec'] = $SettleSec
}

$lines = @(
    "# RAM report: $Browser",
    '',
    "Label: $Label",
    "Time: $($report.timestamp)",
    "Program: $($report.exe)",
    "Metric: $metric",
    "Mode: $($report.mode)$(if ($Scripted) { ", $Profiles profiles x $Tabs tabs, settled $SettleSec s" })",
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
$suffix = $Browser
if ($Scripted) { $suffix = "$Browser-scripted" }
$baseName = Join-Path $outPath ('{0}-{1}' -f $now.ToString('yyyyMMdd-HHmmss'), $suffix)
$utf8 = New-Object Text.UTF8Encoding($false)
[IO.File]::WriteAllText("$baseName.json", (ConvertTo-Json $report -Depth 4), $utf8)
[IO.File]::WriteAllText("$baseName.md", ($lines -join "`r`n") + "`r`n", $utf8)

$lines | ForEach-Object { Write-Host $_ }
Write-Host ''
Write-Host "Saved: $baseName.json"
Write-Host "Saved: $baseName.md"
exit 0
