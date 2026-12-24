# Read the reviewed executable on disk. Do not start the game.
param([string]$Image = 'D:/SteamLibrary/steamapps/common/SovietRepublic/SOVIET64.exe')
$ErrorActionPreference = 'Stop'
$expected = '3EB4649C01C6A4E01F86ACE3BD8135D6359EC3774CF93E17AB69C0F1B65E6D28'
$bytes = [IO.File]::ReadAllBytes((Resolve-Path -LiteralPath $Image).Path)
$hash = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($bytes))
if ($hash -ne $expected) { throw "Unverified game image $hash" }
Write-Output "Image $hash"
$pe = [BitConverter]::ToInt32($bytes,60)
$section = $pe + 24 + [BitConverter]::ToUInt16($bytes,($pe + 20))
if ([Text.Encoding]::ASCII.GetString($bytes,$section,5) -ne '.text') { throw 'Unexpected first section' }
$rva = [BitConverter]::ToInt32($bytes,($section + 12))
$raw = [BitConverter]::ToInt32($bytes,($section + 20))
$size = [BitConverter]::ToInt32($bytes,($section + 16))
# Byte matches are candidates. They do not prove instruction boundaries or runtime use.
$i = $raw
while (($i = [array]::IndexOf[byte]($bytes,0xe8,$i)) -ge 0 -and $i -lt ($raw + $size - 4)) {
    $site = $i + $rva - $raw
    $target = $site + 5 + [BitConverter]::ToInt32($bytes,($i + 1))
    if ($target -in 0x18e6b0,0x1ec7b0) { 'Candidate RVA {0:X} -> {1:X}' -f $site,$target }
    $i++
}
