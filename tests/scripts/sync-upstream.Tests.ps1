# Purpose: tests for scripts/sync-upstream.ps1 (P0-2 A1, A4; P1-01) in a temp root, from a local Helium clone.
# Set EG_HELIUM_CLONE to the clone path.
. (Join-Path $PSScriptRoot '_helpers.ps1')
$clone = $env:EG_HELIUM_CLONE
if (-not $clone) { $clone = Join-Path $env:LOCALAPPDATA 'Temp\claude\s\532310472331\scratchpad\helium-src' }

function Get-TreeHash([string]$Dir) {
    (Get-ChildItem -LiteralPath $Dir -Recurse -File -Force | Sort-Object FullName |
        ForEach-Object { $_.FullName.Substring($Dir.Length) + ' ' + (Get-FileHash -LiteralPath $_.FullName).Hash }) -join "`n"
}

Describe 'sync-upstream' {
    $t = New-TempRoot @('scripts\sync-upstream.ps1', 'browser\series-remove.txt')
    $script = Join-Path $t 'scripts\sync-upstream.ps1'
    $helium = Join-Path $t 'browser\helium'
    $lock = Join-Path $t 'browser\upstream.lock'
    $r1 = Invoke-Script $script @('-Source', $clone)

    It 'first sync exits 0, no .git, pinned commit and Chromium version' {
        $r1.Code | Should Be 0
        Test-Path (Join-Path $helium '.git') | Should Be $false
        $j = Get-Content $lock -Raw | ConvertFrom-Json
        $j.helium_commit | Should Be 'c52cabb998bfdb6663ea1217e4aae0ed605bad94'
        $j.chromium_version | Should Be '159.0.8154.112'
    }
    It 'patch series is LF only' {
        [IO.File]::ReadAllText((Join-Path $helium 'patches\series')).Contains("`r") | Should Be $false
    }
    It 'second sync is idempotent and drops stray files' {
        $h1 = Get-TreeHash $helium
        $l1 = [IO.File]::ReadAllText($lock)
        Set-Content (Join-Path $helium 'stray.txt') 'x'
        (Invoke-Script $script @('-Source', $clone)).Code | Should Be 0
        [IO.File]::ReadAllText($lock) | Should BeExactly $l1
        (Get-TreeHash $helium) | Should BeExactly $h1
    }
    It 'a bad source exits 1 and keeps the old copy' {
        (Invoke-Script $script @('-Source', (Join-Path $t 'scripts'))).Code | Should Be 1
        Test-Path (Join-Path $helium 'patches\series') | Should Be $true
    }
    It 'a removal naming a gone patch exits 2' {
        Add-Line (Join-Path $t 'browser\series-remove.txt') 'helium/core/no-such.patch # fake'
        (Invoke-Script $script @('-Source', $clone)).Code | Should Be 2
    }
    It 'the delete guard allows exactly the three vendor folders' {
        $text = [IO.File]::ReadAllText($script)
        $text | Should Match "\`$allowed = @\('browser\\helium', 'windows', 'services\\eg-services'\)"
        $text | Should Match 'cnotcontains \$Target\) \{ throw'
    }
    Remove-TempRoot $t
}

# Why: small stand-in repos let the windows and services cases run without the network.
function New-FakeRepo([string]$Dir, [string[]]$Files) {
    foreach ($f in $Files) {
        $path = Join-Path $Dir $f
        New-Item -ItemType Directory -Path (Split-Path -Parent $path) -Force | Out-Null
        [IO.File]::WriteAllText($path, "x`n")
    }
    $ErrorActionPreference = 'Continue'
    & git -C $Dir init -q
    & git -C $Dir -c core.autocrlf=false add -A
    & git -C $Dir -c user.name=t -c user.email=t@t.invalid -c commit.gpgsign=false commit -q -m fake
}

