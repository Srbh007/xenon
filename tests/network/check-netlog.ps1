<#
.SYNOPSIS
  Audit 3: fail if a Chromium netlog shows a host outside the allowlist.
.DESCRIPTION
  Reads a --log-net-log JSON file and checks every host in the "host", "hostname",
  "url" and "original_url" fields against allowlist.json (architecture section 8).
  Exit 0 = all allowed, 1 = at least one FAIL, 2 = the input could not be checked.
.EXAMPLE
  powershell -NoProfile -File tests/network/check-netlog.ps1 -NetLog netlog.json
#>
param(
    [Parameter(Mandatory = $true)][string]$NetLog,
    [string]$Allowlist
)

$ErrorActionPreference = 'Stop'

# Why: an input problem must never look like a pass (0) or a found host (1).
trap { Write-Host "ERROR $($_.Exception.Message)"; exit 2 }

if (-not $Allowlist) { $Allowlist = Join-Path $PSScriptRoot 'allowlist.json' }
$config = Get-Content -LiteralPath $Allowlist -Raw | ConvertFrom-Json

# Replace ${VAR} from the environment. Returns $null when a variable is unset,
# so our not-yet-chosen domains are skipped instead of matching anything.
function Expand-Entry([string]$text) {
    foreach ($m in [regex]::Matches($text, '\$\{(\w+)\}')) {
        $value = [Environment]::GetEnvironmentVariable($m.Groups[1].Value)
        if (-not $value) {
            Write-Host "NOTE $($m.Value) is not set; entry skipped"
            return $null
        }
        $value = $value.Trim()
        # Why: EG_FEED_BASE is a full URL; only its host belongs in the allowlist.
        if ($value.Contains('://')) { $value = ([Uri]$value).Host }
        $text = $text.Replace($m.Value, $value)
    }
    return $text
}

# "*.x" matches subdomains only; anything else is an exact host.
function Test-HostMatch([string]$name, [string]$pattern) {
    if ($pattern.StartsWith('*.')) {
        return $name.EndsWith($pattern.Substring(1), [StringComparison]::OrdinalIgnoreCase)
    }
    return $name -eq $pattern
}

$allowHosts = @()
$allowPaths = @()
foreach ($entry in $config.allow) {
    $text = Expand-Entry $entry.host
    if (-not $text) { continue }
    $slash = $text.IndexOf('/')
    if ($slash -lt 0) {
        $allowHosts += $text
    } else {
        $allowPaths += @{ Name = $text.Substring(0, $slash); Path = $text.Substring($slash) }
    }
}

# Why a line-by-line regex and not ConvertFrom-Json, for every file size: PS 5.1
# fails or uses gigabytes on large JSON (netlogs reach ~200 MB), and one code
# path means the small fixtures test the same logic as a real run.
$field = [regex]'"(host|hostname|url|original_url)"\s*:\s*"((?:[^"\\]|\\.)*)"'
$seen = @{}
$hasEvents = $false

$reader = New-Object System.IO.StreamReader((Get-Item -LiteralPath $NetLog).FullName)
try {
    while ($null -ne ($line = $reader.ReadLine())) {
        if (-not $hasEvents -and $line -match '"events"\s*:') { $hasEvents = $true }
        foreach ($m in $field.Matches($line)) {
            $key = $m.Groups[1].Value
            $value = $m.Groups[2].Value
            if ($value.Contains('\')) { $value = [regex]::Unescape($value) }

            $isUrlKey = ($key -eq 'url' -or $key -eq 'original_url')
            $name = $null
            $path = $null
            if ($value -match '^[a-z][a-z0-9+.-]*://') {
                # Why: only network schemes leave the PC; chrome: and friends do not.
                if ($value -notmatch '^(https?|wss?|ftp)://') { continue }
                $uri = $null
                if ([Uri]::TryCreate($value, [UriKind]::Absolute, [ref]$uri)) {
                    $name = $uri.Host
                    if ($isUrlKey) { $path = $uri.AbsolutePath }
                } else {
                    # Why: an unreadable URL is reported, not silently dropped.
                    $name = $value
                }
            } elseif ($value -match '^(data|chrome|about|blob|file):') {
                continue
            } elseif ($value -match '^\[([^\]]+)\](:\d+)?$') {
                $name = $Matches[1]
            } elseif ($value -match '^([^:/]+)(:\d+)?(/.*)?$') {
                $name = $Matches[1]
                if ($isUrlKey) { $path = $Matches[3] }
            } else {
                $name = $value
            }

            $name = $name.Trim('[', ']').TrimEnd('.').ToLowerInvariant()
            if (-not $name -or $name -eq 'localhost' -or $name -eq '127.0.0.1' -or $name -eq '::1') { continue }

            if (-not $seen.ContainsKey($name)) {
                $seen[$name] = @{ Count = 0; Paths = @{} }
            }
            $seen[$name].Count++
            if ($path) { $seen[$name].Paths[$path] = $true }
        }
    }
} finally {
    $reader.Dispose()
}

if (-not $hasEvents) {
    Write-Host "ERROR no ""events"" array in $NetLog"
    exit 2
}

$failed = 0
foreach ($name in ($seen.Keys | Sort-Object)) {
    $count = $seen[$name].Count
    $reason = $null

    if (@($config.must_not_appear | Where-Object { Test-HostMatch $name $_ }).Count -gt 0) {
        $reason = 'must not appear'
    } elseif (@($allowHosts | Where-Object { Test-HostMatch $name $_ }).Count -eq 0) {
        # Path-limited host: every URL seen must be under an allowed path, and at
        # least one must be. Bare DNS/connect entries for it then ride along.
        $prefixes = @($allowPaths | Where-Object { Test-HostMatch $name $_.Name } | ForEach-Object { $_.Path })
        $paths = @($seen[$name].Paths.Keys)
        $outside = @($paths | Where-Object {
                $p = $_
                @($prefixes | Where-Object { $p.StartsWith($_, [StringComparison]::Ordinal) }).Count -eq 0
            })
        if ($prefixes.Count -eq 0 -or $paths.Count -eq 0 -or $outside.Count -gt 0) {
            $reason = 'not allowed'
        }
    }

    if ($reason) {
        $failed++
        Write-Host "FAIL $name ($count) [$reason]"
    } else {
        Write-Host "PASS $name ($count)"
    }
}

if ($failed -gt 0) { exit 1 }
exit 0
