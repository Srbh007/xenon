# Purpose: P3-01b. vendor-eg-crates.ps1 checks sha256 before unpacking, refuses unsafe archives,
# falls back to EG_CRATES_MIRROR and skips crates already in place. Fake .crate files, no network.
. (Join-Path $PSScriptRoot '_helpers.ps1')

$Script = Join-Path $RepoRoot 'scripts\vendor-eg-crates.ps1'

# Why a hand-made tar: tests must not depend on tar.exe and must be able to build unsafe entries.
function New-TarHeader([string]$Name, [int64]$Size, [char]$Type) {
    $h = New-Object byte[] 512
    $n = [Text.Encoding]::ASCII.GetBytes($Name); [Array]::Copy($n, 0, $h, 0, [Math]::Min($n.Length, 100))
    $put = { param($off, $text) $b = [Text.Encoding]::ASCII.GetBytes($text); [Array]::Copy($b, 0, $h, $off, $b.Length) }
    & $put 100 '0000644'; & $put 108 '0000000'; & $put 116 '0000000'
    & $put 124 ([Convert]::ToString($Size, 8).PadLeft(11, '0')); & $put 136 '00000000000'
    $h[156] = [byte]$Type
    & $put 257 'ustar'; & $put 263 '00'
    for ($i = 148; $i -lt 156; $i++) { $h[$i] = 32 }
    $sum = 0; foreach ($b in $h) { $sum += $b }
    & $put 148 ([Convert]::ToString($sum, 8).PadLeft(6, '0')); $h[154] = 0
    return , $h
}

function New-FakeCrate([string]$Path, $Entries) {
    $ms = New-Object IO.MemoryStream
    foreach ($e in $Entries) {
        $data = [Text.Encoding]::UTF8.GetBytes([string]$e.Text)
        $type = if ($e.Type) { [char]$e.Type } else { [char]'0' }
        $size = if ($type -eq '0') { $data.Length } else { 0 }
        $h = New-TarHeader $e.Name $size $type
        $ms.Write($h, 0, 512)
        if ($size -gt 0) { $ms.Write($data, 0, $size); $pad = (512 - ($size % 512)) % 512; $ms.Write((New-Object byte[] $pad), 0, $pad) }
    }
    $ms.Write((New-Object byte[] 1024), 0, 1024)
    $out = New-Object IO.MemoryStream
    $gz = New-Object IO.Compression.GZipStream($out, [IO.Compression.CompressionMode]::Compress)
    $tar = $ms.ToArray(); $gz.Write($tar, 0, $tar.Length); $gz.Dispose()
    New-Item -ItemType Directory -Path (Split-Path -Parent $Path) -Force | Out-Null
    [IO.File]::WriteAllBytes($Path, $out.ToArray())
    return (Get-FileHash -Algorithm SHA256 -LiteralPath $Path).Hash.ToLower()
}

function New-Case([string]$Name, $Entries, [string]$Sha = '') {
    $temp = New-TempRoot @()
    $src = Join-Path $temp 'src'
    New-Item -ItemType Directory -Path (Join-Path $src 'third_party\rust\chromium_crates_io') -Force | Out-Null
    $reg = Join-Path $temp 'registry'
    $hash = New-FakeCrate (Join-Path $reg "$Name\$Name-0.1.0.crate") $Entries
    if (-not $Sha) { $Sha = $hash }
    $lock = Join-Path $temp 'crates.lock'
    [IO.File]::WriteAllText($lock, "# test lock`n$Name 0.1.0 $Sha`n")
    return New-Object psobject -Property @{ Temp = $temp; Src = $src; Lock = $lock; Registry = 'file:///' + ($reg -replace '\\', '/'); Reg = $reg
        Vendor = Join-Path $src "third_party\rust\chromium_crates_io\vendor\$Name-v0_1" }
}

function Invoke-Vendor($Case, [string]$Registry = '') {
    if (-not $Registry) { $Registry = $Case.Registry }
    return Invoke-Script $Script @('-Src', $Case.Src, '-Lock', $Case.Lock, '-Registry', $Registry, '-TimeoutSec', '5')
}

