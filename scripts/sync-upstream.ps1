<#
.SYNOPSIS
  Vendors one of Helium's repos at one commit and records it in browser/upstream.lock.
.DESCRIPTION
  -Repo <name>     helium (default) -> browser/helium, windows -> windows,
                   services -> services/eg-services.
  -Source <clone>  read from a local git clone (no network). Only committed content is used.
  -Commit <ref>    full sha or tag to vendor; default is the source's HEAD.
  Exit codes: 0 ok, 1 failure, 2 (helium only) synced but series-remove.txt names a patch that is gone.
  The target folder is replaced on every run, so never edit it by hand or put your own files in it.
#>
param(
    [string]$Commit = 'HEAD',
    [string]$Source = '',
    [string]$Repo = 'helium'
)

$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
$Browser = Join-Path $Root 'browser'
$LockPath = Join-Path $Browser 'upstream.lock'
$RemovePath = Join-Path $Browser 'series-remove.txt'

# Why: Needed lists what only that repo has at its root, so a wrong -Source cannot replace a good copy.
$Repos = @{
    helium   = @{ Url = 'https://github.com/imputnet/helium'; Dir = 'browser\helium'; Key = 'helium'
        Needed = 'patches\series', 'chromium_version.txt', 'version.txt', 'revision.txt' }
    windows  = @{ Url = 'https://github.com/imputnet/helium-windows'; Dir = 'windows'; Key = 'helium_windows'
        Needed = 'build.py', 'signing.py' }
    services = @{ Url = 'https://github.com/imputnet/helium-services'; Dir = 'services\eg-services'; Key = 'helium_services'
        Needed = 'compose.yml', 'svc' }
}
# Why: a fixed order gives the same lock file whichever repo was synced last.
$LockKeys = 'helium_repo', 'helium_commit', 'chromium_version', 'helium_version', 'synced_at',
    'helium_windows_repo', 'helium_windows_commit', 'helium_services_repo', 'helium_services_commit'

# Why: PowerShell does not stop on a failing native command, and git writes progress to stderr.
function Invoke-Git {
    param([string[]]$GitArgs)
    $ErrorActionPreference = 'Continue'
    $out = & git @GitArgs
    if ($LASTEXITCODE -ne 0) { throw "git $($GitArgs -join ' ') failed (exit $LASTEXITCODE)" }
    return $out
}

# Why: series files mix comments and blank lines with patch paths; only the paths count.
function Get-ListEntries {
    param([string]$Path)
    foreach ($line in [IO.File]::ReadAllLines($Path)) {
        $entry = ($line -replace '(^|\s)#.*$', '').Trim()
        if ($entry) { $entry }
    }
}

