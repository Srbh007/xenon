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

  Scenario mode (-Scenario <id>, build 6 R5/D22): reads tests/ram/scenarios.json and runs
  that scenario in scripted mode: N profiles x M tabs opened one tab at a time (round-robin
  over the profiles, -LaunchGapSec apart), pages from tests/ram/pages served on 127.0.0.1
  with one host per site (site1.localhost ... site12.localhost), settle, sample, stop; the
  median of -Runs fresh runs is compared with the scenario's target_mb and limit_mb. The page
  server listens on 127.0.0.1 only and serves only the page files and the generated pictures.
  - A user-data folder that is, holds or sits inside a real browser profile folder (any
    "User Data" folder, Xenon's, Chrome's, Edge's, Brave's) is refused, even under %TEMP%.
  - -BrowserSwitch accepts only the GPU and process switches of the build 6 investigation.

  Exit codes: 0 = report written, 2 = scripted input refused (nothing started),
  3 = the browser is not running, 4 = the scripted build exited on its own.
.EXAMPLE
  powershell -NoProfile -File tests/ram/ram-harness.ps1 -Browser chrome -Samples 3 -Label "my usual day"
.EXAMPLE
  powershell -NoProfile -File tests/ram/ram-harness.ps1 -Browser eg -Scripted -Exe D:\xenon\chrome.exe -UserDataDir $env:TEMP\xenon-ram-1 -Profiles 15 -Tabs 3
.EXAMPLE
  powershell -NoProfile -File tests/ram/ram-harness.ps1 -Browser eg -Scenario five-profiles-60 -Exe D:\xenon\chrome.exe -UserDataDir $env:TEMP\xenon-ram-b6 -Runs 3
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
    [switch]$KeepUserData,
    # Scenario mode (build 6).
    [string]$Scenario,
    [string]$ScenarioFile,
    [ValidateRange(0, 20)]
    [int]$Runs = 0,
    [switch]$Gradual,
    [string[]]$BrowserSwitch = @(),
    [string]$Pages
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
    # A few browser pages only (new tab, GPU info, EG pages), never chrome://settings and the like.
    if ($Value -match '^chrome://(?:newtab|gpu|version|eg-[a-z]+(?:-[a-z]+)*)/?$') { return $true }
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

