# Purpose: shared helpers for the script tests. Every destructive case runs in a throwaway copy of the repo.
$RepoRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)

function Invoke-Script([string]$Script, [string[]]$ScriptArgs = @()) {
    $ErrorActionPreference = 'Continue'
    $out = @(& powershell.exe -NoProfile -NonInteractive -File $Script @ScriptArgs 2>&1 | ForEach-Object { "$_" })
    return New-Object psobject -Property @{ Code = $LASTEXITCODE; Text = ($out -join "`n"); Lines = $out }
}

function New-TempRoot([string[]]$Files) {
    $temp = Join-Path ([IO.Path]::GetTempPath()) ('eg-test-' + [Guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path $temp -Force | Out-Null
    foreach ($f in $Files) {
        $to = Join-Path $temp $f
        New-Item -ItemType Directory -Path (Split-Path -Parent $to) -Force | Out-Null
        Copy-Item -LiteralPath (Join-Path $RepoRoot $f) -Destination $to
    }
    return $temp
}

function Remove-TempRoot([string]$Path) {
    if ($Path -and (Test-Path -LiteralPath $Path)) { Remove-Item -LiteralPath $Path -Recurse -Force -ErrorAction SilentlyContinue }
}

function Add-Line([string]$File, [string]$Line) { [IO.File]::AppendAllText($File, "`n$Line`n") }
