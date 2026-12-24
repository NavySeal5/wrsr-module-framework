#requires -Version 7.2
# Make a private package item. It adds JSONC modules to the vanilla brick factory. No DLL is necessary.
[CmdletBinding()]
param([string]$Media = 'D:\SteamLibrary\steamapps\common\SovietRepublic\media_soviet', [switch]$Install)
$ErrorActionPreference = 'Stop'
if ($Install -and (Get-Process SOVIET64 -ErrorAction SilentlyContinue)) { throw 'Close the game first.' }
$id = '9100000036'
$root = if ($Install) { Join-Path $Media 'workshop_wip' } else { Join-Path $PSScriptRoot '../build/package-test' }
$path = Join-Path $root $id
if ($Install -and (Test-Path -LiteralPath $path)) { throw "Item $id already exists. Keep the existing files." }
$stock = Join-Path $Media 'buildings_types/brick_factory.ini'
if (!(Test-Path -LiteralPath $stock -PathType Leaf)) { throw "Missing $stock" }
if ((Get-Content -Raw -LiteralPath $stock) -notmatch '(?m)^\$TYPE_FACTORY\s*$') { throw 'Check the stock brick factory.' }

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
@'
{
    "version": 1,
    "profiles": [{
        "asset": "brick_factory",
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
    }]
}
'@ | Set-Content -LiteralPath "$folder/buildings.jsonc" -Encoding ascii
@"
`$ITEM_ID $id
`$OWNER_ID 0
`$ITEM_TYPE WORKSHOP_ITEMTYPE_BUILDING
`$VISIBILITY 2
`$ITEM_NAME "MBF - Package test"
`$ITEM_DESC "Private test of modules from a JSONC package."
`$END
"@ | Set-Content -LiteralPath "$path/workshopconfig.ini" -Encoding ascii
Get-ChildItem -LiteralPath $path -File -Recurse | Get-FileHash | Select-Object Hash,Path