# True when $Path is, holds or sits inside a real browser profile folder. Pure string
# test (no disk access), so it can run before anything looks at the folder. Any folder
# named "User Data" counts, whatever browser made it; this harness never uses that name.
function Test-RealProfilePath([string]$Path, [string]$LocalRoot) {
    $p = $Path.TrimEnd('\') + '\'
    if ($p -match '\\User Data\\') { return $true }
    foreach ($name in 'ElectroGlobal\Xenon\User Data', 'Xenon\User Data', 'Google\Chrome\User Data',
        'Google\Chrome Beta\User Data', 'Google\Chrome SxS\User Data', 'Chromium\User Data',
        'Microsoft\Edge\User Data', 'BraveSoftware\Brave-Browser\User Data') {
        $real = (Join-Path $LocalRoot $name).TrimEnd('\') + '\'
        if ($p.StartsWith($real, [StringComparison]::OrdinalIgnoreCase)) { return $true }
        if ($real.StartsWith($p, [StringComparison]::OrdinalIgnoreCase)) { return $true }
    }
    return $false
}

# Only the switches of the build 6 GPU and process investigation (B6-D13, MISSING-5).
function Test-SafeSwitch([string]$Value) {
    return $Value -cmatch ('^(?:--force-gpu-mem-discardable-limit-mb=\d{1,5}|--force-gpu-mem-available-mb=\d{1,5}' +
        '|--disable-gpu-rasterization|--disable-features=SpareRendererForSitePerProcess)$')
}

# A bare page name of tests/ram/pages (served by the page server), such as "list.html" or "blur.html?blur=0".
function Test-PageName([string]$Value) {
    return $Value -cmatch '^[a-z0-9-]+\.html(?:\?[A-Za-z0-9=&]*)?$'
}

# Median; with an even count, the mean of the two middle values.
function Get-Median([double[]]$Values) {
    $sorted = @($Values | Sort-Object)
    if ($sorted.Count -eq 0) { return $null }
    $low = $sorted[[int][Math]::Floor(($sorted.Count - 1) / 2)]
    $high = $sorted[[int][Math]::Floor($sorted.Count / 2)]
    return [Math]::Round(($low + $high) / 2, 1)
}

# Reads one scenario of scenarios.json ("scenarios" = gated, "reported" = report only,
# "probes" = investigation runs) into the harness settings. $null if the id is unknown.
function Get-ScenarioPlan([string]$File, [string]$Id) {
    $json = [IO.File]::ReadAllText($File) | ConvertFrom-Json
    foreach ($kind in 'scenarios', 'reported', 'probes') {
        foreach ($s in @($json.$kind)) {
            if ($null -eq $s -or $s.id -cne $Id) { continue }
            $profiles = [int]$s.profiles
            if ($null -ne $s.tabs_per_profile) { $tabs = [int]$s.tabs_per_profile }
            else { $tabs = [int][Math]::Max(1, [Math]::Ceiling(([int]$s.live_tabs + [int]$s.sleeping_tabs) / [double]$profiles)) }
            if ($null -ne $s.settle_sec) { $settle = [int]$s.settle_sec } else { $settle = [int]$s.minutes * 60 }
            $gradual = $null -ne $s.load_gap_sec
            $gap = 3
            if ($gradual) { $gap = [int]$s.load_gap_sec }
            $runs = 1
            if ($null -ne $s.runs) { $runs = [int]$s.runs }
            $urls = @($s.urls | Where-Object { $_ })
            if ($urls.Count -eq 0) {
                if ($s.pages) { $urls = @('article.html', 'list.html', 'app.html', 'form.html', 'video.html') }
                else { $urls = @('about:blank') }
            }
            $gate = $kind -eq 'scenarios'
            return [pscustomobject]@{
                Id            = [string]$s.id
                Kind          = $kind
                Profiles      = $profiles
                Tabs          = $tabs
                Gradual       = $gradual
                LaunchGapSec  = $gap
                SettleSec     = $settle
                Runs          = $runs
                Urls          = $urls
                Profile1Urls  = @($s.profile1_urls | Where-Object { $_ })
                Switches      = @($s.switches | Where-Object { $_ })
                Pages         = [string]$s.pages
                LoginWaitSec  = [int]$s.login_wait_sec
                AwakeExpected = $s.awake_expected
                TargetMb      = $(if ($gate) { $s.target_mb } else { $null })
                LimitMb       = $(if ($gate) { $s.limit_mb } else { $null })
            }
        }
    }
    return $null
}

# The tabs to open, in launch order: @{ Profile; Index; Url } with Url as written (a page
# name or a full address). Gradual = one tab per launch, round-robin over the profiles.
function Get-TabPlan([int]$ProfileCount, [int]$TabCount, [string[]]$Urls, [string[]]$Profile1Urls, [bool]$OneByOne) {
    $plan = @()
    $cell = {
        param($p, $t)
        $list = $Urls
        if ($p -eq 1 -and $Profile1Urls.Count -gt 0) { $list = $Profile1Urls }
        [pscustomobject]@{ Profile = $p; Index = $t; Url = $list[$t % $list.Count] }
    }
    if ($OneByOne) {
        for ($t = 0; $t -lt $TabCount; $t++) { for ($p = 1; $p -le $ProfileCount; $p++) { $plan += & $cell $p $t } }
    }
    else {
        for ($p = 1; $p -le $ProfileCount; $p++) { for ($t = 0; $t -lt $TabCount; $t++) { $plan += & $cell $p $t } }
    }
    return , $plan
}

# A page name becomes http://site<N>.localhost:<port>/<name>: one host per site (ports
# alone are one site), 12 hosts in turn. Chromium sends *.localhost to 127.0.0.1 itself.
function Resolve-TabUrl([string]$Value, [int]$Index, [int]$Port) {
    if (-not (Test-PageName $Value)) { return $Value }
    return 'http://site{0}.localhost:{1}/{2}' -f (($Index % 12) + 1), $Port, $Value
}

# A tiny HTTP server on 127.0.0.1 only (a free port): GET of a page file of $PagesDir
# (lower-case name.html) or of a generated picture in $AssetsDir; everything else is 404.
function Start-PageServer([string]$PagesDir, [string]$AssetsDir) {
    if (-not ('EgHarness.PageServer' -as [type])) {
        Add-Type -TypeDefinition @'
using System;
using System.IO;
using System.Net;
using System.Net.Sockets;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
namespace EgHarness {
public sealed class PageServer : IDisposable {
    static readonly Regex PagePath = new Regex("^/([a-z0-9-]+\\.html)(?:\\?[A-Za-z0-9=&]*)?$");
    static readonly Regex AssetPath = new Regex("^/assets/(picture-[0-9]{2}\\.bmp)$");
    readonly TcpListener listener;
    readonly string pages;
    readonly string assets;
    volatile bool stopped;
    public readonly int Port;
    public int Served;
    public PageServer(string pagesDir, string assetsDir) {
        pages = pagesDir;
        assets = assetsDir;
        listener = new TcpListener(IPAddress.Loopback, 0);
        listener.Start();
        Port = ((IPEndPoint)listener.LocalEndpoint).Port;
        Thread t = new Thread(Loop);
        t.IsBackground = true;
        t.Start();
    }
    public string Resolve(string target) {
        Match m = PagePath.Match(target);
        if (m.Success) { return Path.Combine(pages, m.Groups[1].Value); }
        m = AssetPath.Match(target);
        if (m.Success && !String.IsNullOrEmpty(assets)) { return Path.Combine(assets, m.Groups[1].Value); }
        return null;
    }
    void Loop() {
        while (!stopped) {
            TcpClient c;
            try { c = listener.AcceptTcpClient(); } catch { return; }
            ThreadPool.QueueUserWorkItem(delegate { Serve(c); });
        }
    }
    void Serve(TcpClient c) {
        try {
            using (c) {
                c.ReceiveTimeout = 5000;
                c.SendTimeout = 5000;
                NetworkStream s = c.GetStream();
                byte[] buf = new byte[8192];
                int n = 0;
                while (n < buf.Length) {
                    int r = s.Read(buf, n, buf.Length - n);
                    if (r <= 0) { break; }
                    n += r;
                    if (Encoding.ASCII.GetString(buf, 0, n).Contains("\r\n\r\n")) { break; }
                }
                string[] first = Encoding.ASCII.GetString(buf, 0, n).Split('\r')[0].Split(' ');
                string file = (first.Length == 3 && first[0] == "GET") ? Resolve(first[1]) : null;
                byte[] body;
                string status = "200 OK";
                string type = "text/html; charset=utf-8";
                if (file != null && File.Exists(file)) {
                    body = File.ReadAllBytes(file);
                    if (file.EndsWith(".bmp", StringComparison.Ordinal)) { type = "image/bmp"; }
                    Interlocked.Increment(ref Served);
                } else {
                    body = Encoding.ASCII.GetBytes("not found");
                    status = "404 Not Found";
                    type = "text/plain";
                }
                byte[] head = Encoding.ASCII.GetBytes("HTTP/1.1 " + status + "\r\nContent-Type: " + type +
                    "\r\nContent-Length: " + body.Length + "\r\nCache-Control: max-age=600\r\nConnection: close\r\n\r\n");
                s.Write(head, 0, head.Length);
                s.Write(body, 0, body.Length);
            }
        } catch { }
    }
    public void Dispose() {
        stopped = true;
        try { listener.Stop(); } catch { }
    }
}
}
'@
    }
    return New-Object EgHarness.PageServer -ArgumentList $PagesDir, $AssetsDir
}

function Assert-ScriptedInput {
    # First, before anything touches the disk: never a real browser profile folder.
    if ($UserDataDir -and [IO.Path]::IsPathRooted($UserDataDir) -and
        (Test-RealProfilePath ([IO.Path]::GetFullPath($UserDataDir)) ([Environment]::GetFolderPath('LocalApplicationData')))) {
        Stop-Refused '-UserDataDir is, holds or sits inside a real browser profile folder'
    }
    if ($Browser -ne 'eg') { Stop-Refused '-Scripted starts only a Xenon build (-Browser eg)' }
    if (-not $Exe -or -not [IO.Path]::IsPathRooted($Exe)) { Stop-Refused '-Exe must be a full path to a Xenon build' }
    if (-not (Test-Path -LiteralPath $Exe -PathType Leaf)) { Stop-Refused "-Exe not found: $Exe" }
    $product = [Diagnostics.FileVersionInfo]::GetVersionInfo($Exe).ProductName
    if ($product -ne 'Xenon') { Stop-Refused "-Exe is not a Xenon build (ProductName '$product')" }
    $fileRoots = @([IO.Path]::GetTempPath(), (Split-Path -Parent (Split-Path -Parent $PSScriptRoot)))
    $repo = Get-LongPath (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))
    if ($Pages) {
        $pagesLong = Get-LongPath $Pages
        if (-not (Test-Path -LiteralPath $pagesLong -PathType Container) -or
            -not ($pagesLong + '\').StartsWith($repo + '\', [StringComparison]::OrdinalIgnoreCase) -or
            (Test-LinkOnPath $pagesLong $repo)) {
            Stop-Refused "-Pages must be a folder inside the repo: $Pages"
        }
    }
    foreach ($u in @($Url) + @($script:Profile1Url)) {
        if (-not $u) { continue }
        if ($Pages -and (Test-PageName $u)) {
            $name = ($u -split '\?')[0]
            if (-not (Test-Path -LiteralPath (Join-Path $pagesLong $name) -PathType Leaf)) { Stop-Refused "page '$name' is not in $Pages" }
            continue
        }
        if (-not (Test-SafeUrl $u $fileRoots)) {
            Stop-Refused "-Url '$u' is not an http, https or about address, or a file address inside the temp folder or the repo"
        }
    }
    foreach ($sw in $BrowserSwitch) {
        if (-not (Test-SafeSwitch $sw)) { Stop-Refused "-BrowserSwitch '$sw' is not one of the GPU or process switches this harness allows" }
    }

    if (-not $UserDataDir -or -not [IO.Path]::IsPathRooted($UserDataDir)) { Stop-Refused '-UserDataDir must be a full path' }
    # Checked again after 8.3 names are expanded (the first check ran on the name as given).
    $localRoot = [Environment]::GetFolderPath('LocalApplicationData')
    $temp = (Get-LongPath ([IO.Path]::GetTempPath())) + '\'
    $dir = Get-LongPath $UserDataDir
    if (Test-RealProfilePath $dir $localRoot) { Stop-Refused '-UserDataDir is, holds or sits inside a real browser profile folder' }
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

# Our processes still alive with the recorded creation time (a process that has exited
# but is still listed while Windows finishes it counts as alive: it may hold files open).
function Get-OursLeft {
    return @($script:Ours.Keys | Where-Object {
            $p = Get-CimInstance Win32_Process -Filter "ProcessId=$_"
            $null -ne $p -and $p.CreationDate -eq $script:Ours[$_]
        })
}

# Loads the small window helper (count and close the top-level windows of one PID).
function Initialize-WindowHelper {
    if (-not ('EgHarness.Windows' -as [type])) {
        Add-Type -Namespace EgHarness -Name Windows -MemberDefinition @'
private delegate bool EnumProc(IntPtr hwnd, IntPtr lParam);
[DllImport("user32.dll")] private static extern bool EnumWindows(EnumProc cb, IntPtr lParam);
[DllImport("user32.dll")] private static extern uint GetWindowThreadProcessId(IntPtr hwnd, out uint pid);
[DllImport("user32.dll")] private static extern bool IsWindowVisible(IntPtr hwnd);
[DllImport("user32.dll")] private static extern bool PostMessage(IntPtr hwnd, uint msg, IntPtr w, IntPtr l);
public static int CountVisible(uint processId) {
    int n = 0;
    EnumWindows(delegate (IntPtr h, IntPtr l) {
        uint owner;
        GetWindowThreadProcessId(h, out owner);
        if (owner == processId && IsWindowVisible(h)) { n++; }
        return true;
    }, IntPtr.Zero);
    return n;
}
public static int CloseAll(uint processId) {
    int n = 0;
    EnumWindows(delegate (IntPtr h, IntPtr l) {
        uint owner;
        GetWindowThreadProcessId(h, out owner);
        if (owner == processId && IsWindowVisible(h)) { PostMessage(h, 0x0010, IntPtr.Zero, IntPtr.Zero); n++; }
        return true;
    }, IntPtr.Zero);
    return n;
}
'@
    }
}

# Asks the windows of one process to close (WM_CLOSE), as a click on X would. Returns how many.
function Close-WindowsOf([int]$ProcessId) {
    Initialize-WindowHelper
    return [EgHarness.Windows]::CloseAll([uint32]$ProcessId)
}

# Waits until a start has finished: the first start of a run becomes the browser (done when
# it shows a window), a later start hands its tab to that browser and exits. Starting the next
# tab before that makes Chromium show "Xenon is unresponsive. Relaunch now?" (seen on build 5
# with a 1 s gap while the first window was still opening). $false after $Seconds.
function Wait-Started([Diagnostics.Process]$Proc, [bool]$First, [int]$Seconds) {
    Initialize-WindowHelper
    $until = (Get-Date).AddSeconds($Seconds)
    while ((Get-Date) -lt $until) {
        if ($First) {
            if ([EgHarness.Windows]::CountVisible([uint32]$Proc.Id) -gt 0) { return $true }
            if ($Proc.HasExited) { return $false }
        }
        elseif ($Proc.HasExited) { return $true }
        Start-Sleep -Milliseconds 250
    }
    return $false
}

# Stops only processes this run started, each checked by PID and creation time. First
# closes their windows so the browser shuts down cleanly and releases its files (a hard
# stop can leave a dying process holding the test folder), then stops what is left.
function Stop-Ours {
    [void](Update-Ours)
    $asked = @()
    foreach ($id in @($script:Ours.Keys)) {
        $p = Get-CimInstance Win32_Process -Filter "ProcessId=$id"
        if ($null -eq $p -or $p.CreationDate -ne $script:Ours[$id]) { continue }
        if ([string]$p.CommandLine -notmatch '--type=' -and (Close-WindowsOf $id) -gt 0) { $asked += $id }
    }
    # Up to 15 s for the browser processes that were asked to close; their helpers follow.
    for ($i = 0; $i -lt 30 -and $asked.Count -gt 0; $i++) {
        [void](Update-Ours)
        $open = @(Get-OursLeft | Where-Object { $asked -contains $_ })
        if ($open.Count -eq 0) { Start-Sleep -Milliseconds 1500; break }
        Start-Sleep -Milliseconds 500
    }
    [void](Update-Ours)
    foreach ($id in @($script:Ours.Keys)) {
        $p = Get-CimInstance Win32_Process -Filter "ProcessId=$id"
        if ($null -eq $p -or $p.CreationDate -ne $script:Ours[$id]) { continue }
        Stop-Process -Id $id -Force -ErrorAction SilentlyContinue
    }
    for ($i = 0; $i -lt 60; $i++) {
        $left = Get-OursLeft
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

    # Private commit (PrivateMemorySize64) = what Chromium's Performance Manager calls the
    # private memory footprint on Windows. Recorded next to the gate metric, never instead of it.
    $commit = @{}
    foreach ($p in @(Get-Process -Name $processName -ErrorAction SilentlyContinue)) {
        $commit[[int]$p.Id] = [double]$p.PrivateMemorySize64
    }
    $footprint = 0.0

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
        if ($commit.ContainsKey($id)) { $footprint += $commit[$id] / 1MB }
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
        FootprintMb  = [Math]::Round($footprint, 1)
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


# Deletes a user-data folder of this harness (marker inside, no link inside); anything else stays.
function Remove-OwnFolder([string]$Dir) {
    if (-not (Test-Path -LiteralPath (Join-Path $Dir $markerName) -PathType Leaf)) { return }
    # Rescan first: a link inside would let a recursive delete reach outside the test folder.
    $tempRoot = (Get-LongPath ([IO.Path]::GetTempPath()))
    if ((Test-LinkOnPath $Dir $tempRoot) -or (Test-LinkInside $Dir)) { Write-Warning "Left in place (is or contains a link): $Dir"; return }
    for ($i = 0; $i -lt 60; $i++) {
        try { [IO.Directory]::Delete($Dir, $true) } catch { }
        if (-not (Test-Path -LiteralPath $Dir)) { return }
        Start-Sleep -Milliseconds 1000
    }
    Write-Warning "Could not delete: $Dir"
}

# The only place a browser is started: the checked exe, and its PID is recorded at once.
function Start-OurBrowser([string[]]$Arguments) {
    $proc = Start-Process -FilePath $script:ExeLong -ArgumentList ($Arguments -join ' ') -PassThru
    $cim = Get-CimInstance Win32_Process -Filter "ProcessId=$($proc.Id)"
    if ($null -ne $cim) { $script:Ours[[int]$proc.Id] = $cim.CreationDate }
    return $proc
}

# One fresh run: open every tab of $TabPlan, wait, sample, stop our processes by PID.
function Invoke-OneRun([string]$Dir, [object[]]$TabPlan, [int]$Port, [bool]$RemoveAfter) {
    New-Item -ItemType Directory -Force -Path $Dir | Out-Null
    [IO.File]::WriteAllText((Join-Path $Dir $markerName), "Made by tests/ram/ram-harness.ps1. Safe to delete.`r`n")
    $script:Ours = @{}
    $taken = $null
    # --profile-directory also skips the profile picker at startup (B6 gap check D6).
    $common = @("--user-data-dir=`"$Dir`"")
    $flags = @('--no-first-run', '--no-default-browser-check') + @($BrowserSwitch)
    try {
        # One start per tab (gradual) or per profile. The first start owns the user-data
        # folder; later starts hand their profile and tabs to it and exit (Chromium's
        # process singleton). Each start must finish before the next one.
        $starts = @()
        if ($Gradual) {
            foreach ($tab in $TabPlan) {
                $starts += , @("--profile-directory=`"Profile $($tab.Profile)`"", '--', ('"' + (Resolve-TabUrl $tab.Url $tab.Index $Port) + '"'))
            }
        }
        else {
            for ($n = 1; $n -le $Profiles; $n++) {
                $addresses = @($TabPlan | Where-Object { $_.Profile -eq $n } | ForEach-Object { '"' + (Resolve-TabUrl $_.Url $_.Index $Port) + '"' })
                $starts += , (@("--profile-directory=`"Profile $n`"", '--') + $addresses)
            }
        }
        for ($i = 0; $i -lt $starts.Count; $i++) {
            $profileArg = $starts[$i][0]
            $proc = Start-OurBrowser ($common + @($profileArg) + $flags + @($starts[$i] | Select-Object -Skip 1))
            if (-not (Wait-Started $proc ($i -eq 0) 60)) {
                $script:FailReason = "Start $($i + 1) of $($starts.Count) did not finish within 60 s (a dialog or a hung browser); the run was stopped."
                return
            }
            [void](Update-Ours)
            if ($i -lt $starts.Count - 1) { Wait-Updating $LaunchGapSec }
        }
        if ($script:LoginWaitSec -gt 0) {
            Write-Host "Log in to the TEST accounts in the opened windows now ($($script:LoginWaitSec) s). Never use real accounts' passwords you do not want in a temp folder."
            Wait-Updating $script:LoginWaitSec
        }
        Wait-Updating $SettleSec
        $taken = Get-AllSamples
    }
    finally {
        Stop-Ours
        if ($RemoveAfter) { Remove-OwnFolder $Dir }
    }
    return , $taken
}

$repoRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$plan = $null
$script:Profile1Url = @()
$script:LoginWaitSec = 0
$script:FailReason = $null
if ($Scenario) {
    if (-not $ScenarioFile) { $ScenarioFile = Join-Path $PSScriptRoot 'scenarios.json' }
    try { $plan = Get-ScenarioPlan $ScenarioFile $Scenario }
    catch { Stop-Refused "scenario file could not be read ($($_.Exception.Message))" }
    if ($null -eq $plan) { Stop-Refused "-Scenario '$Scenario' is not in $ScenarioFile" }
    try {
        $Scripted = [switch]$true
        $Profiles = $plan.Profiles
        $Tabs = $plan.Tabs
        $SettleSec = $plan.SettleSec
        $LaunchGapSec = $plan.LaunchGapSec
        if ($Runs -eq 0) { $Runs = $plan.Runs }
    }
    catch { Stop-Refused "scenario '$Scenario' has a value out of range ($($_.Exception.Message))" }
    if ($plan.Gradual) { $Gradual = [switch]$true }
    $Url = $plan.Urls
    $script:Profile1Url = $plan.Profile1Urls
    $BrowserSwitch = @($plan.Switches) + @($BrowserSwitch)
    $script:LoginWaitSec = $plan.LoginWaitSec
    if ($plan.Pages -and -not $Pages) { $Pages = Join-Path $repoRoot $plan.Pages }
    if (-not $UserDataDir) { $UserDataDir = Join-Path ([IO.Path]::GetTempPath()) ('xenon-ram-{0}-{1}' -f $plan.Id, $PID) }
}
if ($Runs -eq 0) { $Runs = 1 }
if (-not $Scripted -and ($Pages -or $Gradual -or $BrowserSwitch.Count -gt 0 -or $Runs -gt 1)) {
    Stop-Refused '-Pages, -Gradual, -BrowserSwitch and -Runs need -Scripted or -Scenario'
}

$runList = @()
if ($Scripted) {
    $dataDir = Assert-ScriptedInput
    $script:ExeLong = Get-LongPath $Exe
    $tabPlan = Get-TabPlan $Profiles $Tabs $Url $script:Profile1Url ([bool]$Gradual)
    $server = $null
    $assetsDir = $null
    $port = 0
    $failed = $false
    try {
        if ($Pages) {
            # A fresh name every time: a folder this run did not make is never reused or deleted.
            $assetsDir = Join-Path ([IO.Path]::GetTempPath()) ('xenon-ram-pages-{0}-{1}' -f $PID, [Guid]::NewGuid().ToString('N'))
            New-Item -ItemType Directory -Path $assetsDir | Out-Null
            [IO.File]::WriteAllText((Join-Path $assetsDir $markerName), "Made by tests/ram/ram-harness.ps1. Safe to delete.`r`n")
            $maker = Join-Path (Get-LongPath $Pages) 'make-assets.ps1'
            if (Test-Path -LiteralPath $maker -PathType Leaf) { & $maker -OutDir $assetsDir -Seed 7 }
            $server = Start-PageServer (Get-LongPath $Pages) $assetsDir
            $port = $server.Port
        }
        for ($r = 1; $r -le $Runs; $r++) {
            if ($Runs -gt 1) { Write-Host "Run $r of $Runs" }
            $keep = $KeepUserData -and $r -eq $Runs
            $taken = Invoke-OneRun $dataDir $tabPlan $port (-not $keep)
            if ($null -eq $taken) { $failed = $true; break }
            $runList += , [pscustomobject]@{ Samples = $taken; Median = (Get-Median @($taken | ForEach-Object { $_.TotalMb })) }
        }
    }
    finally {
        if ($null -ne $server) { $server.Dispose() }
        if ($assetsDir) { Remove-OwnFolder $assetsDir }
    }
    if ($failed) {
        if ($script:FailReason) { Write-Host $script:FailReason }
        else { Write-Host "The Xenon build exited on its own before it could be measured." }
        exit 4
    }
}
else {
    $taken = Get-AllSamples
    if ($null -eq $taken) {
        Write-Host "$exeName is not running. Open the browser the way you normally use it, then run this again."
        exit 3
    }
    $runList += , [pscustomobject]@{ Samples = $taken; Median = (Get-Median @($taken | ForEach-Object { $_.TotalMb })) }
}

# Median, not average: one short spike (a page loading) must not move the result. With
# several runs: the median of the run medians; the breakdown comes from the middle run.
$byRun = @($runList | Sort-Object Median)
$middleRun = $byRun[[int][Math]::Floor(($byRun.Count - 1) / 2)]
$taken = @($middleRun.Samples)
$sorted = @($taken | Sort-Object TotalMb)
$median = Get-Median @($runList | ForEach-Object { $_.Median })
# The breakdown comes from one real sample, so its parts add up to total_mb.
$typical = $sorted[[int][Math]::Floor(($sorted.Count - 1) / 2)]
$allSamples = @($runList | ForEach-Object { $_.Samples } | Sort-Object TotalMb)

$metric = 'Working Set - Private (performance counter)'
if (@($allSamples | Where-Object { $_.UsedFallback }).Count -gt 0) {
    $metric = 'FALLBACK PrivateMemorySize64 (counters unavailable): higher than the real number, do not compare'
}
$profilesOpen = 'unknown'
if ($typical.Profiles -gt 0) { $profilesOpen = $typical.Profiles }
if ($Scripted) { $profilesOpen = $Profiles }

$verdict = $null
if ($plan -and $null -ne $plan.TargetMb) {
    if ($median -le $plan.TargetMb) { $verdict = 'PASS' }
    elseif ($median -le $plan.LimitMb) { $verdict = 'WARN (over target, under limit)' }
    else { $verdict = 'FAIL (over limit)' }
}
elseif ($plan) { $verdict = 'REPORT ONLY' }
$shared = [Math]::Round($typical.ByType['browser'] + $typical.ByType['gpu-process'] + $typical.ByType['utility'] +
    $typical.ByType['crashpad'] + $typical.ByType['other'], 1)
$tabsShare = [Math]::Round(($typical.ByType['renderer'] + $typical.ByType['extension']) / [Math]::Max(1, $Profiles), 1)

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
    min_mb          = $allSamples[0].TotalMb
    max_mb          = $allSamples[$allSamples.Count - 1].TotalMb
    private_footprint_mb = $typical.FootprintMb
    mode            = $(if ($Scripted) { 'scripted' } else { 'measure' })
}
if ($Scripted) {
    $report['tabs_per_profile'] = $Tabs
    $report['settle_sec'] = $SettleSec
    $report['load'] = $(if ($Gradual) { "one tab every $LaunchGapSec s, round-robin over the profiles" } else { "one start per profile, $LaunchGapSec s apart" })
    $report['runs'] = $runList.Count
    $report['run_medians_mb'] = @($runList | ForEach-Object { $_.Median })
    $report['browser_switches'] = @($BrowserSwitch)
    $report['shared_mb'] = $shared
    $report['tabs_mb_per_profile'] = $tabsShare
}
if ($plan) {
    $report['scenario'] = $plan.Id
    $report['scenario_kind'] = $plan.Kind
    $report['target_mb'] = $plan.TargetMb
    $report['limit_mb'] = $plan.LimitMb
    $report['awake_expected'] = $plan.AwakeExpected
    $report['verdict'] = $verdict
    if ($Pages) { $report['note'] = 'Synthetic offline page set (tests/ram/pages), one host per site; a pass proves the budget for this set only, not for real sites.' }
}

$lines = @(
    "# RAM report: $Browser",
    '',
    "Label: $Label",
    "Time: $($report.timestamp)",
    "Program: $($report.exe)",
    "Metric: $metric",
    "Mode: $($report.mode)$(if ($Scripted) { ", $Profiles profiles x $Tabs tabs, settled $SettleSec s, $($runList.Count) run(s)" })"
)
if ($plan) {
    $lines += "Scenario: $($plan.Id) ($($plan.Kind))$(if ($null -ne $plan.TargetMb) { ", target $($plan.TargetMb) MB, limit $($plan.LimitMb) MB" })"
    $lines += "Verdict: $verdict"
    if ($report.note) { $lines += "Note: $($report.note)" }
}
if ($Scripted -and $BrowserSwitch.Count -gt 0) { $lines += "Switches: $($BrowserSwitch -join ' ')" }
$lines += @(
    '',
    '| What | Value |',
    '|---|---|',
    "| Total RAM (median of $(if ($runList.Count -gt 1) { "$($runList.Count) runs" } else { $taken.Count })) | $median MB |",
    "| Lowest / highest | $($report.min_mb) / $($report.max_mb) MB |",
    "| Private footprint (commit, same sample) | $($typical.FootprintMb) MB |",
    "| Processes | $($report.process_count) |",
    "| Renderer processes (tabs, frames, extensions) | $($report.renderer_count) |",
    "| Profiles seen on the command line (not the number of open profiles) | $profilesOpen |"
)
if ($Scripted) {
    $lines += "| Shared by every profile (browser, GPU, utility, other) | $shared MB |"
    $lines += "| Tabs per profile, on average (renderers and extensions / profiles; a renderer carries no profile flag) | $tabsShare MB |"
}
$lines += @(
    '',
    "| Process type | MB (sample with $($typical.TotalMb) MB) |",
    '|---|---|'
)
foreach ($t in $typeNames) { $lines += "| $t | $($typical.ByType[$t]) |" }

$outPath = (New-Item -ItemType Directory -Force -Path $OutDir).FullName
$suffix = $Browser
if ($Scripted) { $suffix = "$Browser-scripted" }
if ($plan) { $suffix = "$Browser-$($plan.Id)" }
$baseName = Join-Path $outPath ('{0}-{1}' -f $now.ToString('yyyyMMdd-HHmmss'), $suffix)
$utf8 = New-Object Text.UTF8Encoding($false)
[IO.File]::WriteAllText("$baseName.json", (ConvertTo-Json $report -Depth 4), $utf8)
[IO.File]::WriteAllText("$baseName.md", ($lines -join "`r`n") + "`r`n", $utf8)

$lines | ForEach-Object { Write-Host $_ }
Write-Host ''
Write-Host "Saved: $baseName.json"
Write-Host "Saved: $baseName.md"
exit 0
