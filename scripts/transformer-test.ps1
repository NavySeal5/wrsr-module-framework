#requires -Version 7.2
[CmdletBinding()]
param([string]$Media = 'D:\SteamLibrary\steamapps\common\SovietRepublic\media_soviet',
      [switch]$Install, [switch]$Variants, [switch]$Yard, [switch]$Connections, [switch]$DefinitionsOnly)
$ErrorActionPreference = 'Stop'
if (@($Variants, $Yard, $Connections).Where({ $_ }).Count -gt 1) { throw 'Select one test item.' }
if ($Install -and (Get-Process SOVIET64 -ErrorAction SilentlyContinue)) { throw 'Close the game first.' }
$id = if ($Connections) { '9100000034' } elseif ($Yard) { '9100000033' } elseif ($Variants) { '9100000032' } else { '9100000031' }
$root = if ($Install) { Join-Path $Media 'workshop_wip' } else { Join-Path $PSScriptRoot '../build/transformer-test' }
$path = Join-Path $root $id
$stock = Join-Path $Media 'buildings_types/eletric_transformator'
$source = Get-Content -Raw -LiteralPath "$stock.ini"
if (($source -split '\$CONNECTION_ELETRIC_LOW_OUTPUT').Count -ne 7 -or
    ($source -split '\$CONNECTION_ELETRIC_HIGH_INPUT').Count -ne 2) { throw 'Check the stock transformer.' }
$body = ($source -split '\$CONNECTION_ELETRIC_LOW_OUTPUT')[0].TrimEnd() -replace '^\$NAME 6301', '$NAME_STR "@TITLE@"'
if ($body -notmatch '@TITLE@' -or ($body -split '\$CONNECTION_ROAD').Count -ne 3 -or
    $body -match 'CONNECTION_ELETRIC') { throw 'Unexpected base connections.' }
foreach ($file in @("$stock.bbox","$stock.fire","$Media/editor/tool_eletric_transformator.png",
                    "$Media/buildings/transformator.nmf","$Media/buildings/transformator.mtl")) {
    if (!(Test-Path -LiteralPath $file -PathType Leaf)) { throw "Missing $file" }
}
if ($Install -and !$DefinitionsOnly -and (Test-Path -LiteralPath $path)) { throw "Item $id already exists. Keep the existing files." }
function New-TransformerCopy([string]$Folder, [string]$Title) {
$asset = Join-Path $path $Folder
$definition = Join-Path $PSScriptRoot "../examples/buildings/$Folder/mbf.building.jsonc"
$target = Join-Path $asset 'mbf.building.jsonc'
$ini = $body.Replace('@TITLE@',$Title) + "`r`nend"
if ($DefinitionsOnly) {
    # Accept earlier copies only if the display name is the only difference.
    $existing = (Get-Content -Raw -LiteralPath "$asset/building.ini").TrimEnd()
    $legacy = $ini.Replace('$NAME_STR "Module Framework - ', '$NAME_STR "MBF - ')
    if ($existing -cne $ini -and $existing -cne $legacy) { throw "Unexpected building in $asset" }
    if (Test-Path -LiteralPath $target) {
        if ((Get-FileHash $target).Hash -ne (Get-FileHash $definition).Hash) { throw "Keep existing $target" }
        return
    }
    [IO.File]::Copy($definition, $target, $false)
    return
}
New-Item -ItemType Directory -Force -Path $asset | Out-Null
Copy-Item -LiteralPath $definition -Destination $target
Set-Content -LiteralPath "$asset/building.ini" -Encoding ascii -Value $ini
Copy-Item -LiteralPath "$stock.bbox" -Destination "$asset/building.bbox"
Copy-Item -LiteralPath "$stock.fire" -Destination "$asset/building.fire"
Copy-Item -LiteralPath "$Media/editor/tool_eletric_transformator.png" -Destination "$asset/imagegui.png"
@'
$TYPE_WORKSHOP
 MODEL ../../../buildings/transformator.nmf
 MATERIAL ../../../buildings/transformator.mtl
 LIFE 4000
 EXPLOSION_GROUP 2
 END
'@ | Set-Content -LiteralPath "$asset/renderconfig.ini" -Encoding ascii
}
if ($Connections) {
    New-TransformerCopy 'mbf_connections' 'Module Framework - Connections test'
    if ($DefinitionsOnly) { return }
@'
$ITEM_ID 9100000034
$OWNER_ID 0
$ITEM_TYPE WORKSHOP_ITEMTYPE_BUILDING
$VISIBILITY 2
$OBJECT_BUILDING mbf_connections
$ITEM_NAME "Module Framework - Connections test"
$ITEM_DESC "Private test of nonpower module connections."
$END
'@ | Set-Content -LiteralPath "$path/workshopconfig.ini" -Encoding ascii
} elseif ($Yard) {
    New-TransformerCopy 'mbf_yard' 'Module Framework - Transformer yard'
    if ($DefinitionsOnly) { return }
@'
$ITEM_ID 9100000033
$OWNER_ID 0
$ITEM_TYPE WORKSHOP_ITEMTYPE_BUILDING
$VISIBILITY 2
$OBJECT_BUILDING mbf_yard
$ITEM_NAME "Module Framework - Transformer yard"
$ITEM_DESC "Private test of five power connections and four slots."
$END
'@ | Set-Content -LiteralPath "$path/workshopconfig.ini" -Encoding ascii
} elseif ($Variants) {
    New-TransformerCopy 'mbf_shared' 'Module Framework - Transformer shared'
    New-TransformerCopy 'mbf_fixed' 'Module Framework - Transformer fixed'
    if ($DefinitionsOnly) { return }
@'
$ITEM_ID 9100000032
$OWNER_ID 0
$ITEM_TYPE WORKSHOP_ITEMTYPE_BUILDING
$VISIBILITY 2
$OBJECT_BUILDING mbf_shared
$OBJECT_BUILDING mbf_fixed
$ITEM_NAME "Module Framework - Transformer spots"
$ITEM_DESC "Private test of dedicated and shared power connections."
$END
'@ | Set-Content -LiteralPath "$path/workshopconfig.ini" -Encoding ascii
} else {
New-TransformerCopy 'mbf_transformer' 'Module Framework - Transformer test'
if ($DefinitionsOnly) { return }
@'
$ITEM_ID 9100000031
$OWNER_ID 0
$ITEM_TYPE WORKSHOP_ITEMTYPE_BUILDING
$VISIBILITY 2
$OBJECT_BUILDING mbf_transformer
$ITEM_NAME "Module Framework - Transformer test"
$ITEM_DESC "Private test of MV and HV modules."
$END
'@ | Set-Content -LiteralPath "$path/workshopconfig.ini" -Encoding ascii
}
Get-ChildItem -LiteralPath $path -File -Recurse | Get-FileHash | Select-Object Hash,Path
