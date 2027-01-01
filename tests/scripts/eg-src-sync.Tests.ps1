# Purpose: browser/eg/src/** reaches the Chromium tree only as new-file hunks inside EG patches
# (prepare-build-tree copies patches, not src). This keeps each hunk byte-equal to its src file
# and makes every src file shipped by exactly one patch. The drift case runs in a temp root.
. (Join-Path $PSScriptRoot '_helpers.ps1')

# Returns one problem string per mismatch (empty when in sync). Paths use forward slashes.
function Get-EgSrcSyncProblems([string]$Root) {
    $utf8 = New-Object System.Text.UTF8Encoding($false)
    $patchDir = Join-Path $Root 'browser\eg\patches'
    $srcDir = Join-Path $Root 'browser\eg\src'
    $problems = @()
    $shipped = @{}
    foreach ($patch in @(Get-ChildItem -LiteralPath $patchDir -Recurse -File -Filter '*.patch')) {
        $lines = [IO.File]::ReadAllText($patch.FullName, $utf8).Split("`n")
        for ($i = 0; $i -lt $lines.Count - 2; $i++) {
            if ($lines[$i] -ne '--- /dev/null' -or $lines[$i + 1] -notmatch '^\+\+\+ b/(.+)$') { continue }
            $target = $Matches[1]
            # Why two roots: src/X ships as chrome/browser/eg/X; code a component must own (a component
            # may not depend on //chrome/*) lives in an eg/ folder under components/ and keeps that
            # full path under src (src/components/.../eg/X ships as components/.../eg/X).
            if ($target.StartsWith('chrome/browser/eg/')) { $rel = $target.Substring('chrome/browser/eg/'.Length) }
            elseif ($target.StartsWith('components/') -and $target.Contains('/eg/')) { $rel = $target }
            else { continue }
            if ($lines[$i + 2] -notmatch '^@@ -0,0 \+1(?:,(\d+))? @@') { $problems += "bad hunk header for $target in $($patch.Name)"; continue }
            $count = if ($Matches[1]) { [int]$Matches[1] } else { 1 }
            $body = New-Object System.Text.StringBuilder
            for ($k = 0; $k -lt $count; $k++) {
                $l = $lines[$i + 3 + $k]
                if ($null -eq $l -or -not $l.StartsWith('+')) { $problems += "short hunk for $target in $($patch.Name)"; break }
                [void]$body.Append($l.Substring(1)).Append("`n")
            }
            if ($lines[$i + 3 + $count] -like '\ No newline*') { $body.Length = $body.Length - 1 }
            if (-not $shipped.ContainsKey($rel)) { $shipped[$rel] = @() }
            $shipped[$rel] += $patch.Name
            $src = Join-Path $srcDir ($rel -replace '/', '\')
            if (-not (Test-Path -LiteralPath $src -PathType Leaf)) { $problems += "browser/eg/src/$rel missing (shipped by $($patch.Name))"; continue }
            $want = [IO.File]::ReadAllBytes($src)
            $have = $utf8.GetBytes($body.ToString())
            if ([Convert]::ToBase64String($want) -ne [Convert]::ToBase64String($have)) {
                $problems += "browser/eg/src/$rel differs from its hunk in $($patch.Name)"
            }
        }
    }
    foreach ($f in @(Get-ChildItem -LiteralPath $srcDir -Recurse -File)) {
        $rel = $f.FullName.Substring($srcDir.Length + 1) -replace '\\', '/'
        $n = if ($shipped.ContainsKey($rel)) { $shipped[$rel].Count } else { 0 }
        if ($n -ne 1) { $problems += "browser/eg/src/$rel is shipped by $n patches (want 1)" }
    }
    return $problems
}

Describe 'eg-src-sync' {
    It 'real repo: every src file equals its patch hunk and is shipped once' {
        $p = @(Get-EgSrcSyncProblems $RepoRoot)
        ($p -join '; ') | Should Be ''
    }
    It 'one changed byte in a src file is reported with its path' {
        $files = @(Get-ChildItem -LiteralPath (Join-Path $RepoRoot 'browser\eg') -Recurse -File |
            Where-Object { $_.FullName -match '\\browser\\eg\\(src|patches)\\' } |
            ForEach-Object { $_.FullName.Substring($RepoRoot.Length + 1) })
        $t = New-TempRoot $files
        try {
            $f = Join-Path $t 'browser\eg\src\prefs\eg_prefs.cc'
            $bytes = [IO.File]::ReadAllBytes($f)
            $bytes[0] = [byte]($bytes[0] -bxor 1)
            [IO.File]::WriteAllBytes($f, $bytes)
            ((Get-EgSrcSyncProblems $t) -join '; ') | Should Match 'browser/eg/src/prefs/eg_prefs\.cc differs'
        } finally { Remove-TempRoot $t }
    }
    It 'a src file no patch ships is reported' {
        $files = @(Get-ChildItem -LiteralPath (Join-Path $RepoRoot 'browser\eg') -Recurse -File |
            Where-Object { $_.FullName -match '\\browser\\eg\\(src|patches)\\' } |
            ForEach-Object { $_.FullName.Substring($RepoRoot.Length + 1) })
        $t = New-TempRoot $files
        try {
            [IO.File]::WriteAllText((Join-Path $t 'browser\eg\src\prefs\extra.h'), "// x`n")
            ((Get-EgSrcSyncProblems $t) -join '; ') | Should Match 'browser/eg/src/prefs/extra\.h is shipped by 0 patches'
        } finally { Remove-TempRoot $t }
    }
}
