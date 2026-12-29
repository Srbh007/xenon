# Purpose: tests for scripts/lib/css-tokens-check.ps1 and run-checks design scope (P0-7b A2).
. (Join-Path $PSScriptRoot '_helpers.ps1')

Describe 'css-tokens-check' {
    $checker = Join-Path $RepoRoot 'scripts\lib\css-tokens-check.ps1'
    $t = New-TempRoot @()
    function Get-Findings([string]$Css) {
        $f = Join-Path $t 'a.css'
        [IO.File]::WriteAllText($f, $Css)
        @(& $checker -Path $f -Root $t)
    }
    $bad = @(
        'color: #fff', 'color: rgb(0, 0, 0)', 'color: rgba(0,0,0,.5)', 'color: hsl(0, 0%, 0%)',
        'font-family: Arial', 'font-family: "Segoe UI"', 'border-radius: 4px', 'border-top-left-radius: 4px',
        'transition: all 1s', 'transition: width 1s', 'transition: 1s', 'transition-property: width',
        'transition: opacity 1s, height 1s'
    )
    foreach ($d in $bad) {
        It "flags $d" {
            $r = @(Get-Findings "a {`n  $d;`n}")
            $r.Count | Should Be 1
            $r[0] | Should Match '^a\.css:2: '
        }
    }
    $good = @(
        'color: var(--eg-text)', 'font-family: var(--eg-font-ui)', 'font-family: inherit', 'border-radius: var(--eg-radius-md)',
        'transition: opacity var(--eg-motion-fast) var(--eg-ease), transform .2s cubic-bezier(0, 0, 1, 1)',
        'transition: none'
    )
    foreach ($d in $good) {
        It "passes $d" { @(Get-Findings "a { $d; }").Count | Should Be 0 }
    }
    It 'ignores comments, strings and id selectors' {
        @(Get-Findings "/* color: #fff; */`n#add { content: `"#fff`"; }").Count | Should Be 0
    }
    It 'run-checks -Scope design fails with 2 path:line findings' {
        $r = New-TempRoot @('scripts\run-checks.ps1', 'scripts\lib\css-tokens-check.ps1')
        try {
            New-Item -ItemType Directory (Join-Path $r 'design') | Out-Null
            [IO.File]::WriteAllText((Join-Path $r 'design\tmp.css'), "a {`n  color: #fff;`n  transition: all 1s;`n}")
            $x = Invoke-Script (Join-Path $r 'scripts\run-checks.ps1') @('-Scope', 'design')
            $x.Code | Should Be 1
            @($x.Lines | Where-Object { $_ -match '^design/tmp\.css:\d+: ' }).Count | Should Be 2
        } finally { Remove-TempRoot $r }
    }
    Remove-TempRoot $t
}
