# Purpose: tests for infra/server/deploy.sh (dry run only, no ssh, no network) and services/eg-config (P1-03, P1-05).
. (Join-Path $PSScriptRoot '_helpers.ps1')

# Why: a plain "bash" can be WSL's, so take the one that ships with Git.
$bash = $null
$dir = Split-Path -Parent (Get-Command git).Source
while ($dir -and -not $bash) {
    if (Test-Path (Join-Path $dir 'bin\bash.exe')) { $bash = Join-Path $dir 'bin\bash.exe' }
    $dir = Split-Path -Parent $dir
}

function Invoke-Bash([string[]]$BashArgs) {
    $ErrorActionPreference = 'Continue'
    Push-Location -LiteralPath $RepoRoot
    try {
        $out = @(& $bash @BashArgs 2>&1 | ForEach-Object { "$_" })
        return New-Object psobject -Property @{ Code = $LASTEXITCODE; Text = ($out -join "`n"); Lines = $out }
    } finally { Pop-Location }
}

# Why: a dry run must not create, delete or edit anything; run-checks logs are not repo content.
function Get-RepoHash {
    (Get-ChildItem -LiteralPath $RepoRoot -Recurse -File -Force |
        Where-Object { $_.FullName -notmatch '\\(audits\\logs|\.git)\\' } | Sort-Object FullName |
        ForEach-Object { $_.FullName + ' ' + (Get-FileHash -LiteralPath $_.FullName).Hash }) -join "`n"
}

Describe 'server-config' {
    $saved = @{ EG_SERVER_HOST = $env:EG_SERVER_HOST; EG_SERVER_DIR = $env:EG_SERVER_DIR }
    $env:EG_SERVER_DIR = $null
    try {
        It 'deploy.sh passes bash -n' {
            (Invoke-Bash @('-n', 'infra/server/deploy.sh')).Code | Should Be 0
        }
        It 'dry run exits 0, prints all steps, passes the folder to every remote script and changes no file' {
            $env:EG_SERVER_HOST = 'example.invalid'
            $before = Get-RepoHash
            $r = Invoke-Bash @('infra/server/deploy.sh', '--dry-run')
            (Get-RepoHash) | Should BeExactly $before
            $r.Code | Should Be 0
            foreach ($n in 1..6) { $r.Text | Should Match "== $n/6 " }
            $r.Text | Should Match 'dry run finished'
            $ssh = @($r.Lines | Where-Object { $_ -match '^\[dry-run\] timeout \d+ ssh ' })
            $ssh.Count | Should Be 5
            @($ssh | Where-Object { $_ -notmatch ' bash -s -- /opt/xenon( |$)' }).Count | Should Be 0
        }
        It 'without EG_SERVER_HOST it exits 1' {
            $env:EG_SERVER_HOST = $null
            $r = Invoke-Bash @('infra/server/deploy.sh', '--dry-run')
            $r.Code | Should Be 1
            $r.Text | Should Match 'EG_SERVER_HOST is not set'
        }
        if (Get-Command docker -ErrorAction SilentlyContinue) {
            It 'docker compose config accepts the override with the example env' {
                $ErrorActionPreference = 'Continue'
                Push-Location -LiteralPath $RepoRoot
                try {
                    $out = @(& docker compose -f services/eg-services/compose.yml -f services/eg-config/compose.eg.yml --env-file services/eg-config/.env.example config 2>&1 | ForEach-Object { "$_" })
                    $code = $LASTEXITCODE
                } finally { Pop-Location }
                $code | Should Be 0
                ($out -join "`n") | Should Match 'mem_limit'
            }
        } else {
            Write-Host 'NOTE docker is not installed; compose config case skipped'
        }
        It '.env.example holds no real secret values' {
            $lines = Get-Content -LiteralPath (Join-Path $RepoRoot 'services\eg-config\.env.example')
            @($lines | Where-Object { $_ -match '^HMAC_SECRET=' }).Count | Should Be 1
            $bad = @($lines | Where-Object {
                    $_ -match '^\w*(SECRET|TOKEN|PASSWORD|KEY)\w*=(.+)$' -and $Matches[2] -notmatch '^(<.*>|changeme|replace.*|x+)$' })
            $bad.Count | Should Be 0
            @($lines | Where-Object { $_ -match '^\w+=.*[0-9a-fA-F]{32,}' }).Count | Should Be 0
        }
    } finally {
        $env:EG_SERVER_HOST = $saved.EG_SERVER_HOST
        $env:EG_SERVER_DIR = $saved.EG_SERVER_DIR
    }
}
