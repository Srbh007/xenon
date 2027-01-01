# Purpose: W2-D5 rebrand. prepare-build-tree.ps1 makes name substitution yield Xenon in the generated
# copy only, and the workflow step rewrites the installer script. Everything runs in temp copies.
. (Join-Path $PSScriptRoot '_helpers.ps1')

function New-BuildRoot {
    $temp = New-TempRoot @('scripts\prepare-build-tree.ps1', 'scripts\compose-series.ps1')
    Copy-Item -LiteralPath (Join-Path $RepoRoot 'browser') -Destination $temp -Recurse
    return $temp
}

function Get-TreeHash([string]$Dir) {
    $files = Get-ChildItem -LiteralPath $Dir -Recurse -File -Force | Sort-Object FullName
    return ($files | ForEach-Object { "$($_.FullName) $((Get-FileHash -LiteralPath $_.FullName).Hash)" }) -join "`n"
}

function Read-Text([string]$Path) { [IO.File]::ReadAllText($Path) }

Describe 'prepare-build-tree rebrand' {
    $temp = New-BuildRoot
    $source = Join-Path $temp 'browser\helium'
    $tree = Join-Path $temp 'windows\helium-chromium'
    $before = Get-TreeHash $source
    $run = Invoke-Script (Join-Path $temp 'scripts\prepare-build-tree.ps1')
    $utils = Read-Text (Join-Path $tree 'utils\name_substitution_utils.py')
    $sanity = Read-Text (Join-Path $tree 'utils\name_substitution.py')

    It 'succeeds' { $run.Code | Should Be 0 }
    It 'substitutes Xenon and keeps the helium:// scheme' {
        $utils.Contains("(?!\w)', r'Xenon'),") | Should Be $true
        $utils.Contains("r'Helium'") | Should Be $false
        $utils.Contains("r'\1helium://'") | Should Be $true
    }
    It 'updates the sanity results' {
        $sanity.Contains("('Chromium', 'Xenon'),") | Should Be $true
        $sanity.Contains("'helium://about'") | Should Be $true
        ($sanity -cmatch "', ' ?Helium") | Should Be $false
    }
    It 'rebrands the English translation source' {
        $json = Read-Text (Join-Path $tree 'i18n\source.gen.json')
        ($json -cmatch 'Xenon') | Should Be $true
        ($json -cmatch '(?<![A-Za-z])Helium(?![A-Za-z])(?! Authors)') | Should Be $false
    }
    It 'passes the sanity check of the generated substitution' {
        $code = "import sys; sys.path.insert(0, sys.argv[1]); import name_substitution as n; n.replacement_sanity()"
        & python -B -c $code (Join-Path $tree 'utils')
        $LASTEXITCODE | Should Be 0
    }
    It 'leaves browser/helium unchanged' { (Get-TreeHash $source) -ceq $before | Should Be $true }
    It 'is idempotent' {
        (Invoke-Script (Join-Path $temp 'scripts\prepare-build-tree.ps1')).Code | Should Be 0
        (Read-Text (Join-Path $tree 'utils\name_substitution_utils.py')) -ceq $utils | Should Be $true
    }
    It 'exits 1 when an expected string is missing' {
        $file = Join-Path $source 'utils\name_substitution.py'
        [IO.File]::WriteAllText($file, (Read-Text $file).Replace("('Chrome', 'Helium'),", ''))
        $bad = Invoke-Script (Join-Path $temp 'scripts\prepare-build-tree.ps1')
        $bad.Code | Should Be 1
        $bad.Text | Should Match 'expected exactly 1'
    }
    Remove-TempRoot $temp
}

Describe 'build-stage installer rebrand step' {
    # Why extract the step from the YAML: the test then runs exactly what the workflow runs.
    $yml = Read-Text (Join-Path $RepoRoot '.github\workflows\build-stage.yml')
    $match = [regex]::Match($yml, '(?s)- name: Rebrand the installer script as Xenon.*?run: \|\r?\n(.*?)\r?\n\r?\n')
    $body = ($match.Groups[1].Value -split '\r?\n' | ForEach-Object { $_ -replace '^ {10}', '' }) -join "`n"
    $temp = New-TempRoot @('windows\installer\helium.nsi')
    $dir = Join-Path $temp 'windows'
    $script = Join-Path $temp 'step.ps1'
    [IO.File]::WriteAllText($script, "`$ErrorActionPreference = 'Stop'`nSet-Location -LiteralPath '$dir'`n$body`n")
    $nsi = Join-Path $dir 'installer\helium.nsi'
    $run = Invoke-Script $script

    It 'rewrites name, company path and GUID' {
        $run.Code | Should Be 0
        $text = Read-Text $nsi
        $text.Contains('PRODUCT_NAME "Xenon"') | Should Be $true
        $text.Contains('PRODUCT_COMPANY_PATH "ElectroGlobal"') | Should Be $true
        $text.Contains('{A67BC5A8-A6E2-4317-A914-5E1557736DDA}') | Should Be $true
        $text.Contains('FB68A146') | Should Be $false
        $text.Contains('imput') | Should Be $false
    }
    It 'fails when the expected strings are gone' { (Invoke-Script $script).Code | Should Be 1 }
    Remove-TempRoot $temp
}

Describe 'prepare-build-tree drops the uBlock download with P3-09' {
    # Why: with the uBlock patches removed from the series, fetching the uBlock zip is wasted time.
    $temp = New-BuildRoot
    $tree = Join-Path $temp 'windows\helium-chromium'
    $remove = Join-Path $temp 'browser\series-remove.txt'
    $deps = Join-Path $temp 'browser\helium\deps.ini'
    $before = Read-Text $deps

    It 'drops [ublock_origin] from the copy when ublock-setup-sources.patch is removed' {
        (Read-Text $remove) | Should Match '(?m)^helium/core/ublock-setup-sources\.patch'
        $run = Invoke-Script (Join-Path $temp 'scripts\prepare-build-tree.ps1')
        $run.Code | Should Be 0
        $text = Read-Text (Join-Path $tree 'deps.ini')
        $text.Contains('[ublock_origin]') | Should Be $false
        $text.Contains('uBlock0') | Should Be $false
        $text.Contains('[onboarding]') | Should Be $true
        $text.Contains('[search_engines_data]') | Should Be $true
    }
    It 'leaves the vendored deps.ini unchanged' { (Read-Text $deps) -ceq $before | Should Be $true }
    It 'keeps [ublock_origin] while the uBlock patches are still in the series' {
        $text = (Read-Text $remove) -replace '(?m)^(helium/core/ublock-setup-sources\.patch)', '# $1'
        [IO.File]::WriteAllText($remove, $text)
        $run = Invoke-Script (Join-Path $temp 'scripts\prepare-build-tree.ps1')
        $run.Code | Should Be 0
        (Read-Text (Join-Path $tree 'deps.ini')).Contains('[ublock_origin]') | Should Be $true
    }
    Remove-TempRoot $temp
}
