# Purpose: every chrome://eg-* page serves browser/eg/src/webui/shared/{tokens,global}.css (rule B7);
# they must stay byte-equal to design/, the one source. On a mismatch: copy the design/ file over
# the shared one, then regenerate its new-file hunk in browser/eg/patches/webui/eg-webui-host.patch.
. (Join-Path $PSScriptRoot '_helpers.ps1')

Describe 'webui-shared-css' {
    foreach ($name in @('tokens.css', 'global.css')) {
        It "shared/$name equals design/$name" {
            $want = [IO.File]::ReadAllBytes((Join-Path $RepoRoot "design\$name"))
            $have = [IO.File]::ReadAllBytes((Join-Path $RepoRoot "browser\eg\src\webui\shared\$name"))
            [Convert]::ToBase64String($have) | Should Be ([Convert]::ToBase64String($want))
        }
    }
}
