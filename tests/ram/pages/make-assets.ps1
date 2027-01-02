<#
.SYNOPSIS
  Writes the images of the RAM test page set (tests/ram/pages/article.html) into a folder.
.DESCRIPTION
  About 2 MB of uncompressed 24-bit BMP pictures, made from a seed so every run (and every PC)
  gets the same bytes. The pictures are made at test time so no binaries sit in git.
  Only writes inside -OutDir; reads nothing.
.EXAMPLE
  powershell -NoProfile -File tests/ram/pages/make-assets.ps1 -OutDir $env:TEMP\xenon-ram-assets -Seed 7
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [string]$OutDir,
    [int]$Seed = 7,
    [ValidateRange(1, 32)]
    [int]$Count = 10
)
$ErrorActionPreference = 'Stop'

if (-not ('EgHarness.Assets' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.IO;
namespace EgHarness {
public static class Assets {
    // 256 x 256, 24-bit, bottom-up BMP: 54-byte header + 196,608 bytes of pixels.
    public static byte[] Picture(int seed, int index) {
        const int w = 256, h = 256, pixels = w * h * 3;
        byte[] b = new byte[54 + pixels];
        WriteInt(b, 0, 0x4D42, 2);
        WriteInt(b, 2, b.Length, 4);
        WriteInt(b, 10, 54, 4);
        WriteInt(b, 14, 40, 4);
        WriteInt(b, 18, w, 4);
        WriteInt(b, 22, h, 4);
        WriteInt(b, 26, 1, 2);
        WriteInt(b, 28, 24, 2);
        WriteInt(b, 34, pixels, 4);
        // Linear congruential generator: same seed, same bytes.
        uint state = unchecked((uint)(seed * 7919 + index * 104729 + 1));
        int o = 54;
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                state = unchecked(state * 1664525u + 1013904223u);
                int noise = (int)(state >> 27);
                b[o++] = (byte)((x + index * 37 + noise) & 0xFF);
                b[o++] = (byte)((y + index * 53 + noise) & 0xFF);
                b[o++] = (byte)(((x ^ y) + index * 71) & 0xFF);
            }
        }
        return b;
    }
    static void WriteInt(byte[] b, int at, int value, int size) {
        for (int i = 0; i < size; i++) { b[at + i] = (byte)((value >> (8 * i)) & 0xFF); }
    }
}
}
'@
}

$dir = [IO.Path]::GetFullPath($OutDir)
New-Item -ItemType Directory -Force -Path $dir | Out-Null
for ($i = 1; $i -le $Count; $i++) {
    [IO.File]::WriteAllBytes((Join-Path $dir ('picture-{0:D2}.bmp' -f $i)), [EgHarness.Assets]::Picture($Seed, $i))
}
