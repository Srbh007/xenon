# Purpose: tests for tests/network/check-netlog.ps1 (P1-18) with the fixtures and small temp netlogs.
. (Join-Path $PSScriptRoot '_helpers.ps1')
$net = Join-Path $RepoRoot 'tests\network'
$script = Join-Path $net 'check-netlog.ps1'
$fix = Join-Path $net 'fixtures'
$vars = @{ EG_SERVICES_DOMAIN = 'services.example.test'; EG_SYNC_DOMAIN = 'sync.example.test'
    EG_FEED_BASE = 'https://feed.example.test/xenon'; EG_CRASH_HOST = 'crash.example.test' }

# Why: the netlog is written per case so each rule is tested on its own.
function New-Netlog([string]$Dir, [string]$Name, [string[]]$Params) {
    $events = ($Params | ForEach-Object { "{`"params`":{$_},`"type`":1}" }) -join ",`n"
    $path = Join-Path $Dir $Name
    [IO.File]::WriteAllText($path, "{`"constants`":{},`n`"events`": [`n$events]}`n")
    return $path
}

Describe 'check-netlog' {
    $saved = @{}
    foreach ($k in $vars.Keys) {
        $saved[$k] = [Environment]::GetEnvironmentVariable($k)
        [Environment]::SetEnvironmentVariable($k, $vars[$k])
    }
    $t = New-TempRoot @()
    try {
        It 'the sample fixture exits 0 with no FAIL' {
            $r = Invoke-Script $script @('-NetLog', (Join-Path $fix 'sample-netlog.json'))
            $r.Code | Should Be 0
            $r.Text | Should Not Match 'FAIL '
            $r.Text | Should Match 'PASS services\.example\.test'
        }
        It 'the bad fixture exits 1 and names update.googleapis.com and the unknown host' {
            $r = Invoke-Script $script @('-NetLog', (Join-Path $fix 'bad-netlog.json'))
            $r.Code | Should Be 1
            $r.Text | Should Match 'FAIL update\.googleapis\.com \(2\) \[must not appear\]'
            $r.Text | Should Match 'FAIL telemetry\.unknown\.example \(1\) \[not allowed\]'
            @($r.Lines | Where-Object { $_ -like 'FAIL *' }).Count | Should Be 2
        }
        It 'a wildcard matches subdomains only, and a must_not_appear wildcard wins' {
            $allow = Join-Path $t 'allow.json'
            [IO.File]::WriteAllText($allow, '{"allow":[{"host":"*.ok.test"}],"must_not_appear":["*.bad.ok.test"]}')
            $log = New-Netlog $t 'w.json' '"host":"a.b.ok.test"', '"host":"ok.test"', '"host":"x.bad.ok.test"', '"host":"evilok.test"'
            $r = Invoke-Script $script @('-NetLog', $log, '-Allowlist', $allow)
            $r.Code | Should Be 1
            $r.Text | Should Match 'PASS a\.b\.ok\.test'
            $r.Text | Should Match 'FAIL ok\.test'
            $r.Text | Should Match 'FAIL evilok\.test'
            $r.Text | Should Match 'FAIL x\.bad\.ok\.test \(1\) \[must not appear\]'
        }
        It 'the allowed www.google.com path passes' {
            $log = New-Netlog $t 'g.json' '"url":"https://www.google.com/dl/release2/chrome_component/x.crx3"', '"host":"www.google.com:443"'
            $r = Invoke-Script $script @('-NetLog', $log)
            $r.Code | Should Be 0
            $r.Text | Should Match 'PASS www\.google\.com \(2\)'
        }
        It 'www.google.com/search fails, also next to an allowed path' {
            $log = New-Netlog $t 's.json' '"url":"https://www.google.com/dl/release2/chrome_component/x.crx3"', '"url":"https://www.google.com/search?q=a"'
            $r = Invoke-Script $script @('-NetLog', $log)
            $r.Code | Should Be 1
            $r.Text | Should Match 'FAIL www\.google\.com'
        }
        It 'hosts carrying :443 are matched without the port' {
            $log = New-Netlog $t 'p.json' '"host":"github.com:443"', '"host":"https://dns.quad9.net:443"', '"host":"update.googleapis.com:443"'
            $r = Invoke-Script $script @('-NetLog', $log)
            $r.Code | Should Be 1
            $r.Text | Should Match 'PASS github\.com \(1\)'
            $r.Text | Should Match 'PASS dns\.quad9\.net \(1\)'
            $r.Text | Should Match 'FAIL update\.googleapis\.com \(1\)'
            $r.Text | Should Not Match ':443'
        }
        It 'a missing file exits 2' {
            $r = Invoke-Script $script @('-NetLog', (Join-Path $t 'no-such.json'))
            $r.Code | Should Be 2
            $r.Text | Should Match 'ERROR'
        }
        It 'an unset env var prints NOTE and its host is not allowed' {
            [Environment]::SetEnvironmentVariable('EG_SYNC_DOMAIN', $null)
            $r = Invoke-Script $script @('-NetLog', (Join-Path $fix 'sample-netlog.json'))
            $r.Text | Should Match 'NOTE \$\{EG_SYNC_DOMAIN\} is not set'
            $r.Code | Should Be 1
            $r.Text | Should Match 'FAIL sync\.example\.test'
        }
    } finally {
        foreach ($k in $saved.Keys) { [Environment]::SetEnvironmentVariable($k, $saved[$k]) }
        Remove-TempRoot $t
    }
}
