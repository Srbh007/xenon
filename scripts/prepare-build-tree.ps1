<#
.SYNOPSIS
  Fills windows/helium-chromium with Helium plus the Xenon (EG) changes, so helium-windows' build.py can run unchanged.
.DESCRIPTION
  1. Runs scripts/compose-series.ps1 (Helium's series - series-remove.txt + browser/eg/series -> browser/out/series).
  2. Empties windows/helium-chromium and copies browser/helium/* into it.
  2b. P3-09: when the composed series no longer has helium/core/ublock-setup-sources.patch, drops the
     [ublock_origin] section from the copy's deps.ini, so the uBlock zip is not downloaded.
  3. Rebrands the generated copy's name substitution and translations from Helium to Xenon (W2-D5).
  4. Replaces windows/helium-chromium/patches/series with browser/out/series.
  5. Copies browser/eg/patches/* into windows/helium-chromium/patches/eg/ (the composed series already says eg/<path>).
  6. With -WithEgFlags, appends the settings in browser/flags.eg.gn to windows/helium-chromium/flags.gn.
  Idempotent: every run starts from an empty windows/helium-chromium.
  Runs on Windows PowerShell 5.1 and pwsh 7. Exit codes: 0 ok, 1 failure.
.PARAMETER WithEgFlags
  Why off by default: helium-windows runs `gn gen --fail-on-unused-args`, so an EG build argument
  that no applied patch declares yet (enable_eg_adblock, enable_eg_sync, eg_channel today) fails the build.
  Turn it on once the patches that declare those arguments are in browser/eg/series.
#>
param([switch]$WithEgFlags)

$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
$Browser = Join-Path $Root 'browser'
$Target = Join-Path $Root 'windows\helium-chromium'

# Why: flags files mix comments and blank lines with settings; only the settings count.
function Get-GnSettings {
    param([string]$Path)
    if (-not (Test-Path -LiteralPath $Path)) { return @() }
    @(foreach ($line in [IO.File]::ReadAllLines($Path)) {
        $entry = ($line -replace '(^|\s)#.*$', '').Trim()
        if ($entry) { $entry }
    })
}

# Why exactly once: if upstream rewords a line we rewrite, the build must stop here instead of
# quietly shipping a browser that calls itself Helium.
function Set-ExactText {
    param([string]$Path, [string]$Old, [string]$New)
    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) { throw "rebrand: file not found: $Path" }
    $text = [IO.File]::ReadAllText($Path)
    $count = [regex]::Matches($text, [regex]::Escape($Old)).Count
    if ($count -ne 1) { throw "rebrand: expected exactly 1 of [$Old] in $(Split-Path -Leaf $Path), found $count" }
    [IO.File]::WriteAllText($Path, $text.Replace($Old, $New))
}

# Why: Helium's name substitution runs after all patches, so it decides the name the UI shows.
# Only the generated copy is edited; browser/helium stays byte-identical to upstream. The
# lowercase helium:// scheme is matched by none of these case-sensitive strings and is kept.
function Set-XenonBrand {
    param([string]$Tree)
    # Why the lookarounds: Helium's patches add strings that say Helium literally, which the
    # Chrom(e|ium) rule never sees. "Helium Authors" is a copyright credit and must stay.
    # ASCII-letter lookarounds, not \b, because CJK text can touch the word directly.
    $word = '(?<![A-Za-z])Helium(?![A-Za-z])(?! Authors)'

    $utils = Join-Path $Tree 'utils\name_substitution_utils.py'
    $rule = "(r'(?:Google )?Chrom(e|ium)(?!\w)', r'Helium'),"
    Set-ExactText $utils $rule ($rule.Replace("r'Helium'", "r'Xenon'") + "`n    (r'$word', r'Xenon'),")

    # Why: name_substitution.py asserts these results on every run, so they must say Xenon too.
    $sanity = Join-Path $Tree 'utils\name_substitution.py'
    foreach ($line in @(
            "(' Chrome  ', ' Helium  '),",
            "('Google Chrome', 'Helium'),",
            "('Chrome Google Chrome Chrome Chromium', 'Helium Helium Helium Helium'),",
            "('Chrome', 'Helium'),",
            "('Chromium', 'Helium'),")) {
        # The first item of each pair is the input and holds no "Helium", so only results change.
        Set-ExactText $sanity $line $line.Replace('Helium', 'Xenon')
    }

    # Why: i18n_apply.py finds a translation by the fingerprint of the English text in
    # source.gen.json. Unless that text says Xenon like the substituted .grd, every string that
    # names the browser falls back to English.
    $i18n = Join-Path $Tree 'i18n'
    $files = @(Join-Path $i18n 'source.gen.json')
    $files += @(Get-ChildItem -LiteralPath (Join-Path $i18n 'translations') -Filter '*.json' -File | ForEach-Object { $_.FullName })
    $total = 0
    foreach ($file in $files) {
        $text = [IO.File]::ReadAllText($file)
        $count = [regex]::Matches($text, $word).Count
        # Why only source.gen.json is required: a new language file may not name the browser yet.
        if ($count -eq 0 -and $file -eq $files[0]) { throw "rebrand: no 'Helium' found in $file" }
        if ($count -gt 0) { [IO.File]::WriteAllText($file, [regex]::Replace($text, $word, 'Xenon')) }
        $total += $count
    }
    Write-Host "rebrand: name substitution now yields Xenon; $total words replaced in $($files.Count) i18n files"
}

# Why (P3-09): browser/helium/deps.ini is vendored, so the uBlock download is dropped from the
# generated copy only. Returns $true when the section was found and removed.
function Remove-IniSection {
    param([string]$Path, [string]$Section)
    $lines = [IO.File]::ReadAllLines($Path)
    $kept = New-Object System.Collections.Generic.List[string]
    $inside = $false
    $found = $false
    foreach ($line in $lines) {
        if ($line -match '^\s*\[(.+?)\]\s*$') { $inside = ($Matches[1] -ceq $Section); if ($inside) { $found = $true } }
        if (-not $inside) { $kept.Add($line) }
    }
    if ($found) { [IO.File]::WriteAllText($Path, (($kept -join "`n").TrimEnd("`n") + "`n")) }
    return $found
}

try {
    # Step 1. Why a child process: compose-series.ps1 calls `exit`, which would end this script too.
    $compose = Join-Path $PSScriptRoot 'compose-series.ps1'
    $shell = (Get-Process -Id $PID).Path
    & $shell -NoProfile -ExecutionPolicy Bypass -File $compose
    if ($LASTEXITCODE -ne 0) { throw "compose-series.ps1 failed with exit code $LASTEXITCODE" }
    $series = Join-Path $Browser 'out\series'
    if (-not (Test-Path -LiteralPath $series -PathType Leaf)) { throw "compose-series.ps1 did not write $series" }

    # Step 2. Why empty first: a patch or file removed upstream must not linger from an earlier run.
    $heliumSrc = Join-Path $Browser 'helium'
    if (-not (Test-Path -LiteralPath (Join-Path $heliumSrc 'patches\series') -PathType Leaf)) {
        throw "browser/helium looks incomplete: patches/series is missing"
    }
    New-Item -ItemType Directory -Path $Target -Force | Out-Null
    Get-ChildItem -LiteralPath $Target -Force | Remove-Item -Recurse -Force
    Get-ChildItem -LiteralPath $heliumSrc -Force | Copy-Item -Destination $Target -Recurse -Force

    # Step 2b (P3-09). Why tied to the series: the uBlock sources are needed exactly while
    # ublock-setup-sources.patch is applied, so the switch in series-remove.txt drives both.
    $composed = @(foreach ($line in [IO.File]::ReadAllLines($series)) { ($line -replace '(^|\s)#.*$', '').Trim() })
    if ($composed -cnotcontains 'helium/core/ublock-setup-sources.patch') {
        if (Remove-IniSection (Join-Path $Target 'deps.ini') 'ublock_origin') {
            Write-Host "deps.ini: uBlock removed from the series, [ublock_origin] download dropped"
        } else {
            Write-Host "deps.ini: no [ublock_origin] section, nothing dropped"
        }
    }

    # Step 3 (W2-D5).
    Set-XenonBrand $Target

    # Step 4. Why a byte copy: the composed series is already LF without BOM, which patch tools expect.
    $patchesDir = Join-Path $Target 'patches'
    Copy-Item -LiteralPath $series -Destination (Join-Path $patchesDir 'series') -Force

    # Step 5. Why optional: before the first EG patch lands, browser/eg/patches may not exist.
    $egSrc = Join-Path $Browser 'eg\patches'
    $egCount = 0
    if (Test-Path -LiteralPath $egSrc -PathType Container) {
        $egDst = Join-Path $patchesDir 'eg'
        New-Item -ItemType Directory -Path $egDst -Force | Out-Null
        Get-ChildItem -LiteralPath $egSrc -Force | Copy-Item -Destination $egDst -Recurse -Force
        $egCount = @(Get-ChildItem -LiteralPath $egDst -Recurse -File).Count
    }

    # Why check every series entry now: a missing file would otherwise fail hours later on the runner.
    $missing = @()
    foreach ($line in [IO.File]::ReadAllLines($series)) {
        $entry = ($line -replace '(^|\s)#.*$', '').Trim()
        if ($entry -and -not (Test-Path -LiteralPath (Join-Path $patchesDir $entry) -PathType Leaf)) { $missing += $entry }
    }
    if ($missing.Count -gt 0) {
        foreach ($m in $missing) { Write-Host "ERROR: series entry has no patch file: $m" }
        throw "$($missing.Count) series entries have no patch file"
    }

    # Step 6. Why the flags.gn is fresh from step 2: appending here can never double the lines.
    $egFlags = @(Get-GnSettings (Join-Path $Browser 'flags.eg.gn'))
    $flagsFile = Join-Path $Target 'flags.gn'
    if ($egFlags.Count -eq 0) {
        Write-Host "flags.eg.gn: no settings, nothing appended"
    }
    elseif (-not $WithEgFlags) {
        Write-Host "flags.eg.gn: $($egFlags.Count) settings NOT appended (gn uses --fail-on-unused-args; pass -WithEgFlags once their patches land)"
    }
    else {
        $text = [IO.File]::ReadAllText($flagsFile)
        if ($text.Length -gt 0 -and -not $text.EndsWith("`n")) { $text += "`n" }
        $text += (($egFlags -join "`n") + "`n")
        [IO.File]::WriteAllText($flagsFile, $text)
        Write-Host "flags.eg.gn: appended $($egFlags.Count) settings"
    }

    $lines = @([IO.File]::ReadAllLines((Join-Path $patchesDir 'series'))).Count
    Write-Host "prepared: $Target (series lines: $lines, eg patch files: $egCount)"
    exit 0
}
catch {
    Write-Host "ERROR: prepare-build-tree: $($_.Exception.Message)"
    exit 1
}
