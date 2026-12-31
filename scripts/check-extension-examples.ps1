#requires -Version 7.2
[CmdletBinding()]
param([ValidateSet('Debug', 'Release')][string]$Preset = 'Debug')

$ErrorActionPreference = 'Stop'
Push-Location (Split-Path $PSScriptRoot -Parent)
try {
    $validator = "./build/$Preset/mbf_validate.exe"
    $files = @((Get-ChildItem examples/extensions/*/mbf/manifest.jsonc).FullName)
    if ($files.Count -ne 4) { throw 'Expected four packages.' }
    $checks = 0
    foreach ($a in $files) {
        foreach ($b in $files | Where-Object { $_ -ne $a }) {
            foreach ($c in $files | Where-Object { $_ -notin @($a, $b) }) {
                $d = $files | Where-Object { $_ -notin @($a, $b, $c) }
                $output = & $validator $a $b $c $d 2>&1
                if ($LASTEXITCODE) { throw "$output" }
                ++$checks
            }
        }
    }
    if ($checks -ne 24) { throw 'Incomplete package order test.' }
    Write-Output "Validated $checks permutations."
    $result = & $validator examples/extensions/drives/mbf/manifest.jsonc 2>&1
    if (!$LASTEXITCODE -or "$result" -notmatch 'missing required package motors') {
        throw "Unexpected result $result"
    }
    Write-Output 'The validator rejected a missing dependency.'

    $design = @('--design', 'steel_works', 'examples/expansion/steel.ini', '--source', 'vanilla')
    $owner = 'examples/expansion/industry/mbf/manifest.jsonc'
    $upgrade = 'examples/expansion/upgrade/mbf/manifest.jsonc'
    $denied = 'examples/expansion/unauthorized/mbf/manifest.jsonc'
    $base = & $validator @design $owner 2>&1
    if ($LASTEXITCODE -or "$base" -notmatch 'Category industry:motor slots 2\b' -or
        "$base" -notmatch 'Module industry:drive\b') {
        throw "Expected two original slots and the industry drive. Received $base"
    }
    foreach ($order in @(@($owner, $upgrade), @($upgrade, $owner))) {
        $expanded = & $validator @design @order 2>&1
        if ($LASTEXITCODE -or "$expanded" -notmatch 'Selector industry:steel .* matched the final design' -or
            "$expanded" -notmatch 'Category industry:motor slots 3\b' -or
            "$expanded" -notmatch 'Module industry:drive\b' -or "$expanded" -notmatch 'Module upgrade:variable\b') {
            throw "Expected three slots and both drives. Received $expanded"
        }
    }
    $rejected = & $validator @design $owner $denied 2>&1
    if (!$LASTEXITCODE -or "$rejected" -notmatch 'cannot extend industry:motor' -or
        "$rejected" -match 'Module unauthorized:oversize\b') {
        throw "Expected rejection of the complete unauthorized contribution. Received $rejected"
    }
    Write-Output 'Checked the slot formula, both orders of the permitted extension and a denied extension.'
    & $validator examples/providers/provider/manifest.jsonc examples/providers/consumer/manifest.jsonc
    if ($LASTEXITCODE) { throw 'Provider fixtures rejected.' }
    $mismatch = & $validator @design examples/site-check/mbf/manifest.jsonc 2>&1
    if ($LASTEXITCODE -or "$mismatch" -notmatch 'Reason: type requires school, found factory') {
        throw "The validator did not explain the building type mismatch. $mismatch"
    }
    foreach ($example in 'factory-check', 'site-check') {
        & $validator "examples/$example/mbf/manifest.jsonc"
        if ($LASTEXITCODE) { throw "The validator rejected $example." }
    }
} finally {
    Pop-Location
}
