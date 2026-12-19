# Local build and verification

Run the commands from the Modular Building Framework checkout in PowerShell 7.2 or later. These targets build libraries, tests and optional benchmarks. They do not start WRSR or install a plugin.

## Prepare the workstation once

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
./scripts/stability.ps1 -Repeat 2
./scripts/benchmark.ps1 -Repetitions 5
```

- Default verification builds Debug and runs offline CTest checks. No SDK, game or consumer repository is required. The three standard presets are Debug, RelWithDebInfo and Release.
- Full verification builds `ModularFramework.dll` and copies `ModularFramework.ini` into the preset directory. It links the loader entry points into a mock host test. It checks formatting and runs clang-tidy on project sources when both tools are available. Add `-Analyze` to require both tools. See [private installation](README.md#test-a-private-build).
- For the SDK, pass `-Sdk` or set `TESMIO_SDK` to the directory containing the reviewed `tesmio_api.h`. The local fallback is the sibling path `wrsr-vehicle-production-manager/third_party/tesmio`. The configure step checks the SHA-256 after normalizing line endings. Review SDK changes before updating the hash.
- This project has no dependency on Heating Rework. Export the interface through [ModularFrameworkApi.cmake](cmake/ModularFrameworkApi.cmake).
- The stability command repeats offline test processes. Long simulated runs require the future simulation core. The bench preset uses optimized code. Its measurements cover individual operations only.
- Each preset writes under `build/<preset>/`. Inspect `tests.xml` for JUnit results and `verified.json` for the checkout revision, working tree status and settings of the last successful verification. The benchmark writes `build/bench/results.json`. Do not use a dirty revision as a release baseline.

For direct use from an x64 developer shell, set `VCPKG_ROOT`, then run `cmake --preset Debug`, `cmake --build --preset Debug` and `ctest --preset Debug`. The verification script sets the integration option explicitly on each run. After an integration build, pass `-DBUILD_INTEGRATION=OFF` to configure the same preset manually without SDK checks.

If Ninja stalls at compiler detection, check the execution environment. The initial sandbox run stalled. A permitted local run outside that sandbox passed. A timeout does not verify a build.
