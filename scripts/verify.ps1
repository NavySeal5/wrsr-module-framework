#requires -Version 7.2
[CmdletBinding()]
param(
    [ValidateSet('Debug', 'RelWithDebInfo', 'Release', 'bench')]
    [string]$Preset = 'Debug',
    [switch]$Full,
    [switch]$Analyze,
    [ValidateRange(1,1000)][int]$Repeat = 1,
    [string]$Sdk = $env:TESMIO_SDK,
    [string]$Vcpkg = $env:VCPKG_ROOT,
    [string]$VisualStudio = $env:VSINSTALLDIR
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$parent = Split-Path $root -Parent
if (!$Vcpkg) { $Vcpkg = Join-Path $parent 'vcpkg' }
if (!(Test-Path -LiteralPath "$Vcpkg/scripts/buildsystems/vcpkg.cmake") -or
    !(Test-Path -LiteralPath "$Vcpkg/vcpkg.exe")) {
    throw "Set VCPKG_ROOT to a bootstrapped checkout. Cannot use $Vcpkg. See BUILDING.md."
}
$Vcpkg = (Resolve-Path -LiteralPath $Vcpkg).Path
if (!$VisualStudio) {
    $finder = Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio/Installer/vswhere.exe'
    if (Test-Path -LiteralPath $finder) {
        $VisualStudio = & $finder -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    }
}
if (!$VisualStudio -or !(Test-Path -LiteralPath "$VisualStudio/Common7/Tools/Microsoft.VisualStudio.DevShell.dll")) {
    throw 'Set -VisualStudio to the Visual Studio installation with the C++ x64 tools.'
}
$argsForConfigure = @('--preset', $Preset, '-DBUILD_TESTING=ON', '-DBUILD_INTEGRATION=OFF')
if ($Full) {
    if (!$Sdk -and (Test-Path "$root/third_party/tesmio/tesmio_api.h")) { $Sdk = "$root/third_party/tesmio" }
    if (!$Sdk) { $Sdk = Join-Path $parent 'wrsr-vehicle-production-manager/third_party/tesmio' }
    if (!(Test-Path -LiteralPath "$Sdk/tesmio_api.h")) { throw "Expected API 4 header in $Sdk. Supply -Sdk." }
    $argsForConfigure[-1] = '-DBUILD_INTEGRATION=ON'
    $argsForConfigure += "-DTESMIO_SDK:PATH=$((Resolve-Path -LiteralPath $Sdk).Path)"
}
# Repeated developer shell initialization duplicates PATH entries in long agent sessions.
if ($env:VSCMD_ARG_TGT_ARCH -ne 'x64' -or $env:VSCMD_ARG_HOST_ARCH -ne 'x64' -or
    !$env:VSINSTALLDIR -or $env:VSINSTALLDIR.TrimEnd('\') -ne $VisualStudio.TrimEnd('\')) {
    Import-Module "$VisualStudio/Common7/Tools/Microsoft.VisualStudio.DevShell.dll"
    Enter-VsDevShell -VsInstallPath $VisualStudio -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64' | Out-Null
}
$env:VCPKG_ROOT = $Vcpkg
$env:VCPKG_DISABLE_METRICS = '1'
foreach ($name in 'cl.exe','cmake','ctest','ninja','git') {
    if (!(Get-Command $name -ErrorAction SilentlyContinue)) { throw "Missing $name. Check BUILDING.md." }
}
# The compiler, CTest fixtures and verification record share the preset directory.
$out = Join-Path $root "build/$Preset"
[IO.Directory]::CreateDirectory($out) | Out-Null
$lockPath = Join-Path $out 'verify.lock'
try {
    $buildLock = [IO.File]::Open($lockPath, 'OpenOrCreate', 'ReadWrite', 'None')
} catch [IO.IOException] {
    throw "Cannot lock $lockPath. Check for another $Preset verification. $_"
}
Push-Location $root
try {
    if (Test-Path -LiteralPath "$out/verified.json") { Remove-Item -LiteralPath "$out/verified.json" }
    cmake @argsForConfigure
    if ($LASTEXITCODE) { throw 'Configuration failed.' }
    cmake --build --preset $Preset
    if ($LASTEXITCODE) { throw 'Build failed.' }
    ctest --preset $Preset --output-junit "$out/tests.xml" --repeat "until-fail:$Repeat"
    if ($LASTEXITCODE) { throw 'CTest failed.' }
    if ($Analyze -or $Full) {
        $llvm = Join-Path $VisualStudio 'VC/Tools/Llvm/x64/bin'
        $format = Get-Command clang-format -ErrorAction SilentlyContinue
        $tidy = Get-Command clang-tidy -ErrorAction SilentlyContinue
        if (!$format) { $format = Get-Command "$llvm/clang-format.exe" -ErrorAction SilentlyContinue }
        if (!$tidy) { $tidy = Get-Command "$llvm/clang-tidy.exe" -ErrorAction SilentlyContinue }
        if ($format -and $tidy) {
            $files = Get-ChildItem src,include,tests,benchmarks -File -Recurse -Include *.cpp,*.c,*.hpp,*.h
            & $format.Source --dry-run --Werror @($files.FullName)
            if ($LASTEXITCODE) { throw 'Formatting check failed.' }
            # Only the integration build has SDK flags for the plugin sources.
            $compiled = (Get-Content -Raw -LiteralPath "$out/compile_commands.json" | ConvertFrom-Json).file |
                ForEach-Object { [IO.Path]::GetFullPath($_) }
            $sources = Get-ChildItem src -Recurse -Filter *.cpp |
                Where-Object { $_.FullName -in $compiled }
            if (!$sources) { throw 'No compiled project sources for clang-tidy.' }
            # Keep analysis independent for each source. LLVM 16 can exhaust
            # resources or stop before it reports diagnostics for later files.
            $analysis = Join-Path $out 'analysis'
            New-Item -ItemType Directory -Force -Path $analysis | Out-Null
            $tidyPath = $tidy.Source
            $errors = @($sources | ForEach-Object -Parallel {
                $file = $_.FullName
                $log = Join-Path $using:analysis ($_.Name + '.log')
                & $using:tidyPath -p $using:out $file *> $log
                if ($LASTEXITCODE) { $log }
            } -ThrottleLimit 4)
            if ($errors.Count) {
                foreach ($log in $errors) { Get-Content -LiteralPath $log }
                throw "Static analysis failed. See $analysis."
            }
        } elseif ($Analyze) {
            throw 'Install clang-format and clang-tidy to run -Analyze.'
        } else {
            Write-Warning 'Skipped optional formatting and analysis. Missing clang-format or clang-tidy.'
        }
    }
    function Get-CheckoutInfo([string]$Path) {
        $head = git -C $Path rev-parse --verify --quiet HEAD
        $changes = git -C $Path status --porcelain
        if ($LASTEXITCODE) { throw "Cannot inspect checkout at $Path." }
        return @{ revision = $head; dirty = [bool]$changes }
    }
    $report = [ordered]@{
        source = Get-CheckoutInfo $root
        preset = $Preset
        repeat = $Repeat
        integration = $Full.IsPresent
        baseline = (Get-Content -Raw vcpkg.json | ConvertFrom-Json).'builtin-baseline'
    }
    if ($Full) {
        $report.dllSha256 = (Get-FileHash -LiteralPath "$out/ModularFramework.dll").Hash
    }
    $report | ConvertTo-Json -Depth 3 | Set-Content -LiteralPath "$out/verified.json"
} finally {
    $buildLock.Dispose()
    Pop-Location
}
