# Purpose: run the seven audits of docs/audits.md and write one traffic-light report in audits/.
# Usage: audit.ps1 -Level quick|full. Exit code 0 only when no audit is FAIL.
# Audits of the built browser (4, 5, 6 and the E2E line) need EG_EXE = the built Xenon .exe; they run
# tests/e2e in throwaway profiles. Without EG_EXE they report NOT YET.
# Note: this file is ASCII on purpose; PowerShell 5.1 misreads emoji in a script saved without a BOM.
param(
    [ValidateSet('quick', 'full')][string]$Level = 'quick'
)
$ErrorActionPreference = 'Stop'
try { [Console]::OutputEncoding = New-Object Text.UTF8Encoding($false) } catch { }

$root = Split-Path -Parent $PSScriptRoot
$dot = [char]0x00B7
$icons = @{
    'PASS'    = [char]::ConvertFromUtf32(0x1F7E2)
    'WARN'    = [char]::ConvertFromUtf32(0x1F7E1)
    'FAIL'    = [char]::ConvertFromUtf32(0x1F534)
    'NOT YET' = [string][char]0x26AA
}

# Why: every audit returns the same shape, so the report code stays simple.
function New-Result([string]$Status, [string]$Detail) { return @{ Status = $Status; Detail = $Detail } }

# Why: phases follow the phase gates in docs/plans/egb-001-implementation.md.
function New-NotYet([int]$Phase) { return New-Result 'NOT YET' "arrives in Phase $Phase" }

# Why: audit 1 reuses run-checks, so there is one definition of "clean".
function Invoke-Static {
    $script = Join-Path $PSScriptRoot 'run-checks.ps1'
    if (-not (Test-Path -LiteralPath $script)) { return New-Result 'FAIL' 'scripts/run-checks.ps1 is missing: restore it' }
    $ErrorActionPreference = 'Continue'
    $out = @(& powershell.exe -NoProfile -NonInteractive -File $script -Scope all 2>&1 | ForEach-Object { "$_" })
    $code = $LASTEXITCODE
    $at = -1
    for ($i = 0; $i -lt $out.Count; $i++) { if ($out[$i] -match '^PASS: \d+  FAIL: (\d+)$') { $at = $i; break } }
    if ($at -lt 0) { return New-Result 'FAIL' "run-checks did not finish (exit $code): run scripts/run-checks.ps1 -Scope all" }
    [void]($out[$at] -match 'FAIL: (\d+)')
    $errors = [int]$Matches[1]
    if ($errors -eq 0 -and $code -eq 0) { return New-Result 'PASS' '0 errors (docs, design, scripts)' }
    return New-Result 'FAIL' "$errors errors, first: $($out[$at + 1]) (run scripts/run-checks.ps1 -Scope all)"
}

