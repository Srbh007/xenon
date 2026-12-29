# Purpose: tests for scripts/make-appcast.ps1 (P1-15), writing only into a temp folder.
. (Join-Path $PSScriptRoot '_helpers.ps1')

Describe 'make-appcast' {
    BeforeEach {
        $t = New-TempRoot @('scripts\make-appcast.ps1')
        $script = Join-Path $t 'scripts\make-appcast.ps1'
        $out = Join-Path $t 'beta\appcast.xml'
        $json = Join-Path $t 'release.json'
        function Add-Release([string]$Version, [string]$Channel = 'beta', [string[]]$Extra = @()) {
            Invoke-Script $script (@('-Version', $Version, '-ChromiumVersion', '159.0.8154.112', '-Channel', $Channel,
                    '-InstallerUrl', "https://example.com/xenon_${Version}_x64-installer.exe", '-Length', '1234',
                    '-EdSignature', 'c2lnbmF0dXJl+/8=', '-Out', $out) + $Extra)
        }
        function Get-Versions {
            [xml]$x = Get-Content -LiteralPath $out -Raw
            @($x.rss.channel.item | ForEach-Object { $_.enclosure.GetAttribute('version', 'http://www.andymatuschak.org/xml-namespaces/sparkle') })
        }
    }
    AfterEach { Remove-TempRoot $t }

    It 'writes a valid appcast item as UTF-8 without BOM and with LF' {
        $r = Add-Release '1.0.0' 'beta' @('-ReleaseJson', $json, '-PubDate', '2026-12-30T10:00:00Z')
        $r.Code | Should Be 0
        [xml]$x = Get-Content -LiteralPath $out -Raw
        $e = $x.rss.channel.item.enclosure
        $ns = 'http://www.andymatuschak.org/xml-namespaces/sparkle'
        $e.url | Should Be 'https://example.com/xenon_1.0.0_x64-installer.exe'
        $e.length | Should Be '1234'
        $e.type | Should Be 'application/octet-stream'
        $e.GetAttribute('edSignature', $ns) | Should Be 'c2lnbmF0dXJl+/8='
        $x.rss.channel.item.pubDate | Should Be 'Wed, 30 Dec 2026 10:00:00 +0000'
        $raw = [IO.File]::ReadAllBytes($out)
        $raw[0] | Should Be ([byte][char]'<')
        ($raw -contains 13) | Should Be $false
    }
    It 'keeps items newest version first, even when added out of order' {
        foreach ($v in '1.0.2', '1.0.10', '1.0.9') { (Add-Release $v 'beta' @('-ReleaseJson', $json)).Code | Should Be 0 }
        (Get-Versions) -join ',' | Should Be '1.0.10,1.0.9,1.0.2'
    }
    It 'replaces a version that is already listed' {
        foreach ($v in '1.0.0', '1.0.0') { (Add-Release $v 'beta' @('-ReleaseJson', $json)).Code | Should Be 0 }
        @(Get-Versions).Count | Should Be 1
    }
    It 'keeps at most 10 items' {
        foreach ($i in 1..11) { (Add-Release "1.0.$i" 'beta' @('-ReleaseJson', $json)).Code | Should Be 0 }
        $v = @(Get-Versions)
        $v.Count | Should Be 10
        $v[0] | Should Be '1.0.11'
        $v[9] | Should Be '1.0.2'
    }
    It 'writes the release.json fields' {
        (Add-Release '1.2.3' 'stable' @('-ReleaseJson', $json, '-PubDate', '2026-12-30T23:00:00Z')).Code | Should Be 0
        $j = Get-Content -LiteralPath $json -Raw | ConvertFrom-Json
        $j.version | Should Be '1.2.3'
        $j.chromium_version | Should Be '159.0.8154.112'
        $j.released_at | Should Be '2026-12-30'
        $j.channel | Should Be 'stable'
    }
    It 'writes to windows/release.json by default' {
        (Add-Release '1.0.0').Code | Should Be 0
        Test-Path (Join-Path $t 'windows\release.json') | Should Be $true
    }
    It 'rejects a bad channel with exit 1 and writes nothing' {
        $r = Add-Release '1.0.0' 'nightly' @('-ReleaseJson', $json)
        $r.Code | Should Be 1
        $r.Text | Should Match "Bad -Channel 'nightly'"
        Test-Path $out | Should Be $false
        Test-Path $json | Should Be $false
    }
}
