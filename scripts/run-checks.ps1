# Purpose: one command for the repo's static checks (docs links, design tokens, script syntax).
# Usage: run-checks.ps1 -Scope docs|design|scripts|all. Exit code 1 on any failure; full log in audits/logs/.
param(
    [ValidateSet('docs', 'design', 'scripts', 'all')][string]$Scope = 'all'
)
$ErrorActionPreference = 'Stop'
try { [Console]::OutputEncoding = New-Object Text.UTF8Encoding($false) } catch { }

$root = Split-Path -Parent $PSScriptRoot
$script:passed = 0
$script:failures = New-Object Collections.Generic.List[string]
$script:log = New-Object Collections.Generic.List[string]

# Why: every result goes to the log; only failures and notes need to reach the screen.
function Add-Pass([string]$What) { $script:passed++; $script:log.Add("PASS $What") }
function Add-Fail([string]$What) { $script:failures.Add($What); $script:log.Add("FAIL $What") }
function Add-Note([string]$What) { $script:log.Add("NOTE $What"); Write-Host $What }

# Why: short repo-relative paths are readable and clickable.
function Get-Shown([string]$Full) { return $Full.Substring($root.Length + 1).Replace('\', '/') }

# Why: design/tokens.css is the only file allowed to hold raw values.
function Test-Design {
    $dir = Join-Path $root 'design'
    $files = @()
    if (Test-Path -LiteralPath $dir) {
        $files = @(Get-ChildItem -LiteralPath $dir -Recurse -File -Filter '*.css' | Where-Object { $_.Name -ne 'tokens.css' })
    }
    $checker = Join-Path $PSScriptRoot 'lib\css-tokens-check.ps1'
    if (-not (Test-Path -LiteralPath $checker)) { Add-Fail 'scripts/lib/css-tokens-check.ps1: missing'; return }
    foreach ($file in $files) {
        $found = @(& $checker -Path $file.FullName -Root $root)
        if ($found.Count -eq 0) { Add-Pass "css $(Get-Shown $file.FullName)" }
        else { foreach ($f in $found) { Add-Fail $f } }
    }

    # Why: gen-tokens is built by another card, so its absence is not a failure.
    $gen = Join-Path $PSScriptRoot 'gen-tokens.ps1'
    if (-not (Test-Path -LiteralPath $gen)) { Add-Note 'gen-tokens check: skipped: not built yet'; return }
    # Why: a child process keeps its "exit" and errors from ending this run; stderr must not throw here.
    $ErrorActionPreference = 'Continue'
    $out = @(& powershell.exe -NoProfile -NonInteractive -File $gen -Check 2>&1 | ForEach-Object { "$_" })
    $code = $LASTEXITCODE
    foreach ($o in $out) { $script:log.Add("     gen-tokens: $o") }
    if ($code -eq 0) { Add-Pass 'gen-tokens -Check' }
    else {
        $first = @($out | Where-Object { $_.Trim() }) | Select-Object -First 3
        Add-Fail "scripts/gen-tokens.ps1: -Check exit ${code}: $($first -join ' | ')"
    }
}

# Why: a script that cannot parse would only fail at release time, when it is most costly.
function Test-Scripts {
    $skip = '^(browser/helium|audits|\.git)/|(^|/)node_modules/'
    $files = @(Get-ChildItem -LiteralPath $root -Recurse -File -Force -Filter '*.ps1' |
            Where-Object { $_.Extension -eq '.ps1' -and (Get-Shown $_.FullName) -notmatch $skip })
    foreach ($file in $files) {
        $shown = Get-Shown $file.FullName
        $tokens = $null; $errors = $null
        [void][System.Management.Automation.Language.Parser]::ParseFile($file.FullName, [ref]$tokens, [ref]$errors)
        $ok = $true
        foreach ($e in $errors) { Add-Fail "${shown}:$($e.Extent.StartLineNumber): parse: $($e.Message)"; $ok = $false }
        # Why: "#requires" is a directive, not a description, so it does not count as the purpose comment.
        $first = @(Get-Content -LiteralPath $file.FullName -Encoding UTF8 |
                Where-Object { $_.Trim() -and $_ -notmatch '^\s*#requires\b' }) | Select-Object -First 1
        if ("$first" -notmatch '^\s*(<#|#)') { Add-Fail "${shown}:1: purpose: script does not start with a purpose comment"; $ok = $false }
        if ($ok) { Add-Pass "ps1 $shown" }
    }
}

# Why: broken links send the owner (who reads README first) to nowhere.
function Test-Docs {
    $files = @()
    $readme = Join-Path $root 'README.md'
    if (Test-Path -LiteralPath $readme) { $files += Get-Item -LiteralPath $readme }
    $docs = Join-Path $root 'docs'
    if (Test-Path -LiteralPath $docs) { $files += @(Get-ChildItem -LiteralPath $docs -File -Filter '*.md') }
    $links = 0
    foreach ($file in $files) {
        $shown = Get-Shown $file.FullName
        $fence = $false; $n = 0; $ok = $true
        foreach ($line in @(Get-Content -LiteralPath $file.FullName -Encoding UTF8)) {
            $n++
            if ($line -match '^\s*(```|~~~)') { $fence = -not $fence; continue }
            if ($fence) { continue }
            # Why: link syntax shown inside inline code is an example, not a link.
            $text = $line -replace '`[^`]*`', ''
            $targets = @([regex]::Matches($text, '\]\(\s*(<[^>]*>|[^)\s]+)(\s+"[^"]*")?\s*\)') | ForEach-Object { $_.Groups[1].Value })
            if ($text -match '^\s{0,3}\[[^\]^]+\]:\s*(<[^>]*>|\S+)') { $targets += $Matches[1] }
            foreach ($t in $targets) {
                $target = $t.Trim('<', '>')
                # Why: web and mail links need the network; "#x" points inside the same file.
                if ($target -match '^([a-zA-Z][a-zA-Z0-9+.-]+:|//|#)') { continue }
                $links++
                $rel = [Uri]::UnescapeDataString(($target -replace '[#?].*$', ''))
                if ($rel.StartsWith('/')) { $full = Join-Path $root $rel.TrimStart('/') }
                else { $full = Join-Path $file.DirectoryName $rel }
                if (-not (Test-Path -LiteralPath $full)) { Add-Fail "${shown}:${n}: link: '$target' does not exist"; $ok = $false }
            }
        }
        if ($ok) { Add-Pass "links $shown" }
    }
    Add-Note "docs: $links relative links checked in $($files.Count) files"
}

$areas = if ($Scope -eq 'all') { @('docs', 'design', 'scripts') } else { @($Scope) }
foreach ($area in $areas) {
    # Why: one crashing check must show up as a failure, not hide the other areas.
    try {
        switch ($area) {
            'docs' { Test-Docs }
            'design' { Test-Design }
            'scripts' { Test-Scripts }
        }
    } catch { Add-Fail "${area}: check crashed: $($_.Exception.Message)" }
}

$logDir = Join-Path $root 'audits\logs'
[void](New-Item -ItemType Directory -Force -Path $logDir)
$logFile = Join-Path $logDir "run-checks-$Scope-$(Get-Date -Format 'yyyyMMdd-HHmmss').log"
$summary = "PASS: $($script:passed)  FAIL: $($script:failures.Count)"
$script:log.Add($summary)
[IO.File]::WriteAllLines($logFile, $script:log, (New-Object Text.UTF8Encoding($false)))

# Why: Write-Output (not Write-Host) so audit.ps1 can read these lines.
Write-Output $summary
$script:failures | Select-Object -First 40 | ForEach-Object { Write-Output $_ }
Write-Output "Log: $(Get-Shown $logFile)"
if ($script:failures.Count -gt 0) { exit 1 }
exit 0
