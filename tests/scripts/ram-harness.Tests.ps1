# Purpose: tests for tests/ram/ram-harness.ps1 (P0-6, P3-18, build 6 L12). Never starts, stops or reads a
# real browser: scripted mode runs against a fake "Xenon" exe built into a temp folder.
. (Join-Path $PSScriptRoot '_helpers.ps1')

# A tiny stand-in browser: ProductName "Xenon"; writes its arguments into the user-data folder.
# Like Chromium's process singleton, the first start for a user-data folder stays: it starts one
# child of itself (like a renderer) and shows one window that is fully transparent and off screen
# (so nothing appears on the desktop) until the window is closed; a later start for the same folder
# only writes its arguments and exits.
function New-FakeXenon([string]$Dir) {
    $exe = Join-Path $Dir 'fake-xenon.exe'
    $code = @'
using System;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Reflection;
using System.Threading;
using System.Windows.Forms;
[assembly: AssemblyProduct("Xenon")]
public static class FakeXenon {
    public static void Main(string[] args) {
        string line = String.Join("\n", args);
        string dir = null;
        foreach (string a in args) {
            if (a.StartsWith("--user-data-dir=")) {
                dir = a.Substring(16).Trim('"');
                File.WriteAllText(Path.Combine(dir, "args-" + Process.GetCurrentProcess().Id + ".txt"), line);
            }
        }
        byte[] ballast = new byte[4 * 1024 * 1024];
        for (int i = 0; i < ballast.Length; i += 4096) { ballast[i] = 1; }
        if (Array.IndexOf(args, "--type=renderer") >= 0 || dir == null) {
            Thread.Sleep(Timeout.Infinite);
            return;
        }
        bool first;
        Mutex m = new Mutex(true, "fake-xenon:" + dir.Replace('\\', '/').ToLowerInvariant(), out first);
        if (!first) { return; }
        Process.Start(Process.GetCurrentProcess().MainModule.FileName, "--type=renderer");
        Form f = new Form();
        f.ShowInTaskbar = false;
        f.FormBorderStyle = FormBorderStyle.None;
        f.StartPosition = FormStartPosition.Manual;
        f.Location = new Point(-32000, -32000);
        f.Size = new Size(1, 1);
        f.Opacity = 0;
        Application.Run(f);
        GC.KeepAlive(m);
        GC.KeepAlive(ballast);
    }
}
'@
    Add-Type -TypeDefinition $code -OutputAssembly $exe -OutputType WindowsApplication -ReferencedAssemblies System.Windows.Forms, System.Drawing
    return $exe
}

# Loads named functions of a script into the caller's scope without running the script.
function Import-ScriptFunction([string]$Path, [string[]]$Names) {
    $ast = [Management.Automation.Language.Parser]::ParseFile($Path, [ref]$null, [ref]$null)
    $text = foreach ($name in $Names) {
        $fn = $ast.Find({ param($n) $n -is [Management.Automation.Language.FunctionDefinitionAst] -and $n.Name -eq $name }, $true)
        $fn.Extent.Text
    }
    return [scriptblock]::Create(($text -join "`n"))
}

function Get-FakeProcess([string]$Exe) {
    return @(Get-CimInstance Win32_Process -Filter "Name='fake-xenon.exe'" | Where-Object { $_.ExecutablePath -eq $Exe })
}