$good = @(@{ Name = 'fake-0.1.0/'; Type = '5' }, @{ Name = 'fake-0.1.0/Cargo.toml'; Text = "[package]`nname = `"fake`"`n" }, @{ Name = 'fake-0.1.0/src/lib.rs'; Text = 'pub fn f() {}' })

Describe 'vendor-eg-crates good crate' {
    $env:EG_CRATES_MIRROR = ''
    $c = New-Case 'fake' $good
    $run = Invoke-Vendor $c
    It 'succeeds' { $run.Code | Should Be 0 }
    It 'unpacks into the gnrt epoch folder' {
        Test-Path -LiteralPath (Join-Path $c.Vendor 'src\lib.rs') | Should Be $true
        [IO.File]::ReadAllText((Join-Path $c.Vendor 'src\lib.rs')) | Should Be 'pub fn f() {}'
    }
    It 'writes the empty cargo checksum file and the hash marker' {
        [IO.File]::ReadAllText((Join-Path $c.Vendor '.cargo-checksum.json')).Trim() | Should Be '{"files":{}}'
        Test-Path -LiteralPath (Join-Path $c.Vendor '.eg-crate-sha256') | Should Be $true
    }
    It 'skips the crate on a rerun' {
        $again = Invoke-Vendor $c
        $again.Code | Should Be 0
        $again.Text | Should Match 'skipped fake 0\.1\.0'
        $again.Text | Should Match 'unpacked 0, skipped 1'
    }
    It 'unpacks again when the marker hash differs' {
        [IO.File]::WriteAllText((Join-Path $c.Vendor '.eg-crate-sha256'), ('0' * 64))
        [IO.File]::WriteAllText((Join-Path $c.Vendor 'stale.txt'), 'old')
        $again = Invoke-Vendor $c
        $again.Text | Should Match 'unpacked 1'
        Test-Path -LiteralPath (Join-Path $c.Vendor 'stale.txt') | Should Be $false
    }
    Remove-TempRoot $c.Temp
}

Describe 'vendor-eg-crates refuses bad input' {
    $env:EG_CRATES_MIRROR = ''
    It 'refuses a sha256 mismatch and unpacks nothing' {
        $c = New-Case 'fake' $good ('a' * 64)
        $run = Invoke-Vendor $c
        $run.Code | Should Be 1
        $run.Text | Should Match 'sha256'
        Test-Path -LiteralPath $c.Vendor | Should Be $false
        Remove-TempRoot $c.Temp
    }
    It 'refuses a parent (..) path' {
        $c = New-Case 'fake' @(@{ Name = 'fake-0.1.0/../../evil.txt'; Text = 'x' })
        $run = Invoke-Vendor $c
        $run.Code | Should Be 1
        $run.Text | Should Match 'parent'
        @(Get-ChildItem -LiteralPath $c.Temp -Recurse -Filter 'evil.txt').Count | Should Be 0
        Remove-TempRoot $c.Temp
    }
    It 'refuses an absolute path' {
        $c = New-Case 'fake' @(@{ Name = '/tmp/evil.txt'; Text = 'x' })
        $run = Invoke-Vendor $c
        $run.Code | Should Be 1
        $run.Text | Should Match 'absolute'
        Remove-TempRoot $c.Temp
    }
    It 'refuses a symlink entry' {
        $c = New-Case 'fake' @(@{ Name = 'fake-0.1.0/link'; Type = '2' })
        $run = Invoke-Vendor $c
        $run.Code | Should Be 1
        $run.Text | Should Match 'link entry'
        Test-Path -LiteralPath $c.Vendor | Should Be $false
        Remove-TempRoot $c.Temp
    }
    It 'refuses an entry outside the crate folder' {
        $c = New-Case 'fake' @(@{ Name = 'other-0.1.0/x.rs'; Text = 'x' })
        (Invoke-Vendor $c).Code | Should Be 1
        Remove-TempRoot $c.Temp
    }
    It 'refuses a bad lock line' {
        $c = New-Case 'fake' $good
        [IO.File]::WriteAllText($c.Lock, "fake 0.1.0 nothex`n")
        $run = Invoke-Vendor $c
        $run.Code | Should Be 1
        $run.Text | Should Match 'bad lock line'
        Remove-TempRoot $c.Temp
    }
}

Describe 'vendor-eg-crates mirror fallback' {
    $c = New-Case 'fake' $good
    $mirror = Join-Path $c.Temp 'mirror'
    New-Item -ItemType Directory -Path $mirror -Force | Out-Null
    Copy-Item -LiteralPath (Join-Path $c.Reg 'fake\fake-0.1.0.crate') -Destination $mirror
    $env:EG_CRATES_MIRROR = 'file:///' + ($mirror -replace '\\', '/')
    $run = Invoke-Vendor $c ('file:///' + (($c.Temp + '\no-registry') -replace '\\', '/'))
    $env:EG_CRATES_MIRROR = ''
    It 'uses the mirror when the registry fails' {
        $run.Code | Should Be 0
        Test-Path -LiteralPath (Join-Path $c.Vendor 'Cargo.toml') | Should Be $true
    }
    It 'fails when neither source has the crate' {
        Remove-Item -LiteralPath $c.Vendor -Recurse -Force
        $none = Invoke-Vendor $c ('file:///' + (($c.Temp + '\no-registry') -replace '\\', '/'))
        $none.Code | Should Be 1
        $none.Text | Should Match 'could not get'
    }
    Remove-TempRoot $c.Temp
}

Describe 'vendor-eg-crates edge cases' {
    $env:EG_CRATES_MIRROR = ''
    It 'leaves no partial or temp folder when a later entry is unsafe' {
        $c = New-Case 'fake' ($good + @(@{ Name = 'fake-0.1.0/../evil.txt'; Text = 'x' }))
        (Invoke-Vendor $c).Code | Should Be 1
        Test-Path -LiteralPath $c.Vendor | Should Be $false
        Test-Path -LiteralPath ($c.Vendor + '.eg-tmp') | Should Be $false
        Remove-TempRoot $c.Temp
    }
    It 'refuses backslash traversal and drive paths' {
        foreach ($name in 'fake-0.1.0\..\..\evil.txt', 'C:\eg-evil.txt', '\eg-evil.txt') {
            $c = New-Case 'fake' @(@{ Name = $name; Text = 'x' })
            $run = Invoke-Vendor $c
            $run.Code | Should Be 1
            $run.Text | Should Match 'unsafe archive'
            Remove-TempRoot $c.Temp
        }
    }
    It 'checks the GNU long name, not only the header name' {
        # The L record carries the real path of the entry that follows it.
        $c = New-Case 'fake' @(@{ Name = '././@LongLink'; Type = '0'; Text = 'fake-0.1.0/../../evil.txt' }, @{ Name = 'fake-0.1.0/ok.rs'; Text = 'x' })
        $file = Join-Path $c.Reg 'fake\fake-0.1.0.crate'
        $gz = New-Object IO.Compression.GZipStream((New-Object IO.MemoryStream -ArgumentList @(, [IO.File]::ReadAllBytes($file))), [IO.Compression.CompressionMode]::Decompress)
        $ms = New-Object IO.MemoryStream; $gz.CopyTo($ms); $gz.Dispose()
        $tar = $ms.ToArray()
        # Turn the first header into type L and redo its checksum.
        $tar[156] = [byte][char]'L'
        for ($i = 148; $i -lt 156; $i++) { $tar[$i] = 32 }
        $sum = 0; for ($i = 0; $i -lt 512; $i++) { $sum += $tar[$i] }
        $b = [Text.Encoding]::ASCII.GetBytes([Convert]::ToString($sum, 8).PadLeft(6, '0')); [Array]::Copy($b, 0, $tar, 148, 6); $tar[154] = 0
        $out = New-Object IO.MemoryStream
        $z = New-Object IO.Compression.GZipStream($out, [IO.Compression.CompressionMode]::Compress); $z.Write($tar, 0, $tar.Length); $z.Dispose()
        [IO.File]::WriteAllBytes($file, $out.ToArray())
        $sha = (Get-FileHash -Algorithm SHA256 -LiteralPath $file).Hash.ToLower()
        [IO.File]::WriteAllText($c.Lock, "fake 0.1.0 $sha`n")
        $run = Invoke-Vendor $c
        $run.Code | Should Be 1
        $run.Text | Should Match 'parent'
        Test-Path -LiteralPath $c.Vendor | Should Be $false
        Remove-TempRoot $c.Temp
    }
    It 'writes nothing outside the crate folder for a dot-dot with a trailing space' {
        $c = New-Case 'fake' @(@{ Name = 'fake-0.1.0/.. /.. /evil.txt'; Text = 'x' })
        Invoke-Vendor $c | Out-Null
        $outside = @(Get-ChildItem -LiteralPath $c.Temp -Recurse -Force -Filter 'evil.txt' | Where-Object { -not $_.FullName.Contains('\fake-v0_1\') })
        $outside.Count | Should Be 0
        Remove-TempRoot $c.Temp
    }
    It 'refuses every kind of malformed lock line' {
        $c = New-Case 'fake' $good
        $h = 'a' * 64
        foreach ($line in "fake 0.1.0", "fake 0.1.0 $h extra", "../fake 0.1.0 $h", "fake 0.1 $h", "fake 0.1.0 $('a' * 63)", "fake 0.1.0/.. $h") {
            [IO.File]::WriteAllText($c.Lock, "$line`n")
            $run = Invoke-Vendor $c
            $run.Code | Should Be 1
            $run.Text | Should Match 'bad lock line 1'
        }
        Remove-TempRoot $c.Temp
    }
    It 'refuses a lock file with no crates' {
        $c = New-Case 'fake' $good
        [IO.File]::WriteAllText($c.Lock, "# only comments`n")
        $run = Invoke-Vendor $c
        $run.Code | Should Be 1
        $run.Text | Should Match 'no crates'
        Remove-TempRoot $c.Temp
    }
    It 'uses the mirror when the registry file has the wrong hash' {
        $c = New-Case 'fake' $good
        $mirror = Join-Path $c.Temp 'mirror'
        New-Item -ItemType Directory -Path $mirror -Force | Out-Null
        Copy-Item -LiteralPath (Join-Path $c.Reg 'fake\fake-0.1.0.crate') -Destination $mirror
        [IO.File]::WriteAllText((Join-Path $c.Reg 'fake\fake-0.1.0.crate'), 'tampered')
        $env:EG_CRATES_MIRROR = 'file:///' + ($mirror -replace '\\', '/') + '/'
        $run = Invoke-Vendor $c
        $env:EG_CRATES_MIRROR = ''
        $run.Code | Should Be 0
        Test-Path -LiteralPath (Join-Path $c.Vendor 'src\lib.rs') | Should Be $true
        Remove-TempRoot $c.Temp
    }
    It 'refuses to replace a folder Chromium already vendors (no marker)' {
        $c = New-Case 'fake' $good
        New-Item -ItemType Directory -Path $c.Vendor -Force | Out-Null
        [IO.File]::WriteAllText((Join-Path $c.Vendor 'chromium.txt'), 'theirs')
        $run = Invoke-Vendor $c
        $run.Code | Should Be 1
        $run.Text | Should Match 'Chromium vendors it'
        [IO.File]::ReadAllText((Join-Path $c.Vendor 'chromium.txt')) | Should Be 'theirs'
        Remove-TempRoot $c.Temp
    }
    It 'refuses two entries that differ only in case' {
        $dup = @(@{ Name = 'fake-0.1.0/'; Type = '5' }, @{ Name = 'fake-0.1.0/a.rs'; Text = 'one' }, @{ Name = 'fake-0.1.0/A.rs'; Text = 'two' })
        $c = New-Case 'fake' $dup
        $run = Invoke-Vendor $c
        $run.Code | Should Be 1
        $run.Text | Should Match 'collides'
        Test-Path -LiteralPath $c.Vendor | Should Be $false
        Remove-TempRoot $c.Temp
    }
}