# Why: a committed key is the worst mistake to ship; only path:line is reported, never the value (rule R5).
function Find-Secrets {
    $patterns = @(
        'AKIA[0-9A-Z]{16}',
        '-----BEGIN [A-Z0-9 ]*PRIVATE KEY( BLOCK)?-----',
        # Why: the name must be a real env var name and the value not a placeholder, so docs that
        # describe the rule ("<value>", "$var", a regex) are not reported as leaks.
        # Why: covers every secret name in architecture.md section 6.3 (..._SECRET, ..._SECRET_ACCESS_KEY,
        # ..._PRIVATE_KEY, ..._TOKEN, ..._PASSWORD), in env (=) and YAML/compose (:) form.
        'EG_[A-Za-z0-9_]*(SECRET|KEY|TOKEN|PASSWORD)[A-Za-z0-9_]*["'']?\s*[:=]\s*["'']?(?![<$%{*`"''\s]|\.\.\.)\S{8,}',
        '(?<![\w-])gh[pousr]_[A-Za-z0-9]{36}',
        'github_pat_[A-Za-z0-9_]{22,}',
        '(?<![\w-])sk-[A-Za-z0-9_-]{20,}'
    )
    $skipDirs = '^(browser/helium|audits/logs|\.git|tests/e2e/(\.tmp|test-results))/|(^|/)node_modules/'
    $binary = '\.(png|jpe?g|gif|webp|ico|bmp|pdf|zip|7z|gz|xz|exe|dll|pdb|msi|woff2?|ttf|mp4|wasm)$'
    foreach ($file in @(Get-ChildItem -LiteralPath $root -Recurse -File -Force)) {
        $shown = $file.FullName.Substring($root.Length + 1).Replace('\', '/')
        if ($shown -match $skipDirs -or $shown -match $binary -or $file.Length -gt 5MB) { continue }
        $n = 0
        # Why: a locked file (a log being written) must not crash the whole audit; it is noted and skipped.
        try { $lines = [IO.File]::ReadAllLines($file.FullName) } catch { "NOTE unreadable: ${shown}"; continue }
        foreach ($line in $lines) {
            $n++
            foreach ($p in $patterns) {
                if ([regex]::IsMatch($line, $p)) { "${shown}:${n}"; break }
            }
        }
    }
}

# Why: a browser that lags Chrome stable is missing security fixes (audits.md: at most 3 days).
function Get-PatchLag {
    $lockFile = Join-Path $root 'browser\upstream.lock'
    if (-not (Test-Path -LiteralPath $lockFile)) { return New-Result 'NOT YET' 'patch lag arrives in Phase 0 (no browser/upstream.lock yet)' }
    try { $ours = [version](Get-Content -LiteralPath $lockFile -Raw -Encoding UTF8 | ConvertFrom-Json).chromium_version }
    catch { $ours = $null }
    if ($null -eq $ours) { return New-Result 'FAIL' 'browser/upstream.lock has no valid chromium_version: re-run scripts/sync-upstream.ps1' }

    $url = 'https://chromiumdash.appspot.com/fetch_releases?channel=Stable&platform=Windows&num=10'
    try {
        [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
        $ProgressPreference = 'SilentlyContinue'
        # Why: assign first; 5.1 passes a JSON array down the pipeline as one object.
        $data = Invoke-RestMethod -Uri $url -TimeoutSec 10 -UseBasicParsing
        $releases = @(foreach ($r in $data) {
                if ($r.version -and $r.time) { New-Object psobject -Property @{ Version = [version]$r.version; Time = [double]$r.time } }
            })
        if ($releases.Count -eq 0) { throw 'no releases in the reply' }
    } catch {
        return New-Result 'WARN' "patch lag unknown, chromiumdash not reachable ($($_.Exception.Message)): run again online"
    }

    $latest = ($releases | Sort-Object Version -Descending | Select-Object -First 1).Version
    $newer = @($releases | Where-Object { $_.Version -gt $ours } | Sort-Object Time)
    if ($newer.Count -eq 0) { return New-Result 'PASS' "0 days behind Chrome (ours $ours, stable $latest)" }
    # Why: lag counts from the first stable release we do not have, not from the newest one.
    $since = (New-Object DateTime(1970, 1, 1, 0, 0, 0, [DateTimeKind]::Utc)).AddMilliseconds($newer[0].Time)
    $days = [int][Math]::Max(0, [Math]::Floor(([DateTime]::UtcNow - $since).TotalDays))
    # Why: if all 10 fetched releases are newer, the real lag may be longer.
    $more = if ($newer.Count -eq $releases.Count) { 'at least ' } else { '' }
    $text = "$more$days days behind Chrome (ours $ours, stable $latest)"
    if ($days -le 3) { return New-Result 'PASS' $text }
    # Why: before the first signed release nothing is installed on anyone's PC, so the lag can't expose users yet.
    # It is a warning that the next sync (or D15 self-rebase) is due; once a release exists, it blocks.
    $released = Test-Path -LiteralPath (Join-Path $root 'windows\release.json')
    if (-not $released) { return New-Result 'WARN' "${text}: no release built yet; sync upstream before the first build (D15)" }
    return New-Result 'FAIL' "${text}: sync upstream (browser/upstream.lock)"
}

# Why: audit 3 is the secret scan plus patch lag today; signing and network checks need a build.
function Invoke-Security {
    $hits = @(Find-Secrets)
    if ($hits.Count -gt 0) {
        $where = ($hits | Select-Object -First 5) -join ', '
        return New-Result 'FAIL' "$($hits.Count) possible secrets at ${where}: remove and rotate them"
    }
    $lag = Get-PatchLag
    $lag.Detail = "$($lag.Detail) $dot no secrets found $dot signing and network checks arrive in Phase 1"
    return $lag
}

# Why: one definition of "is there a build to test" for every audit that needs the browser.
function Test-Build {
    if (-not $env:EG_EXE) { return New-Result 'NOT YET' 'set EG_EXE to the built Xenon to run it' }
    if (-not (Test-Path -LiteralPath $env:EG_EXE -PathType Leaf)) { return New-Result 'FAIL' 'EG_EXE does not name a file: point it at the built Xenon' }
    return $null
}

# Why: audits 4 and 6 and the feature tests are all Playwright projects of tests/e2e.
function Invoke-E2E([string[]]$Projects, [string[]]$Extra = @()) {
    $blocked = Test-Build
    if ($blocked) { return $blocked }
    $dir = Join-Path $root 'tests\e2e'
    $cli = Join-Path $dir 'node_modules\@playwright\test\cli.js'
    if (-not (Test-Path -LiteralPath $cli)) { return New-Result 'FAIL' 'Playwright is not installed: run npm ci in tests/e2e' }
    $ErrorActionPreference = 'Continue'
    $playwrightArgs = @($cli, 'test') + @($Projects | ForEach-Object { "--project=$_" }) + $Extra
    Push-Location -LiteralPath $dir
    try { $out = @(& node @playwrightArgs 2>&1 | ForEach-Object { "$_" }); $code = $LASTEXITCODE }
    finally { Pop-Location }
    $logDir = Join-Path $root 'audits\logs'
    [void](New-Item -ItemType Directory -Force -Path $logDir)
    $log = "e2e-$($Projects -join '-')-$(Get-Date -Format 'yyyyMMdd-HHmmss').log"
    [IO.File]::WriteAllLines((Join-Path $logDir $log), [string[]]$out)
    $counts = @($out | Where-Object { $_ -match '^\s+\d+ (passed|failed|flaky|skipped|did not run)' } | ForEach-Object { $_.Trim() }) -join ', '
    $detail = "$counts (audits/logs/$log)"
    if ($code -ne 0) { return New-Result 'FAIL' $detail }
    # Why: a skipped test proved nothing, so it can't be green.
    if ($counts -notmatch 'passed' -or $counts -match 'skipped|did not run|flaky') { return New-Result 'WARN' $detail }
    return New-Result 'PASS' $detail
}

# Why: audit 4 is axe on the EG pages; the page budgets run on full only (audits.md).
function Invoke-Light {
    if ($Level -eq 'quick') { return Invoke-E2E @('a11y') @('--grep-invert', 'budget') }
    return Invoke-E2E @('a11y')
}

# Why: a picture proves nothing by itself; a fresh reviewer must still judge it (design.md section 3).
function Invoke-Design {
    if ($Level -eq 'quick') { return New-Result 'NOT YET' 'runs on -Level full' }
    $result = Invoke-E2E @('screens')
    if ($result.Status -eq 'PASS') { return New-Result 'WARN' 'pictures in audits/screens: a fresh reviewer checks design.md section 3' }
    return $result
}

# Why: audit 5 compares the harness numbers with the budgets listed in tests/ram/scenarios.json.
function Invoke-Performance {
    $blocked = Test-Build
    if ($blocked) { return $blocked }
    $harness = Join-Path $root 'tests\ram\ram-harness.ps1'
    # Why: measuring the owner's open browser would prove nothing; only the scripted mode (P3-18) may run.
    if (-not (Get-Command $harness).Parameters.ContainsKey('Scenario')) { return New-Result 'NOT YET' 'needs the harness scripted mode (P3-18, -Scenario)' }
    $plan = Get-Content -LiteralPath (Join-Path $root 'tests\ram\scenarios.json') -Raw -Encoding UTF8 | ConvertFrom-Json
    $over = @(); $near = @(); $seen = @()
    foreach ($s in @($plan.scenarios | Where-Object { $Level -eq 'full' -or $_.quick })) {
        $outDir = Join-Path $root "audits\logs\ram-$($s.id)-$(Get-Date -Format 'yyyyMMdd-HHmmss')"
        $totals = @()
        $runs = if ($Level -eq 'full') { $s.runs } else { 1 }
        for ($run = 1; $run -le $runs; $run++) {
            $ErrorActionPreference = 'Continue'
            $null = & powershell.exe -NoProfile -NonInteractive -File $harness -Browser eg -Exe $env:EG_EXE -Scenario $s.id -Runs 1 -OutDir $outDir 2>&1
            $code = $LASTEXITCODE
            $ErrorActionPreference = 'Stop'
            $json = Get-ChildItem -LiteralPath $outDir -Filter '*.json' -ErrorAction SilentlyContinue | Sort-Object LastWriteTime | Select-Object -Last 1
            if ($code -ne 0 -or -not $json) { return New-Result 'FAIL' "harness failed on $($s.id) (exit $code)" }
            $totals += (Get-Content -LiteralPath $json.FullName -Raw -Encoding UTF8 | ConvertFrom-Json).median_total_mb
        }
        $median = @($totals | Sort-Object)[[int][Math]::Floor($totals.Count / 2)]
        $seen += "$($s.id) $median MB"
        if ($median -gt $s.limit_mb) { $over += "$($s.id) $median MB (limit $($s.limit_mb))" }
        elseif ($median -gt $s.target_mb) { $near += "$($s.id) $median MB (target $($s.target_mb))" }
    }
    if ($over.Count) { return New-Result 'FAIL' ($over -join ', ') }
    if ($near.Count) { return New-Result 'WARN' ($near -join ', ') }
    return New-Result 'PASS' "$($seen -join ', '); startup and Speedometer checks are not written yet"
}

$audits = @(
    @{ Name = 'Static'; Run = { Invoke-Static } },
    @{ Name = 'CTO review'; Run = { New-NotYet 2 } },
    @{ Name = 'Security'; Run = { Invoke-Security } },
    @{ Name = 'Light (axe + page speed)'; Run = { Invoke-Light } },
    @{ Name = 'Performance'; Run = { Invoke-Performance } },
    @{ Name = 'Design'; Run = { Invoke-Design } },
    @{ Name = 'Websites work'; Run = { New-NotYet 1 } }
)

# Why: the header names what was audited; there is no EG version before the first build.
$chromium = 'unknown'
try {
    $lockFile = Join-Path $root 'browser\upstream.lock'
    $v = (Get-Content -LiteralPath $lockFile -Raw -Encoding UTF8 | ConvertFrom-Json).chromium_version
    if ($v) { $chromium = $v }
} catch { }

$report = New-Object Collections.Generic.List[string]
$product = if ($env:EG_EXE) { 'Xenon' } else { 'Xenon not built yet' }
$report.Add("$product (Chromium $chromium) $dot $(Get-Date -Format 'yyyy-MM-dd')")
$statuses = @()
for ($i = 0; $i -lt $audits.Count; $i++) {
    # Why: an audit that crashes must be red in the report, never silently missing.
    try { $result = & $audits[$i].Run }
    catch { $result = New-Result 'FAIL' "audit crashed: $($_.Exception.Message)" }
    $label = "$($audits[$i].Name) "
    if ($label.Length -lt 19) { $label = $label.PadRight(19, '.') + ' ' }
    $report.Add(" $($i + 1) $label$($icons[$result.Status]) $($result.Status)  $($result.Detail)")
    $statuses += $result.Status
}
# Why unnumbered: the feature tests (P2-18, P4-16) are a phase gate, not one of the seven audits.
if ($Level -eq 'full') {
    try { $e2e = Invoke-E2E @('features', 'sync') }
    catch { $e2e = New-Result 'FAIL' "audit crashed: $($_.Exception.Message)" }
    $report.Add(" E2E features ..... $($icons[$e2e.Status]) $($e2e.Status)  $($e2e.Detail)")
    $statuses += $e2e.Status
}
if (@($statuses | Where-Object { $_ -ne 'PASS' }).Count -eq 0) { $report.Add('Release: READY') }
else { $report.Add("Release: BLOCKED until every audit is $($icons['PASS']) ($($icons['WARN']) needs a fix or a dated exception)") }

$auditDir = Join-Path $root 'audits'
[void](New-Item -ItemType Directory -Force -Path $auditDir)
$reportFile = Join-Path $auditDir "$(Get-Date -Format 'yyyy-MM-dd-HHmmss')-report.md"
# Why: the code fence keeps one audit per line when the .md is previewed. UTF-8 for the emoji.
$content = @('```') + $report.ToArray() + @('```')
[IO.File]::WriteAllLines($reportFile, [string[]]$content, (New-Object Text.UTF8Encoding($true)))

$report | ForEach-Object { Write-Output $_ }
Write-Output "Report ($Level): audits/$(Split-Path -Leaf $reportFile)"
if ($statuses -contains 'FAIL') { exit 1 }
exit 0