Describe 'ram-harness' {
    $script = Join-Path $RepoRoot 'tests\ram\ram-harness.ps1'
    $t = New-TempRoot @()

    It 'missing browser exits 3 with a message' {
        $r = Invoke-Script $script @('-Browser', 'eg', '-Exe', 'nothere.exe', '-Samples', '1', '-OutDir', $t)
        $r.Code | Should Be 3
        $r.Text | Should Match 'not running'
        @(Get-ChildItem $t).Count | Should Be 0
    }
    It 'reads no AppData, kills nothing by name, stops processes only by PID' {
        $text = [IO.File]::ReadAllText($script)
        $text | Should Not Match 'taskkill|AppData|LOCALAPPDATA|USERPROFILE|\.Kill\('
        $stops = @([regex]::Matches($text, 'Stop-Process[^\r\n]*'))
        $stops.Count | Should Be 1
        $stops[0].Value | Should Match '^Stop-Process -Id \$id '
        @([regex]::Matches($text, 'Start-Process ')).Count | Should Be 1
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

Describe 'ram-harness scripted mode (P3-18)' {
    $script = Join-Path $RepoRoot 'tests\ram\ram-harness.ps1'
    $t = New-TempRoot @()
    $out = Join-Path $t 'out'
    $fake = New-FakeXenon $t
    $base = @('-Browser', 'eg', '-Scripted', '-Samples', '1', '-LaunchGapSec', '0', '-SettleSec', '1', '-OutDir', $out)

    It 'refuses an exe that is not a Xenon build (exit 2, nothing started)' {
        $ps = (Get-Command powershell.exe).Source
        $r = Invoke-Script $script ($base + @('-Exe', $ps, '-UserDataDir', (Join-Path $t 'u1')))
        $r.Code | Should Be 2
        $r.Text | Should Match 'not a Xenon build'
        Test-Path (Join-Path $t 'u1') | Should Be $false
    }
    It 'refuses a relative exe path' {
        $r = Invoke-Script $script ($base + @('-Exe', 'fake-xenon.exe', '-UserDataDir', (Join-Path $t 'u2')))
        $r.Code | Should Be 2
    }
    It 'refuses a user-data folder outside the temp folder' {
        $outside = Join-Path $RepoRoot 'tests\ram\no-such-user-data'
        $r = Invoke-Script $script ($base + @('-Exe', $fake, '-UserDataDir', $outside))
        $r.Code | Should Be 2
        $r.Text | Should Match 'inside the temp folder'
        Test-Path $outside | Should Be $false
    }
    It 'refuses a non-empty folder it did not make, and leaves it untouched' {
        $d = Join-Path $t 'someone-elses'
        New-Item -ItemType Directory -Path $d | Out-Null
        [IO.File]::WriteAllText((Join-Path $d 'Local State'), '{}')
        $r = Invoke-Script $script ($base + @('-Exe', $fake, '-UserDataDir', $d))
        $r.Code | Should Be 2
        @(Get-ChildItem $d -Force).Count | Should Be 1
        (Get-FakeProcess $fake).Count | Should Be 0
    }
    It 'refuses -Url values that are not http, https, file or about (no switch injection)' {
        foreach ($bad in @('javascript:alert(1)', 'https://a.test/x\', 'https://a.test/ --user-data-dir=x', '--user-data-dir=x', 'file:///C:/Windows/win.ini')) {
            $r = Invoke-Script $script ($base + @('-Exe', $fake, '-UserDataDir', (Join-Path $t 'u-url'), '-Url', $bad))
            $r.Code | Should Be 2
            $r.Text | Should Match 'is not an http, https or about address'
        }
        Test-Path (Join-Path $t 'u-url') | Should Be $false
        # A quote cannot survive the powershell -File hop above, so check it directly.
        $ast = [Management.Automation.Language.Parser]::ParseFile($script, [ref]$null, [ref]$null)
        foreach ($name in 'Test-SafeUrl', 'Get-LongPath') {
            $fn = $ast.Find({ param($n) $n -is [Management.Automation.Language.FunctionDefinitionAst] -and $n.Name -eq $name }, $true)
            . ([scriptblock]::Create($fn.Extent.Text))
        }
        $roots = @($t)
        Test-SafeUrl 'about:blank"x' $roots | Should Be $false
        Test-SafeUrl ([Uri](Join-Path $t 'pages\a.html')).AbsoluteUri $roots | Should Be $true
        # Outside the allowed roots, directly or through '..'.
        Test-SafeUrl 'file:///C:/Windows/win.ini' $roots | Should Be $false
        Test-SafeUrl (([Uri](Join-Path $t 'pages')).AbsoluteUri + '/../../../Windows/win.ini') $roots | Should Be $false
        Test-SafeUrl 'file://server/share/a.html' $roots | Should Be $false
    }
    It 'refuses a reused harness folder that contains a link, and leaves the link target alone' {
        $d = Join-Path $t 'u-link'
        $target = Join-Path $t 'link-target'
        New-Item -ItemType Directory -Path $d, $target | Out-Null
        [IO.File]::WriteAllText((Join-Path $d '.xenon-ram-harness'), 'x')
        [IO.File]::WriteAllText((Join-Path $target 'keep.txt'), 'x')
        cmd /c mklink /J (Join-Path $d 'j') $target | Out-Null
        $r = Invoke-Script $script ($base + @('-Exe', $fake, '-UserDataDir', $d))
        $r.Code | Should Be 2
        $r.Text | Should Match 'contains a link'
        Test-Path (Join-Path $target 'keep.txt') | Should Be $true
        [IO.Directory]::Delete((Join-Path $d 'j'))
    }
    It 'Add-OwnChildren adopts a child only of a live parent with the recorded start time and the same exe' {
        $ast = [Management.Automation.Language.Parser]::ParseFile($script, [ref]$null, [ref]$null)
        $fn = $ast.Find({ param($n) $n -is [Management.Automation.Language.FunctionDefinitionAst] -and $n.Name -eq 'Add-OwnChildren' }, $true)
        . ([scriptblock]::Create($fn.Extent.Text))
        $t0 = Get-Date '2027-01-01T10:00:00'
        $exe = 'C:\x\chrome.exe'
        function P($id, $parent, $start, $path) { New-Object psobject -Property @{ ProcessId = $id; ParentProcessId = $parent; CreationDate = $start; ExecutablePath = $path } }
        # PID 100 was ours but exited; an unrelated process reused it (new start time) and has a child.
        $ours = @{ 100 = $t0 }
        Add-OwnChildren @((P 100 1 $t0.AddMinutes(5) $exe), (P 200 100 $t0.AddMinutes(6) $exe)) $ours $exe
        $ours.ContainsKey(200) | Should Be $false
        # Parent gone from the list: nothing adopted.
        $ours = @{ 100 = $t0 }
        Add-OwnChildren @((P 200 100 $t0.AddMinutes(1) $exe)) $ours $exe
        $ours.ContainsKey(200) | Should Be $false
        # Live parent with the recorded time, but the child runs another exe.
        $ours = @{ 100 = $t0 }
        Add-OwnChildren @((P 100 1 $t0 $exe), (P 200 100 $t0.AddMinutes(1) 'C:\y\chrome.exe')) $ours $exe
        $ours.ContainsKey(200) | Should Be $false
        # The real case: live parent, same exe, grandchild too.
        $ours = @{ 100 = $t0 }
        Add-OwnChildren @((P 300 200 $t0.AddMinutes(2) $exe), (P 100 1 $t0 $exe), (P 200 100 $t0.AddMinutes(1) $exe)) $ours $exe
        ($ours.ContainsKey(200) -and $ours.ContainsKey(300)) | Should Be $true
    }
    It 'runs 2 profiles x 3 tabs, measures only its own processes, stops only them' {
        # A process the harness did not start: it must survive the run.
        $other = Start-Process -FilePath $fake -ArgumentList '--type=renderer' -PassThru
        try {
            $d = Join-Path $t 'u-run'
            $r = Invoke-Script $script ($base + @('-Exe', $fake, '-UserDataDir', $d, '-Profiles', '2', '-Tabs', '3',
                        '-Url', 'about:blank', '-KeepUserData'))
            $r.Code | Should Be 0
            $j = Get-Content (Get-ChildItem $out -Filter '*-eg-scripted.json').FullName -Raw | ConvertFrom-Json
            $j.mode | Should Be 'scripted'
            $j.profiles_open | Should Be 2
            $j.tabs_per_profile | Should Be 3
            # The browser (first start) and its child; the second start handed over and exited.
            # The outside process is not counted.
            $j.process_count | Should Be 2
            ($j.total_mb -gt 0) | Should Be $true
            Test-Path (Join-Path $d '.xenon-ram-harness') | Should Be $true
            $starts = @(Get-ChildItem $d -Filter 'args-*.txt' | ForEach-Object { [IO.File]::ReadAllText($_.FullName) })
            $starts.Count | Should Be 2
            ($starts -join "`n") | Should Match '--profile-directory=Profile 2'
            @([regex]::Matches($starts[0], 'about:blank')).Count | Should Be 3
            # The addresses follow a '--', so none can be read as a switch.
            $starts[0] | Should Match "(?m)^--\r?\nabout:blank"
            $left = @(Get-FakeProcess $fake)
            $left.Count | Should Be 1
            $left[0].ProcessId | Should Be $other.Id
        }
        finally { Stop-Process -Id $other.Id -Force -ErrorAction SilentlyContinue }
    }
    It 'deletes its own user-data folder after the run unless asked to keep it' {
        $d = Join-Path $t 'u-clean'
        $r = Invoke-Script $script ($base + @('-Exe', $fake, '-UserDataDir', $d))
        $r.Code | Should Be 0
        Test-Path $d | Should Be $false
        (Get-FakeProcess $fake).Count | Should Be 0
    }
    foreach ($p in @(Get-FakeProcess $fake)) { Stop-Process -Id $p.ProcessId -Force -ErrorAction SilentlyContinue }
    Start-Sleep -Milliseconds 500
    Remove-TempRoot $t
}

Describe 'ram-harness scenarios and page set (build 6 L12)' {
    $script = Join-Path $RepoRoot 'tests\ram\ram-harness.ps1'
    $scenarios = Join-Path $RepoRoot 'tests\ram\scenarios.json'
    $pages = Join-Path $RepoRoot 'tests\ram\pages'
    . (Import-ScriptFunction $script @('Get-ScenarioPlan', 'Get-Median', 'Get-TabPlan', 'Resolve-TabUrl', 'Test-PageName',
            'Test-RealProfilePath', 'Test-SafeSwitch', 'Test-SafeUrl', 'Get-LongPath', 'Start-PageServer'))
    $t = New-TempRoot @()

    It 'reads five-profiles-60 as 5 x 12, one tab every 3 s, 180 s settle, 3 runs, 800 / 900 MB' {
        $p = Get-ScenarioPlan $scenarios 'five-profiles-60'
        $p.Kind | Should Be 'scenarios'
        $p.Profiles | Should Be 5
        $p.Tabs | Should Be 12
        $p.Gradual | Should Be $true
        $p.LaunchGapSec | Should Be 3
        $p.SettleSec | Should Be 180
        $p.Runs | Should Be 3
        $p.TargetMb | Should Be 800
        $p.LimitMb | Should Be 900
        $p.AwakeExpected | Should Be 6
        $p.Pages | Should Be 'tests/ram/pages'
        @($p.Urls).Count | Should Be 5
    }
    It 'reads the older scenarios (totals spread over the profiles, minutes), the report-only one, and refuses unknown ids' {
        $p = Get-ScenarioPlan $scenarios 'fifteen-profiles'
        $p.Tabs | Should Be 3
        $p.SettleSec | Should Be 120
        $p.Gradual | Should Be $false
        @($p.Urls) | Should Be 'about:blank'
        $r = Get-ScenarioPlan $scenarios 'real-sites-reported'
        $r.Kind | Should Be 'reported'
        $r.TargetMb | Should Be $null
        $r.LoginWaitSec | Should Be 300
        $g = Get-ScenarioPlan $scenarios 'probe-5x3-discard64'
        @($g.Switches) | Should Be '--force-gpu-mem-discardable-limit-mb=64'
        Get-ScenarioPlan $scenarios 'no-such-scenario' | Should Be $null
        # Every gated scenario has a target at or under its limit; ids are unique.
        $json = Get-Content -LiteralPath $scenarios -Raw | ConvertFrom-Json
        @($json.scenarios | Where-Object { $_.target_mb -gt $_.limit_mb }).Count | Should Be 0
        $ids = @($json.scenarios + $json.reported + $json.probes | ForEach-Object { $_.id })
        @($ids | Sort-Object -Unique).Count | Should Be $ids.Count
        foreach ($id in $ids) {
            $s = Get-ScenarioPlan $scenarios $id
            foreach ($sw in @($s.Switches)) { Test-SafeSwitch $sw | Should Be $true }
            foreach ($u in @($s.Urls) + @($s.Profile1Urls)) {
                if (Test-PageName $u) { Test-Path (Join-Path $pages ($u -split '\?')[0]) | Should Be $true }
                else { Test-SafeUrl $u @($t) | Should Be $true }
            }
        }
    }
    It 'takes the median (odd and even counts)' {
        Get-Median @(5, 1, 3) | Should Be 3
        Get-Median @(4, 1, 3, 2) | Should Be 2.5
        Get-Median @(700.04) | Should Be 700
    }
    It 'plans tabs round-robin over the profiles, one host per site (12 hosts), profile 1 override' {
        $plan = Get-TabPlan 5 12 @('a.html', 'b.html') @() $true
        $plan.Count | Should Be 60
        (@($plan[0..4] | ForEach-Object { $_.Profile }) -join ',') | Should Be '1,2,3,4,5'
        $plan[5].Index | Should Be 1
        $plan[5].Url | Should Be 'b.html'
        $hosts = @($plan | Where-Object { $_.Profile -eq 1 } | ForEach-Object { ([Uri](Resolve-TabUrl $_.Url $_.Index 8080)).Host })
        @($hosts | Sort-Object -Unique).Count | Should Be 12
        $hosts[0] | Should Be 'site1.localhost'
        Resolve-TabUrl 'chrome://newtab/' 3 8080 | Should Be 'chrome://newtab/'
        $bulk = Get-TabPlan 2 3 @('x.html') @('y.html') $false
        (@($bulk | ForEach-Object { "$($_.Profile)$($_.Url)" }) -join ',') | Should Be '1y.html,1y.html,1y.html,2x.html,2x.html,2x.html'
    }
    It 'refuses a real profile folder by name, also when the temp folder is redirected there' {
        $local = 'C:\Users\someone\LocalData'
        Test-RealProfilePath "$local\ElectroGlobal\Xenon\User Data" $local | Should Be $true
        Test-RealProfilePath "$local\ElectroGlobal\Xenon\User Data\Profile 1" $local | Should Be $true
        Test-RealProfilePath "$local\ElectroGlobal\Xenon" $local | Should Be $true
        Test-RealProfilePath "$local\Google\Chrome\User Data\" $local | Should Be $true
        Test-RealProfilePath "$local\Xenon\User Data" $local | Should Be $true
        Test-RealProfilePath 'D:\anything\User Data\x' $local | Should Be $true
        Test-RealProfilePath "$local\Temp\xenon-ram-b6" $local | Should Be $false
        # End to end: the harness refuses the real Xenon folder by its name, before any disk access (exit 2).
        $fake = New-FakeXenon $t
        $real = Join-Path ([Environment]::GetFolderPath('LocalApplicationData')) 'ElectroGlobal\Xenon\User Data'
        $r = Invoke-Script $script @('-Browser', 'eg', '-Scripted', '-Exe', $fake, '-UserDataDir', $real, '-OutDir', $t)
        $r.Code | Should Be 2
        $r.Text | Should Match 'real browser profile folder'
        $text = [IO.File]::ReadAllText($script)
        $assert = $text.Substring($text.IndexOf('function Assert-ScriptedInput'))
        $first = $assert.IndexOf('Test-RealProfilePath ([IO.Path]::GetFullPath($UserDataDir))')
        ($first -gt 0 -and $first -lt $assert.IndexOf('Get-LongPath')) | Should Be $true
    }
    It 'allows only the investigation switches and a few browser pages' {
        Test-SafeSwitch '--force-gpu-mem-discardable-limit-mb=64' | Should Be $true
        Test-SafeSwitch '--disable-gpu-rasterization' | Should Be $true
        foreach ($bad in '--user-data-dir=x', '--remote-debugging-port=9222', '--disable-gpu-rasterization x', '--load-extension=C:\x') {
            Test-SafeSwitch $bad | Should Be $false
        }
        Test-SafeUrl 'chrome://eg-memory/' @($t) | Should Be $true
        Test-SafeUrl 'chrome://settings/' @($t) | Should Be $false
        Test-PageName 'blur.html?blur=0' | Should Be $true
        Test-PageName '../x.html' | Should Be $false
    }
    It 'page server listens on 127.0.0.1 only and serves only page files and pictures' {
        $assets = Join-Path $t 'assets'
        & (Join-Path $pages 'make-assets.ps1') -OutDir $assets -Seed 7 -Count 1
        $server = Start-PageServer $pages $assets
        try {
            $listen = @(Get-NetTCPConnection -State Listen -LocalPort $server.Port -ErrorAction SilentlyContinue)
            $listen.Count | Should BeGreaterThan 0
            @($listen | Where-Object { $_.LocalAddress -ne '127.0.0.1' }).Count | Should Be 0
            function Get-Status([string]$Path, [string]$HostName) {
                $req = [Net.HttpWebRequest]::Create("http://127.0.0.1:$($server.Port)$Path")
                $req.Proxy = $null
                if ($HostName) { $req.Host = $HostName }
                try { $res = $req.GetResponse(); $code = [int]$res.StatusCode; $res.Close(); return $code }
                catch [Net.WebException] { if ($_.Exception.Response) { return [int]$_.Exception.Response.StatusCode }; throw }
            }
            Get-Status '/list.html' 'site3.localhost' | Should Be 200
            Get-Status '/blur.html?blur=0' '' | Should Be 200
            Get-Status '/assets/picture-01.bmp' '' | Should Be 200
            Get-Status '/make-assets.ps1' '' | Should Be 404
            Get-Status '/../scenarios.json' '' | Should Be 404
            Get-Status '/%2e%2e/scenarios.json' '' | Should Be 404
            Get-Status '/README.html' '' | Should Be 404
        }
        finally { $server.Dispose() }
    }
    It 'page generator makes the same bytes from the same seed (about 2 MB) and other bytes from another seed' {
        $maker = Join-Path $pages 'make-assets.ps1'
        & $maker -OutDir (Join-Path $t 'g1') -Seed 7
        & $maker -OutDir (Join-Path $t 'g2') -Seed 7
        & $maker -OutDir (Join-Path $t 'g3') -Seed 8
        $h = { param($d) (Get-ChildItem $d -Filter '*.bmp' | Sort-Object Name | ForEach-Object { (Get-FileHash $_.FullName -Algorithm SHA256).Hash }) -join ',' }
        (& $h (Join-Path $t 'g1')) | Should Be (& $h (Join-Path $t 'g2'))
        (& $h (Join-Path $t 'g1')) | Should Not Be (& $h (Join-Path $t 'g3'))
        $bytes = (Get-ChildItem (Join-Path $t 'g1') -Filter '*.bmp' | Measure-Object Length -Sum).Sum
        ($bytes -gt 1.8MB -and $bytes -lt 2.5MB) | Should Be $true
    }
    It 'keeps the committed page set small and offline (no remote address, no third-party code)' {
        $files = @(Get-ChildItem $pages -File)
        ($files | Measure-Object Length -Sum).Sum | Should BeLessThan 3MB
        @($files | Where-Object { $_.Extension -notin '.html', '.ps1' }).Count | Should Be 0
        foreach ($f in $files | Where-Object { $_.Extension -eq '.html' }) {
            [IO.File]::ReadAllText($f.FullName) | Should Not Match '(?i)(src|href)\s*=\s*"(https?:)?//'
        }
    }
    It 'scenario mode runs 2 fresh runs of a page scenario, one launch per tab, reports the median and verdict' {
        $began = Get-Date
        $fake = Join-Path $t 'fake-xenon.exe'
        $file = Join-Path $t 'scen.json'
        [IO.File]::WriteAllText($file, '{ "scenarios": [ { "id": "tiny", "profiles": 2, "tabs_per_profile": 2, "load_gap_sec": 0, "settle_sec": 1, "runs": 2, "target_mb": 1, "limit_mb": 100000, "pages": "tests/ram/pages", "urls": ["list.html"] } ] }')
        $out = Join-Path $t 'out-s'
        $d = Join-Path $t 'u-scen'
        $r = Invoke-Script $script @('-Browser', 'eg', '-Scenario', 'tiny', '-ScenarioFile', $file, '-Exe', $fake,
            '-UserDataDir', $d, '-Samples', '1', '-OutDir', $out, '-KeepUserData')
        $r.Code | Should Be 0
        $j = Get-Content (Get-ChildItem $out -Filter '*-eg-tiny.json').FullName -Raw | ConvertFrom-Json
        $j.scenario | Should Be 'tiny'
        $j.runs | Should Be 2
        @($j.run_medians_mb).Count | Should Be 2
        $j.verdict | Should Match '^WARN'
        $j.target_mb | Should Be 1
        ($j.private_footprint_mb -gt 0) | Should Be $true
        # Last run kept (-KeepUserData): 4 launches, one tab each, on distinct *.localhost hosts.
        $starts = @(Get-ChildItem $d -Filter 'args-*.txt' | ForEach-Object { [IO.File]::ReadAllText($_.FullName) })
        $starts.Count | Should Be 4
        ($starts -join "`n") | Should Match 'http://site2\.localhost:\d+/list\.html'
        (Get-FakeProcess $fake).Count | Should Be 0
        # The pictures folder of the run is gone.
        @(Get-ChildItem ([IO.Path]::GetTempPath()) -Directory -Filter 'xenon-ram-pages-*' |
            Where-Object { $_.CreationTime -ge $began -and -not (Get-Process -Id ([int]($_.Name -replace '\D', '')) -ErrorAction SilentlyContinue) }).Count | Should Be 0
    }
    It 'refuses an unknown scenario, a bad switch, and page names without -Pages (exit 2)' {
        $r = Invoke-Script $script @('-Browser', 'eg', '-Scenario', 'no-such', '-Exe', 'x.exe')
        $r.Code | Should Be 2
        $fake = Join-Path $t 'fake-xenon.exe'
        $r = Invoke-Script $script @('-Browser', 'eg', '-Scripted', '-Exe', $fake, '-UserDataDir', (Join-Path $t 'u-sw'), '-BrowserSwitch', '--remote-debugging-port=1')
        $r.Code | Should Be 2
        $r = Invoke-Script $script @('-Browser', 'eg', '-Scripted', '-Exe', $fake, '-UserDataDir', (Join-Path $t 'u-pg'), '-Url', 'list.html')
        $r.Code | Should Be 2
        $r = Invoke-Script $script @('-Browser', 'eg', '-Exe', $fake, '-BrowserSwitch', '--disable-gpu-rasterization')
        $r.Code | Should Be 2
    }
    foreach ($p in @(Get-FakeProcess (Join-Path $t 'fake-xenon.exe'))) { Stop-Process -Id $p.ProcessId -Force -ErrorAction SilentlyContinue }
    Start-Sleep -Milliseconds 500
    Remove-TempRoot $t
}
