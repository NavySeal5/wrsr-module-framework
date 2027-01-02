#requires -Version 7.2
# Stage a verified local build. This command does not publish an item.
[CmdletBinding()]
param(
    [string]$Game = 'D:\SteamLibrary\steamapps\common\SovietRepublic',
    [ValidatePattern('^[1-9][0-9]{0,18}$')][string]$WorkshopId = '3867948073'
)
$ErrorActionPreference = 'Stop'
$wip = Get-Item -LiteralPath (Join-Path $Game 'media_soviet/workshop_wip')
$item = Join-Path $wip.FullName $WorkshopId
if (Get-Process SOVIET64 -ErrorAction SilentlyContinue) { throw 'Close the game first.' }
if ($wip.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "Unexpected link at $wip" }
$config = Join-Path $item 'workshopconfig.ini'
$current = $null
$owner = '0'
if (Test-Path -LiteralPath $item) {
    if (((Get-Item -LiteralPath $item).Attributes -band [IO.FileAttributes]::ReparsePoint) -or
        (Get-ChildItem -LiteralPath $item -Recurse -Force -Attributes ReparsePoint)) {
        throw "Unexpected link in $item"
    }
    $current = Get-Content -LiteralPath $config -Raw
    if ($current -notmatch "(?m)^\`$ITEM_ID $WorkshopId\r?$" -or
        $current -notmatch '(?m)^\$ITEM_NAME "Module Framework"\r?$' -or
        $current -notmatch '(?m)^\$ITEM_TYPE WORKSHOP_ITEMTYPE_SCRIPT\r?$') {
        throw "Check the existing Workshop item at $item."
    }
    $owners = [regex]::Matches($current, '(?m)^\$OWNER_ID (0|[1-9][0-9]{16})(?=\r?$)')
    if ($owners.Count -ne 1) { throw "Check the owner in $config." }
    $owner = $owners[0].Groups[1].Value
}
# Keep an assigned owner even when another Steam account is active.
if ($owner -eq '0' -and (Test-Path -LiteralPath (Join-Path $Game 'SOVIET64.exe') -PathType Leaf)) {
    $account = Get-ItemPropertyValue -LiteralPath 'HKCU:\Software\Valve\Steam\ActiveProcess' -Name ActiveUser -ErrorAction SilentlyContinue
    if ($account) {
        $owner = (76561197960265728L + ([long]$account -band 0xffffffffL)).ToString()
    } else {
        Write-Warning 'Steam owner unavailable. Start Steam and stage again to set the owner.'
    }
}
Push-Location $PSScriptRoot
try {
    $report = Get-Content build/Release/verified.json -Raw | ConvertFrom-Json
    $dll = 'build/Release/ModularFramework.dll'
    if ($report.preset -ne 'Release' -or !$report.integration -or
        $report.dllSha256 -ne (Get-FileHash -LiteralPath $dll).Hash) {
        throw 'Run ./scripts/verify.ps1 -Preset Release -Full first.'
    }
    $files = & ./scripts/package-files.ps1 -Dll $dll
    $description = (Get-Content docs/WORKSHOP-DESCRIPTION.txt -Raw).TrimEnd()
    foreach ($source in $files.Values) {
        if (!(Test-Path -LiteralPath $source -PathType Leaf)) { throw "Missing $source" }
    }
    if (!(Test-Path -LiteralPath $config)) {
        New-Item -ItemType Directory -Path $item | Out-Null
        @"
`$ITEM_ID $WorkshopId
`$OWNER_ID $owner
`$ITEM_TYPE WORKSHOP_ITEMTYPE_SCRIPT
`$VISIBILITY 2
`$ITEM_NAME "Module Framework"
`$ITEM_DESC "$description"
`$END
"@ | Set-Content -LiteralPath $config -Encoding utf8NoBOM
    } elseif ($owner -ne '0' -and $owners[0].Groups[1].Value -eq '0') {
        $updated = $current.Remove($owners[0].Groups[1].Index, 1).Insert($owners[0].Groups[1].Index, $owner)
        $temp = Join-Path $item ([IO.Path]::GetRandomFileName())
        try {
            [IO.File]::WriteAllText($temp, $updated)
            if (![IO.File]::ReadAllText($temp).Equals($updated)) { throw 'Cannot verify the owner change.' }
            [IO.File]::Move($temp, $config, $true)
        } finally {
            if (Test-Path -LiteralPath $temp) { Remove-Item -LiteralPath $temp }
        }
    }
    foreach ($name in $files.Keys) {
        $dest = Join-Path $item $name
        if ($name -in 'plugins/ModularFramework.ini','previewimage.png' -and
            (Test-Path -LiteralPath $dest -PathType Leaf)) { continue }
        New-Item -ItemType Directory -Force (Split-Path $dest) | Out-Null
        if ((Test-Path -LiteralPath $dest -PathType Leaf) -and
            (Get-FileHash $dest).Hash -eq (Get-FileHash $files[$name]).Hash) { continue }
        Copy-Item -LiteralPath $files[$name] -Destination $dest -Force
        if ((Get-FileHash $dest).Hash -ne (Get-FileHash $files[$name]).Hash) { throw $name }
    }
    "Staged Module Framework in $item"
} finally {
    Pop-Location
}
