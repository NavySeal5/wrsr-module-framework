#requires -Version 7.2
[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
Push-Location (Split-Path $PSScriptRoot -Parent)
try {
    $report = Get-Content build/Release/verified.json -Raw | ConvertFrom-Json
    $rev = git rev-parse HEAD
    if ($LASTEXITCODE -or !$rev) { throw 'Cannot read HEAD.' }
    $changes = git status --porcelain
    if ($LASTEXITCODE -or $changes -or $report.source.dirty -or !($report.source.revision -match '^[a-f0-9]{40}$') -or
        $report.preset -ne 'Release' -or !$report.integration) { throw 'Run full verification on a clean revision.' }
    if ($report.source.revision -ne $rev) { throw 'Verify the exact source revision first.' }
    foreach ($path in 'third_party/imgui/imgui.cpp','third_party/tesmio/tesmio_api.h','third_party/vanilla-ui-extender/vanilla_ui_extender_api.h') {
        git ls-files --error-unmatch -- $path | Out-Null
        if ($LASTEXITCODE) { throw 'Use the self-contained candidate checkout.' }
    }
    $version = (Get-Content vcpkg.json -Raw | ConvertFrom-Json).'version-semver'
    $tag = "v$version"
    $source = git rev-parse --verify "refs/tags/$tag^{commit}"
    if ($LASTEXITCODE -or $source -ne $rev) { throw "Tag $tag must identify the verified revision." }
    $url = "https://github.com/NavySeal5/wrsr-module-framework/tree/$tag"
    foreach ($doc in 'INSTALL.txt','docs/WORKSHOP-DESCRIPTION.txt') {
        if (!(Get-Content -Raw $doc).Contains($url)) { throw "Check the source link in $doc." }
    }
    $dll = (Resolve-Path build/Release/ModularFramework.dll).Path
    if ($report.dllSha256 -ne (Get-FileHash -LiteralPath $dll).Hash) {
        throw 'The DLL differs from the verified build. Run full verification again.'
    }
    if (![Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($dll)).Contains("$version`0")) {
        throw 'Unexpected DLL version.'
    }
    $out = "build/dist/ModuleFramework-$version-$($rev.Substring(0,8))"
    if (Test-Path $out) { throw "Output exists at $out. Keep it or move it first." }
    New-Item -ItemType Directory -Path $out -Force | Out-Null
    $icons = 'media_soviet/gui/mbf/connections'
    $files = [ordered]@{
        'plugins/ModularFramework.dll' = $dll
        'plugins/ModularFramework.ini' = 'config/ModularFramework.ini'
        'Dear-ImGui-LICENSE.txt' = 'build/Release/Dear-ImGui-LICENSE.txt'
        'miniz-LICENSE.txt' = 'build/Release/miniz-LICENSE.txt'
        'INSTALL.txt' = 'INSTALL.txt'
        'LICENSE' = 'LICENSE'
        'README.txt' = 'docs/player-guide.txt'
        'previewimage.png' = 'artwork/thumbnail/previewimage.png'
    }
    foreach ($group in 'connections','transformers') {
        foreach ($png in Get-ChildItem "artwork/$group/$icons/*.png") {
            $files.Add("$icons/$($png.Name)", $png.FullName)
        }
    }
    if ($files.Count -ne 24) { throw 'Expected 16 icons.' }
    foreach ($name in $files.Keys) {
        $dest = "$out/content/$name"
        New-Item -ItemType Directory -Force (Split-Path $dest) | Out-Null
        Copy-Item -LiteralPath $files[$name] -Destination $dest
        if ((Get-FileHash $dest).Hash -ne (Get-FileHash $files[$name]).Hash) { throw $name }
    }
    Compress-Archive -Path "$out/content/*" -DestinationPath "$out/ModuleFramework-$version.zip"
    Expand-Archive -LiteralPath "$out/ModuleFramework-$version.zip" -DestinationPath "$out/check"
    if (@(Get-ChildItem "$out/check" -Recurse -File).Count -ne $files.Count) { throw 'Unexpected archive contents.' }
    foreach ($name in $files.Keys) {
        $hash = (Get-FileHash "$out/check/$name").Hash
        if ($hash -ne (Get-FileHash $files[$name]).Hash) { throw $name }
        "$hash  $name" | Add-Content "$out/SHA256SUMS.txt" -Encoding ascii
    }
    Copy-Item build/Release/verified.json $out
    "Package $rev" | Set-Content "$out/revisions.txt"
    "Source $url" | Add-Content "$out/revisions.txt"
    "Build $($report.source.revision)" | Add-Content "$out/revisions.txt"
    Get-FileHash "$out/ModuleFramework-$version.zip" | Format-List
} finally {
    Pop-Location
}
