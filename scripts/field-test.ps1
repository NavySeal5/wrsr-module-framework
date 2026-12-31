#requires -Version 7.2
[CmdletBinding()]
param(
    [ValidateSet('Check','Install','Restore')][string]$Action = 'Check',
    [string]$Game = 'D:\SteamLibrary\steamapps\common\SovietRepublic'
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot/..").Path
$loader = "$Game/tesmioloader"
$ini = "$loader/plugins/ModularFramework.ini"
$state = "$loader/mbf-field-test"
$wip = "$Game/media_soviet/workshop_wip"
$items = [ordered]@{
    '9100000051' = 'site-check'
    '9100000052' = 'factory-check'
    '9100000053' = 'field-check'
    '9100000054' = 'field-extra'
}
function Assert-GameClosed {
    if (Get-Process SOVIET64 -ErrorAction SilentlyContinue) { throw 'Close the game first.' }
}
function Restore-FieldTest {
    if (!(Test-Path "$state/original.ini")) { throw 'No saved test settings.' }
    $current = (Get-FileHash $ini).Hash
    if ($current -notin @((Get-FileHash "$state/test.ini").Hash,(Get-FileHash "$state/original.ini").Hash)) {
        throw "The settings changed. Compare $ini with $state/test.ini before restoration."
    }
    foreach ($id in $items.Keys) {
        if (Test-Path "$state/$id") { continue }
        if (!(Test-Path "$wip/$id/mbf-test-owner.txt") -or
            (Get-Content "$wip/$id/mbf-test-owner.txt" -Raw).Trim() -ne (Get-Content "$state/token" -Raw).Trim()) {
            throw "Cannot identify test item $id."
        }
    }
    foreach ($id in $items.Keys) {
        if (!(Test-Path "$state/$id")) { Move-Item -LiteralPath "$wip/$id" -Destination $state }
    }
    Copy-Item -LiteralPath "$state/original.ini" -Destination $ini -Force
    if ((Get-FileHash $ini).Hash -ne (Get-FileHash "$state/original.ini").Hash) { throw 'Settings mismatch.' }
    Rename-Item -LiteralPath $state -NewName ("mbf-field-archive-" + [guid]::NewGuid())
    Write-Output 'Restored the original INI. Moved all test items out of workshop_wip.'
}
if ($Action -eq 'Restore') {
    Assert-GameClosed
    Restore-FieldTest
    return
}
$manifests = @($items.Values | ForEach-Object { "$root/examples/$_/mbf/manifest.jsonc" })
$report = & "$root/build/Release/mbf_validate.exe" --scan $Game @manifests 2>&1
$errors = @($report | Select-String '^(Warning|Error):')
$modules = @($report | Where-Object { $_ -match '^Module ' } | Sort-Object -Unique)
$report | Select-String '^Design |^Matched |^Warning:|^Error:' | ForEach-Object Line
# Extra designs depend on the installed game content. Check each reference design by ID.
$designs = @($report -match '^Design ' -replace '^Design ', '')
$required = @('distillery','coal_mine','iron_mine','warehouse_open','busstop','school','prison',
    'residental_brick_1','powerplant_coal','water_treatment_small','sewage_treatment_small',
    'clothing_factory','coal_processing','road_cargostation','containerstorage_big',
    'cableway_gravel_loading_big','cableway_gravel_unloading_big')
$missing = @($required | Where-Object { $_ -cnotin $designs })
if ($LASTEXITCODE -or $errors.Count -or $modules.Count -ne 31 -or $missing.Count -or
    !($report -match '^Category fieldcheck:parts slots 2 permits fieldextra')) {
    throw "Check the package scan. Expected 31 modules and the coal mine extension. Missing designs $missing"
}
# The construction menu can offer only bundled or DLC schools.
$media = Join-Path $Game 'media_soviet'
$schools = @('school')
foreach ($pack in Get-ChildItem -LiteralPath $media -Directory | Where-Object Name -Match '^(cwc|dlc[0-9]+)$') {
    $schoolFiles = Get-ChildItem -Path "$($pack.FullName)/buildings/*/building.ini" -File -ErrorAction SilentlyContinue
    foreach ($file in $schoolFiles) {
        if (Select-String -LiteralPath $file.FullName -Pattern '^\s*\$TYPE_SCHOOL\s*$' -Quiet) {
            $schools += $pack.Name.ToUpperInvariant() + '_' + $file.Directory.Name
        }
    }
}
function Assert-DesignEntries($design, $requiredEntries) {
    $index = [array]::IndexOf($report, "Design $design")
    if ($index -lt 0) { throw "Missing design $design" }
    $entries = @()
    for ($i = $index + 1; $i -lt $report.Count -and $report[$i] -notmatch '^Design '; $i++) {
        $entries += $report[$i]
    }
    foreach ($line in $requiredEntries) {
        if ($line -notin $entries) { throw "$design is missing $line" }
    }
}
foreach ($school in $schools) {
    Assert-DesignEntries $school @('Category sitecheck:parts slots 2','Category fieldcheck:parts slots 1',
        'Module sitecheck:worker_slots','Module sitecheck:educated_worker_slots','Module sitecheck:service_slots')
}
foreach ($plant in 'water_treatment_small','sewage_treatment_small') {
    Assert-DesignEntries $plant @('Category fieldcheck:parts slots 1','Module fieldcheck:crew','Module fieldcheck:filters')
}
Write-Output 'Verified crew and filter modules at both treatment plants.'
Write-Output "Verified two staff slots and one field slot at $($schools.Count) schools."
Write-Output 'Verified 31 modules.'
if ($Action -eq 'Check') { return }
Assert-GameClosed
if (Test-Path $state) { throw "Existing test state at $state. Use Restore first." }
if (!(Test-Path $wip -PathType Container)) { throw "Missing $wip." }
foreach ($id in $items.Keys) {
    if (Test-Path "$wip/$id") { throw "Item $id already exists." }
}
$settings = [IO.File]::ReadAllText($ini)
$section = [regex]::Match($settings,'(?ims)^\[ModularFramework\][^\r\n]*\r?\n.*?(?=^\[|\z)')
if (!$section.Success) { throw 'Missing framework section.' }
# Change only the installation mode. Keep package exclusions and recipe overrides.
$block = $section.Value -replace '(?im)^[ \t]*ModuleConstruction[ \t]*=[^\r\n]*\r?\n?', ''
$block = $block.TrimEnd() + "`r`nModuleConstruction=0`r`n"
$new = $settings.Remove($section.Index,$section.Length).Insert($section.Index,$block + "`r`n")
New-Item -ItemType Directory -Path $state | Out-Null
$token = [guid]::NewGuid().ToString()
Set-Content "$state/token" $token
[IO.File]::WriteAllText("$state/test.ini",$new)
Copy-Item -LiteralPath $ini -Destination "$state/original.ini"
foreach ($id in $items.Keys) {
    $name = $items[$id]
    $dir = "$state/$id"
    New-Item -ItemType Directory -Path $dir | Out-Null
    Copy-Item -LiteralPath "$root/examples/$name/mbf" -Destination $dir -Recurse
    Set-Content "$dir/mbf-test-owner.txt" $token
    @"
`$ITEM_ID $id
`$OWNER_ID 0
`$ITEM_TYPE WORKSHOP_ITEMTYPE_BUILDING
`$VISIBILITY 2
`$ITEM_NAME "Module Framework - $name"
`$ITEM_DESC "Private module tests."
`$END
"@ | Set-Content "$dir/workshopconfig.ini" -Encoding ascii
}
Assert-GameClosed
try {
    foreach ($id in $items.Keys) { Move-Item -LiteralPath "$state/$id" -Destination $wip }
    Copy-Item -LiteralPath "$state/test.ini" -Destination $ini -Force
    if ((Get-FileHash $ini).Hash -ne (Get-FileHash "$state/test.ini").Hash) { throw 'Settings mismatch.' }
} catch {
    Restore-FieldTest
    throw
}
Write-Output "Installed four test items. Original settings at $state/original.ini."
