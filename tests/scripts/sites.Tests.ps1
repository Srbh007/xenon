# Purpose: tests for the shape of tests/sites/top30.json (P1-20a).
. (Join-Path $PSScriptRoot '_helpers.ps1')

Describe 'sites' {
    $raw = Get-Content -LiteralPath (Join-Path $RepoRoot 'tests\sites\top30.json') -Raw -Encoding UTF8
    # Why: PS 5.1 returns a JSON array as one object; assigning first unrolls it.
    $parsed = $raw | ConvertFrom-Json
    $sites = @($parsed)

    It 'parses and has exactly 30 entries' { $sites.Count | Should Be 30 }
    It 'every entry has name, https url, checks and a boolean best_effort' {
        $bad = @($sites | Where-Object {
                -not $_.name -or $_.url -cnotmatch '^https://[^/\s]+' -or
                @($_.checks | Where-Object { $_ }).Count -eq 0 -or $_.best_effort -isnot [bool] })
        ($bad | ForEach-Object { $_.name }) -join ',' | Should BeNullOrEmpty
        $bad.Count | Should Be 0
    }
    It 'Netflix is best_effort' {
        $n = @($sites | Where-Object { $_.name -eq 'Netflix' })
        $n.Count | Should Be 1
        $n[0].best_effort | Should Be $true
    }
    It 'has no duplicate urls' {
        @($sites | ForEach-Object { $_.url.TrimEnd('/').ToLowerInvariant() } | Sort-Object -Unique).Count | Should Be $sites.Count
    }
}
