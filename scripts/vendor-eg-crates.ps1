<#
.SYNOPSIS
  Puts the pinned extra Rust crates (browser/eg/rust/crates.lock) into a prepared Chromium tree (P3-01b).
.DESCRIPTION
  For each "name version sha256" line: download name-version.crate (crates.io first, then the mirror
  in EG_CRATES_MIRROR), check sha256 before anything is unpacked, and unpack it into
  <Src>/third_party/rust/chromium_crates_io/vendor/<name>-<epoch>/ (gnrt's dir naming, e.g. adblock-v0_14).
  -Src <path>        Chromium src/ folder (required)
  -Lock <path>       crates lock file; default browser/eg/rust/crates.lock
  -Registry <url>    base URL for <name>/<name>-<version>.crate; default https://static.crates.io/crates
  -TimeoutSec <n>    per-download timeout; default 60
  Env EG_CRATES_MIRROR  optional fallback base URL serving <name>-<version>.crate (architecture 6.3).
  Exit codes: 0 ok, 1 failure (bad lock line, download failed, hash mismatch, unsafe archive).
#>
param(
    [Parameter(Mandatory = $true)][string]$Src,
    [string]$Lock = '',
    [string]$Registry = 'https://static.crates.io/crates',
    [int]$TimeoutSec = 60
)

$ErrorActionPreference = 'Stop'
# Why: Windows PowerShell 5.1 still offers TLS 1.0 first; crates.io needs TLS 1.2.
[Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12

$MarkerName = '.eg-crate-sha256'

# Why gnrt's naming: gnrt gen and the generated BUILD.gn files expect vendor/<name>-v<major>,
# v0_<minor> or v0_0_<patch> (tools/crates/gnrt/lib/crates.rs, Display for Epoch).
function Get-EpochDir([string]$Name, [string]$Version) {
    $m = [regex]::Match($Version, '^(\d+)\.(\d+)\.(\d+)')
    if (-not $m.Success) { throw "bad version: $Version" }
    $maj = [int64]$m.Groups[1].Value; $min = [int64]$m.Groups[2].Value; $pat = [int64]$m.Groups[3].Value
    if ($maj -gt 0) { return "$Name-v$maj" }
    if ($min -gt 0) { return "$Name-v0_$min" }
    return "$Name-v0_0_$pat"
}

function Read-Lock([string]$Path) {
    if (-not (Test-Path -LiteralPath $Path)) { throw "Missing lock file: $Path" }
    $n = 0
    foreach ($line in [IO.File]::ReadAllLines($Path)) {
        $n++
        $t = ($line -replace '#.*$', '').Trim()
        if (-not $t) { continue }
        $p = @($t -split '\s+')
        # Why strict: names and versions become URL and path parts.
        if ($p.Count -ne 3 -or $p[0] -notmatch '^[A-Za-z0-9_-]+$' -or $p[1] -notmatch '^\d+\.\d+\.\d+([+-][0-9A-Za-z.+-]+)?$' -or $p[2] -notmatch '^[0-9a-f]{64}$') {
            throw "bad lock line ${n}: $line"
        }
        New-Object psobject -Property @{ Name = $p[0]; Version = $p[1]; Sha = $p[2] }
    }
}

function Get-Sha256Hex([byte[]]$Bytes) {
    $sha = [Security.Cryptography.SHA256]::Create()
    try { return (($sha.ComputeHash($Bytes) | ForEach-Object { $_.ToString('x2') }) -join '') } finally { $sha.Dispose() }
}

# Why WebRequest, not Invoke-WebRequest: it takes file:// (tests, local mirrors) and a read timeout too.
function Get-UrlBytes([string]$Url) {
    $req = [Net.WebRequest]::Create($Url)
    $req.Timeout = $TimeoutSec * 1000
    if ($req -is [Net.HttpWebRequest]) {
        $req.ReadWriteTimeout = $TimeoutSec * 1000
        $req.UserAgent = 'xenon-build (vendor-eg-crates.ps1)'
    }
    $resp = $req.GetResponse()
    try {
        $in = $resp.GetResponseStream(); $ms = New-Object IO.MemoryStream
        $in.CopyTo($ms)
        return , $ms.ToArray()
    } finally { $resp.Close() }
}

# Why 3 tries per URL (R7): runners see short network drops; a fresh request usually works.
function Get-Crate($Crate) {
    $file = "$($Crate.Name)-$($Crate.Version).crate"
    $urls = @("$($Registry.TrimEnd('/'))/$($Crate.Name)/$file")
    if ($env:EG_CRATES_MIRROR) { $urls += "$($env:EG_CRATES_MIRROR.TrimEnd('/'))/$file" }
    $errors = @()
    foreach ($url in $urls) {
        for ($try = 1; $try -le 3; $try++) {
            try {
                $bytes = Get-UrlBytes $url
                $got = Get-Sha256Hex $bytes
                if ($got -eq $Crate.Sha) { return , $bytes }
                # Why no retry on a bad hash from the same URL: the file is wrong, not the network.
                $errors += "$url sha256 $got, expected $($Crate.Sha)"
                break
            } catch {
                $errors += "$url try ${try}: $($_.Exception.Message)"
                if ($try -lt 3) { Start-Sleep -Seconds ([int][Math]::Pow(2, $try)) }
            }
        }
    }
    throw "could not get a good $file`n  " + ($errors -join "`n  ")
}

function Get-TarString([byte[]]$H, [int]$Off, [int]$Len) {
    $end = $Off
    while ($end -lt $Off + $Len -and $H[$end] -ne 0) { $end++ }
    return [Text.Encoding]::UTF8.GetString($H, $Off, $end - $Off)
}

function Get-TarOctal([byte[]]$H, [int]$Off, [int]$Len) {
    $s = (Get-TarString $H $Off $Len).Trim([char]0, ' ')
    if (-not $s) { return [int64]0 }
    if ($s -notmatch '^[0-7]+$') { throw "unsafe archive: bad octal field '$s'" }
    return [Convert]::ToInt64($s, 8)
}

# Why so strict: a .crate is a tar from the internet; nothing may land outside the crate folder.
function Test-SafeEntry([string]$Path, [string]$Root) {
    if (-not $Path) { return 'empty name' }
    if ($Path.StartsWith('/') -or $Path.StartsWith('\') -or $Path -match '^[A-Za-z]:' -or $Path.Contains(':')) { return 'absolute path' }
    foreach ($seg in ($Path -split '[\\/]')) { if ($seg -eq '..') { return 'parent (..) path' } }
    if (-not ($Path -eq $Root -or $Path -eq "$Root/" -or $Path.StartsWith("$Root/"))) { return "outside $Root/" }
    return ''
}

# Returns a list of @{ Path; Dir; Data } after checking every header; writes nothing.
function Read-CrateEntries([byte[]]$Bytes, [string]$Root) {
    $gz = New-Object IO.Compression.GZipStream((New-Object IO.MemoryStream -ArgumentList @(, $Bytes)), ([IO.Compression.CompressionMode]::Decompress))
    $ms = New-Object IO.MemoryStream
    $gz.CopyTo($ms); $gz.Dispose()
    $tar = $ms.ToArray()
    $pos = 0; $longName = $null; $paxPath = $null
    $list = New-Object System.Collections.ArrayList
    while ($pos + 512 -le $tar.Length) {
        $h = New-Object byte[] 512
        [Array]::Copy($tar, $pos, $h, 0, 512)
        $zero = $true
        foreach ($b in $h) { if ($b -ne 0) { $zero = $false; break } }
        if ($zero) { break }
        $stored = Get-TarOctal $h 148 8
        $sum = 0
        for ($i = 0; $i -lt 512; $i++) { if ($i -ge 148 -and $i -lt 156) { $sum += 32 } else { $sum += $h[$i] } }
        if ($sum -ne $stored) { throw 'unsafe archive: bad tar header checksum' }
        $size = Get-TarOctal $h 124 12
        $type = [char]$h[156]
        $name = Get-TarString $h 0 100
        if ((Get-TarString $h 257 5) -eq 'ustar') {
            $prefix = Get-TarString $h 345 155
            if ($prefix) { $name = "$prefix/$name" }
        }
        $dataStart = $pos + 512
        if ($dataStart + $size -gt $tar.Length) { throw 'unsafe archive: truncated entry' }
        $data = New-Object byte[] $size
        [Array]::Copy($tar, $dataStart, $data, 0, $size)
        $pos = $dataStart + [int64]([Math]::Ceiling($size / 512.0) * 512)
        # Why if, not switch: continue inside a PowerShell switch would not skip to the next tar entry.
        if ($type -eq 'L') { $longName = ([Text.Encoding]::UTF8.GetString($data)).TrimEnd([char]0); continue }
        if ($type -eq 'x') {
            foreach ($rec in ([Text.Encoding]::UTF8.GetString($data) -split "`n")) { if ($rec -match '^\d+ path=(.*)$') { $paxPath = $Matches[1] } }
            continue
        }
        if ($type -eq 'g') { continue }
        if ($paxPath) { $name = $paxPath } elseif ($longName) { $name = $longName }
        $paxPath = $null; $longName = $null
        if ($type -eq '1' -or $type -eq '2') { throw "unsafe archive: link entry $name" }
        if (-not ($type -eq '0' -or $type -eq [char]0 -or $type -eq '5')) { throw "unsafe archive: entry type '$type' for $name" }
        $why = Test-SafeEntry $name $Root
        if ($why) { throw "unsafe archive: $why in $name" }
        [void]$list.Add(@{ Path = $name.Substring($Root.Length).TrimStart('/'); Dir = ($type -eq '5'); Data = $data })
    }
    return , $list
}

function Install-Crate($Crate, [string]$VendorDir) {
    $target = Join-Path $VendorDir (Get-EpochDir $Crate.Name $Crate.Version)
    $marker = Join-Path $target $MarkerName
    if ((Test-Path -LiteralPath $marker) -and ([IO.File]::ReadAllText($marker).Trim() -eq $Crate.Sha)) { return 'skipped' }
    # Why: a folder without our marker belongs to Chromium (a later roll vendored the same crate); never overwrite it.
    if ((Test-Path -LiteralPath $target) -and -not (Test-Path -LiteralPath $marker)) {
        throw "vendor\$(Split-Path -Leaf $target) already exists (Chromium vendors it); drop $($Crate.Name) from crates.lock"
    }
    $bytes = Get-Crate $Crate
    $entries = Read-CrateEntries $bytes "$($Crate.Name)-$($Crate.Version)"
    # Why a temp folder beside the target: a failed run never leaves a half-written crate in place.
    $tmp = "$target.eg-tmp"
    if (Test-Path -LiteralPath $tmp) { Remove-Item -LiteralPath $tmp -Recurse -Force }
    New-Item -ItemType Directory -Path $tmp -Force | Out-Null
    # Why a second guard after the name checks: Windows trims trailing dots and spaces and ignores case,
    # so every final path must stay under $tmp and no two entries may land on the same file.
    $root = [IO.Path]::GetFullPath($tmp).TrimEnd('\') + '\'
    $seen = New-Object 'System.Collections.Generic.HashSet[string]' ([StringComparer]::OrdinalIgnoreCase)
    foreach ($e in $entries) {
        if (-not $e.Path) { continue }
        $out = Join-Path $tmp ($e.Path -replace '/', '\')
        $full = [IO.Path]::GetFullPath($out)
        if (-not $full.StartsWith($root, [StringComparison]::OrdinalIgnoreCase)) { throw "unsafe archive: $($e.Path) resolves outside the crate folder" }
        if (-not $e.Dir -and -not $seen.Add($full)) { throw "unsafe archive: $($e.Path) collides with another entry" }
        if ($e.Dir) { New-Item -ItemType Directory -Path $out -Force | Out-Null; continue }
        New-Item -ItemType Directory -Path (Split-Path -Parent $out) -Force | Out-Null
        [IO.File]::WriteAllBytes($out, $e.Data)
    }
    # Why: gnrt vendor writes this empty checksum file too, so cargo accepts the vendored folder offline.
    $ck = Join-Path $tmp '.cargo-checksum.json'
    if (-not (Test-Path -LiteralPath $ck)) { [IO.File]::WriteAllText($ck, "{`"files`":{}}`n") }
    [IO.File]::WriteAllText((Join-Path $tmp $MarkerName), "$($Crate.Sha)`n")
    if (Test-Path -LiteralPath $target) { Remove-Item -LiteralPath $target -Recurse -Force }
    Move-Item -LiteralPath $tmp -Destination $target
    return 'unpacked'
}

try {
    if (-not $Lock) { $Lock = Join-Path (Split-Path -Parent $PSScriptRoot) 'browser\eg\rust\crates.lock' }
    $Src = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Src)
    $Lock = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Lock)
    $vendor = Join-Path $Src 'third_party\rust\chromium_crates_io\vendor'
    if (-not (Test-Path -LiteralPath (Split-Path -Parent $vendor))) { throw "not a Chromium tree (no third_party\rust\chromium_crates_io): $Src" }
    New-Item -ItemType Directory -Path $vendor -Force | Out-Null
    $crates = @(Read-Lock $Lock)
    if ($crates.Count -eq 0) { throw "no crates in $Lock" }
    $count = @{ unpacked = 0; skipped = 0 }
    foreach ($c in $crates) {
        $r = Install-Crate $c $vendor
        $count[$r]++
        Write-Output "$r $($c.Name) $($c.Version)"
    }
    Write-Output "vendor-eg-crates: $($crates.Count) crates, unpacked $($count.unpacked), skipped $($count.skipped), all sha256 ok"
    exit 0
} catch {
    Write-Output "vendor-eg-crates: $($_.Exception.Message)"
    exit 1
}
