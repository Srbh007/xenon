# Purpose: tests for tests/ram/ram-harness.ps1 (P0-6, P3-18). Never starts, stops or reads a real
# browser: scripted mode runs against a fake "Xenon" exe built into a temp folder.
. (Join-Path $PSScriptRoot '_helpers.ps1')

# A tiny stand-in browser: ProductName "Xenon"; writes its arguments into the user-data folder,
# starts one child of itself (like a renderer) and then waits until it is stopped.
function New-FakeXenon([string]$Dir) {
    $exe = Join-Path $Dir 'fake-xenon.exe'
    $code = @'
using System;
using System.Diagnostics;
using System.IO;
using System.Reflection;
using System.Threading;
[assembly: AssemblyProduct("Xenon")]
public static class FakeXenon {
    public static void Main(string[] args) {
        string line = String.Join("\n", args);
        foreach (string a in args) {
            if (a.StartsWith("--user-data-dir=")) {
                string dir = a.Substring(16).Trim('"');
                File.WriteAllText(Path.Combine(dir, "args-" + Process.GetCurrentProcess().Id + ".txt"), line);
            }
        }
        if (Array.IndexOf(args, "--type=renderer") < 0) {
            Process.Start(Process.GetCurrentProcess().MainModule.FileName, "--type=renderer");
        }
        byte[] ballast = new byte[4 * 1024 * 1024];
        for (int i = 0; i < ballast.Length; i += 4096) { ballast[i] = 1; }
        Thread.Sleep(Timeout.Infinite);
        GC.KeepAlive(ballast);
    }
}
'@
    Add-Type -TypeDefinition $code -OutputAssembly $exe -OutputType WindowsApplication
    return $exe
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
            # 2 started + 2 children; the outside process is not counted.
            $j.process_count | Should Be 4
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
