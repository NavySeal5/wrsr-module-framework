#requires -Version 7.2
# Make private storage buildings for the connection flow test. All tested ports are module ports.
[CmdletBinding()]
param([string]$Media = 'D:\SteamLibrary\steamapps\common\SovietRepublic\media_soviet', [switch]$Install)
$ErrorActionPreference = 'Stop'
if ($Install -and (Get-Process SOVIET64 -ErrorAction SilentlyContinue)) { throw 'Close the game first.' }
$id = '9100000035'
$root = if ($Install) { Join-Path $Media 'workshop_wip' } else { Join-Path $PSScriptRoot '../build/storage-test' }
$path = Join-Path $root $id
if ($Install -and (Test-Path -LiteralPath $path)) { throw "Item $id already exists. Keep the existing files." }
$catalog = Get-Content -Raw -LiteralPath "$Media/buildings/buildingtypes.ini"

function Get-Building([string]$Stock, [string]$Title, [string]$Token, [int]$Ports, [string]$OldStorage, [string[]]$Storage) {
    $text = (Get-Content -Raw -LiteralPath "$Media/buildings_types/$Stock.ini") -replace "`r`n", "`n"
    $change = {
        param([string]$Pattern, [string]$Value, [int]$Count)
        $found = [regex]::Matches($text, $Pattern).Count
        if ($found -ne $Count) { throw "Expected $Count of '$Pattern' in $Stock. Found $found." }
        [regex]::Replace($text, $Pattern, $Value.Replace('$', '$$'))
    }
    $text = & $change '(?m)^\$NAME \d+' "`$NAME_STR `"$Title`"" 1
    # Remove the token and its two point lines.
    $text = & $change "(?m)^\`$CONNECTION_$($Token)_(INPUT|OUTPUT)[ \t]*\n[^\n]+\n[^\n]+\n" '' $Ports
    $text = & $change "(?m)^\`$STORAGE $OldStorage[ \t]*$" ($Storage.ForEach({ "`$STORAGE $_" }) -join "`n") 1
    # The mesh paths are not valid from a Workshop folder.
    $text = [regex]::Replace($text, '(?m)^\$UNDERGROUND_MESH [^\n]+\n[^\n]+\n', '')
    if ($text -match "CONNECTION_$Token" -or $text -match 'UNDERGROUND_MESH') { throw "Unexpected text in $Stock." }
    $text
}
function New-StorageCopy([string]$Folder, [string]$Stock, [string]$Ini) {
    $block = [regex]::Match($catalog, "(?ms)^\`$TYPE $Stock\s*?\r?\n(.*?)(?=^\s*END\b|^\`$TYPE )").Groups[1].Value
    $model = [regex]::Match($block, '(?m)^\s*MODEL (\S+)').Groups[1].Value
    $material = [regex]::Match($block, '(?m)^\s*MATERIAL (\S+)').Groups[1].Value
    $sources = "$Media/$model", "$Media/$material", "$Media/buildings_types/$Stock.bbox",
               "$Media/buildings_types/$Stock.fire", "$Media/editor/tool_$Stock.png"
    foreach ($file in $sources) { if (!(Test-Path -LiteralPath $file -PathType Leaf)) { throw "Missing $file" } }
    $asset = Join-Path $path $Folder
    New-Item -ItemType Directory -Force -Path $asset | Out-Null
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot "../examples/buildings/$Folder/mbf.building.jsonc") -Destination $asset
    Set-Content -LiteralPath "$asset/building.ini" -Encoding ascii -Value ($Ini -replace "`n", "`r`n")
    Copy-Item -LiteralPath $sources[2] -Destination "$asset/building.bbox"
    Copy-Item -LiteralPath $sources[3] -Destination "$asset/building.fire"
    Copy-Item -LiteralPath $sources[4] -Destination "$asset/imagegui.png"
    Set-Content -LiteralPath "$asset/renderconfig.ini" -Encoding ascii -Value @"
`$TYPE_WORKSHOP
 MODEL ../../../$model
 MATERIAL ../../../$material
 LIFE 4000
 EXPLOSION_GROUP 2
 END
"@
}
# Read and check all sources before the first write.
$storage = Get-Building 'oil_storage' 'Module Framework - Storage test' 'PIPE' 4 'RESOURCE_TRANSPORT_OIL 1500' `
    'RESOURCE_TRANSPORT_OIL 500', 'RESOURCE_TRANSPORT_GRAVEL 500', 'RESOURCE_TRANSPORT_CEMENT 500'
$water = Get-Building 'water_reservoir_small' 'Module Framework - Water test' 'WATERPIPE' 2 'RESOURCE_TRANSPORT_WATER 70.0' `
    'RESOURCE_TRANSPORT_WATER 70.0'
$sewage = Get-Building 'sewage_switch' 'Module Framework - Sewage test' 'SEWAGE' 4 'RESOURCE_TRANSPORT_SEWAGE 1' `
    'RESOURCE_TRANSPORT_SEWAGE 20'
New-StorageCopy 'mbf_storage' 'oil_storage' $storage
New-StorageCopy 'mbf_water' 'water_reservoir_small' $water
New-StorageCopy 'mbf_sewage' 'sewage_switch' $sewage
@"
`$ITEM_ID $id
`$OWNER_ID 0
`$ITEM_TYPE WORKSHOP_ITEMTYPE_BUILDING
`$VISIBILITY 2
`$OBJECT_BUILDING mbf_storage
`$OBJECT_BUILDING mbf_water
`$OBJECT_BUILDING mbf_sewage
`$ITEM_NAME "Module Framework - Storage tests"
`$ITEM_DESC "Private test of resource flow through module connections."
`$END
"@ | Set-Content -LiteralPath "$path/workshopconfig.ini" -Encoding ascii
Get-ChildItem -LiteralPath $path -File -Recurse | Get-FileHash | Select-Object Hash,Path
