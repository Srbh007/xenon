<#
.SYNOPSIS
  Adds one release to a WinSparkle appcast and writes windows/release.json (architecture.md 5.4).
.DESCRIPTION
  Creates -Out if missing, else updates it: items are newest version first, at most 10, and a
  version that is already listed is replaced. The signature is made elsewhere and only copied in.
  Runs on Windows PowerShell 5.1 and pwsh 7. Exit codes: 0 ok, 1 failure.
#>
param(
    [string]$Version,
    [string]$ChromiumVersion,
    [string]$Channel,
    [string]$InstallerUrl,
    [string]$Length,
    [string]$EdSignature,
    [string]$Out,
    [string]$ReleaseJson = '',
    # Why: the feed is rebuilt from GitHub Releases, so an item must keep its release date.
    [string]$PubDate = ''
)

$ErrorActionPreference = 'Stop'
$Sparkle = 'http://www.andymatuschak.org/xml-namespaces/sparkle'
$MaxItems = 10

try {
    # Why: checked by hand because ValidateSet and Mandatory do not reliably give exit code 1 with -File.
    if ($Channel -cne 'stable' -and $Channel -cne 'beta') { throw "Bad -Channel '$Channel' (use stable or beta)" }
    foreach ($v in @{ Version = $Version; ChromiumVersion = $ChromiumVersion }.GetEnumerator()) {
        if ($v.Value -notmatch '^\d+(\.\d+){1,3}$') { throw "Bad -$($v.Key) '$($v.Value)' (use numbers and dots)" }
    }
    # Why: an update fetched over plain http could be swapped on the way.
    if ($InstallerUrl -notmatch '^https://\S+$') { throw '-InstallerUrl must be an https URL' }
    $bytes = [long]0
    if (-not [long]::TryParse($Length, [ref]$bytes) -or $bytes -le 0) { throw "Bad -Length '$Length'" }
    # Why: a broken signature in the feed would make every browser reject the update.
    if ($EdSignature -notmatch '^[A-Za-z0-9+/]+={0,2}$') { throw '-EdSignature must be base64' }
    if (-not $Out) { throw '-Out is required' }
    if (-not $ReleaseJson) { $ReleaseJson = Join-Path (Join-Path (Split-Path -Parent $PSScriptRoot) 'windows') 'release.json' }

    $invariant = [Globalization.CultureInfo]::InvariantCulture
    $when = [DateTimeOffset]::UtcNow
    if ($PubDate) { $when = [DateTimeOffset]::Parse($PubDate, $invariant).ToUniversalTime() }

    # Why: .NET resolves relative paths against the process folder, not the PowerShell location.
    $outPath = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Out)
    $jsonPath = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($ReleaseJson)
    $utf8 = New-Object Text.UTF8Encoding($false)

    $doc = New-Object Xml.XmlDocument
    if (Test-Path -LiteralPath $outPath) {
        $doc.Load($outPath)
    } else {
        $doc.LoadXml("<rss version=`"2.0`" xmlns:sparkle=`"$Sparkle`"><channel><title>Xenon ($Channel)</title><link>https://github.com/Srbh007/xenon</link><description>Xenon $Channel updates</description></channel></rss>")
    }
    $feed = $doc.SelectSingleNode('/rss/channel')
    if ($null -eq $feed) { throw "$Out is not an RSS appcast" }

    $item = $doc.CreateElement('item')
    $title = $doc.CreateElement('title')
    $title.InnerText = "Xenon $Version"
    [void]$item.AppendChild($title)
    $date = $doc.CreateElement('pubDate')
    $date.InnerText = $when.ToString("ddd, dd MMM yyyy HH:mm:ss '+0000'", $invariant)
    [void]$item.AppendChild($date)
    $enclosure = $doc.CreateElement('enclosure')
    $enclosure.SetAttribute('url', $InstallerUrl)
    [void]$enclosure.SetAttribute('version', $Sparkle, $Version)
    $enclosure.SetAttribute('length', "$bytes")
    [void]$enclosure.SetAttribute('edSignature', $Sparkle, $EdSignature)
    $enclosure.SetAttribute('type', 'application/octet-stream')
    [void]$item.AppendChild($enclosure)

    $kept = @()
    foreach ($old in @($feed.SelectNodes('item'))) {
        [void]$feed.RemoveChild($old)
        $listed = $old.SelectSingleNode('enclosure').GetAttribute('version', $Sparkle)
        if ($listed -ne $Version) { $kept += $old }
    }
    # Why: sorted by version number, so adding an older release late does not put it on top.
    @($kept) + @($item) |
        Sort-Object -Descending { [version]$_.SelectSingleNode('enclosure').GetAttribute('version', $Sparkle) } |
        Select-Object -First $MaxItems |
        ForEach-Object { [void]$feed.AppendChild($_) }

    $settings = New-Object Xml.XmlWriterSettings
    $settings.Indent = $true
    $settings.NewLineChars = "`n"
    $settings.Encoding = $utf8
    foreach ($path in $outPath, $jsonPath) {
        New-Item -ItemType Directory -Path (Split-Path -Parent $path) -Force | Out-Null
    }
    $writer = [Xml.XmlWriter]::Create($outPath, $settings)
    try { $doc.Save($writer) } finally { $writer.Close() }

    $release = [ordered]@{
        version          = $Version
        chromium_version = $ChromiumVersion
        released_at      = $when.ToString('yyyy-MM-dd', $invariant)
        channel          = $Channel
    }
    [IO.File]::WriteAllText($jsonPath, (($release | ConvertTo-Json).Replace("`r`n", "`n") + "`n"), $utf8)
    Write-Host "Appcast: $outPath ($Channel, $Version)"
    exit 0
}
catch {
    Write-Host "ERROR: $($_.Exception.Message)"
    exit 1
}