Describe 'sync-upstream -Repo' {
    $t = New-TempRoot @('scripts\sync-upstream.ps1')
    $script = Join-Path $t 'scripts\sync-upstream.ps1'
    $lock = Join-Path $t 'browser\upstream.lock'
    New-Item -ItemType Directory -Path (Join-Path $t 'browser') | Out-Null
    [IO.File]::WriteAllText($lock, '{ "helium_repo": "r", "helium_commit": "abc", "chromium_version": "1", "helium_version": "2", "synced_at": "2000-01-01" }')
    $fakeWin = Join-Path $t 'fake-windows'
    $fakeSvc = Join-Path $t 'fake-services'
    New-FakeRepo $fakeWin @('build.py', 'signing.py')
    New-FakeRepo $fakeSvc @('compose.yml', 'svc\a.txt')
    $cases = @(
        @{ Repo = 'windows'; Source = $fakeWin; Wrong = $fakeSvc; Dir = Join-Path $t 'windows' },
        @{ Repo = 'services'; Source = $fakeSvc; Wrong = $fakeWin; Dir = Join-Path $t 'services\eg-services' }
    )

    It 'a bad -Repo value exits 1 and changes nothing' {
        $before = [IO.File]::ReadAllText($lock)
        (Invoke-Script $script @('-Repo', 'nope', '-Source', $fakeWin)).Code | Should Be 1
        [IO.File]::ReadAllText($lock) | Should BeExactly $before
    }
    It 'each repo vendors into its own folder and keeps the other lock fields' {
        foreach ($c in $cases) { (Invoke-Script $script @('-Repo', $c.Repo, '-Source', $c.Source)).Code | Should Be 0 }
        $j = Get-Content $lock -Raw | ConvertFrom-Json
        $j.helium_commit | Should Be 'abc'
        $j.chromium_version | Should Be '1'
        $j.helium_windows_repo | Should Be 'https://github.com/imputnet/helium-windows'
        $j.helium_windows_commit.Length | Should Be 40
        $j.helium_services_repo | Should Be 'https://github.com/imputnet/helium-services'
        $j.helium_services_commit.Length | Should Be 40
        foreach ($c in $cases) { Test-Path (Join-Path $c.Dir '.git') | Should Be $false }
    }
    It 'a second run gives an identical lock' {
        $before = [IO.File]::ReadAllText($lock)
        foreach ($c in $cases) { (Invoke-Script $script @('-Repo', $c.Repo, '-Source', $c.Source)).Code | Should Be 0 }
        [IO.File]::ReadAllText($lock) | Should BeExactly $before
    }
    It 'a source that is the wrong repo exits 1 and keeps the old copy' {
        foreach ($c in $cases) {
            Set-Content (Join-Path $c.Dir 'keep.txt') 'x'
            (Invoke-Script $script @('-Repo', $c.Repo, '-Source', $c.Wrong)).Code | Should Be 1
            Test-Path (Join-Path $c.Dir 'keep.txt') | Should Be $true
        }
        (Invoke-Script $script @('-Repo', 'helium', '-Source', $fakeWin)).Code | Should Be 1
    }
    It 'a junction inside a target, or as its parent, stops the delete' {
        $outside = Join-Path $t 'outside'
        New-Item -ItemType Directory -Path (Join-Path $outside 'eg-services') -Force | Out-Null
        Set-Content (Join-Path $outside 'eg-services\precious.txt') 'x'
        foreach ($c in $cases) {
            $link = Join-Path $c.Dir 'link'
            New-Item -ItemType Junction -Path $link -Target $outside | Out-Null
            (Invoke-Script $script @('-Repo', $c.Repo, '-Source', $c.Source)).Code | Should Be 1
            [IO.Directory]::Delete($link)
        }
        $services = Join-Path $t 'services'
        Remove-Item -LiteralPath $services -Recurse -Force
        New-Item -ItemType Junction -Path $services -Target $outside | Out-Null
        (Invoke-Script $script @('-Repo', 'services', '-Source', $fakeSvc)).Code | Should Be 1
        [IO.Directory]::Delete($services)
        Test-Path (Join-Path $outside 'eg-services\precious.txt') | Should Be $true
    }
    Remove-TempRoot $t
}
