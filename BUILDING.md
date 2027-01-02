# Local build and verification

See [power connection definitions](docs/transformer-ports.md#define-power-connections) for the building file and the `mbf_validate --building` command.

The offline and SDK tests require the x64 Microsoft Macro Assembler (ml64.exe). Install the Visual Studio C++ tools to get this assembler.

The standalone installer uses Dear ImGui 1.92.8 with the Direct3D 11 backend. The default source directory is `third_party/imgui`. Set `MBF_IMGUI_DIR` to use another local copy of that version. No other plugin DLL is required for rendering.

The vcpkg manifest supplies miniz 3.1.0 for the ZIP reader. The build links
it statically. The full build combines the Dear ImGui and miniz notices.
Keep `THIRD-PARTY-LICENSES.txt` from the build directory with the DLL.

For a full build, use the Vanilla UI Extender 1.21 or later header `third_party/vanilla-ui-extender/vanilla_ui_extender_api.h`. Set the CMake cache variable `VUE_SDK` to use a different header directory. Offline builds do not need this header.

The full build uses Windows Imaging Component for [module PNG icons](docs/building-modules.md#png-icons).
The Windows SDK supplies `windowscodecs.lib` and `ole32.lib`.
The icon test uses the Direct3D 11 software renderer (WARP).

Run the commands from the Module Framework checkout in PowerShell 7.2 or later. These targets build libraries, tests and optional benchmarks. They do not start WRSR or install a plugin.

## Prepare the workstation once

Clone [Module Framework](https://github.com/NavySeal5/wrsr-module-framework) into `wrsr-module-framework` beside the other mod repositories. Heating Rework and Waterworks use this folder name by default.

Install Git and Visual Studio 2022 with the MSVC x64 C++ tools, a Windows SDK, CMake 3.25 or newer and Ninja. The scripts use vswhere. Use the optional Visual Studio LLVM tools for formatting and static analysis. The initial verification used MSVC 19.38, CMake 3.27.2, Ninja 1.11 and LLVM 16.

Use the existing sibling vcpkg checkout if available. On a new machine with no checkout, run these commands once in the parent directory.

```powershell
git clone --branch 2025.12.12 --depth 1 https://github.com/microsoft/vcpkg.git vcpkg
./vcpkg/bootstrap-vcpkg.bat -disableMetrics
```

Set `VCPKG_ROOT` to use another bootstrapped checkout. The manifest pins baseline `84bab45d415d22042bd0b9081aea57f362da3f35`. The first build can download dependencies. Catch2 3.11.0 is required for tests. The bench preset also uses Google Benchmark 1.9.4. Use the static x64 triplet and keep the build tree out of source control.

## Commands

```powershell
./scripts/verify.ps1
./scripts/verify.ps1 -Preset RelWithDebInfo -Analyze
./scripts/verify.ps1 -Preset Release -Full
./scripts/check-extension-examples.ps1 -Preset Release
./scripts/field-test.ps1 -Action Check
./scripts/binding-check.ps1
./scripts/stability.ps1 -Repeat 2
./scripts/benchmark.ps1 -Repetitions 5
```

- Default verification builds Debug and runs offline CTest checks. No game or consumer repository is required. The three standard presets are Debug, RelWithDebInfo and Release.
- Full verification builds `ModularFramework.dll` and copies `ModularFramework.ini` into the preset directory. It links the loader entry points into a mock host test. It checks formatting and runs clang-tidy on project sources when both tools are available. Add `-Analyze` to require both tools. See [private installation](README.md#test-a-private-build).
- For the SDK, pass `-Sdk` or set `TESMIO_SDK` to the directory containing the reviewed `tesmio_api.h`. The default path is `third_party/tesmio`. The configure step checks the SHA-256 after normalizing line endings. Review SDK changes before updating the hash.
- This project has no dependency on Heating Rework. Export the interface through [ModularFrameworkApi.cmake](cmake/ModularFrameworkApi.cmake).
- After a Release build, check the example packages and field test data. Use `binding-check.ps1 -Exe <path>` to compare native hook signatures and production calls with the supported SOVIET64.exe. This check reads the file without starting the game.
- The stability command repeats offline test processes. The bench preset uses optimized code. Its measurements cover individual operations only.
- Run one verification at a time for each preset. The script locks the preset directory to protect test files. Full verification records the DLL SHA-256 in `verified.json`.
- Each preset writes under `build/<preset>/`. Inspect `tests.xml` for JUnit results and `verified.json` for the checkout revision, working tree status and settings of the last successful verification. The benchmark writes `build/bench/results.json`. Do not use a dirty revision as a release baseline.

For direct use from an x64 developer shell, set `VCPKG_ROOT`, then run `cmake --preset Debug`, `cmake --build --preset Debug` and `ctest --preset Debug`. The verification script sets the integration option explicitly on each run. After an integration build, pass `-DBUILD_INTEGRATION=OFF` to configure the same preset manually without SDK checks.

If Ninja stalls at compiler detection, check the execution environment. The initial sandbox run stalled. A permitted local run outside that sandbox passed. A timeout does not verify a build.

## Stage a local Workshop item

After `./scripts/verify.ps1 -Preset Release -Full`, close the game and run
`./stage.ps1`. The script checks the Release DLL hash and stages the item
in `media_soviet/workshop_wip/3867948073`. It keeps the existing settings,
preview and Workshop metadata. A new item has private visibility.
In a game installation, the script uses the active Steam account for a new
item or an owner of zero. It keeps an assigned owner. If Steam is offline,
start Steam and stage again. A new test folder without `SOVIET64.exe`
uses owner zero.

Use `./stage.ps1 -WorkshopId 9100000037` for the development item.
Use `-Game <path>` to select another game folder that contains
`media_soviet/workshop_wip`. Staging does not publish an item.

## Offline package validator

Each preset also builds `mbf_validate.exe`. See [the validator instructions](docs/packages.md) for examples, supported checks and exit codes. The example uses only local files.

## Developer diagnostics

Release and RelWithDebInfo omit the three developer options from the DLL.
Only Debug logs repair cost details, individual installation bill items and
the native state of a lost order. Release keeps the building and module IDs
for a lost order. The test programs can still check the diagnostic code. The supplied INI has no
diagnostic settings. The Modules panel and Module Library use Vanilla UI Extender.

For a diagnostic, run `./scripts/verify.ps1 -Preset Debug -Full`. Use the Debug DLL
in a disposable republic on the development machine. Add only the applicable
setting under `[ModularFramework]` in the installed INI. Restart after a change.

| Setting | Default | Use |
|---|---|---|
| `ConstructionProbeAsset` | `off` | [Trace construction](docs/construction.md#construction-office-diagnostic) for an asset name or `*`. |
| `WasteProbeBuilding` | `-1` | [Trace waste](docs/native-waste.md#run-the-diagnostic) for a building ID from 0 to 999999. |
| `ProductionTest` | `0` | Set to `1` to add [test modules](docs/effects.md#owner-test) to six building types. |

## Disposable save probe

The test build creates `mbf_save_probe.dll` with a private [test interface](tests/save_probe.h). The module uses only synthetic building records. The separate Heating Rework test host checks its own payload in a new process for each case. Build the framework before configuring the consumer. Look for `heating_save_pair_test` in the consumer's full test list. Each interruption case ends its test process on purpose. Never load the probe into the game or include it in a plugin package.