$temp = Join-Path ([IO.Path]::GetTempPath()) ('eg-helium-' + [Guid]::NewGuid().ToString('N'))
try {
    # Why: checked by hand because a ValidateSet error does not reliably give exit code 1 with -File.
    if (-not $Repos.ContainsKey($Repo)) { throw "Unknown -Repo '$Repo' (use helium, windows or services)" }
    $info = $Repos[$Repo]
    $Target = Join-Path $Root $info.Dir
    $commitKey = "$($info.Key)_commit"
    $origin = $info.Url
    if ($Source) { $origin = (Resolve-Path -LiteralPath $Source).ProviderPath }

    # Why: a fresh checkout with autocrlf off keeps LF endings even when the local clone has CRLF
    # files on disk; CRLF patches would not apply to Chromium.
    Invoke-Git @('init', '-q', $temp) | Out-Null
    Invoke-Git @('-C', $temp, 'config', 'core.autocrlf', 'false') | Out-Null
    Invoke-Git @('-C', $temp, 'config', 'core.eol', 'lf') | Out-Null
    Invoke-Git @('-C', $temp, 'config', 'core.longpaths', 'true') | Out-Null
    # Why (R7): the only network call in this script. A stalled connection (under 1 KB/s for 60 s)
    # aborts instead of hanging for ever.
    Invoke-Git @('-C', $temp, '-c', 'http.lowSpeedLimit=1000', '-c', 'http.lowSpeedTime=60', 'fetch', '-q', '--depth', '1', $origin, $Commit) | Out-Null
    Invoke-Git @('-C', $temp, 'checkout', '-q', '--detach', 'FETCH_HEAD') | Out-Null
    $newCommit = ([string](Invoke-Git @('-C', $temp, 'rev-parse', 'HEAD'))).Trim()

    # Why: check the download is the expected repo before the old copy is deleted.
    foreach ($needed in $info.Needed) {
        if (-not (Test-Path -LiteralPath (Join-Path $temp $needed))) { throw "Source is not the $Repo repo: it has no $needed" }
    }

    $old = $null
    if (Test-Path -LiteralPath $LockPath) { $old = Get-Content -LiteralPath $LockPath -Raw | ConvertFrom-Json }

    # Why: this path is deleted recursively, so only the three vendor folders are allowed.
    $allowed = @('browser\helium', 'windows', 'services\eg-services') | ForEach-Object { Join-Path $Root $_ }
    if ($allowed -cnotcontains $Target) { throw "Refusing to delete unexpected path: $Target" }
    # Why: a junction in a parent folder (browser, services) would move the delete outside the repo.
    $parent = Split-Path -Parent $Target
    while ($parent.Length -gt $Root.Length) {
        if ((Test-Path -LiteralPath $parent) -and ((Get-Item -LiteralPath $parent -Force).Attributes -band [IO.FileAttributes]::ReparsePoint)) { throw "Refusing to delete: $parent is a link or junction" }
        $parent = Split-Path -Parent $parent
    }
    # Why: PowerShell 5.1 Remove-Item follows junctions and would delete what they point to.
    if (Test-Path -LiteralPath $Target) {
        if ((Get-Item -LiteralPath $Target -Force).Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "Refusing to delete: $Target is itself a link or junction" }
        $links = @(Get-ChildItem -LiteralPath $Target -Recurse -Force -Attributes ReparsePoint -ErrorAction SilentlyContinue)
        if ($links.Count -gt 0) { throw "Refusing to delete: $Target contains a link or junction ($($links[0].FullName))" }
        Remove-Item -LiteralPath $Target -Recurse -Force
    }
    New-Item -ItemType Directory -Path $Target -Force | Out-Null
    Get-ChildItem -LiteralPath $temp -Force | Where-Object { $_.Name -ne '.git' } |
        ForEach-Object { Copy-Item -LiteralPath $_.FullName -Destination $Target -Recurse -Force }

    # Why: start from the old lock so that syncing one repo keeps the other repos' fields.
    $values = @{}
    if ($old) { foreach ($p in $old.PSObject.Properties) { $values[$p.Name] = $p.Value } }
    $oldCommit = '(none)'
    if ($values[$commitKey]) { $oldCommit = $values[$commitKey] }
    $values["$($info.Key)_repo"] = $info.Url
    $values[$commitKey] = $newCommit
    if ($Repo -eq 'helium') {
        $chromium = [IO.File]::ReadAllText((Join-Path $Target 'chromium_version.txt')).Trim()
        $version = [IO.File]::ReadAllText((Join-Path $Target 'version.txt')).Trim()
        $revision = [IO.File]::ReadAllText((Join-Path $Target 'revision.txt')).Trim()
        $values['chromium_version'] = $chromium
        $values['helium_version'] = "$version.$revision"
    }
    # Why: keeping the date for an unchanged commit makes a repeat run produce an identical lock.
    if ($oldCommit -ne $newCommit -or -not $values['synced_at']) { $values['synced_at'] = Get-Date -Format 'yyyy-MM-dd' }

    $lock = [ordered]@{}
    foreach ($k in $LockKeys) { if ($values.ContainsKey($k)) { $lock[$k] = $values[$k] } }
    foreach ($k in @($values.Keys | Sort-Object)) { if (-not $lock.Contains($k)) { $lock[$k] = $values[$k] } }
    # Why: WriteAllText gives UTF-8 without BOM, which every JSON reader accepts.
    [IO.File]::WriteAllText($LockPath, (($lock | ConvertTo-Json).Replace("`r`n", "`n") + "`n"))

    Write-Host "Old commit:       $oldCommit"
    Write-Host "New commit:       $newCommit"
    if ($Repo -ne 'helium') {
        Write-Host "Files:            $(@(Get-ChildItem -LiteralPath $Target -Recurse -File -Force).Count)"
        exit 0
    }
    $series = @(Get-ListEntries (Join-Path $Target 'patches\series'))
    Write-Host "Chromium version: $chromium"
    Write-Host "Helium version:   $version.$revision"
    Write-Host "Patches:          $($series.Count)"

    $missing = @()
    if (Test-Path -LiteralPath $RemovePath) {
        $missing = @(Get-ListEntries $RemovePath | Where-Object { $series -cnotcontains $_ })
    }
    foreach ($m in $missing) { Write-Warning "series-remove.txt: not in the new series: $m" }
    if ($missing.Count -gt 0) { exit 2 }
    exit 0
}
catch {
    Write-Host "ERROR: $($_.Exception.Message)"
    exit 1
}
finally {
    # Why: git marks object files read-only, so -Force is needed to clear the temp checkout.
    if (Test-Path -LiteralPath $temp) { Remove-Item -LiteralPath $temp -Recurse -Force -ErrorAction SilentlyContinue }
}
