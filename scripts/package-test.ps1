#requires -Version 7.2
# Make a private package item. It adds JSONC modules to three brick factories. No DLL is necessary.
# -Force replaces the files of an installed test item.
[CmdletBinding()]
param([string]$Media = 'D:\SteamLibrary\steamapps\common\SovietRepublic\media_soviet', [switch]$Install, [switch]$Force)
$ErrorActionPreference = 'Stop'
if ($Install -and (Get-Process SOVIET64 -ErrorAction SilentlyContinue)) { throw 'Close the game first.' }
$id = '9100000036'
$root = if ($Install) { Join-Path $Media 'workshop_wip' } else { Join-Path $PSScriptRoot '../build/package-test' }
$path = Join-Path $root $id
if ($Install -and (Test-Path -LiteralPath $path)) {
    if (!$Force) { throw "Item $id already exists. Use -Force to replace the test files." }
    $old = Join-Path $path 'mbf/manifest.jsonc'
    if (!(Test-Path -LiteralPath $old) -or (Get-Content -Raw -LiteralPath $old) -notmatch '"id": "mbfpkg"') {
        throw "Item $id is not the test package. Keep the existing files."
    }
}
# Asset name in the game and its definition file.
$assets = [ordered]@{
    'brick_factory' = 'buildings_types/brick_factory.ini'
    'brick_factory_v2' = 'buildings_types/brick_factory_v2.ini'
    'DLC3_brick_factory_small' = 'dlc3/buildings/brick_factory_small/building.ini'
}
foreach ($asset in @($assets.Keys)) {
    $stock = Join-Path $Media $assets[$asset]
    if (!(Test-Path -LiteralPath $stock -PathType Leaf)) {
        # A player can have the game without the DLC.
        if ($asset -like 'DLC3_*') { Write-Warning "Skip $asset. The DLC is missing."; $assets.Remove($asset); continue }
        throw "Missing $stock"
    }
    if ((Get-Content -Raw -LiteralPath $stock) -notmatch '(?m)^\$TYPE_FACTORY\s*$') { throw "Check the type of $asset." }
}

$folder = Join-Path $path 'mbf'
New-Item -ItemType Directory -Force -Path $folder | Out-Null
@'
{
    "format": 1,
    "id": "mbfpkg",
    "version": "1.0.0",
    "definitions": ["equipment.jsonc"],
    "buildings": ["buildings.jsonc"]
}
'@ | Set-Content -LiteralPath "$folder/manifest.jsonc" -Encoding ascii
@'
{
    "version": 1,
    "equipment": [
        {"id": "mbfpkg:boost", "category": "mbfpkg:line", "name": "Package line boost", "slots": 1, "limit": 1,
         "effects": [{"id": "mbfpkg:boost_rate", "property": "mbf:production_rate", "group": "mbf:additive",
                      "value": 0.2, "electricity": "scale"}]},
        {"id": "mbfpkg:control", "category": "mbfpkg:line", "name": "Package line control", "slots": 1, "limit": 1,
         "effects": [{"id": "mbfpkg:control_rate", "property": "mbf:production_rate", "group": "mbf:additive",
                      "value": 0.05, "electricity": "keep"}],
         "installation": [{"equipment": "mbfpkg:boost", "min": 1, "message": "Install the line boost first"}]},
        {"id": "mbfpkg:manual", "category": "mbfpkg:line", "name": "Package manual post", "slots": 1, "limit": 1,
         "excludes": ["mbfpkg:control"],
         "effects": [{"id": "mbfpkg:manual_rate", "property": "mbf:production_rate", "group": "mbf:additive",
                      "value": 0.1, "electricity": "keep"}]}
    ]
}
'@ | Set-Content -LiteralPath "$folder/equipment.jsonc" -Encoding ascii
# No "type". The framework takes the native type at the first use.
$template = @'
{
        "asset": "@ASSET@",
        "groups": [{"category": "mbfpkg:line", "label": "Package line", "capacity": 4}],
        "modules": [
            {"equipment": "mbfpkg:boost", "details": "Output +20%. Electricity use goes up.",
             "effects": ["Output +20%", "Electricity +20%"],
             "bill": {"workdays": 4, "materials": {"steel": 1.5, "mcomponents": 0.2}}},
            {"equipment": "mbfpkg:control", "details": "Output +5%. Requires the line boost.",
             "effects": ["Output +5%", "Electricity unchanged"]},
            {"equipment": "mbfpkg:manual", "details": "Output +10%. Not with the line control.",
             "effects": ["Output +10%", "Electricity unchanged"]}
        ]
    }
'@
$profiles = @($assets.Keys | ForEach-Object { $template.Replace('@ASSET@', $_) }) -join ', '
@"
{
    "version": 1,
    "profiles": [$profiles]
}
"@ | Set-Content -LiteralPath "$folder/buildings.jsonc" -Encoding ascii
@"
`$ITEM_ID $id
`$OWNER_ID 0
`$ITEM_TYPE WORKSHOP_ITEMTYPE_BUILDING
`$VISIBILITY 2
`$ITEM_NAME "Module Framework - Package test"
`$ITEM_DESC "Private test of modules from a JSONC package."
`$END
"@ | Set-Content -LiteralPath "$path/workshopconfig.ini" -Encoding ascii
Get-ChildItem -LiteralPath $path -File -Recurse | Get-FileHash | Select-Object Hash,Path
