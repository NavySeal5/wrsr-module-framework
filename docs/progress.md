# Development log

## Repository name, 29 December 2026

Use `wrsr-module-framework` for the checkout and the vcpkg package.
The DLL, INI, CMake targets and service names stay the same. Commit
`7c6d7d0` contains the 0.5.2 update. The checks below used that revision
with local changes to the checkout name and UI header location.

- Build. In the new folder, run `cmake --fresh --preset Debug` and
  `cmake --fresh --preset Release` to replace the old absolute paths.
  Both runs used `-DBUILD_TESTING=ON`. Debug used `-DBUILD_INTEGRATION=OFF`.
  Release used `-DBUILD_INTEGRATION=ON`,
  `-DTESMIO_SDK:PATH=D:/dev/wrsr-vehicle-production-manager/third_party/tesmio`
  and `-DVUE_SDK:PATH=D:/dev/wrsr-vanilla-ui-extender/include`.
- Offline. The first `./scripts/verify.ps1` run failed the profile test.
  `ctest --preset Debug -R '^mbf_profiles_test$' --repeat until-fail:5 --output-on-failure`
  passed five times. The next `./scripts/verify.ps1` passed all 34 tests.
- SDK. `./scripts/verify.ps1 -Full -Preset Release` passed all 50 tests,
  formatting and static analysis on 48 sources. The build used Vehicle
  Production Manager at `67b64fa` and Vanilla UI Extender at `140b24b`
  with its header under `include`.
- Installation. Republic MCP `list_game_processes` and `Get-Process` found
  no game. `Copy-Item` installed the private DLL. `Get-FileHash` confirmed
  the original INI and a matching Release DLL with SHA-256
  `4C9D7E9C50059F51266E5932C8350DD5CEEC5F5F3A1B3002EF7AE2C9DBD84D16`.
- In game. The [owner checks](save-compatibility.md#owner-checks-in-disposable-republics)
  remain pending. No game session or Workshop upload ran.

## Workshop folders, save names and ZIP warning, 29 December 2026

Private Modular Building Framework 0.5.2 at `b920e02` and Heating Rework
0.36.2 at `0d1a2e0`. Both checkouts had local changes. The main framework
API stays at 2. The save formats and the save identity extension are unchanged.

- [Workshop folders](package-scan.md#locations). The icon, cost, connection
  and package readers use the same `workshop_path` setting. The default
  location, local item priority for definitions and subscription priority
  for icons remain the same.
- [Save events](save-events.md). The framework sends the Windows folder
  name as UTF-8 to `mbf.save` version 2. Version 1 still accepts ASCII names
  only. Both tables use one registration list. Heating Rework decodes the
  UTF-8 event and checks the corresponding native folder on reload.
- [ZIP saves](save-compatibility.md#zip-saves). After a ZIP save, the game
  overlay shows a warning for 15 seconds. The warning takes no input.
  The ZIP file still omits module data. A change of republic clears the
  warning. The temporary reload folder does not trigger it.

### Verification

- Offline. The first `./scripts/verify.ps1` run found an obsolete PowerShell
  path in the vcpkg build cache. For Debug and Release,
  `cmake --preset <preset> -U Z_VCPKG_PWSH_PATH -U Z_VCPKG_POWERSHELL_PATH`
  refreshed the paths. The repeat passed all 34 Debug tests.
- SDK. `./scripts/verify.ps1 -Full -Preset Release` passed 50 of 50 tests,
  formatting and static analysis on 48 sources. MSVC reported the existing
  C4459 warning in `src/plugin.cpp`. The inputs included Vanilla UI Extender
  at `b700efc` and TesmioLoader API 4 headers from Vehicle Production
  Manager at `67b64fa`. The mock save set the ZIP flag during the call.
  The test checked the warning draw list, input, expiry, previous files,
  subscriber count, internal reload and change of republic.
- Regression check. `./build/workshop-review/check.ps1` found one icon,
  one building and one package in the custom folder. Each save sent one
  notification. The first test compared native bytes with UTF-8 bytes.
  With the expected names in UTF-8, the Workshop check passed five
  assertions and each save run passed 269. All fixtures were synthetic.
- Game file. `./scripts/binding-check.ps1` matched the executable hash and
  12 patterns on 1.2.0.9, Steam build 26953348. The shared index includes
  the two ZIP flag checks.
- Installation. Republic MCP `list_game_processes` and `Get-Process` found
  no game. `Copy-Item` replaced the private framework DLL. `Get-FileHash`
  confirmed an unchanged INI and a matching Release DLL with SHA-256
  `09F4CACED69072522AC2E372F7937E445B298CE97655082B2D79F9BEB0DE451C`.
- Consumer. In Heating Rework, `./scripts/verify.ps1 -Full -Preset Release`
  passed all 126 tests and formatting. The save test used version 2 to save
  and load `café`. Both DLL load orders passed. The game was still closed.
  `Copy-Item` installed the private Heating Rework DLL. `Get-FileHash`
  confirmed an unchanged INI and a matching Release DLL with SHA-256
  `B159D0401C6A0DDB86D32CCA4F4BB95ECD0386AFD846821E0BA7B6A1C479DB59`.
- In game. Pending [owner checks](save-compatibility.md#owner-checks-in-disposable-republics).
  Check both Workshop paths, the Library, connection costs and installation.
  Use the new DLLs together for the accented name and ZIP checks. No game
  session, Workshop upload or publication occurred.

## Steam Workshop review, 29 December 2026

Keep 0.5.1 private until the save and installation checks pass. This review
used `b920e02` with local changes. No plugin code or game files changed.

1. **Warn players about saves.** [ZIP saves](#autosave-investigation-24-december-2026)
   omit the framework files. The [save code](../src/native_inventory.cpp#L314)
   reports a skipped write only in the log. The framework verified both
   synthetic folder saves. The subscriber received one notification for
   the name that started with `cafe_` and none for `café_`.
   The [version 1 callback](../src/save_events.hpp#L31) accepts ASCII only.
   A dependent mod can miss the save. Tell players to use folder saves with
   ASCII names. Show a warning in the game when the framework cannot save
   module data or notify a dependent mod.
2. **Use the configured Workshop folder for all readers.** With
   [TesmioLoader's `workshop_path`](https://github.com/MaxLegend/TesmioLoader/blob/master/docs/09-plugins.md),
   the [icon reader](../src/module_icons.cpp#L214) found one icon.
   The [other readers](../src/local_input.hpp#L15) found zero buildings
   and zero packages. Both scans found one item when given the same folder
   directly. Use one function to get the folder. Test both locations.
3. **Prepare a reproducible package.** Git does not track the new
   [save sources](../cmake/Targets.cmake#L11) or the compatibility test yet.
   The Release folder has no `verified.json`. Run
   `./scripts/verify.ps1 -Full -Preset Release` on a clean revision.
   Follow the [distribution plan](design.md#plugin-distribution-and-dependencies-point-163117).
   Include the DLL, default INI, Dear ImGui licence, 16 connection icons
   and player instructions. Exclude [the test DLL](../BUILDING.md#disposable-save-probe).
   Explain which mods supply modules and that `PackageScan=0` is the default.
   Replace the [manual test steps](../README.md#test-a-private-build) in
   the player guide with subscription instructions. Include the separate
   TesmioLoader setup and Vanilla UI Extender 1.21 for the Library.

### Verification

- Offline. The sandbox denied the vcpkg lock. With access to the lock,
  `./scripts/verify.ps1` passed all 34 Debug tests.
- SDK. `ninja -C build/Release -n` found no pending work.
  `ctest --preset Release --output-on-failure` passed all 50 tests in the
  existing build. No new plugin build or consumer test ran.
- Local diagnostic. `./build/workshop-review/check.ps1` used Release
  objects and synthetic files. It measured the results in steps 1 and 2.
  The first link needed the console subsystem. The first accented test
  also changed a map name in a separate log check. With that map name in
  ASCII, both save runs passed 248 assertions each. The diagnostic prints
  the notification and discovery counts separately.
- Game file. `./scripts/binding-check.ps1` matched the executable hash and
  all ten patterns. `Get-FileHash` confirmed that the installed DLL matched
  the Release DLL. The default INI matched the one in the build directory.
- In game. Pending [owner checks](save-compatibility.md#owner-checks-in-disposable-republics)
  for saves, building IDs and connections. Test the Workshop installation
  without a local DLL of the same name. Check the loaded path in the log.
  No Workshop item was staged or published.

## DLL installation and cleanup, 29 December 2026

Replace the DLL without making a backup. Keep the installed INI file.
If you need an earlier DLL, [build and verify it](../BUILDING.md#commands)
from the required source revision. Earlier entries record the backup
paths in use at the time of each test.

- `Remove-Item -LiteralPath` removed six old CMake builds, obsolete test
  files and 50 DLL backups from `build`. The age limit was 24 hours.
  `Get-FileHash` confirmed that the two newer DLL backups, the Release
  DLL and the selected settings and source files stayed unchanged.
- `./scripts/verify.ps1` passed all 34 offline tests. No SDK or in-game
  tests ran. The installed plugin did not change.

## Building identity and save checks, 28 December 2026

Private Modular Building Framework 0.5.1 on `b920e02` with local changes.
The public API stays at version 2. The save service and its identity
extension stay at version 1. The native save format is unchanged.

### Evidence and changes

- On game 1.2.0.9, Steam build 26953348, placement and import call the
  building constructor at RVA `276C10`. Removal and world release call the
  destructor at `17D500`. The two hooks retire any serial at that address
  before the previous function runs. Unknown entries disable the inventory.
  This leaves the Waterworks registration hook at `17E680` unchanged.
- The removal routine at `17B600` can shift surviving buildings in the list
  at `17C03C` to `17C0D5`. The save calls `450BD0` at `451129`.
  It writes the new index at `450ECD`. The framework now keeps each live
  key and writes the new list positions to the manifest, equipment, module
  orders and connection orders. It checks list membership before it uses a
  recorded address. The load still waits for final indices.
- The folder save writes networks at `4523BB` to `452783`. Late writes
  include statistics, tools, replacement history, used vehicles and windows
  at `452E74` to `453102`. The new marker checks 11 required files and up
  to six network files. It checks write times in the original directory.
  The framework records an overwrite before it calls the game. It removes
  the temporary record after successful replacement or an unchanged folder.
  An incomplete save blocks the inventory and sends no event.
- [Save compatibility](save-compatibility.md) gives the upgrade and recovery
  procedure. The reader accepts 0.4.1 and 0.5.0 with their original checks.
  A new marker needs 0.5.1. Use **Save As** and keep the original backup.

### Verification

- `./scripts/verify.ps1` passed all 34 Debug targets.
- `./scripts/verify.ps1 -Full -Preset Release` passed all 50 targets,
  formatting and static analysis on 48 sources. The build used Vanilla UI
  Extender at `b700efc` and TesmioLoader API 4 from Vehicle Production
  Manager at `67b64fa`. A separate CTest run with `--repeat until-fail:5`
  passed all nine selected save, identity, grid, connection and SDK tests
  on every pass.
- The first checks found missing test bindings, a formatting error and
  an unnecessary copy of the temporary ID. The code now uses the same
  pointer conversions as the other adapters. Two repair tests showed
  that an order must wait through a temporary change in progress. The
  corrected code checks membership separately from the work conditions.
  Tests use synthetic files and simulated native calls.
- Heating Rework at `0d1a2e0` with local changes passed all 126 targets
  with `./scripts/verify.ps1 -Full -Preset Release`. These include paired
  recovery and both load orders. Waterworks at `b3d08d0` with local changes
  passed `./test_dam_modules.ps1` against the Release core.
- The game was closed. The installed private DLL matches the Release DLL.
  SHA-256 is `4A964AAAF3292C7027352C806A0180716F440D9DB7E7AB7681852CE993062EDC`.
  The backup is `build/Release/previous-678AD9FDA7C8824D6E960A3BB53F05E7F887464CD7BB9768FA2099316FF30E7F.dll.bak`.
  The installed INI hash stayed the same.
- The [owner checks](save-compatibility.md#owner-checks-in-disposable-republics)
  are pending. Use disposable republics. Check both hooks, rapid rebuilds,
  surviving buildings, connected ports, folder autosaves, paused overwrites
  and transfers. Confirm that the game keeps the temporary file during an
  overwrite and rewrites the required files. Keep the release private.
- No permanent native building ID or independent native save number was
  verified. A path that skips both object hooks and all intervening checks
  can still escape detection. A complete rollback with identical file
  evidence is indistinguishable from a genuine restore. Copies to another
  directory can have different write times. The framework keeps no separate
  history. ZIP archives still lack persistent framework data.

## Save compatibility, 28 December 2026

Private Modular Building Framework 0.5.0 on `b920e02` with local changes.
The build used Vanilla UI Extender headers at `b700efc` and TesmioLoader API
4 from Vehicle Production Manager at `67b64fa`. The original `mbf.save`
version 1 table remains the first part of the [extended service](save-events.md).
The framework API stays at version 2.

- The framework assigns a serial to each complete building in the save scan.
  It can match a changed index by an exact, unique placement. It rejects a
  missing or ambiguous match. Count queries reject a retired instance.
- Each folder save has a new ID and a separate marker. The loader checks both
  files and the native hashes. A player folder with neither file needs explicit
  first use. A partial pair blocks the inventory.
- The [version 2 inventory](save-compatibility.md) reads older files before
  migration. Slot positions are relative to the category. A paid order can wait
  for its original slot. The connection manifest checks added ports, wires
  and reservations before the player can edit the grid.
- Offline verification with `./scripts/verify.ps1` passed 34 of 34 Debug
  targets. The fixed version 1 and version 2 vectors use synthetic data.
  The first integration run found obsolete reset and renumbering expectations.
  The next run found a label alignment error. The mock game now checks
  confirmation, cancellation, changed files, world switches and ID reuse.
- Release verification with `./scripts/verify.ps1 -Full -Preset Release`
  passed 50 of 50 targets, formatting and static analysis on 47 sources.
  A second CTest run with `--repeat until-fail:5`
  passed all nine selected save, identity, grid, port and SDK targets in
  each run. MSVC reported the existing C4459 warning in `src/plugin.cpp`.
- Heating Rework at `0d1a2e0` with local changes passed all 126 targets with
  `./scripts/verify.ps1 -Full -Preset Release`. These include the paired
  save check, recovery and both DLL load orders. The consumer still uses its
  inventory digest. Waterworks at `b3d08d0` with local changes passed
  `./test_dam_modules.ps1` against the Release core. This covers the two
  turbine bay sizes, saved orders, machine repairs, replacements and reload.
- The game was closed. The installed private DLL matches the Release DLL.
  Its SHA-256 is `678AD9FDA7C8824D6E960A3BB53F05E7F887464CD7BB9768FA2099316FF30E7F`.
  The previous DLL is in `build/Release/previous-4906B70FE8A474EF32AEF710D26CC421B9FE1C11EF52E53F16C3FF1DCF6B16C8.dll.bak`.
  The hash of the installed INI stayed the same.
- Native checks are pending. The [owner checklist](save-compatibility.md#owner-checks-in-disposable-republics)
  covers first use, migration, autosaves, rapid reconstruction, a missing
  companion and wired ports. The game has no verified permanent building ID.
  A rebuild that reuses all observed values between checks can escape detection.
  A full stale pair with identical native files also needs independent evidence.
  Keep a separate version 1 backup. Older plugins cannot read version 2.

## Turbine installation costs, 28 December 2026

Private changes on Modular Framework 0.4.1 at `484e811` and Waterworks
0.14.8-dev at `b3d08d0`. Both checkouts included local changes. The
[slot service](profiles.md) now accepts version 3. Versions 1 and 2
keep their original rates. No save format change is necessary.

Waterworks reads the preset at startup. Vanilla uses 50% of the materials
and workdays in dam package 0.5.3, Enhanced uses 100% and Realistic uses
250%. The installer, new orders, replacements and machine repairs use the
same rate. Existing orders keep their bills. The Module Library shows the
base bill. The development setting `AllowPresetOverride=1` enables a
separate preset for each plan.

- Offline. `./scripts/verify.ps1` passed 33 of 33 Debug tests. The new
  package test checks a price change, an invalid quote and a saved order.
- SDK. `./scripts/verify.ps1 -Preset Release -Full` passed 49 of 49
  Release tests, the format check and static analysis. A separate run of
  `clang-tidy -p build/Release` for each of the 46 compiled sources passed.
  MSVC reported the existing C4459 warning in `src/plugin.cpp`.
- Consumer. In Waterworks, `./build.ps1` passed the Quick suite and
  `./test_dam_modules.ps1` passed with the Release core. Tests checked
  all ten models at all three rates, quotes, paid orders, reload,
  replacement and repair costs. The planner tests covered both settings
  of the development switch. The comparison covered 18 dams per preset.
- Installation. Republic MCP and `Get-Process` found no running game.
  Installed both DLLs in the local plugin directory. `Get-FileHash`
  confirmed both builds and unchanged INI files. SHA-256 values follow.
  - ModularFramework.dll `4906B70FE8A474EF32AEF710D26CC421B9FE1C11EF52E53F16C3FF1DCF6B16C8`
  - Waterworks.dll `F10F95F80211CFE6DB9FEE306DFC5359F8B51B59E484A5073C2C64CDC3F1D81E`
- In game. Pending owner test in a disposable republic. Check a Crossflow
  quote and the construction office request after each restart. The
  expected values are 2.5, 5 and 12.5 workdays. Load a queued order with
  a different startup preset and check that its bill stays the same.

## Module Library button and pointer, 28 December 2026

Private changes on Modular Framework 0.4.0 at `484e811`. Heating Rework
at `0d1a2e0` and Vanilla UI Extender at `6c55b3e` also had local changes.
The public API, save format and player settings did not change.

Select [Module Library](building-modules.md#module-library) again to close it.
While the Library is open, its input filter keeps mouse clicks out of
the game. The sidebar still writes the title of the button under the
pointer to the tooltip at `world+D640`. On a new left press outside the
window, the Library checks that title. It keeps the press until release.
If the window covers the button, the window gets the click.

The game draws its pointer before the overlay. Where the window hides
that pointer, the overlay draws it again with the installed cursor PNG.
It uses the ImGui pointer if the picture is unavailable. If Windows shows
its own pointer, the overlay draws no pointer.

- Offline. The sandbox denied the vcpkg lock. With access to the shared
  checkout, `./scripts/verify.ps1` passed 33 of 33 Debug tests.
  `Get-FileHash` confirmed game version 1.2.0.9, build 26953348.
  The shared index now includes the title write at `33E393`, the press
  check at `33E3DB` and the tooltip read at `34AF3A`.
  `./scripts/binding-check.ps1` matched all ten existing patterns.
- SDK. `cmake --build --preset Release --target mbf_native_grid_test mbf_module_icons_test mbf_sdk_test`
  passed. MSVC reported the existing C4459 warning in `src/plugin.cpp`.
  After the mouse input test was added, `./scripts/verify.ps1 -Full -Preset Release`
  passed 49 of 49 Release tests and the format check. Static analysis
  stalled after file 23. I stopped that step and the script returned 1.
  The three separate runs of
  `./build/Release/mbf_${name}_test.exe --reporter compact` passed 484
  assertions for `native_grid`, 59 for `module_icons` and 123 for `sdk`.
  `./build/Release/mbf_native_grid_test.exe 'The library*' --reporter compact --order rand --rng-seed 20261228`
  passed 145 assertions in six cases.
- Static analysis. `clang-tidy -p build/Release src/native_section.cpp src/overlay_panel.cpp src/overlay.cpp src/installer.cpp src/library_window.cpp src/module_icons.cpp`
  passed for all changed C++ sources. The separate check of file 24,
  `clang-tidy -p build/Release src/native_inventory.cpp --enable-check-profile`,
  also passed. Two runs of `clang-tidy -p build/Release @($sources.FullName)`
  passed for the other 39 sources. From `Get-ChildItem src -Recurse -Filter *.cpp`,
  I took the first 23 files and the files after 24 in separate groups.
  I excluded the six files that passed the first check. All 46 sources
  passed with the project checks active.
- Renderer. `./build/library-pointer-check.exe` used the Release objects,
  Direct3D 11 WARP, the installed cursor PNG and synthetic input.
  At 960 x 640, 1920 x 1080 and 3840 x 2160, the draw list had one pointer
  inside the Library and none outside or when Windows showed a pointer.
  At each size, the second press closed the Library. In a second run,
  the button closed the Library during a search. After a drag over the
  button, the window received the click. After a resize, the button
  was visible again and the next press closed the Library.
- Consumer. All nine cases of
  `../wrsr-heat-rework/build/Release/heating_loader_test.exe $case $heating $framework`
  passed with both Release DLLs. The cases were `heating_first`,
  `framework_first`, `duplicate_equipment`, `invalid_settings`, `registration_only`,
  `auto_resume`, `trial_tools`, `wear_settings` and `old_wear`.
- Installation pending. Republic MCP `list_game_processes` found
  `SOVIET64` after the build. The installed files stayed unchanged.
  Release DLL SHA-256 from `Get-FileHash`
  `5F325B70547949DB9F6808A49B83C26554C37FF5B5BD6170AF376E9D5C69646E`.
- In game. Pending [owner test in a disposable republic](building-modules.md#owner-test-in-a-disposable-republic).
  Check one pointer over the map, the sidebar and the window. Select
  the button again during a search and with a construction tool active.
  Check that the Library closes and that the tool places no building.

## Installer selection and quantity, 27 December 2026

Private local changes on Modular Framework 0.4.0 at `484e811`.
The [installer](building-modules.md#install-a-module) keeps the last accepted
module ID for each category until the game stops. It opens at that row.
Each new selection starts with one module. **Max** uses the selected slot
first and checks the rules for each additional copy. Each construction
order keeps its own bill and position in the queue. The public API, player
settings and save format did not change.

- Offline. The sandbox blocked the vcpkg lock. With access to the shared
  checkout, `./scripts/verify.ps1` found a missing test helper. After the
  correction, all 33 Debug tests passed. The cases include adjacent slots,
  order reservations, limits, confirmation by a linked inventory and
  duplicate connection spots. A second run passed all 33 tests after the
  correction to show **Wait for the queue** for a blocked immediate change.
- SDK. `./scripts/verify.ps1 -Full -Preset Release` passed 49 of 49
  Release tests. The mock window test used two categories with the same
  label. It checked the quantity buttons, cancellation, a second building
  and selection after an order. MSVC reported C4459 in `src/plugin.cpp`.
  The first static analysis stalled in the optional access check. I stopped
  it and changed the pending repeat to use the same storage method as the
  pending inventory. `clang-tidy -p build/Release src/grid.cpp --enable-check-profile`
  then completed with all project checks active.
  The second full build passed all 49 tests. The separate checks
  `./build/Release/mbf_native_grid_test.exe 'The installer remembers*' --reporter compact`
  and `./build/Release/mbf_grid_test.exe 'Removal and immediate*' --reporter compact`
  passed 34 and 24 assertions.
  The second full analysis found one error. The connection queue did
  not reserve space before adding the orders. After that correction,
  `cmake --build --preset Release` and
  `ctest --preset Release --output-on-failure --output-junit build/Release/tests.xml`
  passed all 49 tests. `clang-format --dry-run --Werror` on all project
  sources and `clang-tidy -p build/Release src/native_transformer.cpp`
  on the only changed source passed. The final checks were separate.
- Preview. `./build/quantity-check.exe 1` used the Release objects,
  Direct3D 11 WARP and synthetic data. The window showed **3 of 3**,
  **Install 3** and the cost per module after a click on **Max**.
  `./build/recall-check.exe 1` queued one module. The next building had
  the same module at position 13. The list scrolled to that module and
  the installer selected it with a quantity of one.
- Consumer. Heating Rework at `0d1a2e0` had local changes. All nine cases of
  `../wrsr-heat-rework/build/Release/heating_loader_test.exe $case $heating $framework`
  passed with both Release builds. The cases were `heating_first`,
  `framework_first`, `duplicate_equipment`, `invalid_settings`, `registration_only`,
  `auto_resume`, `trial_tools`, `wear_settings` and `old_wear`.
- Installation. Republic MCP `list_game_processes` found `SOVIET64`
  after the first two builds. After the final build, that check and
  `Get-Process -Name 'SOVIET*'` found no game process.
  `Copy-Item -LiteralPath 'build/Release/ModularFramework.dll' -Destination $dll -Force`
  updated only `tesmioloader/plugins/ModularFramework.dll`.
  `Get-FileHash` confirmed the build and installed DLL had the same SHA-256
  `60850CF200E86FCDD1384385856ED4CFEDB534AFA3F0916B5E4B1CEF8D6F1C43`.
  The INI hash stayed the same.
- In game. Pending owner test in a disposable republic. Install two boilers
  with maintenance off. With maintenance on, queue two and cancel one.
  Check the selection in another plant and after a change of category.
  Select two connection spots. Cancel before the second click and check
  that no order starts. Repeat and complete both selections.

## Save notification service, 27 December 2026

Private local changes on framework `484e811` and Heating Rework `0d1a2e0`.
Added [mbf.save version 1](save-events.md). The service reports a completed
inventory replacement for a native folder save. Heating Rework checks
the native snapshot and inventory before it replaces its companion.
There is no change to the inventory file format.

In this checkout, `./scripts/verify.ps1` passed 33 of 33 Debug tests.
`./scripts/verify.ps1 -Full -Preset Release` passed 49 of 49 tests and
the format and analysis checks after formatting the new headers.
Heating Rework passed 137 of 137 Release tests with this checkout.
The final consumer run passed the format check and all 137 tests. Its
trial script used the framework Release DLL with the game executable as
data. The callback tests, all three ten-year trials and the separate
159-test observer run passed. See Heating Rework
`build/trial/20261227-110014-103/inputs.csv`.

The game was closed. Backed up the previous framework DLL as
`build/ModularFramework.before-save-v1-20261227-1100.dll`. Installed the
verified framework DLL. The installed SHA-256 is
`FA765FA18F951F6C63DB7CD0400AC26EF0544C23D45B0581B30F79B000860316`.
The original framework INI hash stayed the same. Heating Rework was
built separately and its installed DLL was left in place. Native save
order and a running autosave still need the owner checks in the service guide.

## Local power storage study, 27 December 2026

Modular Framework 0.4.0 at `484e811` had local changes. I also read
the Waterworks study at `98f47ee` and the Heating Rework meter code at
`6c2052e`. No public interface, save format or game plugin changed.

The [study](power-storage.md) identifies the electricity buffer, the
source factor and the transfer counter in game build 26953348. The
proposed battery keeps a separate balance. The native capacity also
limits the transfer rate. A stopped plant can have a zero supply factor
with energy in its buffer.

- Offline. `Get-FileHash D:\SteamLibrary\steamapps\common\SovietRepublic\SOVIET64.exe`
  matched the shared index. `./scripts/production-evidence.ps1` found
  the plant production call at `1D20D4`. `./scripts/verify.ps1` first
  stopped at the vcpkg lock in the sandbox. The same command outside
  the sandbox passed 33 of 33 Debug tests. `./scripts/power-storage-study.ps1`
  passed 11 synthetic checks after a correction to use decimal inputs.
- SDK. No SDK test or plugin build. No installation.
- Read-only game check. Republic MCP `list_game_processes`, `attach`,
  `list_modules`, `inspect_module`, `read_memory`, `export_finding` and
  `detach` on PID 38564. All 15 samples matched the installed game file.
  The local framework DLL hash matched `E7F3C5F7…0AD79` in the
  control house test record. The local report in
  `build/power-storage/observation.json` contains the paths and readings.
- In-game delivery remains open. There was no type 17 plant during
  the check. Next, measure stock and delivery at an isolated wind
  plant through a loss of wind in a disposable republic.

## Control house connections after a map generator rebuild, 27 December 2026

Modular Framework 0.4.0 at `484e811` and Waterworks at `93ef0f0` had
local changes. The public interface and save format did not change.

The player saw “Connections unavailable” on a medium dam control house.
On game build 26953348, Republic MCP confirmed that TesmioLoader loaded
the previous fix (`3B8BB9B6`) from `tesmioloader/plugins`. A new local
build of Advanced Map Generator 0.30.6 moved the height function again.
The log showed `MBF transformer test rejected import 8B1060`.
The [check](transformer-ports.md#advanced-map-generator-0306) now follows
the live entry and verifies the call and its target independently of the
locations of the function and the saved pointer.

- Offline. `./scripts/verify.ps1` passed 33 of 33 Debug tests. The
  transformer test covers three recorded layouts and a simulated move.
  The local `relocated-replay.exe` check matched all 464 sampled bytes
  in the installed map generator image. It accepted the recorded engine
  address and rejected a different address.
- SDK. With `BUILD_INTEGRATION=ON`, `cmake --build --preset Release`
  and `ctest --preset Release --output-on-failure` passed all 49 tests.
  After the pointer conversion correction, `clang-format --dry-run --Werror`
  passed for the three changed C++ files. `clang-tidy -p build/Release src/native_transformer.cpp`
  passed. `./scripts/binding-check.ps1` matched all ten game patterns.
  `../wrsr-water/test_dam_modules.ps1` passed for all three houses.
- Private Release DLL SHA-256
  `E7F3C5F7205ED988F37A97B8573718E8B5FD6E8B1B0F244B803A1496A5B0AD79`.
  After the game closed, Republic `list_game_processes` and
  `Get-Process -Name 'SOVIET*'` found no game process. `Copy-Item`
  installed the DLL in the local TesmioLoader plugins folder.
  `Get-FileHash` confirmed the installed hash and unchanged settings.
- In-game test pending. With the new DLL and Advanced Map Generator
  active, check for `MBF transformer test terrain chain` and
  `MBF transformer test ready`. In a disposable republic, open the
  completed medium house. Check for three HV spots and one MV spot.
  Add an HV module and wait for construction. Check the log for
  `MBF transformer test verified` and connect a line to the new port.

## Waterworks control house connections, 27 December 2026

Modular Framework 0.4.0 at `484e811` and Waterworks at `93ef0f0` had
local changes. The public interface and save format did not change.

The loader log showed `MBF transformer test rejected import 8B1060`.
The framework disabled connections before it checked a building.
Republic MCP confirmed that the local build of Advanced Map Generator
0.30.6 forwards terrain height to the expected engine function.
The [import check](transformer-ports.md#advanced-map-generator-0306)
now accepts both verified builds. It rejects a change to the entry,
forwarding call or saved engine address.

- Offline. `./scripts/verify.ps1` passed 33 of 33 Debug tests. With the
  same recorded instructions and synthetic addresses, the old check
  rejected the local build and the new check accepted it.
- SDK. `./scripts/verify.ps1 -Preset Release -Full` passed 49 of 49
  tests, formatting and static analysis. `./scripts/binding-check.ps1`
  matched the game file hash and all ten patterns.
- Waterworks. `../wrsr-water/test_dam_modules.ps1` passed with the
  Release build. It checked each voltage order and blocked removal
  of wired ports. `./build/Release/mbf_validate.exe --building` accepted
  the installed definitions with 1, 4 and 7 optional ports. The same
  tool accepted the installed `mbf/manifest.jsonc` with six equipment
  definitions and all three building profiles.
- The private Release DLL has SHA-256
  `3B8BB9B63BE1C15FFE38D962ADB64D1425D4E05978A64925F03F1A02A7E81D59`.
  After the game closed, Republic `list_game_processes` and
  `Get-Process -Name 'SOVIET*'` found no game process. `Copy-Item`
  installed the DLL in the local TesmioLoader plugins folder.
  `Get-FileHash` confirmed the installed hash and unchanged settings.
- In-game checks are pending. Keep Advanced Map Generator enabled.
  On the next start, check for `MBF transformer test terrain chain`
  and `MBF transformer test ready`. In a disposable republic, add a
  power module to a completed control house. After construction, check
  for `MBF transformer test verified` and connect a line to the new port.

## Review corrections, 26 December 2026

Modular Framework 0.4.0 at `484e811` had local changes. The public C interface
and save format did not change. The numbers refer to the [review](review-2026-12-26.md).

| Findings | Correction | Regression tests |
|---|---|---|
| 1 and 2 | One handle has one site. A blocked grid returns `MBF_STALE` before the link or production binding. | [Grid](../tests/grid.cpp) checks repeat calls, two sites, two profiles, a mirror, both load failures, a display profile, retry and saved counts. |
| 3 | The line tool blocks additions and removals. Check again before the write. A paid order waits. | [Ports](../tests/transformer.cpp) checks additions, removal of the last and earlier unwired ports, and reservations. |
| 4 | An order without a visible cell has a cancel icon below the slots. | [Window](../tests/native_grid.cpp) checks two slots, zero slots, a connection behind the hidden order and a connection without a spot. |
| 5 and 9 | Check unpaid orders against the remaining modules. Keep started work. Live properties come from the consumer after the load. | [Grid](../tests/grid.cpp) checks missing orders, replacements, conflicts, independent work, live properties and a started order. |
| 6 | Use the original grid row positions to restore the mixed queue. | [Connection orders](../tests/connection_orders.cpp) removes the first or middle row and checks two loads. |
| 7 | When slots return, check limits and exclusions in installation order. Keep the other records inactive. | [Grid](../tests/grid.cpp) compares counts, production, repair cost and saved records at full and reduced capacity. |
| 8 | A stopped recipe shows zero electricity input. Mines keep their separate input rule. | [Production](../tests/native_production.cpp) checks factories, both treatment types, mines, power output and a consumer source. |

### Verification

- Offline. The sandbox denied the vcpkg lock on the first attempt.
  `./scripts/verify.ps1` with access to the lock passed 33 of 33 Debug tests.
- SDK. `./scripts/verify.ps1 -Preset Release -Full` built the DLL and passed
  49 of 49 tests, formatting and static analysis.
  `./scripts/binding-check.ps1` matched the executable hash
  and all ten patterns. This check reads the game file.
- I ran `./build/Release/mbf_${name}_test.exe --reporter compact --order rand --rng-seed 20261226`
  for `grid`, `connection_orders`, `transformer`, `native_grid` and `native_production`.
  All 104 cases passed. The two processes in `./build/review/retest.ps1` also
  confirmed that a missing A left the MV connection before B and removed D.
  The local diagnostics use synthetic data in the ignored build folder.
- Heating Rework at `6c2052e` had local changes. All nine cases of
  `../wrsr-heat-rework/build/Release/heating_loader_test.exe $case "$plugins/HeatingRework.dll" $framework`
  passed with the installed Heating Rework DLL and the new Release DLL.
  The cases were `heating_first`, `framework_first`, `duplicate_equipment`,
  `invalid_settings`, `registration_only`, `auto_resume`, `trial_tools`,
  `wear_settings` and `old_wear`.
- Waterworks at `414f7e0` had local changes. `../wrsr-water/test_dam_modules.ps1`
  stopped at `dam_capacity_test.cpp` line 53. The test expects three control
  house profiles. The package defines only `9100000345/WaterworksDam`.
  I copied the package to `build/review/water/dam-site` and added the small
  and large names to the copy. From `build/review/water/bin` I ran
  `$water/build/dam_capacity_test.exe` with that copy. It passed.
  I built and ran `./dam_modules_test.exe` separately with the Release DLL.
  It passed. The original package still needs the two profiles.
- Installation. Republic `list_game_processes` and `Get-Process -Name 'SOVIET*'`
  found no game process. `Copy-Item` installed the verified DLL in the local
  TesmioLoader plugins folder. `Get-FileHash` confirmed the same SHA-256 for
  the build and the installed DLL, and no change to the settings file.
  The DLL hash is `35F6C3C9D610B4B2DB8DEC6F5C405C44B366B1519838F3227455E5CE035C5B01`.
- In-game checks are pending. In a disposable republic, check a free port change
  with the line tool open, then closed. Check cancellation with hidden slots,
  a mixed queue after reload, and the electricity display at zero production.
  No game session ran.

## Code review, 26 December 2026

Modular Framework 0.4.0 at `484e811` had local changes. The
[review](review-2026-12-26.md) records eight findings and one open rule
for cancellation. Correct inventory links and protect the port list first.

- Offline. The first `./scripts/verify.ps1` could not take the vcpkg lock.
  The same command with access to the lock passed 33 of 33 Debug tests.
- SDK. `ninja -C build/Release -n` showed no work pending.
  `ctest --preset Release --output-on-failure` passed 49 of 49 tests.
  `./scripts/binding-check.ps1` matched all ten patterns in the game file.
- Local diagnostics. `./build/review/run.ps1` reproduced the results with
  synthetic data. The review lists the commands and the pending native checks.
- No DLL build, installation or game test. The public interface did not change.

## Module group spacing, 26 December 2026

- Modular Framework 0.4.0 at `484e811` and Dynamic Rivers at `414f7e0` had local changes.
  Only the framework changed for this fix. The turbine and connection groups now share space
  for a tooltip or dialog. The window shows the building queue once. For four turbine slots,
  the transformer heading starts 98 layout units below the turbine heading. It was 196.
- Offline checks. `./scripts/verify.ps1` passed 33 tests.
- SDK checks. `./scripts/verify.ps1 -Preset Release -Full` built the DLL with MSVC 19.38.
  The first runs identified duplicate slot IDs and an incorrect free count in the new test data.
  After correction, all 49 tests, formatting and static analysis passed.
  `mbf_native_grid_test` passed 367 checks in eight cases. These include three interface scales,
  a second row, tooltip clearance, dialog input and the transformer button.
  `clang-tidy -p build/Release src/native_grid.cpp src/native_section.cpp` also passed.
- Installation. Republic `list_game_processes` and `Get-Process -Name SOVIET64` found no game process.
  `Copy-Item` installed the DLL in the local loader folder. `Get-FileHash` confirmed SHA-256
  `267FAB4A23082AF8A8AB1A7BCDCFD6AAE0DFB06D3B8A7DC77CBCA0A7C08EBECE`.
  The settings file did not change.
- In-game check pending. In a disposable republic, check the gap and the slot buttons at a dam.
  Check the tooltip, the dialog and scrolling with one and two turbine rows.

## Module size at each dam, 26 December 2026

- Modular Framework 0.4.0 at `484e811` and Dynamic Rivers 0.13.75-dev at `414f7e0` both had local changes.
  Version 2 of the [capacity service](../include/mbf/capacity.h) checks each module at the selected site.
  The framework still accepts version 1 for providers that specify only the slot count.
  Dynamic Rivers supplies only version 2. Install both DLLs together.
- Offline checks. `./scripts/verify.ps1` passed 33 tests. In the water project,
  `./test_dam_modules.ps1` passed with dam package 0.2.0. Two dams had different bay sizes.
  The checks included mixed types, replacement, stale orders, removal and a load from a save.
  `python test_dam_power.py`, `./build/test.exe --sites` and `./build/reservoir_test.exe` passed.
  `./build.ps1` built the DLL and passed the dam tests. The full water suite stopped at
  the known winding river accuracy failure in `snake_test.h` at line 129.
- SDK checks. `./scripts/verify.ps1 -Preset Release -Full` passed 49 tests and the format check.
  The full analysis stopped after 23 files with no further progress. I stopped that scan and a separate
  scan of `src/native_inventory.cpp`. The latter file had no changes for this task.
  `clang-tidy -p build/Release src/grid.cpp src/package_loader.cpp src/plugin.cpp` passed.
- Installation. Republic `list_game_processes` and `Get-Process -Name SOVIET64` confirmed that the game had closed.
  `Copy-Item` installed both DLLs in the local loader folder. The settings did not change.
  `Get-FileHash` confirmed SHA-256 `16AE18319722AA8896CC7F21C6F0550C683626768809116D6B0153A51D6003F4`
  for Modular Framework and `C16999526893B5FFCC1431E465FDDD2E73AE10802CEE21168260CD4C988B44E1` for Dynamic Rivers.
- In-game checks are pending. In a disposable republic, check the installation and replacement lists
  for small and large bays. Replace a turbine of the wrong size and check **Start turbines**.

## Connection icons, 26 December 2026

- Installation. Republic `list_game_processes` and `Get-Process -Name SOVIET64` found no game process.
  `Copy-Item` installed the approved `mv.png` and `hv.png` in
  `workshop_wip/9100000031/media_soviet/gui/mbf/connections` in the private MBF transformer item.
  `Get-FileHash` confirmed that both copies match the source files.
  The DLL and settings did not change.
- [New designs](../artwork/connections/preview.png). `./artwork/connections/export.ps1`
  exported the two heating icons and six input and output pairs. Repeated exports gave
  identical hashes. The 14 PNGs have transparency and measure 96 by 96 pixels.
  A pixel comparison found no differences outside the arrow area in each pair.
- Local SDK checks. `./build/Release/mbf_module_icons_test.exe --reporter compact` passed 52 checks.
  The local test program `./build/check-connector-art.exe` found the two installed icons.
  With the repository artwork it found all 16 types and checked them with a test canvas and Direct3D 11 WARP.
  `./build/power-ui-check.exe 4` rendered the [Library preview](../artwork/connections/library.png).
- After approval, `Copy-Item` installed the other 14 icons beside MV and HV with the game closed.
  `Get-FileHash -Algorithm SHA256` confirmed that all 16 installed files match the source PNGs.
  `./build/check-installed-icons.exe` loaded all 16 from `workshop_wip` alone and checked
  their IDs with a test canvas and Direct3D 11 WARP. The in-game check is pending.

## MV and HV icon designs, 26 December 2026

The [transformer designs](../artwork/transformers/) include two transparent
96 by 96 PNG files. The revised MV icon has a blue cylindrical tank,
one insulator and a cyan bolt. The HV icon has a wide tank, three tall
insulators, yellow cooling fins and a triangular warning sign.
The local preview commands `./build/power-ui-check.exe 5` and
`./build/power-ui-check.exe 9` showed both files in the Library
with Direct3D 11 WARP and sample data. See the [light](../artwork/transformers/library-light.png)
and [dark](../artwork/transformers/library-dark.png) themes.
This design review made no change to the DLL or the installed game.
The next entry above records the installation.

## PNG module icons, 26 December 2026

Framework 0.3.0 at `484e811` and Heating Rework at `6c2052e` both had local changes.
The [PNG paths](building-modules.md#png-icons) use the module ID or connection type.
This change keeps the public API, settings, save format and connector artwork.

- Offline. `./scripts/verify.ps1` passed 33 of 33 with access to the shared vcpkg lock.
- `clang-tidy -p build/Release src/module_icons.cpp src/native_section.cpp src/overlay_panel.cpp`
  found an implicit conversion and a pointer size expression. Corrected both.
- SDK. `./scripts/verify.ps1 -Preset Release -Full` passed 49 of 49, formatting and static analysis.
- `./build/Release/mbf_module_icons_test.exe --reporter compact` passed 52 checks.
  The test reads the RGBA values from a Direct3D 11 WARP texture.
  It checks duplicate paths, bad files, transparency, the native canvas and device changes.
  `./build/Release/mbf_native_grid_test.exe --reporter compact` passed 341 checks in eight cases.
  `./scripts/binding-check.ps1` matched all ten patterns.
- Local test programs in the build folder used sample data.
  `./build/png-start/png-start.exe` checked all 16 connection IDs, the configured Workshop path,
  the development folder, size limits and a reduction from 1024 by 512 to 128 by 64 pixels.
  `./build/png-ui-check.exe $i` for 0, 2, 5 and 9 showed the fallback icons with relative test roots.
  With the same absolute paths that the plugin uses, the previews showed the test PNGs
  in the Library and replacement window. Other entries kept their pixel icons.
  An entry without a building showed the spare part.
- Consumer. All nine cases of
  `../wrsr-heat-rework/build/Release/heating_loader_test.exe $case "$plugins/HeatingRework.dll" $framework`
  passed with the installed Heating Rework and the Release framework.
- Installation. Republic `list_game_processes` and `Get-Process -Name SOVIET64` found no game process.
  `Copy-Item` saved the previous DLL in `build/backup-before-png-bc6c8c06` and copied the Release
  DLL to `tesmioloader/plugins`. `Get-FileHash` confirmed SHA-256
  `093ED8984F360E9C6D30A49534D09301EED11CE787B90D1AB7F1C9B44171EA58` for both copies of the new DLL.
  The INI hash stayed the same. All nine consumer cases passed again with the installed framework.
- Pending in game. The owner checks [icons in a disposable republic](building-modules.md#check-the-icons-in-a-disposable-republic).

## Slot count for each building, 26 December 2026

Framework 0.3.0 at `484e811` and Dynamic Rivers at `b939424` both had local changes.
The optional [capacity service](profiles.md#slots-for-each-building) uses a separate C table.
The existing framework API, settings and save formats stay the same.

- Offline. `./scripts/verify.ps1` passed 33 of 33. The first run exposed a test package name shared with another case. The new test now uses a separate name.
- SDK. `./scripts/verify.ps1 -Preset Release -Full` passed 48 of 48, formatting and static analysis on retry. Ninja could not replace its log on the first attempt.
- Consumer. In wrsr-water, `./test_dam_modules.ps1` passed with the real dam package, two buildings and the Release framework. `python test_dam_power.py` and `../wrsr-module-framework/build/Debug/mbf_validate.exe dam-site/9100000345/mbf/manifest.jsonc` passed.
- In game. Check different dam layouts, the module windows, orders and reload in a disposable republic.

## Module windows and connection groups, 26 December 2026

Framework `484e811`, Heating Rework `6c2052e` and Vehicle Production Manager
`67b64fa` had local changes. The Release build also includes the separate
capacity work in the 0.3.0 checkout. The window changes use no new public API.

- The [Library and installer](building-modules.md#module-library) share a
  movable title bar, a theme switch, Arial with a fallback font, icons and
  cost tables. The narrow Library has a category menu. **Connections** has
  one heading for each network in the list. Search checks the module name
  and network. The installer shows all choices in a scrollable list.
  The action buttons stay visible. A replacement shows the effects and
  waste of the current module.
- Offline. `./scripts/verify.ps1` passed 33 of 33 with access to the
  shared vcpkg lock. The sandbox alone could not take that lock.
- SDK. The first `./scripts/verify.ps1 -Preset Release -Full` passed 47
  of 48. The package loader test failed on the absent plugin case.
  `./build/Release/mbf_package_loader_test.exe --reporter compact` passed
  all 16 cases. The package test source changed during this work.
  The next full run passed all 48 tests. Its analysis had read the
  panel source before the three corrections below and reported those errors.
- After the icon contrast change, `clang-tidy -p build/Release src/overlay_panel.cpp`
  found three numeric conversion problems. The same check passed after
  correction. `cmake --build --preset Release` and
  `ctest --preset Release --output-on-failure --output-junit build/Release/tests.xml`
  passed 48 of 48. `./build/Release/mbf_native_grid_test.exe --reporter compact`
  passed 341 checks in eight cases. These include the search field,
  key release, title drag, narrow layout, network search and selection
  of the last of 13 choices. `./scripts/binding-check.ps1` matched all ten patterns.
- Final SDK check. `./scripts/verify.ps1 -Preset Release -Full` passed
  48 of 48, formatting and static analysis on the corrected sources.
- Preview. `./build/ui-check.exe $i` for 0 through 9 rendered sample data
  with Direct3D 11 WARP. One category held 16 connections in eight
  networks. Simulated keys for **Power** left only the HV and MV transformers.
  The preview also showed both themes and a replacement. A blocked choice
  with nine materials kept the reason and buttons visible after scrolling.
- Consumer. All nine cases of
  `../wrsr-heat-rework/build/Release/heating_loader_test.exe $case "$plugins/HeatingRework.dll" $framework`
  passed with the installed Heating Rework and the final Release DLL.
  The cases were `heating_first`, `framework_first`, `duplicate_equipment`,
  `invalid_settings`, `registration_only`, `auto_resume`, `trial_tools`,
  `wear_settings` and `old_wear`.
- `Get-FileHash` gave SHA-256
  `BC6C8C06F1D9E912B94F512DA4123BD8CF5FAEF108D6CB9B713EAC0DE649E630`
  for `build/Release/ModularFramework.dll`.
- Installation verified. After the game closed, Republic `list_game_processes`
  returned no processes. `Get-FileHash` confirmed that the DLL in
  `tesmioloader/plugins` already had the Release hash above. No copy was
  necessary. The INI hash stayed unchanged. All nine consumer cases passed
  again with `$framework` set to the installed DLL.
- Pending in game. The owner checks the [windows in a disposable republic](building-modules.md#owner-test-in-a-disposable-republic).

## Library filter and module summary, 26 December 2026

Framework `484e811` and Heating Rework `6c2052e`, both with local changes.
The public headers, INI and save formats did not change.

- [Hide empty](building-modules.md#module-library) hides modules with no
  building profile and removes empty categories. The filter starts off and
  keeps its state until the game stops. The window keeps the selection if
  possible. If the category disappears, it shows **All categories**.
- The four sections show compatible buildings, effects, installation costs
  and requirements. A building and its mirror count once. The summary
  shows each different cost once. The installer checks the specific site.
- Offline. `./scripts/verify.ps1` passed 33 of 33.
- SDK. `cmake --build --preset Release` and
  `ctest --preset Release --output-on-failure --output-junit build/Release/tests.xml`
  passed 48 of 48. In the first checkbox test, the click came before ImGui
  positioned the window. The test now waits one frame.
  `./build/Release/mbf_native_grid_test.exe 'The library*'` passed 61 checks
  in four tests. The Direct3D 11 WARP preview with sample profiles went
  from 23 modules to 22. Four plant profiles gave two building names.
- `clang-format --dry-run --Werror src/library_window.cpp src/library_window.hpp src/installer.cpp tests/native_grid.cpp src/native_transformer.cpp`
  and `clang-tidy -p build/Release src/library_window.cpp src/installer.cpp src/native_transformer.cpp` passed.
- The game was running at the first installation check. After it closed,
  `Copy-Item` installed the combined update. `Get-FileHash` confirmed an
  unchanged INI and the same SHA-256 for the installed and Release DLLs,
  `B9E18925D8C4A12A5C47653649B7C5653D533F1720A401AD573BF0DEA1D19221`.
  The old DLL is in `build/backup-before-library-summary-6d799aa9`.
  All nine `heating_loader_test.exe` cases below passed with the Release
  build and again with both installed DLLs.

Pending in game. The owner checks the [filter and summary](building-modules.md#owner-test-in-a-disposable-republic)
in a disposable republic.

## Module Library, 26 December 2026

Framework `484e811` and Heating Rework `6c2052e`, both with local changes.
The Vanilla UI Extender header came from `6c55b3e`. The public C headers
and save formats did not change.

- Select [Module Library](building-modules.md#module-library) in the left
  sidebar. The button uses the game list icon and Vanilla UI Extender 1.21
  or later. The building section has a separate registration.
- The Library groups equipment by its registered category and connections
  by network. **All categories** has a heading for each group. The details
  show the compatible buildings. A shared module has one entry.
- Each time the window opens, it reads the registered equipment and grid
  profiles. The startup scan keeps valid connection definitions for both
  windows. The Library needs no site, inventory or order. It shows the
  limits of the profile. The installer checks the conditions at the site.
- Offline. The first `./scripts/verify.ps1` could not lock the shared
  vcpkg folder. With access to that folder, the command passed 33 of 33.
  Tests cover package publication, rejected data, shared equipment, limits,
  costs and a building with no bound type. After the change to categories,
  the same command passed 33 of 33 with checks for the category ID and label.
- SDK. The first `./scripts/verify.ps1 -Full -Preset Release` passed 48 of
  48 tests. Static analysis reported a possible copy of the building map.
  The cache now takes an rvalue reference. The second run passed 48 of 48
  tests. Its analysis reported compiler errors during the category changes.
  The separate check of `src/spot_overlay.cpp` and `src/library_window.cpp`
  with `clang-tidy -p build/Release` passed.
  The final `./scripts/verify.ps1 -Full -Preset Release` passed 48 of 48,
  formatting and static analysis. `./build/Release/mbf_native_grid_test.exe 'The library*'`
  passed 23 assertions in two tests.
  The mock tests cover sidebar registration, an absent icon, filtering,
  disabled connection families, an empty list, scrolling, resize and close.
- A local test program rendered the window with Direct3D 11 WARP and sample
  profiles. The category test showed 22 modules. A click on **Boilers**
  left the two expected modules. Before the category change, `cmake --build --preset Release`
  and `ctest --preset Release --output-on-failure --output-junit build/Release/tests.xml`
  passed 48 of 48. Both `clang-format --dry-run --Werror src/library_window.cpp`
  and `clang-tidy -p build/Release src/library_window.cpp` passed.
- Consumer. All nine cases passed with
  `../wrsr-heat-rework/build/Release/heating_loader_test.exe $case "$plugins/HeatingRework.dll" $framework`.
  The cases were `heating_first`, `framework_first`, `duplicate_equipment`,
  `invalid_settings`, `registration_only`, `auto_resume`, `trial_tools`,
  `wear_settings` and `old_wear`. The test used the installed Heating Rework
  0.34.0 and the Release build of ModularFramework. All nine cases passed
  again with both installed DLLs.
- Installation. With WRSR closed, `Copy-Item` replaced only the framework
  DLL in `tesmioloader/plugins`. `Get-FileHash` confirmed that the INI stayed
  unchanged and that the Release and installed DLLs have SHA-256
  `6D799AA9902BCD0EA490423C80F901C46D7A3ADE874C2D58A798AC8407262805`.
  The old DLL is in `build/backup-before-library-7943acef`.

Pending game check for the owner. Use the [Library test](building-modules.md#owner-test-in-a-disposable-republic).
The installed executable matches the supported SHA-256. The last loader log
shows Vanilla UI Extender 1.26.0. No game test of this change has run.

## Queue and construction cleanup, 26 December 2026

Framework `484e811` and Heating Rework `6c2052e`, both with local changes.
The public C headers and the save format did not change.

- The connection window reads the mixed queue once per refresh. The grid
  sorts references to the orders. A count no longer needs labels, icons or
  copies of recipes. Tests read the grid heads directly.
- The installation service searches the sorted list by site. When it must
  clear old waits or log records, it indexes the orders once by kind and
  generation. Planning and delivery use the same approval check.
- The [construction probe](construction.md#construction-office-diagnostic)
  controls office search messages and restart call stacks. Normal logs keep
  the bills, state changes and failures. The probe skips the building table
  between samples when no scan is due.
- Offline checks passed 33 of 33 with `./scripts/verify.ps1`. The two-building
  test adds sites in reverse order. The mixed queue test checks the order
  numbers and counts before and after cancellation.
- SDK checks passed 48 of 48 with `./scripts/verify.ps1 -Full -Preset Release`.
  The repair test checks that a restart keeps the supplied amounts with the
  probe off and on. After the extra site check, the Release test build and
  `ctest --preset Release` again passed 48 of 48.
- In Heating Rework, `ctest --preset Release --output-on-failure` passed
  135 of 135 with the new framework DLL. Both tests in
  `tools/observer/test_installation31.py` passed. `dumpbin /exports`
  showed the same three exports and ordinals as the installed DLL.
- Formatting and static analysis passed. With WRSR closed, the verified DLL
  replaced the old one. Backup in `build/backup-before-cleanup-20261226-081822`.
  The installed INI hash stayed the same. All nine paired tests with
  `heating_loader_test.exe` passed with both installed DLLs.
  Framework SHA-256 `7943ACEFF00F50DCAEAE15472DB47A000FDBA88CAF215B69229B419F765B6FFC`.

Pending game check for the owner. In a disposable republic, enable maintenance.
Queue a module and a connection at the same building. Cancel the waiting
order and check the remaining position and bill. Save and reload. Check
that supplied amounts stay the same. With the probe off, check that the
log has no office search details or restart call stacks. For a trace,
select the asset in the probe and restart the game before the next test.

## Materials of Construction Resources, 26 December 2026

Request: find the resources of all registered modules and enable them in the plugin Construction Resources.

- Before, a bill accepted only the nine native materials. Now it accepts each valid resource name. See
  [other materials](construction.md#other-materials).
- `TsmPluginStart` requests each non-native material one time. The sources are the bills and replacement bills of
  plugins, the recipes in the INI, the packages (before their commit), the connection settings and the
  `mbf.building.jsonc` files. Construction Resources closes its list before the world starts, so a later request is lost.
- The installer shows `(no delivery)` or `(unknown)` at a material. An unknown material refuses a paid order. A saved
  order with an unknown material waits and writes one log line.
- The repair cost leaves out a material that the offices do not deliver, so that it does not stop a reconstruction.
- The framework works without Construction Resources. The public C headers did not change.
- Offline. `./scripts/verify.ps1` passed 33 of 33. The four schema scripts passed.
- SDK. `./scripts/verify.ps1 -Full -Preset Release` passed 48 of 48, with formatting and static analysis.
- Mutation checks. The request buffer, the request at the package read, the refusal of an unknown material and the
  repair rule were disabled one at a time. A test failed in each case. The source was restored.
- DLL SHA-256 `7F77E6F213CBF1233629365F871799D707B052E6EB8E282008D7427A2521FBB8`.
- Revisions. Framework `b54c51a` with uncommitted changes. Construction Resources `14d0fd2` (0.4.0).
- Installed at 06:48 while the game was closed. The installed hash is correct. The INI did not change.
  Backup: `build/backup-before-construction-resources-20261226064834`.
- Start in the game at 06:59, read from the loader log. Two packages and nine building files were read, none
  rejected, in 14 ms. The world loaded, and the log has no framework error. No module of this installation has another
  material, so there was no request. Construction Resources enabled eight resources from its other sources. The request
  and the delivery are not verified in the game.
- Next, the owner test in a disposable republic:
  1. Add `,fabric:0.5` to the line `heating:plant.tank_control` in `[ModuleInstallation]`. Keep `fabric=0` in the
     settings of Construction Resources. Start the game.
  2. The log must show `requested construction resources: fabric` and `enabled resources:` with fabric.
  3. Order the module. The office must deliver fabric from its fabric row, and the module must become active.
  4. Set `Enabled=0` in Construction Resources. The installer must show `(no delivery)` at the fabric.
  5. Use a wrong material name. The installer must refuse the module with `Unknown material`.

## Free changes with maintenance off, 25 December 2026

Owner rule: with the maintenance setting of the game off, each installation, replacement and connection is free and
immediate. The cost of the module does not apply.

- Change. `grid::set_free` follows the setting every 250 ms. Paid connections use the immediate path. A change of the
  setting makes open dialogs stale. The installer shows `Immediate installation.`
- Existing orders complete without cost after 2 seconds with the setting off. The game clears +879 of a started job
  (1565E4 calls 179D70, which writes at 179DE3). This is not a lost order.
- A load keeps saved orders. If the setting cannot be read, the usual costs apply. The public C headers did not change.
  See [Maintenance off](construction.md#maintenance-off).
- Offline. `./scripts/verify.ps1` passed 32 of 32.
- SDK. `./scripts/verify.ps1 -Full -Preset Release` passed 45 of 45, with formatting and static analysis.
- Mutation check. Without the free state in `paid()`, `mbf_grid_test` failed. The source was restored.
- No test covers the changes in `native_transformer.cpp`. No game check.
- DLL SHA-256 `38B6C7705CD4627D146F54D07C8F21BFDF545392732C5603971D9FA0D10EF8C3`.
- Installed at 14:11 while the game was closed. The installed hash is correct. The INI did not change.
  Backup: `build/backup-before-maintenance-off-20261225141127`.
- Next: the [owner test](construction.md#maintenance-off).

## Orders with maintenance off, static check, 25 December 2026

Question: can module orders use offices, workers and deliveries when the game maintenance setting is off? No code
change. No game test. Static reading of the executable with SHA-256 `3EB4649C...`. Addresses are hexadecimal RVAs.

- The setting has more than 200 uses. The world object is static at A1EF20. Thus some code reads the setting at A1F504
  directly. A search for the offset +5E4 alone does not find these uses.
- Two checks are not the only barrier. Office assignment (17A638), the job tests (1C2A40, 1C2AB0, 1C2B20), the office
  scans (15EBB2, 15FED0, 1600AA), the delivery progress (165B76, 165D80, 1668EE, 166A6C, 166CA0), the workers (16C32D)
  and the work step (171A71) read the setting separately.
- The main update releases the job. At 1565E4 it reads the setting for a building with an active job. With the setting
  off, it calls 179D70. That function then reads +604, which is 1 for a completed building, and starts the release.
- Zero wear also blocks assignment at 17A653. The start (1C1A50) and the cleanup (1C2390) do not read the setting.
- Candidate: keep the native setting on and stop the growth of wear. Building wear grows in 1C0470 and machine wear in
  1C2980. The functions for vehicle wear are not known. The zero-wear check at 17A653 stays a problem.
- Decision of the owner: with maintenance off, all changes are free and immediate. The candidate is not in use.

## Removal with waste management off, 25 December 2026

Owner rule: with waste management off, a removal must not make waste and must not fail because of waste storage.

- Cause. The usual removal already obeyed the rule. A removal was denied before the read of the waste setting in two
  cases: the profile had no building type yet, or a linked plugin removed a module that is not in the profile.
- Change. These two cases succeed without a deposit when waste management is off. With waste management on, or with a
  setting that cannot be read, they stay denied. See [removal settings](native-waste.md#configure-module-removal).
- The public C headers did not change.
- Offline. `./scripts/verify.ps1` passed 32 of 32.
- SDK. `./scripts/verify.ps1 -Full -Preset Release` passed 44 of 44, with formatting and static analysis.
- Mutation check. The two cases always gave false. `mbf_grid_test` and `mbf_native_grid_test` failed. The source was
  restored.
- DLL SHA-256 `699C1EB0D29345FF84D09EE0FA0081B832AD0F9FB612EB96D82540BB33BB8F4E`.
- Installed at 12:55 while the game was closed. The INI did not change.
  Backup: `build/backup-before-waste-off-20261225125549`. No game check.

## New game on a map, 25 December 2026

Report: after the start of a campaign, the log showed `inventory rejected. Failed to resolve native save folder`. The
module window stayed blocked for the session.

- Cause. The native path of a new game is a map folder, for example `campaign_map`. The load accepted only
  `terrainblank`, `saved_last`, `terrain_reload` and `save/<name>`.
- Change. A path that is not a save folder or a reload folder starts with an empty inventory. The load stays blocked if
  the map folder contains `ModularFramework.inventory`, or if the path is empty. The rejection log now shows the path.
  See [storage](building-modules.md#storage). The save rules did not change.
- Offline. `./scripts/verify.ps1` passed 32 of 32.
- SDK. `./scripts/verify.ps1 -Full -Preset Release` passed 44 of 44, with formatting and static analysis.
- Mutation check. `map_template` gave false. `mbf_save_files_test` and `mbf_native_grid_test` failed. The source was
  restored.
- DLL SHA-256 `30CF1C40019D69AC27F98763790F3489DCEA88632E300ACAA16CB278D2D8A750`.
- Installed at 12:14 while the game was closed. The INI did not change.
  Backup: `build/backup-before-map-start-20261225121444`. No game check.

## Base production of a profile, 25 December 2026

Request: a power plant must give no output without modules, without a visible helper module.

- Cause. The only method was a module with a flat value of -1. The player saw it and could remove it.
- Change. A profile in `buildings.jsonc` has the optional field `baseProduction` from 0 to 1 (default 1). It is the
  start value of `mbf:production_rate` for both factors. See [profiles](profiles.md) and
  [native application](effects.md#native-application). A base other than 1 also installs the production hooks.
- While the module data is blocked, a building with such a base gets the base and not its native values.
- The public C headers did not change. A plugin profile has the base 1.
- Offline. `./scripts/verify.ps1` passed 32 of 32.
- SDK. `./scripts/verify.ps1 -Full -Preset Release` passed 44 of 44, with formatting and static analysis.
- Other checks. The four schema scripts passed.
- Mutation check. The blocked case ignored the base. `mbf_grid_test` failed. The source was restored.
- DLL SHA-256 `DF396FEDD673260FEB6BADF572D83C70AFB569915E7CE63CD7E8482918BB165E`.
- Installed at 11:52 while the game was closed. The INI did not change.
  Backup: `build/backup-before-base-production-20261225115244`.
- No game check. Open: the behaviour of a native power plant with the recipe amount 0.

## Machine wear repair costs, 25 December 2026

Owner rule: a module that follows native machine wear adds installation cost × wear × share to the machine
replacement bill. Only the building wear variant existed.

- Cause. The framework had only the C function `bindBuilding`, and it changed only job kind 18.
- Change. Equipment JSONC has the optional field `wear` with `input` (`machine` or `building`) and `repairShare`
  (default 0.25). A package or `loadEquipment` binds it when it publishes the equipment. A kind 19 bill gets only the
  machine modules with the machine wear from 1C31B0. A kind 18 bill gets only the building modules. The log shows
  `MBF repair cost machines`. See [repair costs](wear.md#repair-costs).
- The public C headers did not change. `bindBuilding` gives `MBF_DUPLICATE` for an ID with machine wear.
- The check of the machine wear bytes now also occurs without module construction.
- Limits. An older DLL rejects an equipment file with `wear`. Module orders get no extra cost. A change of the wear
  during an active machine replacement does not change its bill.
- Offline. `./scripts/verify.ps1` passed 32 of 32.
- SDK. `./scripts/verify.ps1 -Full -Preset Release` passed 44 of 44, with formatting and static analysis.
  The first run stopped: clang-tidy 16 crashed on an optional rule in `equipment.cpp`. The rule now uses `exempt`
  as the value for no binding.
- Other checks. The four schema scripts passed. `./scripts/binding-check.ps1` passed.
- Mutation check. The kind 19 path used the building wear. `mbf_native_machine_repair_test`
  failed. The preview had 6 workdays and not 7. The source was restored.
- DLL SHA-256 `60846A1B8B2970AB8FEB79560EE0BFF22E4B9C3A394AB38170AC2E6C8BF37A51`.
- Installed at 11:41 while the game was closed. DLL SHA-256
  `60846A1B8B2970AB8FEB79560EE0BFF22E4B9C3A394AB38170AC2E6C8BF37A51`. The INI did not change.
  Backup: `build/backup-before-machine-wear-20261225114129`.
- No game check.

## Reload through terrain_reload, 25 December 2026

Owner report: a new control house in a new save did not load its modules correctly. The log shows
`inventory blank terrain`, then `inventory capture refused` at the save, then
`inventory rejected. Failed to resolve native save folder. Native slot check failed` at the load.

- Cause. For a reload, the game (1.2.0.9, at 333DA1) sets the native path to `terrain_reload`, saves with 450F50,
  restores the old path and then loads `terrain_reload`. The framework accepted only `save/<name>` and
  `saved_last`. Thus it blocked all modules after the reload.
- Change. The save hook keeps one inventory in memory with the fingerprint of the saved files. The next load from
  `terrain_reload` uses it only if the fingerprint is equal. The framework writes no inventory file in this folder.
- The folder also receives extracted ZIP saves. Thus `terrain_reload` is never a new slot. Without a matching
  inventory, the modules stay blocked. A load from a different folder drops the kept inventory. A normal save
  does not change it, because the fingerprint protects it.
- The public interface did not change.
- Offline. `./scripts/verify.ps1` passed 32 of 32. The new fingerprint test failed when the comparison was removed.
- SDK. `./scripts/verify.ps1 -Full -Preset Release` passed 43 of 43, with formatting and static analysis.
  The native test uses a mock host. It covers a release between the save and the load, and a republic without
  buildings.
- Installed at 10:53 while the game was closed. DLL SHA-256
  `6C4BC2428E34FA79E181DCA4B505A3C96C93C69FDF004FAF7FF3530E9AF4AE75`. The INI did not change.
  Backup: `build/backup-before-reload-20261225105343`.
- No game check. Next, the owner makes a new republic, installs a module in a control house, lets
  the game reload, and checks the module and the log line `inventory kept for reload`.
- Known limit, ZIP saves (see the open defect in the autosave investigation). 450F50 changes the path after the
  hook read it. The hook logs `inventory skipped` and the archive has no inventory. A load of a ZIP save now logs
  `No kept inventory matches terrain_reload` and stays blocked, as before. This comes from disassembly and code
  reading. No ZIP save was tested in the game.
- Also not tested: a reload while `AUTOSAVE_TO_ZIP` is not 0.

## Wear increase replaced the module bill, 24 December 2026

Owner result with DLL `077F471B...`: on a worn building, a normal reconstruction replaced the active module job.

- Cause. 1C0470 calls 1C12F0 after a wear increase of one day or more. 1C12F0 calculates the bill of an active job
  of kind 18 again. It changed the module bill, and the framework stopped the order. The log shows this two times for
  building 43. This probably also explains the earlier lost orders with an unknown cause.
- Correction. A hook on 1C12F0 keeps the bill of an active module order. The log shows `bill kept after wear increase`.
  If the binding is not correct, module construction is disabled. See
  [Wear during an active order](construction.md#wear-during-an-active-order).
- Second defect. A boiler order ended with 7.99998 of 8 workdays and was lost. The framework now uses the game limit
  of 0.9999 for workdays. Materials stay exact.
- The public interface did not change. Base ec675b4 and Heating Rework fc5c42c or later, with local changes.
- Offline. `./scripts/verify.ps1` passed 32 of 32. The new wear test failed without the hook.
- SDK. `./scripts/verify.ps1 -Preset Release -Full` passed 43 of 43, with formatting and static analysis.
  `./scripts/binding-check.ps1` passed. A separate check found the two new patterns in the game file.
- Consumer. The Heating Rework `ctest --test-dir build/Release -j 6` passed 134 of 134. It was not built again.
- Installed at 20:43 while the game was closed. DLL SHA-256
  `585607BCD55930D5BCD5E40E83EDF5D93ABC43DCD08876D54622DF32DE950086`. The INI did not change.
  Backup: `build/backup-before-wear-bill-20261224204333`.
- Known limit. A wear increase during an ordinary reconstruction can remove the extra repair cost of modules.
- Not tested. No in-game check.
- Next, the owner does step 10 of the queue test in [construction](construction.md#owner-test-in-a-disposable-republic).

## Replace an installed module, 24 December 2026

Owner decisions: replacement only, without levels. A module can replace any module of the same slot group. The full
bill of the new module applies, or a separate bill from the author. Without levels, a separate bill belongs to a pair
of modules. Heating Rework gets the function at the same time. See [Replace a module](building-modules.md#replace-a-module).

- Interface. `mbfReplacement(api)` is an optional tail of construction v1 with `configureReplacement`. The version of
  the framework is 0.2.0. JSONC profiles have the optional field `replacements` in a module.
- Order. The old module stays active until the order is complete. The first cell does not change. The new module
  has a new serial and full condition. A replacement can join the queue. Removal still waits for the queue.
- Dependencies. A replacement is refused if another module then loses a dependency. The last boiler can now be
  replaced directly.
- Waste. The old module goes to the bin one time, at the exchange. With a full bin, a completed order waits and tries
  again. The inventory service now also puts the old item of a linked replacement in the bin.
- Save. Only a save with a replacement order uses `MBFI3`. An older DLL cannot load that save.
- Window. A click on a module card opens the popup with **Replace**, **Remove** and **Cancel**.
- Base ec675b4 and Heating Rework fc5c42c, both with local changes.
- Offline. `./scripts/verify.ps1` passed 32 of 32 tests. The four schema scripts passed.
- SDK. `./scripts/verify.ps1 -Preset Release -Full` passed 43 of 43, with formatting and static analysis.
  `./scripts/binding-check.ps1` passed.
- Changed tests. In `tests/native_grid.cpp`, the popup title and two button positions are different.
- Consumer. The Heating Rework `./scripts/verify.ps1 -Full -Preset Release` built against this version and passed
  132 of 132. This includes the pipe and icon work of other sessions.
- Installed at 18:51 while the game was closed. DLL SHA-256
  `077F471B1A3F08797BF61F4F7A06DC89EEADCCAAE038DA446A93E55000829130`. The INI did not change.
  Backup: `build/backup-before-replacement-20261224185107`.
- Not tested. No in-game check. No automatic test covers the bin check before a linked replacement with a mock bin,
  the full path from the window to Heating Rework, or a replacement in a mirrored building.
- Next, the owner does the
  [replacement test](building-modules.md#owner-test-for-replacement-in-a-disposable-republic).

## Required modules cannot be removed, 24 December 2026

Owner result with DLL `21210E79...`: the package test works in the game. The log shows 3 profiles, the
installation of `mbfpkg:boost` and `mbfpkg:control`, and a load without inactive modules.

- Defect found by the owner. The player could remove the boost while the control was installed. The grid
  checked dependencies only at installation.
- Owner decision. The player cannot remove a module while another installed module depends on it. This
  applies to JSONC requirements and to `requiredCategory`. The dialog shows **Required by** and the module.
- Changed behaviour in Heating Rework. The efficiency module blocks the removal of the last boiler. To
  exchange that boiler, install the new boiler first. This replaces the earlier rule that the last boiler can go.
- The public interface did not change. Base ec675b4 and Heating Rework fc5c42c, both with local changes.
- Offline. `./scripts/verify.ps1` passed 32 of 32 tests. The new test failed on the old code.
- SDK. `./scripts/verify.ps1 -Preset Release -Full` passed 43 of 43, with formatting and static analysis.
- Consumer. The Heating Rework `ctest --test-dir build/Release -j 6` ran. The same 8 damaged programs did not
  start (BAD_COMMAND). No other test failed. The consumer was not built for this change.
- Installed at 18:08 while the game was closed. DLL SHA-256
  `C137792499C83C8AF14177C5FAC70754CFCEEEBB7E2E48701555E0C0E3BB8DA9`. The INI did not change.
  Backup: `build/backup-before-dependency-removal-20261224180839`.
- Limits. Two modules that depend only on each other can block each other until the player installs another
  suitable module. No known module does this. `EquipmentPanel` for consumer plugins has no such check.
- In game. On 25 December 2026 the owner reported that the removal rule works. The report does not name the DLL.
- Next, the owner does steps 11 to 13 of [the package test](package-scan.md#owner-test-procedure).

## Module installation queue, 24 December 2026

Owner decision: the framework manages one queue for each building. The active job finishes first. Then the
order is: building reconstruction, machine replacement, queued modules. See
[Installation queue](construction.md#installation-queue). The public interface did not change.

- Queue. Module orders and connection orders share it. The slots show **Queued N** and a cancel icon.
  A save keeps the order. Connection orders use the new `MBFC2` part. The framework also reads `MBFC1`.
- Priority. The game keeps no repair request. Its offices scan each 30 or 90 seconds. The next module waits
  while an office wants the building and has not scanned. The limit is 240 seconds without pauses.
  The game starts the job with the higher wear. For a building with a queue, the framework changes
  machine replacement to reconstruction if the assigned office also wants reconstruction.
- Changed behaviour. A busy building or disabled maintenance makes an order wait. Before, the order stopped.
- Base ec675b4 with local changes. The tree also contains the mirrored-building change.
- Offline. `./scripts/verify.ps1` passed 32 of 32 tests.
- SDK. `./scripts/verify.ps1 -Preset Release -Full` passed 43 of 43, with formatting and static analysis.
  `./scripts/binding-check.ps1` found 10 of 10 patterns.
- Consumer. The Heating Rework `ctest --test-dir build/Release -j 8` passed 123 of 131. The other 8 programs did
  not start. Their files contain only zeros after an interrupted Heating Rework build at 13:18. Build them
  and repeat the tests. The consumer was not built for this change.
- Installed at 13:21 while the game was closed. DLL SHA-256
  `21210E790A1071D012DC88FEEA5E6E8C56CF6B7924210788BCDB9DAD07DDAFF6`. The INI did not change.
  Backup: `build/backup-before-module-queue-20261224132141`.
- Not tested. No in-game check of the queue. No automatic test calls `transformer_view` or
  `activate_connection`. The cause of the lost orders below is still unknown.
- Next, the owner does the owner test of the queue.

## Mirrored buildings have a different name, 24 December 2026

Corrected in the code. No in-game check.

- The game makes a second definition for a building and names it `MIRRORZ_` plus the full name, for
  example `MIRRORZ_3345767237/Smallcov`. The parser at 1267F0 does this. Saves keep the prefixed name.
- Defect. All framework lookups used the exact name. A mirrored building got no profile, no modules, no
  effects and no connection spots, unless a plugin registered the prefixed name.
- Geometry. The game negates local Z of each port position, direction point and attachment point
  in the list at definition +300 (134B30 to 134C14). It keeps the port order. It exchanges the
  input and output flags only for one-way ports of kind 1, which the framework does not add.
- Correction. Profile and production source lookups try the exact name, then the name without the
  prefix. Registration and duplicate checks stay exact. A mirrored building uses the building file
  of the usual building with local Z negated. Sites, anchors, saves and callbacks keep the full name.
- Offline. `./scripts/verify.ps1` passed 32 of 32 tests.
- SDK. `./scripts/verify.ps1 -Preset Release -Full` passed 43 of 43 tests, but the script stopped at the
  formatting check of `tests/maintenance_turn.cpp`, a file of the parallel queue work. Static analysis
  of the changed sources passed separately. The entry of the queue work gives the combined result.
- Combined tree, reported by the queue session: 32 of 32 and 43 of 43, with formatting and static analysis.
- Consumer. 123 of 131 Heating Rework tests passed. 8 programs did not start, because an interrupted
  build left damaged files. Run them again after a Heating Rework build.
- Installed at 13:21 with the queue work. DLL SHA-256 `21210E79...`. The installed hash was checked again.
- Not tested. No automatic test covers the file search for a mirrored Workshop building.
- Limit. The inventory scan ignores names of 64 bytes or more. The prefix uses 8 bytes. Thus a usual
  name of 56 bytes or more does not work when mirrored.
- Next, the owner places a mirrored test building with connection spots. Compare the markers with the
  model, install a connection, connect a line, save and load.

## Order overlay on the slot, 24 December 2026

Owner decision: an overlay on the affected slot replaces the buttons on the **Modules** heading.
A click opens the reconstruction window. See [Order overlay](construction.md#order-overlay-on-the-slot).

- In game, DLL `BD50A0DD...`. The owner reported that the buttons work. The log shows an order funded
  with rubles and activated at 12:27, and the start of a second order in the same slot at 12:28.
  The log ended before the second order completed. No restart or lost line was recorded.
- The framework no longer contains code for funding, prices or cancellation. Two vanilla call sites remain.
- Offline. `./scripts/verify.ps1` passed 31 of 31 tests.
- SDK. `./scripts/verify.ps1 -Preset Release -Full` passed 40 of 40, with formatting and static analysis.
  `./scripts/binding-check.ps1` found 2 of 2 patterns.
- Consumer. The Heating Rework `ctest --test-dir build/Release -j 8` passed 130 of 130. It was not
  built again. The public interface did not change.
- Installed at 12:38 while the game was closed. DLL SHA-256
  `96AAD5EA3E0BB579DEB4E8361F7F00B2A078E258B12B12EC6CD0AB3D4AAA8488`. The INI did not change.
  Backup: `build/backup-before-slot-overlay-20261224123809`.
- Not tested. No automatic test covers the overlay cell of a connection order. The overlay has no
  in-game check. The zero wear start has no in-game check.
- Next, the owner does the overlay test.

## Lost and waiting module orders, 24 December 2026

Owner test with DLL `C581B990...`. The first order in building 43 was correct: the buttons
showed, the ruble funding worked, the order completed and the module activated (12:01).

- Defect 1. The second order started at 12:02:00 and stopped at 12:03:01 with `native order
  cancelled or changed`. The buttons disappeared. Republic MCP showed an active type 18 job with an
  ordinary reconstruction bill of 29.9 workdays. The game caller that replaced the bill is not known.
  Building 44 showed the same result at 11:42.
- Correction 1. If the game starts an active order again through 1C1A50, the framework keeps the
  module bill and the supplied amounts. The log shows `bill kept after native restart` and
  the callers. A lost order writes `MBF installation lost` with the job data.
- Defect 2. An order stayed queued at zero wear. New wear collects in +EB8 while the building
  operates. It moves to +EC8 at certain times, for example during a save. The order read only +EC8.
- Correction 2. The order starts if +EC8 or +EB8 is positive. If both are zero, it starts after
  5 seconds. The framework does not write the wear.
- Offline. `./scripts/verify.ps1` passed 31 of 31 tests. The restart test failed with the old code.
- SDK. `./scripts/verify.ps1 -Preset Release -Full` passed 40 of 40, with formatting and static
  analysis. `./scripts/binding-check.ps1` found 10 of 10 patterns.
- Consumer. The Heating Rework `ctest --test-dir build/Release -j 12` passed 129 of 129. It was not
  built again. The public interface did not change.
- Installed at 12:19 while the game was closed. DLL SHA-256
  `BD50A0DD845D7470577044ECF9150C7130FE31C5A312C72E47A6D695F76B3C1D`. The INI did not change.
  Backup: `build/backup-before-order-fixes-20261224121932`.
- Pending. No in-game check of the two corrections. Check also the office assignment after a start at
  zero wear. The game refuses an office until the wear is more than zero.
- Next, the owner installs two modules, one after the other, in the same building. If an order
  stops, read the `lost` and `restart callers` lines.

## Order buttons correction, 24 December 2026

The owner saw no buttons on the Modules heading. Game log, 11:38: `order buttons disabled. Native
binding unavailable`. DLL `A7F897CE...`.

- Cause. The pattern for 7B28D7 in `src/native_actions.cpp` had two wrong bytes. The unit test had
  the same wrong bytes, thus it passed. The review did not find the error.
- Corrected. All 10 patterns agree with the game file. The new `./scripts/binding-check.ps1` makes this
  comparison. The log line now names the call site that fails.
- Offline. `./scripts/verify.ps1` passed 31 of 31 tests.
- SDK. `./scripts/verify.ps1 -Preset Release -Full` passed 40 of 40 tests, formatting and static analysis.
- Release DLL SHA-256 `C581B990B6D4DB36A5DF0F6F405D527455401013E7DB24D1D516AD8EFD71707B`.
- Consumer. The Heating Rework `ctest --test-dir build/Release -j 12` passed 128 of 128.
- Installed on 24 December 2026 at 11:53. The game was closed. The INI did not change.
  The previous DLL is in `build/backup-before-button-fix-20261224115300`.
- Pending. No in-game check of the buttons.
- Open question. The boiler order of building 44 started at 11:42:18 and stopped at 11:42:33 with
  `native order cancelled or changed`. Later the building had an ordinary reconstruction of 29.4
  workdays. The log does not show if the owner cancelled the order.
- Next, the owner repeats the button test.

## Construction cost for connection modules, 24 December 2026

Owner decision: the 16 connection modules stay in the framework and have a default
construction cost. A mod can change it, or make it free and immediate.
See [Construction cost](connection-types.md#construction-cost).

- `connectionCosts` in `mbf.building.jsonc` has priority over the module ID key in
  `[ModuleInstallation]`. The default values are estimates. `FREE` and
  `ModuleConstruction=0` keep the immediate installation.
- A paid installation uses a construction office. A building can have one order in
  total. Orders are saved in an `MBFC1` part in front of the grid data. A save without
  an order does not change. An older DLL cannot load a save with an open connection order.
- The order buttons of the **Modules** heading also apply to connection orders.
- Offline. `./scripts/verify.ps1` passed 31 of 31. All 8 building examples passed
  `mbf_validate --building` and the schema test.
- SDK. `./scripts/verify.ps1 -Preset Release -Full` passed 40 of 40, with formatting
  and static analysis. The public headers did not change. No consumer build was run.
- Consumer. The Heating Rework `ctest --test-dir build/Release -j 12` passed 128 of 128 after the
  merge. The consumer was not built again.
- Installed while the game was closed. DLL SHA-256
  A7F897CEBA16C1FC577F735BEE0970DA375475B975CE139FDF210A34DC5E0CE9.
  Backup: `build/install-backup-20261224112417`. The settings did not change.
- Pending. No test runs the native code of connection orders. The owner must do the
  owner test in the same document.

## Order buttons on the Modules heading, 24 December 2026

The owner asked for the vanilla construction buttons on the Modules heading. While a module
order is active, the heading shows: open reconstruction window, fund with rubles, fund with
dollars. After funding, cancel contract replaces the two fund buttons.
See [the buttons](construction.md#buttons-on-the-modules-heading). The public interface did not change.

- Code. `src/native_actions.cpp` draws the buttons. `src/native_canvas.hpp` has the draw helper from
  `src/native_grid.cpp`. `module_order_active` is in `src/native_installation.cpp`.
- Rules. Prices, tooltips and limits are those of vanilla. If a vanilla call site is different, only
  the buttons are disabled.
- Framework base ec675b4 and Heating Rework base fc5c42c, both with local changes.
- Offline. `./scripts/verify.ps1` passed 30 of 30 tests.
- SDK. `./scripts/verify.ps1 -Preset Release -Full` passed 39 of 39 tests, formatting and
  static analysis. The new test uses mock native functions.
- Consumer. `ctest --test-dir build/Release -j 6` passed 128 of 128. The consumer was not built again.
- Installed on 24 December 2026 at 11:10. The game was closed. The INI did not change.
  The previous DLL is in `build/backup-before-order-buttons-20261224111029`.
  Release DLL SHA-256 `FD95502AAB015B8425158259FEC3846BF8D7ED5CDF12954D9A085A67D65132D6`.
- Limits. The buttons do not show while the Modules section is collapsed. The UI extender does not
  call the framework for a collapsed section. The power connection view has no buttons.
- Pending. No in-game check. Check the tooltips and the button positions first.
- Next, the owner does [the button test](construction.md#owner-test-in-a-disposable-republic-1).

## Autosave investigation, 24 December 2026

Investigation only. No code change, no build and no installation. The installed DLL was `C581B990...`.

- Passed in the game, folder autosaves. `autosave1` loaded at 12:01:07 with 5 supported buildings and
  0 inactive records. The game then wrote `autosave2` at 12:03:53. The log shows `inventory saved in autosave2`.
- Passed offline. The checksum, folder, content digest and timestamps matched in all 19 inventory files,
  which include `autosave1` to `autosave5`.
- Native path. The routine at 333975 writes `save/autosave%d` to world +A20 before it calls 450F50 at
  3339C9, then restores the previous path. Thus a new republic without a manual save also has a valid path.
- Open defect, ZIP saves. If `AUTOSAVE_TO_ZIP` is not 0, 450F50 changes the path to `terrain_reload`,
  writes the files there and makes the archive before it returns. No monitored folder changes, so the hook
  logs `inventory skipped` and the archive has no inventory. Manual ZIP saves use the same flag (+14DEE).
  This comes from disassembly. No ZIP save was tested in the game. The setting is 0 on the owner's computer.
- Next, the owner selects a ZIP solution: a warning, or an inventory file for each archive.

## First in-game check of the package scan, 24 December 2026

The owner ran the game with DLL `F3789634...` and `PackageScan=1`. Source: `tesmioloader.log`,
07:44 to 07:49. The game was still open.

- Passed. The game started with item 9100000036, which has no building. The log has no game error for it.
- Passed. The scan read 1 package and rejected 0. The commit occurred at the first world
  initialization, 07:45:08: 3 equipment definitions and 1 profile.
- Passed. The save `autosave4` loaded at 07:47:19 with 74 buildings, 3 supported and 0 inactive records.
- Not tested. The log has no module installation, no save and no placeholder.
- Test package defect. The profile uses `brick_factory`. The log shows build tooltips only for
  `brick_factory_v2` and `DLC3_brick_factory_small`. A profile applies to one exact asset name, so
  these two buildings get no package modules.
- Corrected. `scripts/package-test.ps1` now makes profiles for `brick_factory`, `brick_factory_v2` and
  `DLC3_brick_factory_small`. `mbf_validate` accepted 3 equipment definitions and 3 profiles.
  `-Force` replaces an installed test item.
- Installed on 24 December 2026 with `./scripts/package-test.ps1 -Install -Force`. The game was closed.
  `mbf_validate` accepted the installed files. They are the same as the build output.
- Next, the owner repeats the test from step 3 of the owner test procedure.

## Save protection, JSONC building profiles and package scan, 24 December 2026

The owner approved this order: save protection, building profiles, package scan. The public
interface did not change. See [the package scan](package-scan.md) and [profiles](profiles.md).

- Save protection. A missing or changed module becomes an inactive placeholder. A building
  without a profile keeps its records in each new save. Paid orders of missing modules stay
  in the save data. Before, one unknown module blocked the inventory of the full republic.
- Load correction. A save with a started order is no longer rejected if the building list is
  still empty at the first check. No test covers this native code.
- Profiles. `buildings` in the manifest gives JSONC profiles. `type` is optional.
  `mbf_validate` checks full packages.
- Package scan. `PackageScan=1` loads `<item>/mbf/manifest.jsonc` from `workshop_wip` and
  the Workshop folder. The default is 0. Registration occurs at the first world initialization.
  `DisabledPackages` gives the package IDs that must not load.
- Framework base 0c025b7 and Heating Rework base 80f93cd, both with local changes.
- Offline. `./scripts/verify.ps1` passed 30 of 30 tests. The three schema scripts passed.
- SDK. `./scripts/verify.ps1 -Preset Release -Full` passed 38 of 38 tests, formatting and
  static analysis.
- Consumer. `ctest --test-dir build/Release -j 6` passed 122 of 122 with the new DLL.
- Installed on 24 December 2026 at 07:38. The game was closed. The INI did not change.
  The previous DLL is in `build/backup-before-package-scan-20261224073848`.
  Release DLL SHA-256 `F37896341B6E6BD6C8ED16CB40B4232D5BC0D48EB8604F505D119D3596004B6D`.
- Limits. If a full package is missing, its building has no module window, so placeholders are
  not visible there. A started order can be lost if module construction was off for a time.
  An older DLL can reject a save with inactive records.
- Pending. No in-game check of these changes. Steam retention of the `mbf` folder is unknown.
- Next, the owner does [the package test](package-scan.md#owner-test-procedure).
## JSONC rules in the module grid and load diagnostics, 24 December 2026

Two defects in the use of equipment files are corrected. The public interface did not change.

- Grid. A new module choice now obeys `excludes`, `exclusiveGroup`, `installation` and the
  registered `limit`. The lower of the plugin limit and the registered limit applies. The
  installer shows the reason. Before, only the plugin limit applied.
- Saves. Saved modules, linked inventories and paid orders use the placement rules only.
  The new rules cannot reject an existing save.
- Properties. A linked inventory supplies its conditions to the grid. An unlinked inventory
  has no properties, thus a property condition blocks the installation.
- Diagnostics. A failed `loadEquipment` call writes the owner, line, column and reason to the
  loader log. The return codes did not change.
- Installer text. Reasons can contain non-ASCII characters. Long reasons wrap and clip.
- Framework base 0c025b7 and Heating Rework base 80f93cd, both with local changes.
- Offline. `./scripts/verify.ps1` passed 26 of 26 tests.
- SDK. `./scripts/verify.ps1 -Preset Release -Full` passed 34 of 34 tests, formatting and
  static analysis. With the old code, `mbf_grid_test` and `mbf_sdk_test` failed the new checks.
- Consumer. `ctest --test-dir build/Release -j 4` passed 121 of 121 with the new DLL.
- Installed on 24 December 2026 at 06:06. The game was closed. The INI did not change.
  The previous DLL is in `build/backup-before-jsonc-rules-20261224060618`.
  Release DLL SHA-256 `678095D007750D381C6BF86A7758802EF3EC7994ED62812416170F68375BFA20`.
- Pending. No in-game check of the rules, the reason text or its font. An open installer
  window keeps old availability after a condition changes. The installation is then refused.
  A second module of the same type in an `exclusiveGroup` shows a conflict with its own name.
- Next, the owner reviews the [package scan plan](package-scan.md). A missing module definition
  blocks the module inventory of the full republic. Correct this before the scan.

## Module production effects connected to the hooks, 24 December 2026

`mbf:production_rate` now changes the native production. Each effect must have the
field `electricity` with `scale` or `keep`. See [native application](effects.md#native-application).

- Owner decision. The field is mandatory. Only the modules with `scale` change the electricity.
  The choice does not include the electricity for each worker.
- Interface. `mbfProductionEffects(api)` is an optional tail of effects v1 with
  `registerProduction`. `registerModifier` returns MBF_DENIED for this property.
  JSONC files with a production effect and no `electricity` field are now invalid.
- Native. MINES has one more hook at 0x18FB60 for the electricity entry.
- Test option. `ProductionTest` (default 0) adds three test modules to six vanilla assets.
- Framework base 0c025b7 and Heating Rework base 80f93cd, both with local changes.
- Offline. `./scripts/verify.ps1` passed 26 of 26 tests. `./tests/equipment_schema.ps1` passed.
- SDK. `./scripts/verify.ps1 -Preset Release -Full` passed 34 of 34 tests,
  formatting and static analysis. No automated test covers the lookup of the
  building in `native_section.cpp` or `ProductionTest=1` through the plugin entry points.
- Consumer. The Heating Rework `./scripts/verify.ps1` passed 48 of 48.
  `cmake --build --preset Release` and `ctest --test-dir build/Release -j 4` passed 121 of
  121 with the new DLL. The first run had a segmentation fault in
  `heating_paired_recovery`. The test kept its host table on the stack, but the
  loader keeps the table for the process. The test uses a static table now.
  The test and `docs/effect-authors.md` use the new field.
- In game. The loader log of 24 December 2026 at 05:30 shows `production features=15` with the
  previous DLL. This confirms the start of the earlier hooks only.
- Installed on 24 December 2026 at 05:46. The game was closed. The INI did not change.
  The previous DLL is in `build/backup-before-effects-adapter-20261224054634`.
  Release DLL SHA-256 `0E334095019DE12EFB4DDE187EF8FB6AF3D329F4C02D21C0B47D5BB32B6CE552`.
- Next, the owner adds `ProductionTest=1` to the installed INI and does
  [the test](effects.md#owner-test). The water wells have no hook.

## Production hooks for treatment plants and mines, 23 December 2026

The [production interface](effects.md#recipe-scaling-of-one-building) has two new
feature bits, TREATMENT (4) and MINES (8). MBF_PRODUCTION_VERSION stays 1
because no structure changed. The woodcutting post and the water wells keep
their native values.

- Framework base 0c025b7 and Heating Rework base 80f93cd, both with local
  changes.
- Offline. `./scripts/verify.ps1` passed 25 of 25 tests.
- SDK. `./scripts/verify.ps1 -Preset Release -Full` passed 33 of 33 tests,
  formatting and static analysis. The tests use synthetic data. No unit test covers the
  return address check of the treatment hook.
- The entry bytes and the three calls agree with the game file.
- Consumer. The Heating Rework `./scripts/verify.ps1` passed 48 of 48.
  `ctest --test-dir build/Release -j 4` passed 121 of 121 with the new DLL.
- Installed on 23 December 2026 at 21:57. The game was closed. The INI did
  not change. The previous DLL is in
  `build/backup-before-production-20261223215745`. Release DLL SHA-256
  `B0793F841E63129099BBC1F623879CBD2FF7D36AB16A4568F6929D42323E1240`.
- Pending. No mod registers a treatment plant or a mine. The owner can check only
  the start now. The log must show `production features=15`, and Test 35 of
  Heating Rework must give the same results as before. The effect on treatment plants and mines
  needs a source.
- Next, the owner decides the open points for the electricity field. Then connect
  `mbf:production_rate` to these hooks, and add the water wells.

## Storage buildings for the flow test, 23 December 2026

The owner asked for a test building with storage. `scripts/storage-test.ps1` makes
the private item 9100000035 with three buildings: storage, water and sewage. See the
[flow test](connection-types.md#resource-flow-test). No framework code changed.

- `mbf_validate --building` and `Test-Json` accepted the three new spot files.
- The buildings have no game check yet. Heating and steam have no storage test.

## Production study, 23 December 2026

A static study of build 26953348 found the native production code for all
types in scope. See the [production study](production-study.md). The owner moved
the woodcutting post to a later time.

- The present hook covers electronics factories and power plants, with the
  electricity output. Treatment plants and mines need small additions.
  Water wells need a new method because they have no recipe call.
- Correction. The present hook already increases `CONSUMPTION_PER_SECOND`
  for factories. The earlier notes said that it did not.
- Documents only. No source, interface, schema or DLL change. No build, test
  run or game check. The tool is `build/production-study/wd.py`.
- Next, the owner decides the open points for the electricity field. Then add the hooks
  for treatment plants and mines, and after that the water wells.

## Production scope and electricity rule, 23 December 2026

The owner selected the next building types for production scaling: water and
sewage treatment, mines, water wells, power plants and electronics factories.
Production lines can follow later. Farms and scrapyards are not in scope.
The module specifies if electricity consumption increases linearly. See
[design](design.md#effect-integration) and
[effects](effects.md#electricity-consumption).

- A scan of the 489 vanilla building files gave the types with production values.
- Documents only. No source, interface, schema or DLL change. No build or test run.
- Next, find the tick function of the water wells. Then confirm the recipe
  calls for treatment plants and mines in the disassembly.

## Spot selection and exact removal, 23 December 2026

The owner tested the general connection modules. The loader log shows 11
verified installations and no failure. Fluid input, fluid output and bulk
output had complete lines. The owner then reported that a line at spot 7 blocked the
removal of other modules, and asked for spot selection in the game view.

- Each module now belongs to one spot. The player clicks the spot in the game
  view. The panel highlights the spot of an installed module.
- The adapter can move a connected last port and correct its index in the
  network node. See [the evidence](connection-types.md#move-a-connected-port).
- Offline. `./scripts/verify.ps1` passed 25 of 25 tests.
- SDK. The first `./scripts/verify.ps1 -Preset Release -Full` run had two static
  analysis findings. After the correction, two runs passed 33 of 33 tests,
  formatting and static analysis. `mbf_transformer_test` passed 85088
  assertions in 23 cases. `mbf_validate --building` accepted all five examples.
- Framework base 0c025b7 with local changes. No public interface change and no
  consumer build. `grid.cpp` and `grid.hpp` did not change.
- Installed on 23 December 2026. The owner reported the installation. A check at
  21:40 confirmed SHA-256
  `5D36EA1FB3C8F24DFC26647BB2A68DF6F6BB3336008D7D4EC5C77DB7E8A2F085`.
  The installed settings file is older than this build. The loader log shows
  `MBF connection overlay ready` and `MBF transformer test ready`.
  A copy of the DLL is in `build/spot-selection`.
- In-game test on 23 December 2026. The owner reported that installation,
  removal, the block for a connected port, reload and demolition work. The
  loader log shows 17 verified changes and one connected move (spot 7, index 11
  to 4). A reload followed. No change failed and none was refused. The first list
  of changes was on the test building, and four more were on the yard.
- Not reported: demolition of the line of the moved port, planned lines, the edge
  arrow, other screen sizes and the family settings. Steam output and sewage
  output were never installed. No resource flow was tested.

## Module cost in the reconstruction bill, 23 December 2026

A building reconstruction now costs more if the building has worn modules
that follow building wear. The extra cost is installation cost × wear × share.
See [repair costs](wear.md#repair-costs). `mbf/wear.h` has the new optional
table `MbfWearRulesApi` (version 1) with `bindBuilding`. MBF_API_VERSION
stays 2. The save format did not change. Heating Rework 0.32.0 is the first
consumer and uses a share of 25%.

- Static analysis of build 26953348: 1C0A30 builds the bill for the real
  start (1C1AFC) and for the preview window (7F5E9E). There are no other
  direct callers. The framework adds the cost after the native result, so
  both show the same total. Any error keeps the native bill.
- Module orders and machine replacement get no extra cost.
- `ModuleConstruction=0` also supports the extra cost.
- Framework base 0c025b7 and Heating Rework base 80f93cd, both with local
  changes, including the general connection modules of the next section.
- Offline. `./scripts/verify.ps1` passed 25 of 25.
- SDK. `./scripts/verify.ps1 -Preset Release -Full` passed 33 of 33 tests,
  formatting and static analysis. The tests use synthetic game memory.
- Consumer. The Heating Rework Release run passed 121 of 121 tests.
- Installed on 23 December 2026 at 21:00 with the game closed and Heating
  Rework 0.32.0. The INI files did not change. SHA-256
  `EB49111ADC70B1CEB4AD8AFA6DE692571C45A83527BA85CC087922D1984FA677`.
  Backup: `D:/dev/wrsr-heat-rework/build/wear-install/installed-before-20261223210035`.
- Done. The owner accepted the feature on 23 December 2026. At 20.3943% wear,
  4 standard boilers added 1.63154 workdays and 0.407886 t of steel to the
  native bill. The office delivered the full bill and the wear went to 0.
  A reload during a reconstruction was not tested.
## General connection modules, 23 December 2026

The adapter now supports 16 types in place of MV and HV only. The building file
has a new `connections` list. See [connection types](connection-types.md).
Existing files keep their result. The public C interface did not change.
The framework blocks new ports on buildings with cableway ports.

- Framework base 0c025b7 with local changes. No consumer build for this change.
- Offline. `./scripts/verify.ps1` passed 25 of 25 tests.
- SDK. `./scripts/verify.ps1 -Preset Release -Full` passed 31 of 31 tests,
  formatting and static analysis. A second run gave the same result.
  `./build/Release/mbf_transformer_test.exe` passed 123248 assertions in 16
  cases. `mbf_validate --building` and `Test-Json` accepted all five examples.
- Assets. `./scripts/transformer-test.ps1 -Connections` generated item
  9100000034. It is installed in `workshop_wip` for the owner test.
- Installed on 23 December 2026 at 21:00 as part of the DLL of the section
  above (`EB49111A...`). `mbf_transformer_test` passed 123248 assertions in 16 cases
  after the merge. The first build of this section
  (`6572E1C20DF8501414106097EDC60F95A16584D63B09BD08B88F44CC45F869F6`)
  is in `build/connection-types`. It was not installed.
- Republic MCP confirmed the kinds for water and sewage on free ports. Steam
  was absent. No game check of the new modules has occurred.
- Next, do the
  [owner test](connection-types.md#owner-test-for-the-modules).

## Connection types beyond power, 23 December 2026

The owner requires module connections for heating, steam, water, sewage and
dry bulk. The mod author decides where to use them. Conveyors and general
fluids use the same native code. See [connection types](connection-types.md).
The owner also reported good results from the first game tests of the
transformer modules. The report did not name the steps or the DLL. The
[owner test](transformer-ports.md#owner-test) stays open.

- Static analysis of build 26953348 gave the kind and direction flags of
  eight types. A second script confirmed the masks 1B9A50 and 191850, the
  height rule, the count check and the code for pipe, steam, conveyor and bulk.
- Republic MCP read the running game without changes. It confirmed kinds
  4, 6, 11, 12 and 16. Steam, water and sewage were absent. Only power and
  heating had connected ports.
- Framework base 0c025b7 with local changes. No source, interface, schema
  or DLL change. No build or test run.
- Next, the owner prepares the [missing connections](connection-types.md#owner-test-for-the-missing-evidence).

## Building wear interface, 23 December 2026

Added [mbf/wear.h](../include/mbf/wear.h) (version 1), the service in
`src/building_wear.cpp` and the native reader in `src/native_wear.cpp`.
MBF_API_VERSION stays 2. A consumer can read the structural wear of a
building that it has just found. See [wear](wear.md#read-building-wear).
Heating Rework 0.31.0 is the first consumer.

- The reader takes the double at building +EC8. It checks the asset and the
  position first. It has no hook and writes no memory. It starts only after
  the executable check.
- `WearPlan::bind` has a simpler group lookup. Its results did not change.
- Framework base 0c025b7 and Heating Rework base 80f93cd, both with local
  changes.
- Offline. `./scripts/verify.ps1` passed 25 of 25.
- SDK. `./scripts/verify.ps1 -Preset Release -Full` passed 31 of 31 tests,
  formatting and static analysis. The tests use synthetic building memory.
- Consumer. The Heating Rework Release run passed 119 of 119.
- Another session installed it on 23 December 2026 with a later 0.31.0 build.
  The installed hash was checked at 19:45. Release DLL SHA-256
  `1714D88C20CE1578F5704AD2A835F3465B2D3F81BF103B0A13BEF74119E89B39`.
  It needs Heating Rework 0.31.0 for the wear effect.
- Pending. The owner compares the value with the game (Heating Rework
  Test 38). The 25% cost is not in a native repair bill. JSONC and the
  public interface cannot select a wear input for a module.

## Building wear and repair costs, 23 December 2026

The owner added [two wear rules](design.md#building-wear-and-repair-costs).
A module can use the structural wear of its building. Modules bound to
building or machine wear add 25% of their installation cost × wear to the
applicable repair. The [offline model](wear.md#building-wear) has the new
`building` input, `repair_share` and `repair_surcharge`. The public C
interface and the save format did not change.

- Framework base 0c025b7 with local changes, including the production
  scaling interface. No consumer build for this change.
- Offline. The first `./scripts/verify.ps1` passed 23 of 24. A new test used
  an incorrect number of workdays. After correction of the test, 24 of 24 passed.
- SDK. `./scripts/verify.ps1 -Preset Release -Full` passed 29 of 29 tests,
  formatting and static analysis. `mbf_wear_test` passed 96370 assertions
  in 18 cases.
- Installed on 23 December 2026 at 15:16. The Release DLL has SHA-256
  `5F388283FA0DC9C158B4A54DFB934C460500E19777B3CB56B2A15A99A01C6A11`.
- Pending. No native code supplies the building reading or changes a repair
  bill. The public interface and JSONC cannot select a wear input yet.
  Measure the native productivity penalty above 49% building wear.
  The owner changed the Heating Rework rules to building wear for boilers,
  pumps and exchangers on the same day. That change is in its documents only.

## Production scaling interface, 23 December 2026

Added [mbf/production.h](../include/mbf/production.h) (version 1), the
registry in `src/production.cpp` and the native layer in
`src/native_production.cpp`. MBF_API_VERSION stays 2. The interface and the
limits are in [effects](effects.md#recipe-scaling-of-one-building). Heating
Rework 0.30.0 is the first consumer. The `mbf:production_rate` adapter stays
unsupported. Offline tests use synthetic data. The game check is pending.
The DLL was installed on 23 December 2026 at 15:16, together with Heating
Rework 0.30.0. SHA-256
`5f388283fa0dc9c158b4a54dfb934c460500e19777b3cb56b2a15a99a01c6a11`.

## Effects DLL installed, 22 December 2026

Republic MCP `list_game_processes` and unrestricted `Get-Process -Name SOVIET64`
confirmed that the game was closed. `Copy-Item` saved the previous DLL in
`build/backup-before-effects-20261222142314` and installed the verified Release
DLL in `tesmioloader/plugins`. `Get-FileHash` confirmed the backup, unchanged
INI and installed SHA-256
`385E02F5FD11A0D8014F5F8AEE8AE12018ACD5945816C4A1BFBD2F3519025FD1`.
The disposable factory test remains pending.

## Equipment effects API v1, 22 December 2026

Both checkouts contained local changes. Framework base 0c025b7d6656fec189c8dc7eb67009f47a4c8261.
Heating Rework base 80f93cd016f8d1e75d3f7b072fe1c070ab64c2eb.
No changes to Heating Rework source or gameplay. No publication.

The [effect service](effects.md) extends API v2. It uses the existing modifier plan,
property cache, inventory operation checks, wear curves and preview tickets.
The provider copies definitions and keeps one application route per handle and property.
The owner supplies immutable group order and the original base. The first dispatch
starts automatic absolute value updates. A conflict disables both claimants.
The existing save format remains valid. Rebuild routes after load.
The linked module rows show results and availability. The separate native grid
has no new property editor. The package host must load JSONC and bind inventories.
The CLI checks standard effects. A consumer property requires a registered provider.

### Verification

- Offline. `./scripts/verify.ps1` passed 23 Debug targets. The sandbox denied the
  shared vcpkg lock. The permitted run used the same checkout. The first motor
  fixture used another owner's category. Corrected the fixture. A later test
  confirms that condition updates preserve pending grid requests.
- `./tests/equipment_schema.ps1` passed. `Test-Json` with the equipment schema,
  IgnoreComments and AllowTrailingCommas accepted `examples/consumer-effects.jsonc`.
  `./build/Release/mbf_validate.exe --equipment sample examples/equipment.jsonc`
  accepted two definitions. With `--equipment drive examples/consumer-effects.jsonc`
  the CLI returned 1 for drive:tank as expected without a provider.
- `./build/Release/mbf_inventory_service_test.exe --order rand --rng-seed 12345`
  passed 425 assertions. `./build/Release/mbf_modifiers_test.exe` passed 461.
  A single 20% bonus gave 120% with the test adapter and with the reference
  consumer. Repeated dispatch did not give 144%. The C interface tests include reversed
  registration, all standard groups, custom calculations and limits.
- LLVM 16 crashed in the optional access check on the first Release analysis.
  Use revision zero until delivery. Valid revisions start at one. All checks
  remain enabled. A link retry was necessary while the consumer held the DLL.
- `../wrsr-heat-rework/scripts/verify.ps1 -Full -Preset Release` passed 108
  tests and static analysis on the existing consumer build. Its first run used
  the earlier framework DLL. The final `ctest --test-dir ../wrsr-heat-rework/build/Release --output-on-failure`
  passed all 108 tests with the new DLL, including both load orders.
- SDK. `./scripts/verify.ps1 -Full -Preset Release` passed 27 targets,
  formatting and static analysis on the final source. Logs are in
  `build/effects-release-final.log` and `build/effects-consumer-final.log`.
- Installation pending. The unrestricted `Get-Process -Name SOVIET64` check
  stopped the installation before the copy. Republic MCP
  `list_game_processes` confirmed PID 5524. Sandbox process checks did
  not show it. Use the unrestricted check before each copy.
  `Get-FileHash` confirmed the installed DLL still has SHA-256
  B46D51E51E8688A1B601C7CE40C8BA1DDE3D669AD06CFEAC2988271E39AAA27D.
  The verified Release DLL has SHA-256
  385E02F5FD11A0D8014F5F8AEE8AE12018ACD5945816C4A1BFBD2F3519025FD1.
  When the game closes, install the verified DLL. Keep the INI and check both hashes.

### Native checks

`./scripts/production-evidence.ps1` confirmed the game image hash from the plant
study. See [production evidence and the disposable test](effects.md#production-investigation-and-owner-test).
Five candidate calls cannot establish which one controls a factory. No native
production adapter is enabled. No game session was started. Next capture a
factory trace with stable workforce and measured inputs and outputs. Verify
the shared chain and limits before enabling a write. Heating Rework adoption
and a repeat of test 30e remain pending. Keep the existing transformer, waste,
construction and save investigations open.


## Module effect integration, 22 December 2026

The owner approved [effect integration](design.md#effect-integration) in point 16.3.1.4.
The framework calculates each property. Only one component can apply
the result for a building. Show a reason if neither component can apply it.
Next expose the modifier system through the public C interface and
JSONC. Investigate production rate on a vanilla factory first.

Both working trees had local changes. Offline `./scripts/verify.ps1`
passed 44 Debug tests in Heating Rework (80f93cd) and 23 in the
framework (0c025b7). The shared rules match. This decision changes
no code or public interface. SDK and game checks for the new integration
remain pending.

## Building power definitions — 2026-12-22

The [building file](transformer-ports.md#define-power-connections) now supplies
the local geometry, voltage rules and transformer slot count. This replaces
the private asset profiles and the TransformerSpots setting. The spot list
has no fixed count. The module grid still permits up to 128 cells per group.
The public C API did not change. The framework base was 0c025b7.

- Offline. `./scripts/verify.ps1` passed 23 tests. Coverage includes 150 spots
  and different numbers of permanent ports. `Test-Json -SchemaFile ./schema/building.schema.json`
  accepted all four examples.
- SDK. `./scripts/verify.ps1 -Full -Preset Release` first detected extra grid
  spacing. After the spacing and format corrections, all 27 tests, formatting
  and static analysis passed. `./build/Release/mbf_transformer_test.exe` passed
  122619 assertions in seven cases.
- Assets. Ran `./scripts/transformer-test.ps1` with no switch, with `-Variants`
  and with `-Yard`. Used `-Install -DefinitionsOnly` for the first two items
  and `-Yard -Install` for 9100000033. All 27 hashes matched the generated files.
  `./build/Release/mbf_validate.exe --building` accepted all four installed files.
- Installation. `Get-Process SOVIET64` found no game process. `Copy-Item`
  backed up the old DLL in `build/backup-before-consumer-20261222135300`.
  `Get-FileHash` confirmed unchanged settings and installed Release DLL SHA-256
  `B46D51E51E8688A1B601C7CE40C8BA1DDE3D669AD06CFEAC2988271E39AAA27D`.
- In-game checks are pending. Test the five-spot yard and the three original
  layouts. Check status rows, cable alignment, wired removal, power and reload.

## Dedicated and shared power spots — 2026-12-22

The owner confirmed both voltages, removal and the cable block on
the two-slot build. The intermediate four-slot build was not installed.
The [three-spot test](transformer-ports.md#owner-test)
now supports MV, HV and ANY at each position. The adapter uses the
same three slot choices on all copies. It checks the asset profile
and geometry before changes. A wired last record can prevent removal
of an earlier free record. Slot positions can change on reload.
The public API did not change.

- Offline. `./scripts/verify.ps1` passed all 22 Debug tests.
- SDK. `./scripts/verify.ps1 -Full -Preset Release` passed all 26 tests,
  formatting and static analysis. `./build/Release/mbf_transformer_test.exe`
  passed 122605 assertions in five cases. Coverage includes 27 profiles,
  slot permutations, repeated voltages and conflicting wires.
- Assets. `./scripts/transformer-test.ps1 -Variants` generated the shared
  and fixed copies. `./scripts/transformer-test.ps1 -Variants -Install`
  installed item 9100000032. All 11 file hashes matched. The original
  private item 9100000031 now uses the mixed profile.
- Installation. `Get-Process SOVIET64` found no game process.
  `Copy-Item` backed up the prior DLL in
  `build/backup-before-transformer-spots-20261222131205` and installed
  the Release DLL. `Get-FileHash` confirmed unchanged settings and DLL
  SHA-256 `93887F26F2F09C286C7292CBE5AABBB8ED36A23D3BC9E412A76D865B70818747`.
- Next, test all three copies in a disposable republic. Check wire
  alignment, removal order, power delivery and reload.

## Transformer panel compatibility — 2026-12-22

The first test disabled both slots at startup. Republic MCP and the
loader log identified the [Advanced Map Generator 0.30.6 terrain
hook](transformer-ports.md#advanced-map-generator-0306). The adapter
now checks this call path and keeps the existing target. No public
interface or building file changed.

- `./scripts/verify.ps1` passed 22 offline Debug tests.
- `./scripts/verify.ps1 -Full -Preset Release` passed 26 tests,
  formatting and static analysis. `./build/Release/mbf_transformer_test.exe`
  passed 57 assertions in three cases. The installed map generator
  matched both byte samples on disk.
- `Get-Process SOVIET64` found no game process. `Copy-Item` backed up
  the old DLL in `build/backup-before-transformer-chain-20261222120512`
  and installed the new DLL in `tesmioloader/plugins`. `Get-FileHash`
  verified the backup, unchanged settings and installed SHA-256
  `7192A1BAF472DD03018D4221602E0428362271FDABB1DB003F860BBE4A08C8DC`.
- Next, restart with the same plugins. Check the ready message and
  both slots on the existing test copy. Live installation is pending.

## Private MV and HV module test — 2026-12-22

The [test transformer](transformer-ports.md#private-test-building)
has two road connections and two module slots. Its native ports supply
the slot states. Installation and removal use no construction order.
The adapter checks the current links again on input refresh. It blocks
removal of a wired port and movement of a wired neighbour. Only the
private asset `9100000031/mbf_transformer` can use this path.
The public interface did not change. The framework base was `0c025b7`
with local changes. Heating Rework stayed at base `80f93cd`.

- Offline. The first `./scripts/verify.ps1` stopped after linking because
  the Debug cache referenced an old PowerShell path. After updating the
  two local vcpkg PowerShell cache entries, the repeat passed 22 tests.
- SDK. `./scripts/verify.ps1 -Full -Preset Release` passed 26 tests.
  The first analysis failed on address conversions and an offset
  assertion. After correction, the same command passed all 26 tests,
  formatting and static analysis. No consumer build was necessary.
- Building. `./scripts/transformer-test.ps1` generated the private copy.
  `./scripts/transformer-test.ps1 -Install` installed it in
  `media_soviet/workshop_wip/9100000031`. All six hashes matched.
  All 24 MV and 42 HV coordinate values matched the stock definition.
- DLL. `Get-Process SOVIET64` found no game process after each build.
  `Copy-Item` backed up the previous DLL to
  `build/backup-before-transformer-20261222113345` and installed
  `build/Release/ModularFramework.dll` in `tesmioloader/plugins`.
  `Get-FileHash` confirmed the backup, unchanged settings and installed
  SHA-256 `26B5618187849EB819CDA45E887CB44633553AF5843128E2747589AD6E26557F`.
- In game. The owner must test the new asset and native writes in a
  disposable republic. Start with one free MV port. Wire snapping,
  delivery, removal, list relocation and reload are unverified.
  A failed native write has no automatic rollback.

## Transformer placement and removal — 2026-12-22

The owner and Republic MCP checked two stock switches on build 26953348.
Both had ports at 0% construction. Planned lines occupied the ports.
MV cancellation and completed HV demolition cleared them. Queued
demolition kept the HV port occupied. Save As and reload preserved
the geometry and HV link. The list capacity changed. See the
[native code and test results](transformer-ports.md#placement-and-construction).

The repeat of `./scripts/verify.ps1` outside the sandbox passed all
21 offline Debug tests. No SDK build, DLL installation or interface
change occurred. The game checks used read access only. Next, check
native allocation, cached references and rollback before a one-port
test. Removal from the middle of the list remains unresolved.

## Transformer connections — 2026-12-22

The [read-only investigation](transformer-ports.md) found the native
port copy loop and a candidate cable check. Republic MCP matched four
code samples and 11 port nodes to segment ends. The time of creation,
the rules for planned lines and safe changes to one building remain open.
Next, compare placement and completion in a disposable republic.

Offline `./scripts/verify.ps1` first stopped at the vcpkg lock in the
sandbox. The same command outside the sandbox passed 21 of 21 Debug
tests. No SDK build, DLL installation or controlled game test occurred.
No interface or plugin code changed.

## Native funding for equipment orders

Test 29e used two native currency orders with unlimited funds. The game
completed both orders. The framework rejected both. Inspection of build
26953348 showed that the game can credit the last work increment after
it updates material counters. Cleanup can then clear the funding flags.

The adapter now checks the currency selection at the native completion
call. It checks the same site, stage, reservation and bill again before
it accepts the order. The log shows each bill amount. Read `verified=1`
as a successful transition. If `full=1` or `funded=1` and `verified=0`,
the transition failed. Two zero checks prevent a transition. The grid
still waits for the linked consumer. The public interface did not change.
See [equipment work orders](construction.md#native-completion).

Verification used framework 0c025b7 and Heating Rework 80f93cd with
local changes.

- Offline. `./scripts/verify.ps1` passed 21/21. A read-only comparison
  of the adapter signatures with SOVIET64.exe matched all 17 locations.
- SDK. The first Release link used a PowerShell path from a removed
  runtime. Ran `cmake --preset Release -U Z_VCPKG_PWSH_PATH -U Z_VCPKG_POWERSHELL_PATH`
  to refresh the build cache. Then `./scripts/verify.ps1 -Preset Release -Full`
  passed 25/25. Formatting and static analysis passed.
  `./build/Release/mbf_construction_probe_test.exe 'Native funded*' -r compact`
  passed 54 assertions. The tests use synthetic bills. They cover both
  currency flags, missing proof, incomplete work, a changed job, a changed
  bill, stale reservations and duplicate use.
- Consumer. Ran the two loader commands below with the installed Test 29
  Heating Rework DLL and the new framework DLL. Both returned 0.
- Release DLL SHA-256 is
  `574A045C9BD6F78671E85EC66844596C1548B2422D38427395E9BAEED9860998`.
  The paired deployment is part of the Heating Rework test batch.
- In game. Pending. Repeat Test 29e with both currencies. Check a cancelled
  order, an office delivery and a reload. The offline checks do not confirm
  the native call sequence or the state of the counters during play.

## Modules at the top of the building sections

The framework calls `registerBuildingSectionAt` with `VUE_TOP`, no anchor
and `VUE_SKIP`. It does not register a bottom section. The extender can
show the title and building controls above the first detected section.
The SDK test checks the placement, missing API and older service size.

- Offline. `./scripts/verify.ps1` passed 21/21.
- SDK. `./scripts/verify.ps1 -Preset Release -Full` started before the
  request to remove fallback placement. It passed. Rebuilt the final code with
  `cmake --build --preset Release`. Ran
  `ctest --preset Release --output-junit build/Release/tests.xml`.
  All 25 passed. `clang-format --dry-run --Werror src/native_section.cpp tests/sdk.cpp`
  and `clang-tidy -p build/Release src/native_section.cpp` passed.
- Consumer. Repeated the two Heating Rework loader commands below with
  framework 0c025b7 and consumer 80f93cd. Both returned 0.
- Deployment. After the game closed, used `Copy-Item` to back up the DLL in
  `build/backup-before-top-only-20261221212340` and install the new DLL.
  `Get-FileHash` confirmed the installed copy. In-game placement remains unverified.

## Module construction for registered grid parts

The optional construction v1 API extends installer v1. The base service
stays at v2. Each part can specify workdays and up to nine materials in
tonnes. The INI supplies bills for existing plugins. See
[Equipment work orders](construction.md) for the API and test procedure.

The grid keeps one order per building. MBFI2 stores the original bill,
module, slot, phase and building identity. MBFI1 remains readable. A
linked building keeps its completed order until its inventory confirms
the change. Other buildings can continue during a retry.

Verification used framework 0c025b7 and Heating Rework 80f93cd with local
changes. The initial paired loader run found an INI read during consumer
startup. The native adapter now loads INI bills only in the supported
game. The first static analysis found integer division in the display
and an implicit size conversion in the building lookup. Both were fixed.

- Offline. `./scripts/verify.ps1` passed 21/21. The grid tests include
  two active sites, cancellation, reload, stale tickets, delayed consumer
  confirmation and old controller saves.
- SDK. `./scripts/verify.ps1 -Preset Release -Full` passed 25/25 tests.
  Formatting and static analysis passed.
  The native bill test checks incomplete materials and mismatched bills.
- Author example. `cl.exe /nologo /std:c17 /W4 /WX /TC /Iinclude /Zs build/general-author.c`
  passed for the C example from the construction guide.
- Consumer. Ran `../wrsr-heat-rework/build/Release/heating_loader_test.exe framework_first "$plugins/HeatingRework.dll" (Resolve-Path build/Release/ModularFramework.dll)`
  and repeated with `heating_first`. Both returned 0. The variable
  `$plugins` points to the installed TesmioLoader plugins directory.
- Deployment. `Get-Process SOVIET*` found no game process. Used
  `Copy-Item` for the Release DLL and `build/ModuleConstruction.ini`.
  `Get-FileHash` confirmed both installed copies. The DLL SHA-256 is
  `E1E501698D9A58DA0B4C2F5EE09087380988E7FDF322F7B29C52CA3B79334F73`.
  Backup folder `build/backup-before-general-install-20261221211123`. The test INI
  keeps the small plant trace and the existing waste settings.
- In game. Pending. Check two simultaneous installations, delivery of
  multiple materials, fractional workdays, a labour-only order, reload
  and independent completion. Zero wear still delays the start. Native
  reconstruction can reduce productivity during installation.

## Controller completed after mid-installation reload

PID 44680. At 20:59:38.586 the loader recorded 2/2 workdays and
0.20300007 t delivered. One verified completion skipped repair and one
activation submission followed for slot 4 after the reload. Republic
MCP read_memory compared plant 18 and office 29 with the 55% state.
The job, ten construction workers, both links and paired value cleared.
Wear increased from 0.0687162% to 0.0687847%. The paused screen showed
one controller in the first auxiliary slot, two free slots, 100%
productivity and 1.10 t waste. This verifies installation after reload.
The separate Heating Rework simulation effect remains unverified.

## Controller restored at 55%

PID 44680. Loader samples 253 and 254 across the afterRemoval reload
matched at 1.0996438/2 workdays, 0.20300007 t delivered and 10 workers.
Republic MCP read_memory confirmed 54.9822% and reciprocal links to
office 29 at the new addresses. The screen showed 55%, 0.093 t steel
remaining and controller installation in progress. MBFI1 retained phase
1 and slot 4. Only the boiler was installed. Heating Rework again logged
a separate load probe rejection. Next verify completion after reload.

## Controller restored before delivery

PID 44680. The second order saved in afterRemoval at 20:55:42.
The inventory companion contained MBFI1 phase 1, slot 4, plant 18
and only the boiler installed. Loader samples 192 and 193 matched
across reload. Republic MCP read_memory resolved new object addresses
and confirmed one type 18 job, 0/2 workdays, 0/0.2 t steel and both
links to office 29 with value 319.6534. The paused screen showed 0%
progress, 70% productivity and 1.10 t waste after the 0.1 t removal.
The separate Heating Rework load probe again rejected the slot.
Next check reload with nonzero progress and subsequent activation.

## Completed controller restored after reload

PID 44680. The afterRemoval inventory companion contained one temperature
controller and one standard coal boiler for plant 18. The loader waited
for valid IDs and loaded the inventory at 20:53:41.369. The paused
screen showed the controller in the first auxiliary slot, two free slots
and 100% productivity. Republic MCP read_memory confirmed unchanged
wear, no job and no office links. The separate Heating Rework load probe
reported a rejected slot. Controller effects on heating remain unverified.
Next test save and reload during installation.

## Controller installation completed

PID 44680. At 20:52:41.962 the release log showed 2/2 workdays and
0.20300007/0.2 t steel. The log recorded one verified completion with
repair skipped and one activation submission for slot 4. Republic MCP
read_memory compared with 13% progress. Construction workers fell from
11 to zero. The job, both assignment links and the paired value cleared.
Wear rose from 0.0392072% to 0.0392843% without a reset. The paused
screen showed 100% productivity, one temperature controller in the first
auxiliary slot and two free slots. Next verify persistence after reload.

## Controller at 13% progress

PID 44680. Loader sample 45 and Republic MCP read_memory confirmed
0.26730058 of 2 workdays (13.365%). Both windows showed 13%. The
site had 11 workers, no machines and one assigned office. The bill
still recorded 0.203 t supplied. The site displayed 0.18 t remaining.
The controller was pending and productivity was 70%. Next verify
cleanup, activation and structural wear after completion.

## Controller steel delivered before labour

PID 44680. The loader sampled 0.036999572 t and then 0.20300007 t
against 0.2 t required. Republic MCP read_memory confirmed that only
the four supplied steel bytes changed in the bill. The 8632-byte job
was unchanged. Both links and 319.6534 remained. The screen showed
0.20 t on site, no outstanding steel, 0/90 workers, 0% progress and
70% productivity. The controller was pending. Work remained at 0/2
despite 3 workdays displayed. Next check worker arrival and completion.

## Controller accepted below the repair threshold

PID 44680, paused. The loader logged slot 4 and automatic assignment
from return RVA 1C22BD. Republic MCP compare_snapshots found 102 changed
plant bytes and 39 office bytes. One type 18 job replaced the three idle
records. The new bill had 0/2 workdays and 0/0.2 t steel. The screen
showed 3 workdays, 0.20 t steel, no workers, 0% progress and 70%
productivity. The controller remained pending. Plant 18 and office 29
linked in both directions with paired value 319.6534. Wear rose from
0.0195968% to 0.0196036% as +EB8 cleared. The office threshold stayed
at 50%. No controller class 6 score message appeared. The successful
assignment does not establish which filter admitted it. Next check
steel delivery, work and completion.

## Controller baseline before selection

Republic MCP inspect_module matched the controller DLL in PID 44680.
The loader reported all three controller hooks and all three trace hooks
ready. Inventory loaded after the ID retry. The paused screen showed
one boiler, three free auxiliary slots, 100% productivity and 0% wear.
Plant 18 had +EC8 = 0.00019596818875525568, +EB8 = 0.0006944444,
no active job and no office links. Office 29 had zero targets, +11BD
clear and a 50% threshold. Six ctrlBefore snapshots cover the two
buildings, three idle job records and their three bills. Next compare
the paused controller request with this baseline.

## Controller installation prototype

MBF 0c025b7 with local changes. Heating Rework 80f93cd. Public C
interface unchanged. [Test and limits](construction.md#temperature-controller-prototype).
The small heating plant controller reserves a slot and uses a native
type 18 stage for 2 workdays and 0.2 t steel. Exact zero wear delays
start until wear advances. The installation score affects only the
initial search. An MBFI1 prefix stores the pending order in the existing
inventory companion. No order means no change to the inventory format.

- Offline `./scripts/verify.ps1` passed 21 suites. The grid test checks
  stale tickets, reservation, reload, anchor rejection and single activation.
- The first SDK run passed tests. Stopped the long clang-tidy analysis
  before editing the locked grid file. Replaced optional order comparisons
  and corrected pointer conversions reported by the isolated analysis.
- `./scripts/verify.ps1 -Preset Release -Full` passed 25 suites including
  the controller recipe checks. A Python check of SOVIET64.exe verified
  the file hash and nine native instruction sequences.
- `Copy-Item` backed up the prior DLL and INI to
  `build/backup-before-controller-20261221204051`.
- Formatting and static analysis passed. `Get-Process` found no game.
  `Copy-Item` installed the Release build and test INI. `Get-FileHash`
  verified both against staging. DLL SHA-256
  `0F257047C2841E22A2E272DAD7764D10F4A0E87A2EB8E6B637E991545FD0B206`.
  `Select-String` confirmed ControllerPrototype=1, small heating plant
  tracing and disabled waste tracing.
- In-game verification pending. First check the paused bill, office
  links and reserved slot at low positive wear. Then check delivery,
  completion, wear, activation, reload and ordinary maintenance.

## Iron plant after road connection and assignment attempt

PID 7628. Republic MCP compare_snapshots found 99 changed plant bytes
and 64 changed office bytes. One reciprocal link connected plant 32 and
office 29. The paired value was 422.443. The type 19 job and bill
remained byte-identical. The road warning cleared. The date advanced
from 1 to 2 March 1980. +EC8 rose from zero to 0.00013689253935660506
and +ED8 fell by one. The UI still showed 0% building wear. The office
machine threshold stayed at 50%. The heating-only trace cannot establish
the assignment route or exact wear at the call. Repeat with the road
connected before setting wear to zero. Keep simulation time fixed.

## Machine replacement started at exact zero wear

PID 7628. Republic MCP snapshot and compare_snapshots found 19 changed
plant bytes and five office bytes. Plant +879 and +E04 became 1. One
type 19 record appeared. +EC8 and +EB8 remained exactly zero and +ED8
stayed at 2721.898604. Both office link lists stayed empty. The bill
had zero supplied and required 27 workdays (28 displayed), 3.048676 t
steel, 2.438941 t mechanical components and 0.853629 t electronic
components. Productivity fell to 70% and efficiency to 0%. The screen
also reported a missing construction road connection. Resolve that
warning and recheck zero wear before interpreting manual assignment.

## Exact zero iron plant control

Republic MCP PID 7628. Before replacement, DLC3_iron_processing ID 32
had +EC8, +EB8 and +EC0 all zero, +EB2 set, no jobs and no offices.
Machine wear calculated from +ED8 and definition +A08 was 41.5517%.
The paused panel showed 42%, productivity 100% and efficiency 90%.
Office 29 had no targets, +11BC clear and +E54 at 50%. Captured
ironBefore_plant and ironBefore_office. Lower the machine threshold
below 42% before testing automatic selection. The active loader filter
only covers heating_plant_small. Read both lists directly for this test.

## Zero-wear installation design

Static inspection with rg and Python against build/waste-disasm.txt
traced the separate machine score at 21679A and shared building wear
decision at 17A653. Reviewed the local API 4 header, Earthworks assignment
filter and grid commit path. See [prototype design](construction.md#machine-replacement-and-the-zero-wear-prototype).
The prior machine test had positive building wear. Next check a machine
job with exact zero structural wear and measure deferred time. No game
changes, new DLL, SDK build or live machine test in this investigation.

## Paused manual reassignment at 70% wear

PID 41660. At 20:14:58.406 the probe recorded one assignment through
17A5E0 from return RVA 1F495F with value 0 and flags 0,0. No new start
occurred. Automatic assignment used return RVA 1C22BD, value 319.6534
and flags 1,0. Both windows and Republic MCP read_memory confirmed
reciprocal links at index 0. The separate float entry now contained 0.
Only +115C and +115D differed in each 5120-byte object compared with
automatic assignment. Their purpose is unknown. The type 18 job and
bill matched both earlier states byte for byte. Progress stayed at 0%.
Next isolate zero-wear registration for a custom order. This test
confirmed reassignment of an existing job at positive wear only.

## Paused office release at 70% wear

PID 41660. At 20:14:09.570 the loader logged release from return RVA
7A4C23. Republic MCP read_memory compared the assigned and released
states. Only three bytes changed in the two 5120-byte building ranges.
Plant +888 and office +F98 decreased by 8 each. Office +FB0 decreased
by 4. Both links and the paired value left the active lists. The 8632-byte
type 18 job and 80-byte bill stayed identical. The screen showed no
office, 0% progress, 0/90 workers and 56% productivity. Next compare
manual reassignment with automatic assignment while paused.

## Paused automatic assignment at 70% wear

PID 41660. Republic MCP snapshot and read_memory showed identical idle
records and all three bills at 23.7313% and 70.1281% wear. The eight
snapshot slots were full. Used read_memory for the active comparison.
At 20:13:04.316 the loader logged start (return RVA 7B36C9, flags 0,1).
Before the nested assign call (return RVA 1C22BD, flags 1,0), the game
had set +879 and +E04 to 1 and replaced three idle records with one
type 18 record. No offices were linked yet. Office 29 had E50=0.5.
After assignment, each direction had one link at index 0. The paired
float was 319.6534. Start returned with those links in place.

The bill required 126.82753 workdays, 5.617458 t steel, 0.459818 t
mechanical components, 8.707233 t bricks and 2.902411 t boards.
All supplied values were zero. The screen showed 0% progress, 0/90
workers, no machines and 56% productivity. The earlier 49% test on
another plant had a smaller bill. Test the same plant at a second
start wear to isolate the effect. Next remove office 29 while paused.

## Paused construction baseline

Republic MCP inspect_module matched the diagnostic DLL below in PID 41660.
The loader reported all three hooks active. Assignment chains through
EarthworksPlanning.dll. Start and release chain to the game. The probe
found heating_plant_small ID 18 without an ID setting. The screen showed
0% wear and 100% productivity. read_memory confirmed stored wear of
0.00019596818875525568. This is a low positive wear control.

The plant had active=0, E04=0, no offices, BC0=5 and C20=0. Three job
records remained with first kind 0 and four bill entries. An existing
bill alone does not identify active reconstruction. Office 29 had empty
target and value lists and E50=0.5. Republic MCP snapshot captured
idle_plant, idle_office29, idle_jobs and idle_bill. Check the current
record addresses before comparison. Next check the first start attempt
while paused. No assignment has been tested yet.

## Construction office diagnostic

MBF 0c025b7 with local changes. Heating Rework 80f93cd. No public API
or save format change. See [test procedure](construction.md#construction-office-diagnostic).
The probe selects assets across republics. It records start, assignment
and removal calls. It samples bill changes, worker lists and cleanup.
The distributed INI keeps the diagnostic off.

- Offline `./scripts/verify.ps1` passed 21 suites after a retry with
  access to the shared vcpkg lock.
- SDK `./scripts/verify.ps1 -Preset Release -Full` initially found a
  duplicate test name. Renamed the SDK test. All 25 suites passed,
  including synthetic chained calls, both link indices, idle discovery,
  filtering and a changed building ID.
- `Get-FileHash` confirmed the executable in native-waste.md. PowerShell
  compared all three 16-byte entry sequences with the executable.
  All matched. `Copy-Item` saved the previous DLL and settings in
  `build/backup-before-construction-20261221200353`.
- Formatting and static analysis passed. `Get-Process` found no game.
  `Copy-Item` installed the Release DLL and test INI. `Get-FileHash`
  matched both staged files. DLL SHA-256
  `6C43C256CBCA1B59C6EEFE34D669F7F2015C8DE76614E0D2787AA89614E8723F`.
  `Select-String` confirmed heating_plant_small and disabled waste tracing.
- Live verification pending. Check idle discovery, automatic and manual
  assignment, removal, deliveries, worker counts, completion and reload.

## Office eligibility at zero wear

Get-FileHash confirmed the executable in native-waste.md.
`rg 'call +000000014017A5E0' build/waste-disasm.txt` found 21 calls.
Static inspection identified separate selection, assignment and work
checks. See [office assignment](construction.md#office-assignment-at-zero-wear).
Next, trace a normal assignment and release before testing one MBF order.
Republic MCP reported no running game. Documentation only. No SDK build,
DLL installation or live verification.

## Installation design investigation

Get-FileHash confirmed the executable documented in native-waste.md.
Static inspection with rg of build/waste-disasm.txt located candidate
bill creation, office assignment and repair paths. See
[custom installation orders](construction.md#custom-installation-order-and-native-offices).
The next native check is office eligibility at zero wear. No plugin
change, installation or live test in this step.

## General module removal

MBF 0c025b7 and Heating Rework 80f93cd with local changes. No change to
the public C interface or save format. Direct and linked grid removals
use the registered part's recipe. The default is 0.100 t of waste_other
per module. Authors can change Default or individual module IDs in
[ModuleRemovalWaste]. See [removal settings](native-waste.md#configure-module-removal).
The dialog shows the total or the disabled setting. The commit reads
the current game mode. When waste is off, it skips the bin and recipe
checks. A setting read failure blocks removal.

Offline `./scripts/verify.ps1` passed 21 suites. The first SDK run of
`./scripts/verify.ps1 -Full -Preset Release` failed a test that expected
the boost recipe on a second installed boiler. The corrected test checks
the boost option directly and confirms the second boiler ID. The same
command then passed 24 suites. Mock checks include a disabled republic
without a bin, enabled mode with an unavailable binding, default and
custom masses, full capacity and stale requests.
Formatting and static analysis passed. Republic MCP list_game_processes
and Get-Process confirmed the game was closed. New-Item and Copy-Item
backed up the installed DLL and INI in
`build/backup-before-general-removal-20261221195027`. Copy-Item installed
the Release DLL. Get-FileHash verified the unchanged INI and DLL SHA-256
`3FCE02B03C09051B226FD7A60D935CF31760588115311284BF6C837E97F7EEF4`.
Pending native tests include an unconfigured module with waste on,
an author override and removal with waste off.

## Paused afterRemoval reload passed

Republic MCP inspect_module confirmed the readiness build in PID 38192.
Select-String showed MBF waiting at 19:41:53.733. At 19:41:54.614 all
32 entries passed the scan. MBF found one supported plant and logged
inventory loaded. The paused panel showed one boiler, three free boiler
slots, three free auxiliary slots and 1.00 t of mixed waste. No second
deposit appeared. Heating Rework logged a separate load probe rejection.
Its plant_preview.cpp uses plant_limits(size).initial for standardSlots.
That preview does not measure restored inventory. Heating simulation
behavior remains unverified.

## Retry restoration while paused

MBF 0c025b7 with local changes. Heating Rework 80f93cd. No public API or
save format change. The input refresh hook starts independently of the
installer window. After initialization, MBF keeps the verified payload
while an occupied building entry has an ID different from its index.
The first mismatch stops the scan. Retries use GetTickCount64 at intervals
of at least 100 ms. The panel and save callbacks also check pending work.
World changes cancel the pending data. A successful scan still requires
exact saved keys and valid equipment. A failed validation stops retries.

Offline `./scripts/verify.ps1` passed 21 suites. SDK
`./scripts/verify.ps1 -Full -Preset Release` passed 24 suites.
The synthetic grid test calls the retry function with advancing wall time
and no simulation steps. It checks both observed temporary IDs, sparse and
empty lists, retry spacing, a single commit, cancellation on release and
reload, and rejection of a different valid building ID.
Formatting and static analysis passed. Republic MCP list_game_processes
and Get-Process found no game process. New-Item and Copy-Item backed up
the installed pair in `build/backup-before-readiness-20261221194034`.
Copy-Item installed the Release DLL. Get-FileHash verified the unchanged
INI and installed DLL SHA-256
`8C3339C196D43A6944EA36D75F1497E1EE5A1E7D982DBD16176B8A739DF211A8`.
In-game verification pending. Load afterRemoval while paused. Check that
the scan succeeds, one standard boiler remains and waste stays at 1.00 t.

## Deferred restoration failed in afterRemoval

Republic MCP inspect_module confirmed the staged DLL hash in PID 41460.
Select-String showed deferral at 19:35:38.879 and Game initialized at
19:35:38.892. At 19:35:38.932 the single supported plant matched every
saved key field except ID (16777215 instead of 18). The grid rejected
the inventory and the paused panel showed the error. Heating Rework
reported two standard slots. Later read_memory showed ID 18 at index 18
and all 32 IDs matched their list indices. Waste remained 0.2/0.1/0.7 t.
The initializer return alone does not establish ID readiness. Test a
later readiness check before committing or rejecting a pending inventory.

## Installed deferred restoration build

Republic MCP list_game_processes and Get-Process found no game process.
New-Item and Copy-Item backed up the DLL and INI in
`build/backup-before-deferred-20261221193507`. Copy-Item installed the
deferred restoration DLL. Get-FileHash confirmed the staged DLL hash
below and an unchanged INI. The afterRemoval reload test is pending.

## Deferred inventory restoration

MBF 0c025b7 with local changes. Heating Rework 80f93cd. The C interface
and save format are unchanged. Static inspection of build/waste-disasm.txt
shows the world initializer at RVA 2A83E0. It calls import at 2B000B,
reports Game initialized at 2B008B and returns at 2B08B0.
Republic MCP inspect_module matched the 18 entry bytes against the
verified executable in PID 23420. The live import call site differs from
the file. The framework leaves that call site intact and uses the existing
Tesmio entry chains.

The import hook checks the companion file and native fingerprint while
the source path is available. The outer hook owns the pending bytes on
the load thread. It validates building keys and placement after the
original initializer returns. Release cancels a pending restoration.
The synthetic native grid test uses the temporary ID from the log.
It checks the blocked grid during import, restored equipment after return,
cancellation and rejection of a persistent mismatch.

Offline `./scripts/verify.ps1` passed 21 suites. SDK
`./scripts/verify.ps1 -Full -Preset Release` passed 24 suites, formatting
and static analysis. Copy-Item staged the Release DLL, license and existing test INI in
`build/deferred-A21FE5DF`. Get-FileHash confirmed DLL SHA-256
`A21FE5DFE7E12A8B57ED9A002D8C57518067C0E45D09DCEBEE489597E387D972`.
Pending native test after installation. Load afterRemoval. Expect the
deferred message before Game initialized and the scan and loaded messages
after it. Verify one boiler, three free boiler slots and 1.00 t of local
waste. Check Heating Rework counts before any further changes.

## Confirmed load-time ID mismatch in afterRemoval

Republic MCP inspect_module confirmed the diagnostic DLL hash in PID 23420.
Select-String showed 32 complete buildings and one supported plant at
19:29:16.552. The saved ID was 18. The load hook read 4293454056
(0xFFE8E8E8) at building offset zero. All other key fields matched.
The game reported initialization complete at 19:29:16.566. Republic MCP
read_memory then found the exact saved key at building list index 18,
including ID 18. The paused UI showed a blocked grid and 1.00 t of waste.
Defer the exact identity check until IDs stabilize. Keep the existing
save and validation rules. Test with the same save before another removal.

## Installed inventory restoration diagnostics

Republic MCP list_game_processes and Get-Process found no game process.
New-Item and Copy-Item backed up the DLL and INI in
`build/backup-before-restore-20261221192741`. Copy-Item installed the
diagnostic DLL and ImGui license. Get-FileHash verified the backups and
confirmed that all three installed files match the staged build below.
The existing INI retained both recipes and WasteProbeBuilding=-1.
Next, load afterRemoval and check the scan and restoration log.

## Investigation of the afterRemoval rejection

MBF 0c025b7 and Heating Rework 80f93cd with local changes. No public API
or save format change. Select-String showed import completion at 19:21:32.153,
rejection at .171 and game initialization at .187. The rejection stage
requires a valid envelope and matching native fingerprint. It covers both
the native building scan and grid restoration. The old log did not record
which check failed.

Republic MCP read_memory confirmed completion 1, type 70, transform element
15 equal to 1 and ID 18 after startup. A read-only Python struct check of
buildings_game.bin found the same transform values. A local scratch program
used the Release core and all five heating options. Commands from the
Visual Studio developer shell were
`cl /nologo /EHsc /std:c++20 /MT /DNDEBUG /Isrc /Iinclude build/replay_inventory.cpp build/Release/mbf_core.lib /Fobuild/replay_inventory.obj /Febuild/replay_inventory.exe`
and `./build/replay_inventory.exe 'D:/SteamLibrary/steamapps/common/SovietRepublic/media_soviet/save/20723 - afterRemoval/ModularFramework.inventory'`.
The observed live key restored one standard boiler in slot zero. Re-encoding
gave identical payload bytes. An empty scan rejected the same record.
This control does not establish that the live scan was empty during load.
No game files were changed. Automated tests use synthetic data.

The new loader log separates scan errors, unmatched building keys,
definition errors and placement failures. It keeps all validation checks.
The mock load test covers incomplete buildings, ID mismatch and recovery
on a subsequent valid load. Offline `./scripts/verify.ps1` passed 21 suites.
SDK `./scripts/verify.ps1 -Full -Preset Release` passed 24 suites,
formatting and static analysis.
Copy-Item staged the DLL, license and existing test INI in
`build/restore-diagnostics-464B7ED2`. Get-FileHash confirmed DLL SHA-256
`464B7ED2A7122187E979F8C7BB8AF5511FFE5094E20B823319048B79B2DD3123`.
Pending native test after installation. Load the same afterRemoval save
without overwriting it. Check the scan counters and rejection detail.

## Reload after boiler removal

Select-String found the inventory save at 19:21:20.943 in
`20723 - afterRemoval` and a building or equipment validation failure at
19:21:32.171. The Modules panel showed the same failure. Heating Rework
reported two standard slots. The companion file contains one standard
boiler. Its plant key matches the live key after load, including the five
transform fields. Check key availability during the load hook and isolate
inventory decoding and validation failures before changing the save format.

Republic MCP read_memory located plant 18 and stand 30 at new addresses.
All ten component masses in each mixed bin matched the post-removal
readings exactly. The local bin retained 1.00 t. No second deposit appeared
in the log. Waste persistence passed. Module restoration failed.

## Paused boiler removal test

The owner removed one standard coal boiler at plant 18. The screen showed
one boiler left and 1.00 of 6.50 t in the local bin (15%). Select-String
found one successful deposit at 19:19:49.961. Republic MCP read_memory
and compare_snapshots confirmed that only three local masses changed.
Gravel increased by 0.200 t, steel by 0.100 t and other waste by 0.700 t.
The storage records and the mixed waste table at stand 30 did not change.
This verifies one paused removal with the blank terrain fix. Save and
reload after removal, full capacity and disabled waste still need tests.

## New republic on blank terrain

The owner saw a blocked Modules section before the first save. At 19:06:38
the game log showed terrainblank. MBF rejected the folder before file access.
The load hook now clears the grid for this template. The save hook still
requires a save destination. A saved republic named terrainblank still
uses normal inventory checks.

Offline `./scripts/verify.ps1` passed 21 suites. SDK
`./scripts/verify.ps1 -Full -Preset Release` passed 24 suites, then failed
the format check. After clang-format the same command passed 24 suites,
formatting and static analysis.
With the game closed, Copy-Item backed up the previous plugin to
build/before-blank-20261221190935.dll and installed the Release DLL.
Get-FileHash confirmed both copies. Installed SHA-256
27ED8DB4D066F99F4B174116B2348972126C9A8A77EF8912A21FBFB5F1D3AE26.
Owner check pending. Open Modules before the first save in a new disposable
republic, install a module and check the first autosave after reload.

## Inventory files for numbered autosaves

MBF 0c025b7 with local changes. The public interface did not change.
The save hook previously checked only the folder in the native path field.
It now also checks autosave folders with a numeric suffix under media_soviet/save.
It writes ModularFramework.inventory only if all four native file times
change in one folder and no other monitored folder changes. The log gives
the destination or a reason for failure. Existing saves remain unchanged.

The sandbox blocked the vcpkg lock. Outside the sandbox, the offline command
`./scripts/verify.ps1` passed 21 of 21 suites. The SDK command
`./scripts/verify.ps1 -Full -Preset Release` passed 24 of 24 suites.
Formatting and static analysis passed. The synthetic test covers a new slot, reuse, partial writes and two changed slots.

In-game check pending. In a disposable republic, make a manual save.
Change the installed modules before each autosave. Check the logged folder
and its inventory file. Let the game reuse a slot. Reload each autosave
and the manual save. Compare the modules with the state at each save.
Confirm that the game calls the hook for each autosave.

## Module removal waste prototype

MBF 0c025b7 with local changes. Heating Rework 80f93cd. The public C
interface did not change. The grid calls the deposit function before a
direct removal. A linked inventory waits for ticket validation and the
commit step. The native adapter checks the current building anchor and
local bin. It calls RVA 4458A0 with a borrowed range. See
[author instructions](native-waste.md#configure-module-removal).

- Offline `./scripts/verify.ps1` passed 21 of 21 suites. The linked test
  denied the first deposit and accepted the retry. A stale ticket did
  not repeat the deposit.
- SDK `./scripts/verify.ps1 -Full -Preset Release` first passed 24 suites.
  Static analysis rejected the bin offset multiplication. MBF now checks
  the original storage address and bin data again before the native call.
  The same SDK command then passed all 24 suites, formatting and static
  analysis. The native addition test used a simulated function and bin.
- `Copy-Item` and `Set-Content` staged a private build in
  `build/removal-591F573A`. `Get-FileHash` confirmed DLL SHA-256
  `591F573A899D4382BA3F0E219FC84C8D7CC113ADD791C4923562AF529E24AA22`.
  Only the test INI enables the example quantities. Standard coal boiler
  removal adds 1 t (20% gravel, 10% steel, 70% other). Efficiency module
  removal adds 0.1 t (75% steel, 25% other). Both INIs disable tracing.
- Installation complete. `Get-Process -Name 'SOVIET*'` found no game process.
  `New-Item` and `Copy-Item` backed up the DLL and INI in
  `tesmioloader/plugins/backup-before-removal-20261221184925`.
  `Copy-Item` installed the staged pair and the Release ImGui license.
  `Get-FileHash` verified both backups and both installed files.
  `Get-Content` confirmed both recipes and `WasteProbeBuilding=-1`.
  In-game test pending. Check load validation in a disposable republic first.
  Test removal, full capacity, disabled waste and save persistence.
  Check the native mode gate and whether statistics need RVA 1AD280.

## Counter build in game

The loader confirmed both hooks. Republic MCP confirmed the DLL hash in
PID 39420. At 18:32:43 the production log sampled source 38 at return RVA
191B0D. All 32768 calls counted so far were for other IDs. The configured
39 is now residential. The current iron plant is 38 with different coordinates
from the previous plant. Do not subtract readings across those sessions.
Snapshot waste38 held 1.547704 t of 24.50 t. Snapshot waste39 held zero
of 0.12 t. The plant definition at +8F8 contained gravel 0.736, steel
0.368 and other 2.576, exactly 20/10/70 after normalization. Trace the
current plant by asset to avoid dependence on numeric IDs after reload.

## Installed plant 39 counter build

With the game closed, Copy-Item installed the counter DLL from
build/waste-probe-39-counters. Get-FileHash confirmed the Release hash
below and both backups in plugins/backup-before-waste39-counters-20261221182707.
The installed INI already matched the staged INI. WasteProbeBuilding=39
and ModularFramework=1 remain active. Check both startup lines for
counters=all after the owner starts the game. No live test in this step.

## Waste counters and raw iron recipe

The [waste diagnostic](native-waste.md) now counts all calls to 1B1D80 and
1A9820 independently before filtering. The second hook observes new transfer
records. The rawiron branch in 1ADD00 contains the measured 20/10/70 mix.
Static checks used Get-FileHash, dumpbin output and direct reads of the PE
call displacements and float constants. No live trace of 1A9820 yet.

./scripts/verify.ps1 passed 21 Debug offline tests. ./scripts/verify.ps1
-Full -Preset Release passed 24 tests, formatting and static analysis.
The mock checked rejected calls, counting beyond 64 matches and a moved
transfer list. build/waste-probe-39-counters contains the verified Release
DLL and a separate plant 39 INI. DLL SHA-256 is
B8297BC90CB1AE4F04525FBF5E00BF9F9E7EEAD43F5AC74B29F45BC9B0BC4AAE.
The installed DLL is still the earlier version. Compare queued components
with actual bin changes in the disposable republic after installation.

## Iron plant bin increase without a matching event

At 18:17:17 the loader log still had no waste events. Republic MCP confirmed
the same process, plant 39 address and live jump into MBF. The 24.50 t bin
rose from 6.776736 to 6.997771 t. Gravel increased by 0.044208 t, steel
by 0.022104 t and other waste by 0.154723 t (approximately 20/10/70%).
The other seven entries did not change. The probe filters world and source
before logging. Count entries and filter outcomes before excluding 1B1D80.
Check for a separate industrial waste path.

## Waste probe startup in game

At 18:12:54 the loader confirmed the hook at RVA 1B1D80 and source 39.
Republic MCP confirmed the installed DLL hash, a live jump into MBF and
iron plant ID 39. The log had zero waste events through 18:15:05. The
current local bin baseline is 6.776736 of 24.50 t. Compare after the next
increase. The separate inventory restore rejected building or equipment
validation at 18:13:55. The cause is open. No files in the game changed.

## Installed plant 39 diagnostic

With the game closed, copied the DLL and INI from build/waste-probe-39
to tesmioloader/plugins. Get-FileHash confirmed both backups and both
installed files. The original files are in the plugin subdirectory
backup-before-waste39-20261221181240. The loader already enabled MBF.
Next check the startup log and native deposits after the owner loads the
disposable republic. No game launch or new build in this step.

## Optional waste diagnostic

Added [the waste probe](native-waste.md#run-the-diagnostic) on local
0c025b7 with working changes. WasteProbeBuilding defaults to -1. A selected
source ID enables up to 64 calls per process. The probe copies the input
before the game can free it and compares local and nearby bins afterwards.
It uses the same executable check and hook chain validation as inventory.
No public interface or save format changed.

./scripts/verify.ps1 passed 21 Debug offline tests. The first
./scripts/verify.ps1 -Full -Preset Release passed 24 tests but static
analysis flagged an address conversion. The corrected build passed all
24 tests again with the same full command. Formatting and static analysis
passed. The mock host tested chaining, input lifetime, source
filtering, invalid reads, the trace limit and local and nearby deposits.
The test DLL in build/waste-probe-39 matches the Release SHA-256
E3EA966F91D54F745F6E1205476D5F50F628FE2FBC4439BBC8EB8855D85F29DD.
Its separate INI selects 39. No game files changed. The owner still needs
to test native calls in the disposable republic, first at plant 39 and
then at residence 14. Check the loaded DLL path before comparing log lines.

## Native waste addition investigation

See [native waste addition](native-waste.md). Static analysis identified
a candidate at 0x1B1D80. Republic MCP matched seven code samples and
confirmed the storage layout on four buildings. No call was executed by
MBF. The next check is a trace of an ordinary deposit at plant 39.
./scripts/verify.ps1 passed all 21 Debug offline tests. No SDK build ran.

## Iron plant 39 before waste collection

On 20 February 1970 in the paused test republic, the internal stand showed
0.18 of 24.50 t (1%). The tooltip named technical services. Reconstruction
was at 0.00%. Republic MCP read_memory captured the plant, the 1344-byte
storage list at +0x970 and both 160-byte tables in its last record.
Offsets below are relative to the storage list base for this plant only.
Capacity was 24.5 at +0x4EC. Pointers at +0x460 and +0x478 led to ten
16-byte entries each. The resource name pointer is at entry +0 and the
candidate mass float at +8. Repeated reads matched. The second table had
zero mass in every entry. Its function is unknown.

| First table resource | Tonnes |
|---|---:|
| waste_gravel | 0.02679978 |
| waste_steel | 0.01339989 |
| waste_bio | 0.00805148 |
| waste_burnable | 0.01610295 |
| waste_other | 0.11795358 |

Aluminium, plastic, fertiliser, toxic waste and ash read zero. The sum
was 0.18230768 t. All five shares matched the tooltip thresholds. Compare
both tables immediately before loading and after collection with truck cargo.
No code change or build.

## Both job types on iron plant 39

Republic MCP read_memory found 18 at first record +4 for ordinary
reconstruction after 19 for machine replacement on this same plant.
Heating plant reconstruction also gave 18. These values distinguish the
observed jobs on this build. No test establishes that changing the field
selects the completion effect. Both flags returned to 1. Both offices linked
to plant 39. The panel showed 0 of 314 workers, 0.00% progress, 70%
productivity and 100% efficiency. Building wear stayed at 0.394449 in memory.
Machine wear stayed at 0% and mixed waste at 0.18 t on screen.

The five entries in order required 248.441620 workdays, 22.121960 t bricks,
7.373986 t boards, 10.514060 t steel and 0.334131 t mechanical components.
All supplied fields were zero. Steel was second on plant 16 and fourth here.
Match resource names across jobs. Next identify native job creation and
completion code before enabling module orders. No code change or build.

## Completed machine replacement

Republic MCP read_memory compared plant 39 and offices 6 and 7 with 49.94%.
All kept their IDs and addresses. Both offices released the job. Plant flags
+0x879 and +0xE04 cleared. Active lengths at +0x610, +0x640, +0x658,
+0x670 and +0x880 fell to zero as in wear reconstruction. The screen
showed machine wear 28% to 0%, productivity 70% to 100%, efficiency 0% to
100% and mixed waste 0.14 to 0.18 t. The waste source is unknown.
Building wear stayed at 39% on screen. +0xEC8 rose from 0.386071 to
0.394449. +0xED8 rose from 3330.52 to 6242.14. Its meaning is unverified.
Next compare ordinary reconstruction on this same plant to check the
candidate job type and maintenance effects. No code change or build.

## Maintenance panel at 49.94% machine replacement

The paused panel showed 39% building wear and 28% machine wear, up from
37% and 27% at the start. Productivity stayed at 70% and efficiency at 0%.
Mixed waste rose from 0.13 to 0.14 t. Compare both wear readings at completion.

## Machine replacement at 49.94%

Republic MCP read_memory confirmed 13.483024 of 27 workdays (49.9371%).
The screen showed 14 remaining, 48 construction workers, no machinery,
zero plant workers and 0.00% production. Both offices remained assigned.
The record still showed 19. Only the four +8 fields changed in the bill.
Steel, mechanical and electronic components each exceeded the requirement
by about 3 kg. Calculated stock matched 1.5, 1.2 and 0.31 t on screen.
Building +0xEC8 rose from 0.373717 to 0.386071. Machine wear was out of view.
Check both wear readings before and after completion.

## Iron processing plant replacement request

Republic MCP read_memory confirmed links between plant 39 and offices 6 and
7 in both directions. Both +0x879 and +0xE04 changed from 0 to 1 as in
wear reconstruction. The first record at the pointer in +0x610 had integer
19 at +4 versus 18 for heating plant reconstruction. Test both jobs on the
same asset before treating this as a job type. The four 16-byte entries
had zero supplied and required 27 workers (workdays), 3.048676 t steel,
2.438941 t mcomponents and 0.609735 t ecomponents. The screen showed
28 workdays despite two reads of exactly 27. Check the ratio during work.

The panel showed 0 of 314 workers, no machinery and 0.00% progress.
Productivity fell from 100% to 70% and efficiency from 96% to 0%.
Building and machine wear stayed at 37% and 27%. +0xEB4 stayed at
0.712411. The date advanced from 14 to 15 February between captures.
Do not attribute the 0.13 t mixed waste increase to the request alone.

## Before machine replacement

Republic MCP read_memory identified DLC3_iron_processing ID 39. The panel
showed 37% building wear, 27% machine wear, 100% productivity, 96% efficiency
and 0.00 of 24.50 t mixed waste. Building +0xEC8 read 0.373717. Machine wear
has no verified field yet. Both candidate flags and both office assignment
counts were zero. Compare after starting machine replacement before delivery.

## Completed wear reconstruction

Republic MCP read_memory compared the paused plant and offices with 98.69%.
Plant 16 kept its address, definition pointer, transform and completion 1.
The +0x970 storage list kept its base and 1344-byte length. Module contents
were not visible. Both offices lost the assignment. Plant +0x879 and +0xE04
cleared. Ranges at +0x610, +0x640, +0x658, +0x670 and +0x880 became empty
and retained capacity. The bill was no longer active. Surplus disposal is
unknown. Mixed waste rose from 0.68 to 0.69 t on screen. Productivity rose
from 68% to 100%.

The 64-bit float at plant +0xEC8 tracked displayed wear. At start, 5.30%,
50.51%, 98.69% and completion it read 0.487078, 0.501775, 0.519502,
0.525398 and 0. The earlier demolition withdrawal preserved 0.487075.
The adjacent +0xED0 double changed from 3671.74 to 10356.84 at completion.
Its purpose is unknown. Verify the completion path before enabling module
jobs. Identify how the game clears assignments separately from repair.
Do not infer success from an empty list. No code change or build.

## Before completion at 98.69%

Republic MCP read_memory confirmed both office links and both candidate
flags at 1. Only the completed work field changed in the 80-byte list
since halfway. Work reached 86.957199 of 88.115593 workdays (98.68537%).
The screen showed 2 workdays left, 11 workers, one machine, 53% wear,
68% maintenance productivity and 0.68 t mixed waste. Delivered tonnes
minus required tonnes times the work fraction matched all displayed
stocks (steel 0.056, components 0.008, bricks 0.071, boards 0.026).
Compare the same plant and both offices immediately after completion.

## Halfway reading

Republic MCP read_memory found only bytes +8 through +11 changed in the
80-byte list since 5.30%. Work reached 44.505867 of 88.115593 workdays.
The screen matched the ratio (50.51%) and showed 44 workdays left, 11 workers,
one machine, 52% wear and 69% maintenance productivity. Both offices remained
assigned. The screen showed 2.0 t steel, 0.21 t components, 2.6 t bricks and
0.86 t boards. Subtracting progress times required boards from delivered boards
gives 0.85584 t. Scaling all delivered boards by remaining progress gives
0.85432 t. Only the first rounds to 0.86 t. Check again near completion.

## First partial work reading

The paused screen showed 19 of 90 workers, no machinery, 5.30% progress,
84 workdays left and 70% maintenance productivity. Republic MCP read_memory
found only bytes +8 through +11 changed in the 80-byte list. Completed work
rose from 0 to 4.668570 of 88.115593 workdays (5.29823%). All four delivered
quantities stayed fixed. The screen showed 3.8 t steel, 0.40 t components,
4.9 t bricks and 1.6 t boards. These agree with proportional consumption
at display precision. The material counters do not show remaining stock.
Check again near halfway before testing completion.

## Fully supplied reconstruction before labour

Republic MCP read_memory compared the 80-byte list with the second unloading.
Only steel (+0x18) and bricks (+0x38) changed. Steel reached 4.016675 t
and bricks reached 5.172603 t. All four materials exceeded their requirements
by approximately 0.003 t each. The workers entry stayed at 0 of 88.115593.
The screen showed only 89 workdays outstanding, 0 of 90 workers, no machinery
and 0.00% progress. Compare these readings with the first partial work result.

## Second unloading

Republic MCP read_memory found only four changed bytes in the 80-byte list
at plant 16. Offsets 0x48 through 0x4B (boards entry +8) changed from zero
to 1.726201 t. The requirement stayed at 1.723201 t. Both deliveries exceeded
the listed requirement by approximately 0.003 t. The screen showed 1.7 t
of boards and 0.42 t of components on site. Steel and bricks were missing.
Progress was 0.00% with no workers or machinery. Compare the next readings
when work starts to distinguish stock from cumulative deliveries.

## First unloading in the second request

The paused screen showed 0.42 t mechanical components on site, 0.00%
progress, 0 of 90 workers and no machinery. Both assignments remained.
Republic MCP read_memory found the same 8632 bytes at the plant 16
+0x610 range as before delivery. The three arrays at +0x640, +0x658
and +0x670 also matched. The first object at the pointer in +0x610
contains begin and end pointers at +8 and +16. The 80-byte range holds
five 16-byte entries. Each starts with a pointer to a resource name.
Candidate float fields at +8 and +12 gave these readings.

| Resource | On site or completed | Required |
|---|---:|---:|
| workers | 0 | 88.115593 |
| steel | 0 | 4.013675 |
| mcomponents | 0.417357 | 0.414357 |
| bricks | 0 | 5.169603 |
| boards | 0 | 1.723201 |

The earlier capture did not include this nested range. Confirm the field
roles after the next unloading and again when work starts. Do not assume
that the 0.003 t difference is a fixed delivery allowance. No code change
or build.

## Second bill before delivery

The paused reconstruction window showed 89 workdays, 4.0 t steel, 5.2 t
bricks, 1.7 t boards and 0.41 t mechanical components for both the current
phase and the entire job. This matches the first active job. The earlier
preview showed 88 workdays. Both offices were assigned. Progress was 0.00%
with 0 of 90 workers and no machinery. Compare after the first unloading.

## Second paused request at plant 16

Republic MCP read_memory confirmed the same building addresses. Both offices
again referenced plant 16. The plant list again contained offices 7 and 6.
Arrays at +0x640, +0x658 and +0x670 matched the first request byte for byte
(29892, 636 and 16 bytes). Both candidate flags returned to 1. The value
at +0xEB4 fell from 0.67613518 to 0.47329462. The screen showed 49% wear,
70% productivity and 0.00% progress. Mixed waste stayed at 0.64 t.

The second bill was out of view. A search for aligned 32-bit floats near
the first bill in the plant and sampled arrays found no complete set.
Do not treat the matching arrays as the material bill. Capture the second
bill before deliveries, then compare after the first unloading. No build
or code change.

## Maintenance panel after scrolling

The paused panel showed 100% productivity, 49% wear and 0.64 of 6.50 t
mixed waste. A fresh Republic MCP read showed +0xEB4 at 0.67613518.
Both candidate flags stayed zero. The timing of the change is unknown.
Repeat the reading before and after viewing maintenance on the next job.

## Five seconds after demolition withdrawal

The owner ran the simulation at normal speed for five seconds and paused.
Republic MCP read_memory confirmed the same building addresses. At plant 16,
+0x879 and +0xE04 both changed from 1 to 0. Active length at +0x670
fell from 32 bytes to zero. The other two arrays and assignment list stayed
empty. +0xEB4 stayed at 0.473295. The screen showed 0 of 7 workers and
0.00% current production. The maintenance productivity line was out of view.
Check that line before another request. No code change or build.

## Demolition request withdrawn before work

Direct cancellation was unavailable. The owner requested demolition and
withdrew it before work. Republic MCP read_memory confirmed the same plant
ID 16, address, asset and completion. Compared with the unassigned state,
229 bytes changed in the first 0x1500 bytes. Neither office nor plant 17
changed. Active lengths at +0x640 and +0x658 fell to zero. At +0x670
the length rose from 16 to 32 bytes. Both +0x879 and +0xE04 stayed 1.
Neither alone identifies active reconstruction. +0xEB4 stayed at 0.473295.

The paused screen offered Start reconstruction (88 workdays). Both office
lists were empty. Wear was 49% and productivity was still 70%. Mixed waste
read 0.64 t versus 0.04 t on the earlier screen. The cause is unknown.
Do not use demolition as a cancellation method. Check productivity after
a short simulation interval before another request. No code change or build.

## Paused removal of the last office

Republic MCP read_memory compared the first 0x1500 bytes per object with
the one-office readings. Only plant 16 +0x888 and office 6 +0xF98 and
+0xFB0 changed. All assignment lists were empty. Office 7 and plant 17
were unchanged. The three arrays at plant 16 +0x640, +0x658 and +0x670
still matched the initial request byte for byte. Both candidate flags
remained 1 and +0xEB4 remained 0.473295. This establishes persistence
while paused only. Next cancel reconstruction while paused to isolate
job changes from assignment changes. No build or code change.

## Paused removal of Construction Office 2

Compared Republic MCP read_memory results for the first 0x1500 bytes of each
object with the saved two-office readings in the same process. Plant 16 kept
office 6 only. Its +0x880 list shrank from 16 to 8 active bytes (+0x888 end).
Office 7 lost plant 16 from +0xF90 and its paired float from +0xFA8.
Both lists kept their allocated capacity. Office 6 retained plant 16.
The three plant arrays at +0x640, +0x658 and +0x670 were unchanged.
All four objects changed at +0x115C. Office 7 also changed at +0x600.
These fields have no confirmed meaning.

The request multiplied plant +0xEB4 by 0.70. Removing one office left this
value unchanged. Check it again after cancellation. The owner reports 70%
productivity for wear reconstruction and 0% for machine replacement. Only
wear reconstruction was observed. Test machine replacement separately.
Next, remove office 6 while paused and check whether the job stays active.
No code change or build in this step.

## Paused reconstruction request

The paused screen confirmed assignment in both directions. Both offices had
auto-search enabled and listed the plant at 0.00%. Both showed 0.00 of 30.00 t
of fuel. The plant showed 49% wear and 70% productivity. Do not treat +0xEB4
as displayed wear. The phase and total each showed 89 workdays, 4.0 t steel,
5.2 t bricks, 1.7 t boards and 0.41 t mechanical components. Next, remove
office 2 from the job while paused and compare both lists.

The owner started reconstruction at standard plant 16 without manual assignment.
Republic MCP compared snapshots at 16:23:07 and 16:23:54 UTC on 2026-12-21.
The executable hash matches [native sections](native-sections.md). Local files
build/reconstruction-baseline.json and build/reconstruction-request.json record
module paths and changes. Ignore offsets at or above 0x1500 because the
8192-byte captures include adjacent objects. Plant 17 had no independent change.

Plant 16 retained completion 1 at +0x604. Byte +0x879 and integer +0xE04
changed from 0 to 1. Float +0xEB4 changed from 0.676136 to 0.473295.
The new range at +0x880 contains pointers to offices 7 and 6. Each office
range ending at +0xF98 gained the plant pointer. The ranges ending at +0xFB0
gained floats 173.0555 (7) and 231.0936 (6). Meanings remain unverified.
Check both office lists before manual assignment. Compare one assignment
with the other office as a control. No code change or build in this step.

## Construction office and waste investigation

Reviewed local framework 0c025b7 and Heating Rework 80f93cd with local changes.
See the [native test plan](construction.md#native-test-plan). First check a
reconstruction job at a completed building. No interface or game logic changed.

The first ./scripts/verify.ps1 run could not lock vcpkg. With access to the
shared lock, ./scripts/verify.ps1 passed all 21 Debug offline tests.
No SDK build ran. Republic MCP found no game process. Native tests remain open.

## Storage section overlap

Changed the sibling Vanilla UI Extender. Indexed stores keep their original
heading and contents together. VUE_TOP runs at the shared list for these
buildings. VUE_BEFORE storage uses the missing anchor policy for indexed stores.
The framework interface did not change.

Ran `./build.ps1` in the extender. After removal of a duplicate test block,
the SDK build and all three test programs passed. Ran `./scripts/verify.ps1`
here. The sandbox blocked vcpkg configuration. The retry passed 21/21 offline
tests. No framework SDK run. Owner check pending in a disposable republic.
Expand and collapse aggregate import storage and Building details. Check
that the coal row stays clear and After storage appears only once.

## Module removal dialog

Center Remove and Cancel with estimated text widths from the screenshot. Keep the same click areas.
The sandbox blocked the vcpkg lock. With access to the lock, `./scripts/verify.ps1` passed 21/21
offline tests. `./scripts/verify.ps1 -Full -Preset Release` passed 23/23 tests with the SDK.
The mock checks both label positions and actions. Windows locked the active DLL. File replacement
kept a backup in the plugins folder. The installed DLL hash matches the Release build.

Owner check pending. Restart the game. In a disposable republic, check both labels at different
UI scales. Check that Cancel keeps the module and Remove removes it.

## Standalone installer

The plus button opens a movable two-column window in the game display. The building section
keeps its grid height. The removal dialog stays over the grid. The installer stores a copy
of the grid view and checks the inventory revision before use. The framework uses its own
Dear ImGui context and Direct3D 11 renderer. It chains the display and input callbacks at the
first request. The consumer interface and save format stay the same.

Ran `./scripts/verify.ps1` (21/21 offline) and `./scripts/verify.ps1 -Full -Preset Release`
(23/23 SDK). The headless ImGui test checks blocked and valid choices, cancellation, resizing,
close, and invalidation on world release without a building redraw. Corrected conversion and
comparison warnings after the first static check. Checked the local engine exports and getter
bytes. Ran heating_loader_test.exe in both orders with Heating Rework 80f93cd and framework
0c025b7 with local changes. Both returned 0 and installer=1.

Formatting and static analysis passed. Installed the verified framework and license after backup
in build/before-standalone. The installed pair passed both test loader orders.

Owner test pending. Open two plants in a disposable republic. Click + and drag the window.
Check Escape, Cancel, close, resize, a blocked choice and installation into the original slot.
Check that no click reaches a building or an active map tool. Check other display plugins.
The mock does not run the live game display or input callbacks.

## Rejected inventory diagnostics

The loader reported successful registration and a subsequent inventory rejection. Read-only checks
confirmed a reused slot with different native hashes and timestamps. The original cause of the
older companion file is unknown. The panel now distinguishes snapshot, file and building errors.
The log identifies each snapshot check. Rejected inventories stay blocked. No saves were changed.

Ran `./scripts/verify.ps1` (21/21 offline) and `./scripts/verify.ps1 -Full -Preset Release`
(23/23 SDK, formatting and static analysis passed). The synthetic load test checks mismatched,
invalid and absent files. Installed the framework DLL after backup in build/before-diagnostics.
Ran heating_loader_test.exe in both load orders with built and installed DLLs. Both orders passed.
Owner check pending for the diagnostic message and default inventory in a disposable republic.

## Two-column module installer

Framework 0c025b7d6656fec189c8dc7eb67009f47a4c8261 and Heating Rework
80f93cd016f8d1e75d3f7b072fe1c070ab64c2eb with local changes.

Installer v1 extends grid v1. The framework draws the list, description, estimated cost, dependencies,
effects and confirmation controls inside the building section. The section grows to 516 game units
while the installer is open. The building window handles scrolling. The removal dialog stays small.
The framework copies the metadata and checks the optional required category again before installation.
The save format stays the same.

Heating Rework supplies all five entries. The efficiency module checks for a boiler at installation
as in the UI preview. Existing installations remain valid. Steel and labour values are provisional
display estimates. No resources are consumed. The small plant factor is 1.8 for efficiency and tank
equipment. Base heat and fuel savings use the values from boilers.cpp. No research state is inferred.

Ran `./scripts/verify.ps1` in each repository. Offline tests passed 21/21 and 42/42.
Ran `./scripts/verify.ps1 -Full -Preset Release` in each. SDK tests passed 23/23 and 94/94.
Rebuilt mbf_native_grid_test and ran `ctest --test-dir build/Release --output-on-failure` (23/23).
The mock covers selection, blocked installation, cancellation, confirmation and save recovery.
Ran heating_loader_test.exe in heating_first and framework_first order. Both returned 0 with installer=1.

Formatting and static analysis passed. Installed both DLLs with the game closed. The installed pair
passed both load orders. INI hashes stayed unchanged. Backup in framework build/before-installer.

Owner test pending. In a disposable republic, check both groups, text at two UI scales, the footer
after scrolling, cancellation and installation. Remove all boilers and check the blocked efficiency
module. Add a boiler and check again. Save and reload. Check two open windows independently.

## Native building section registration

Vanilla UI Extender 1.6.0 (583a7ec) owns the building window layout hook and scroll boundary.
Modular Framework (0c025b7 with local changes) registers mbf.modules. The framework supplies the
visibility rule, grid, popups and text. Its service and save format stay the same.

Ran ./scripts/verify.ps1 (21/21) and ./scripts/verify.ps1 -Full -Preset Release (23/23).
Formatting and static analysis passed. Ran heating_loader_test.exe with heating_first and
framework_first against HeatingRework.dll and ModularFramework.dll (Heating Rework 80f93cd).
Both returned 0 with grid=1. The simulated host skips native hooks. Vanilla UI Extender
build.ps1 and build_demo.ps1 passed, including the simulated section layout test.
Installed both provider DLLs and checked file hashes. Previous DLLs have the suffix .vue16backup.
Owner check pending on WRSR 1.2.0.9 with TesmioLoader API 4. In a disposable republic, open two
completed plants and an unrelated building. Check visibility, collapse, scrolling, popup input
and the native sections above Modules.

## Module popups, 21 December 2026

The owner reported text behind the tooltip. Keep the tooltip inside the grid and skip covered headings.
Draw the grid behind the installation and removal popups. Disable slot input while either popup is open.
Keep the same scroll height. Show up to three choices on each page. The API and save format stay the same.

Ran `./scripts/verify.ps1` (21/21 offline) and `./scripts/verify.ps1 -Full -Preset Release` (23/23 with SDK).
The simulated window checks the covered heading, input isolation, fixed height, installation, cancellation
and confirmed removal. Made row rounding explicit after a static check.
Ran `heating_loader_test.exe` with both load orders. Both returned 0 with grid=1.
Static analysis passed. Installed the verified framework DLL. Backup in build/before-popups.
Owner check pending for visibility, placement and clicks at different game scales.

## Persistent module grid, 21 December 2026

Framework 0c025b7d6656fec189c8dc7eb67009f47a4c8261 and Heating Rework
80f93cd016f8d1e75d3f7b072fe1c070ab64c2eb include local changes.

Grid extension v1 adds per-building storage, four columns, installation, hover details and removal confirmation.
The consumer supplies five small plant modules and icons. The trial controls heating effects.
The framework saves completed buildings with registered grid profiles even if their windows stay closed.
The inventory file uses the native snapshot and building identity. Unknown hook entries disable editing.

Ran `./scripts/verify.ps1` in each repository. Offline tests passed, 21/21 framework and 42/42 heating.
Ran `./scripts/verify.ps1 -Full -Preset Release` in each repository.
SDK test counts were 23/23 framework and 94/94 heating.
Corrected a missing inventory lookup after 22 heating failures. Fixed a pointer conversion after a static check.
Ran `heating_loader_test.exe` with both Release DLLs in heating_first and framework_first order.
Both returned 0 and reported grid=1. The hook pattern tests accept original code and Tesmio jumps.
The simulated host checks grid input and a synthetic save. No game test ran.
Both full checks passed formatting and static analysis. Backups are in the framework build/before-grid directory.
Installed both Release DLLs with the game closed. Both INI hashes stayed unchanged.
The installed DLLs passed the same loader tests in both orders.

Owner checks remain open for native alignment, clicks, save and reload, autosave, identity after demolition,
other save plugins and trial synchronization. Use a disposable republic.

## Small plant inventory display, 21 December 2026

Framework base `0c025b7`, Heating Rework base `80f93cd`. Both have local changes.
The owner confirmed collapse, scrolling and independent windows for the previous fixed row.
The framework now owns the profile registry, inventory linkage, free-slot calculation and display rows.
Heating Rework declares the standard small profile and supplies the placement and handle for the active single-plant trial.
The optional building extension is v1 on the v2 service. There is no new save format.
Unlinked plants show a labelled default layout. Test live changes and resume in a disposable republic.
The separate two-plant simulation has no live equipment inventories.

In each checkout, `./scripts/verify.ps1` and `./scripts/verify.ps1 -Full -Preset Release` passed.
Framework results were 20 Debug and 21 Release tests. Heating Rework passed 42 Debug and 94 Release tests.
Formatting and static analysis passed. See `build/modules-data-debug.log` and `build/modules-data-release.log`.
Both built and installed pairs passed the following mock host checks from the framework checkout.
Use the consumer and provider DLL paths in that order. Both orders logged profile status 0.

```powershell
../wrsr-heat-rework/build/Release/heating_loader_test.exe heating_first $consumer $provider
../wrsr-heat-rework/build/Release/heating_loader_test.exe framework_first $consumer $provider
```

With the game closed, Copy-Item saved the previous pair under the framework's `build/before-module-data/`
and replaced only the two local plugin DLLs. Get-FileHash confirmed both INI files were unchanged.
Installed SHA-256 values follow.

- ModularFramework.dll `A8C931E878D52E6C86EB1A9C5D673278CB9411DF4C37373CF2D4B1FEA05FBBEE`
- HeatingRework.dll `38FEEF94E19B0044EA635D7A24522DF14AA55C5A275950449BD56192DC5334E5`

See [Building modules](building-modules.md) for the owner checks.

## First native Modules test, 21 December 2026

The owner's screenshot shows the expanded Modules header and the full test row below the water gauges.
The loader log records installation at 14:26:22, the first small plant draw at 14:27:10 and expansion at 14:27:14.
Get-FileHash confirmed the prototype DLL listed below. No code change or rebuild.
Check collapse, independent windows, other building types, clipping and input at a second scale next.

## Small plant Modules prototype, 21 December 2026

Framework base `0c025b7`, Heating Rework base `80f93cd`, installed Heating Rework 0.20.0. No public API change.
The [owner test](modules-probe.md) covers a native header and one read-only row after the shared layout.
The initial Release check found implicit memcmp comparisons. After correction, `./scripts/verify.ps1` passed 20 Debug tests.
`./scripts/verify.ps1 -Full -Preset Release` passed all 21 tests, formatting and static analysis.
`./build/Release/mbf_sdk_test.exe` passed 85 assertions in three cases. The controls were mocks.
Python PE inspection confirmed the game hash, image size and three entry signatures. The stolen instructions total 14 bytes.

With $plugins set to D:/SteamLibrary/steamapps/common/SovietRepublic/tesmioloader/plugins, both commands returned zero.

```powershell
../wrsr-heat-rework/build/Release/heating_loader_test.exe heating_first "$plugins/HeatingRework.dll" (Resolve-Path build/Release/ModularFramework.dll)
../wrsr-heat-rework/build/Release/heating_loader_test.exe framework_first "$plugins/HeatingRework.dll" (Resolve-Path build/Release/ModularFramework.dll)
```

With the game closed, Copy-Item saved the previous DLL to build/before-modules-probe.dll and installed only ModularFramework.dll.
Get-FileHash verified SHA-256 `189DA1B20B134AB7F431B99AAE86AE8067094C94B12E5D49E31E596334BDB0FD` and an unchanged INI.
The missing ModulesProbe key defaults to 1. No game launch or live UI verification. Owner testing is next.

## Native toggle, 21 December 2026

See [the native toggle contract](native-toggle.md). Offline Python analysis used pefile and Capstone on the game and engine files. Republic MCP ran attach, inspect_module, list_modules, read_memory and detach. All 14 EXE samples matched. Three loaded mods intercept relevant imports. Check window identity, click propagation and layout passes before drawing a test row. Documentation only. No build, SDK test or in-game interaction.

## Building section inventory, 21 December 2026

[Section inventory and call sites](section-inventory.md). Offline Python analysis with pefile and Capstone identified six shared content calls, 27 direct toggle helper calls and 68 shared layout calls. Three callers add sewage information after the shared layout. Check cursor movement before choosing the final position. Documentation only. No SDK or in-game run.

## Native section trace, 21 December 2026

See [the native section trace](native-sections.md). Framework base `0c025b7`, Heating Rework base `80f93cd`. No interface change.
The offline inspection used `python -m pip install --target build/ui-tools capstone pefile --retries 1` with the bundled interpreter and read-only Python analysis.
`./scripts/verify.ps1` passed 20 Debug tests. `./build/Debug/mbf_module_section_test.exe` passed 24 assertions in two cases, including a synthetic small plant. No SDK rerun for this test-only change.
Republic MCP matched 13 code samples. No UI action, injection or installation occurred. Next, confirm the maintenance call arguments and the trial-to-building mapping in a disposable republic.

## Building window feasibility, 21 December 2026

Open [the interactive sample](modules-preview.html) in a browser. It uses synthetic data. The proposed position is below maintenance. The C++ model in `src/module_section.hpp` reads an EquipmentView. Use one instance per window. Show the section for free capacity or installed items, including records with missing definitions. Count each installed item once. Use the group rows to show where the free slots are. Update the model before input and drawing. Pass the key from the displayed header to toggle. Release the instance when the window closes.

The installed `media_soviet/scripts/SOVIETInstructions.txt` lines 1557–1600 expose window data and the referenced object. Focus can change the window index. The local Tesmio API 4 host table has no section registration function. The installed `gui/default.ini` defines control styles. These sources do not establish whether the game uses a common section list or separate draw calls.

Next, identify the native layout pass for an existing section. In a disposable republic, compare two open windows while the owner changes focus, expands one section and scrolls it out of view. Check the building reference and the change in content height. Before enabling a native adapter, verify that a test row moves the following controls, changes the scroll range, clips at the window edge and receives clicks only inside its bounds. Repeat at a second UI scale, with a construction tool active, after reload and with an unsupported building. Keep native integration disabled until these checks pass.

Framework base `0c025b7`, Heating Rework base `80f93cd`. No public interface change or consumer run. The first sandbox run could not lock vcpkg. The first local run omitted the new test and failed Release formatting. After correction, `./scripts/verify.ps1` passed 20 Debug tests. `./scripts/verify.ps1 -Full -Preset Release` passed 21 tests including the mock SDK host, formatting and static analysis. Both lists include mbf_module_section_test. No native test or installation occurred.

## Consumer comparison at 23:48 CET on 19 December 2026

The private provider based on `0c025b7` supported fuel efficiency, tank volume, temperature and workforce controls in the shared auxiliary group. Both loader orders passed the same 2,109 inventory layouts. Each order checked 1,079,808 previews, 10,545 production cases and 3,674 removals. The schema, registration capture and two validators agreed on all 32 records. Heating Rework based on `80f93cd` passed 25 Debug targets and two runs of 43 Release targets. All 42 paired save processes passed. Both files together rejected 1,585 truncated required prefixes and 1,585 single bit faults. See `build/phase6/curve-20261219-2349/` in Heating Rework. The framework interface did not change. The next integration work concerns shared station controller slots. A two-controller replacement needs a transaction for the full change. Keep native integration and checkpoints pending.

## Consumer comparison at 23:38 CET on 19 December 2026

The private provider based on `0c025b7` accepted 14 booster installations across the four station sizes in each loader order. Full auxiliary groups left all machinery slots available. Both validators accepted 29 equipment definitions. Heating Rework based on `80f93cd` passed 25 Debug targets and two runs of 43 Release targets. All 42 save processes passed. Both files together rejected 1,581 truncated required prefixes and 1,581 single bit faults. Separate HRTH11 district fixtures covered booster settings. See `build/phase6/booster-20261219-2339/` in Heating Rework. The framework interface did not change. Native checks remain pending.

## Consumer comparison at 23:28 CET on 19 December 2026

The private provider based on `0c025b7` supported all 90 ordered changes between different boiler types in both loader orders. Both validators accepted 28 definitions. The Heating Rework working tree based on `80f93cd` passed 25 Debug targets and two runs of 43 Release targets. HRTH10 preserved dispatch for mixed electric and combustion production. All 42 save processes passed. Both files together rejected 1,581 truncated required prefixes and 1,581 single bit faults. See `build/phase6/mixed-20261219-2329/` in Heating Rework. The framework interface did not change. Native checks remain pending.

## Consumer comparison at 23:16 CET on 19 December 2026

The private provider based on `0c025b7` passed a transformer test with both loader orders. Each order covered 298 installations, 36,816 cable previews and 2,301 completed changes. Both validators accepted the 26 heating equipment records. Heating Rework based on `80f93cd` passed 25 Debug targets and two runs of 43 Release targets. The HRTH9 tests included 42 save processes and rejection of 1,560 truncated required prefixes and 1,560 single bit faults. See `build/phase6/electric-20261219-2319/` in Heating Rework. The framework interface did not change. Native electricity checks remain pending.

## Consumer comparison at 23:06 CET on 19 December 2026

Both framework validators accepted the 22 heating definitions. The unchanged private provider based on `0c025b7` supported 56 boiler changes across the two loader orders. Heating Rework based on `80f93cd` passed 24 Debug targets and two runs of 42 Release targets. The private HRTH8 payload stores four fuels. All 42 save processes passed. Both files together rejected 1,544 truncated required prefixes and 1,544 single bit faults. See `build/phase6/combustion-20261219-2309/` in Heating Rework. The public interface did not change. The two test inventories are separate. Native identity checks remain pending.

## Consumer comparison at 22:58 CET on 19 December 2026

The unchanged private provider based on `0c025b7` supplied all 25 exchanger tier pairs to both loader orders. Both builds of `mbf_validate` accepted all 17 definitions. A separate capture in Heating Rework matched the JSONC records to every registered ID, category and slot cost. The Heating Rework working tree based on `80f93cd` passed 24 Debug targets and two runs of all 42 Release targets. The tests included 42 save processes. See `build/phase6/tiers-20261219-2259/` in that checkout. Native operation remains pending.

## Offline package validator on 19 December 2026

The [validator](packages.md) checks local manifests or individual equipment files. It shares the JSONC reader with the framework. The resolver checks version intervals, mandatory and optional dependencies, conflicts, cycles and blocked dependents. It reports source locations and keeps duplicate declarations from overriding each other. The CLI stops on a graph error before it reads the equipment files. It rejects paths outside the package, links and network drives. The first format and its limits are provisional.

### Verification at 22:47 CET

The framework working tree based on `0c025b7` passed 19 Debug targets with `./scripts/verify.ps1 -Analyze`. All 20 Release targets passed twice with `./scripts/verify.ps1 -Full -Preset Release -Analyze -Repeat 2`. Static analysis first found an unnecessary path copy. The corrected build passed. The package suite passed 28,582 assertions in six cases and ten more randomized orders. It checked 720 permutations, all 4,096 directed four-package graphs without self-edges against independent transitive closure and a chain of 4,096 packages. The two schema scripts passed 18 manifest cases and 15 equipment cases.

The separate Heating Rework checkout based on `80f93cd` tested both validator builds. Each gave the same exit code and diagnostic text in 279 CLI cases. Python graphlib supplied the independent reference for 107 acyclic and 149 cyclic graphs. Both builds accepted the 14 equipment records in the heating manifest. All 41 Heating Rework Release targets passed twice with the paired provider. The public C contract did not change. See `build/phase6/packages-20261219-2249/` here and `build/phase6/validator-pair-20261219-2249/` in the heating checkout.

**Limits and next implementation** — This is an offline check of explicitly supplied files in stable local directories. The game and loader do not scan packages. Building slot compatibility, external references, plugin data, translations, assets, replacement permissions and Workshop discovery still need work. Extend package checks when the corresponding inputs become available. Continue independent heating equipment work under point 7.3. Keep acceptance pending.

## Private equipment definitions on 19 December 2026

The [reader and registration tests](definitions.md) cover point 16.3.1.12 for a first equipment format. They accept UTF-8 JSON and JSONC with both comment forms and trailing commas. They reject invalid encoding, duplicate keys, numeric overflow, fractional slot counts, namespace conflicts and invalid rules. A diagnostic gives the first error, source name, line and character column. The provisional file limit is 4 MiB.

A complete valid file can register equipment before a building inventory opens. Existing C pointers remain valid. A failed file adds no entries. Both C and private registrations use the same inventory rules. The example separates installation research, required equipment counts and operating power. The reader does not open schema paths, scan for files or activate a plugin. No change was necessary to the version 2 C contract.

### Verification at 22:37 CET

The framework working tree based on `0c025b7` passed 15 Debug targets with `./scripts/verify.ps1 -Analyze`. All 16 Release targets passed twice with `./scripts/verify.ps1 -Full -Preset Release -Analyze -Repeat 2`. The first analysis found a width conversion in the size check. The corrected calculation uses the native size type. The definition suite passed 699 assertions in seven cases and ten more randomized orders. The separate `./tests/equipment_schema.ps1` check passed all 15 cases.

A Python reference used the standard JSON library and decimal arithmetic. All 24,576 comparisons matched, including 16,106 expected rejections. The Release reader parsed 100, 1,000 and 10,000 definitions in median times of 0.153, 1.747 and 16.882 ms over five trials per size. Each entry had a name and a property requirement. These results exclude file access, service publication and native calls.

The fixture in Heating Rework matched the 14 actual C registrations by ID, category and slot count. All 40 Heating Rework Release targets based on `80f93cd` passed twice with the new provider. The checks included both loader orders and 42 save processes. Evidence is in `build/phase6/defs-20261219-2239/` here and `build/phase6/defs-pair-20261219-2239/` in Heating Rework.

**Limits** — Keep the equipment reader separate from native activation. Building profiles and optional extensions require further validation.

## Phase 7.1 — Machinery condition on 19 December 2026

The private [wear model](wear.md) supports native machinery readings, elapsed days, actual use and exempt equipment. A group shares one condition and can use different performance curves for its members. Use the same machinery reading for all pumps in a station. Keep structural wear separate. A missing definition retains the saved condition. The model checks operating rules on binding and refresh. Construction shutdown suspends use. No extra save fields are necessary.

A replacement holds the old machine and its group at their previous condition. A new individual machine starts at full condition. A new member of an existing group inherits the surviving members' condition. This prevents a single addition from renewing the group. Supply the verified native condition after complete group renewal. The paired fixture checks that a 75% machine ignores an early full-condition reading during work. The new machine accepts a 98% reading after successful activation.

### Verification at 21:58 CET

The framework working tree based on `0c025b7` passed 14 Debug targets with `./scripts/verify.ps1 -Analyze`. All 15 Release targets passed twice with `./scripts/verify.ps1 -Full -Preset Release -Analyze -Repeat 2`. Repeated both checks after adding the operating requirement cache and shutdown tests. The wear suite passed 96,235 assertions in 11 cases and ten more randomized orders. An independent integer model made 742,627 exact condition comparisons over 24,387 edits, 7,812 reloads and 31,801 updates in 32 deterministic runs.

Three Release measurements used 1,024 panels with 64 machines each. Each scenario ran 180 updates. Median time per update for all panels was 0.0033–0.0037 ms for exempt equipment, 0.150–0.152 ms for shared native readings, 0.483–0.485 ms for individual elapsed wear and 0.723–0.743 ms for shared use. The test excluded native reads, setup and performance curve evaluation. These values apply to this computer and these synthetic inputs. See `build/phase6/wear-20261219-2159/` for the two reference programs, measurements, test reports and hashes.

The Heating Rework working tree based on `80f93cd` passed all 38 Release targets twice with the new provider. Both loader orders and 42 save processes passed. See `build/phase6/wear-pair-20261219-2159/` in that checkout. The public C interface remains at version 2.

**Limits and next steps** — Wear rules and factors remain private. The adapter must supply readings and apply each penalty once. Native wear, full group renewal and activation during replacement require owner tests. Keep checkpoint acceptance and balance open.

## Phase 7.1 — Construction and cancellation on 19 December 2026

The [offline model](construction.md) accepts an equipment preview and reserves one building. It checks deliveries against the quote, optional manual approval, labour, machinery and shutdown requirements. Standard replacement keeps the old machine in service at its current condition. Only successful activation replaces it. Custom stages can restrict a machine or the building. A power failure still affects ordinary operation.

The private BLD3 record adds the proposed change, stage definitions, costs, partial deliveries, approval and work progress. Load checks the order against the current definition and independently supplied construction policy. The paired test saves a replacement at three of eight installation workdays. It checks the original machine at 75% condition, completes the other five workdays and verifies the new serial, condition and waste.

### Verification at 21:19 CET

The framework working tree based on `0c025b7` passed 13 Debug targets with `./scripts/verify.ps1 -Analyze`. All 14 Release targets passed twice with `./scripts/verify.ps1 -Full -Preset Release -Analyze -Repeat 2`. Fixed an unchecked optional and an unnecessary copy after the initial analysis. Kept all checks enabled. The construction suite passed 7,245 assertions in eight cases and ten additional randomized test orders. It includes cancellation at eight different steps with waste on and off, fractional deliveries and eight consecutive loads with different handles. See `build/phase6/work-20261219-2119/`.

The Heating Rework working tree based on `80f93cd` passed all 35 existing Release targets twice with the new provider. Both DLL orders and 42 save processes passed. See `build/phase6/work-pair-20261219-2119/` in that checkout. The public C interface remains at version 2.

**Limits and next steps** — Supplies count as consumed at stage completion in these tests. Check that assumption against native resource use. Native orders, delivery, recycling, initial construction, parallel queues and live save events remain pending. Keep machine wear independent of structural wear. Leave native acceptance and balance open.

## Phase 6 — Staged inventory restoration on 19 December 2026

The [restore interface](inventory-restore.md) captures a complete session. The BLD2 payload includes a work stage, completion fraction and reserved machine serial for each building with work in progress. It preserves empty inventories, serial counters, inactive placeholders and binary settings. A work record that refers to an absent machine or building stops the load.

Build new panels with verified building identities and current operating properties before commit. Discarding a plan leaves previous bindings intact. A successful commit gives every restored panel a fresh handle. It rejects the old preview tickets and preserves unrelated sessions. An intervening edit, new binding or changed preview makes a plan stale. The private test probe restores and captures its inventory again after validating the companion set.

### Verification at 20:57 CET

On the working tree based on `0c025b7`, `./scripts/verify.ps1 -Analyze` passed 12 Debug targets. The command `./scripts/verify.ps1 -Full -Preset Release -Analyze -Repeat 2` passed all 13 Release targets twice. Formatting and analysis passed. MSVC could allocate while moving a result map or pending preview. The final implementation transfers ownership through pointers. Compile-time checks enforce the required nonthrowing moves and swaps. Explicit map entry access resolved a crash in the LLVM optional access check. All checks remain enabled.

The [restore suite](../tests/inventory_restore.cpp) passed 1,071 assertions in six cases and ten additional randomized test orders. A two-load test reversed all 128 building handles and retained all 8,192 machines with identical encoded bytes. Other tests checked failures after staging, interrupted edits, changed definitions, restoring inactive equipment, operational requirements, work reservations and ticket invalidation. See `build/phase6/restore-20261219-2057/` for the reports, input hashes, test orders and initial failures.

Heating Rework on the working tree based on `80f93cd` passed all 34 full Release targets twice. The paired test used the new probe and both DLL load orders passed. The public C interface remains at version 2.

**Limits and next steps** — Work status protects a panel during one job. Native construction orders, resource reservations, parallel queues and live save events remain pending. The adapter must supply trusted session identities, independent save generations and frozen layouts. Keep the two plugins staged until all participants can commit. Continue with typed heating controls and fuel state in the consumer. The next independent framework task is offline work stages and cancellation under point 16.3.1.6.

## Phase 6 — Paired companion recovery on 19 December 2026

The [file transaction](../src/save_transaction.cpp) now permits a client to protect a required prefix and recover optional data separately. Supply both callbacks or omit both. The equipment file always needs a complete checksum. During a save, check the exact staged bytes, both files and the pending marker before commit. Recovery is available only on load.

The [segmented record](../src/save_codec.cpp) protects the owner, slot, native snapshot, generation, version, required data, tail length and expected tail checksum. Reject a longer tail, changed prefix length or damaged header. A shorter tail or failed tail checksum requires explicit acceptance from the client after validation. The client must identify damaged frames and discard bad data. Store callback results temporarily. Discard them if a different participant fails.

### Verification at 20:34 CET

On the working tree based on `0c025b7`, `./scripts/verify.ps1 -Analyze` passed 11 Debug targets. The command `./scripts/verify.ps1 -Full -Preset Release -Analyze -Repeat 2` passed 12 Release targets twice. Formatting and analysis passed. The file suite passed 531 assertions in 10 cases. The new tests cover every byte and truncated prefix of an example record, invalid callback pairs, a changed boundary, partial writes and required equipment protection. See `build/phase6/save-pair-20261219-2034/` for reports and input hashes.

The [test probe](../tests/save_probe.cpp) supplies a synthetic equipment inventory and verifies a building with a new session handle. The separate Heating Rework host supplies a real thermal payload and validation callbacks. The consumer working tree based on `80f93cd` passed 33 Release targets twice. The host rejected mixed generations, missing participants, incomplete transactions, equipment damage and a damaged required header. Valid supply data survived a damaged return. The probe is separate from the plugin. The public API remains at version 2.

**Limits and next steps** — There is no native generation source or verified save lifecycle. The synthetic key does not establish a native building identity. See the staged inventory checks above. Keep live integration and acceptance pending.

## Phase 6 — Inventory service and paired offline tests

### Public contract on 19 December 2026

The public [C header](../include/mbf/api.h) and CMake export now use framework API 2. Version 1 of the inventory table supports creation, revision checks, item reads, previews, commits and close. See [the call sequence](../README.md#equipment-inventories). Use the matching consumer build. Leave the existing in-game prototype pair unchanged.

The [service](../src/inventory_service.cpp) owns one equipment panel for each open binding. A successful preview stores a pending proposal inside the provider. A commit repeats the panel checks. A successful edit through the dialog invalidates earlier tickets. Closing frees the panel. Reopening the same building creates a new handle. The provider copies inputs and writes item strings into caller-owned records.

**Limits** — The client supplies session and building keys. These keys do not establish native identity. The first adapter supports local categories and explicitly selected registered equipment. It does not expose shared-category permissions, advanced rules, costs or persistence across the C boundary. Registration still has no transaction rollback. Calls require one thread. Keep the provider loaded until all clients close their bindings.

### Verification at 20:18 CET

On the framework working tree based on `0c025b7`, `./scripts/verify.ps1 -Analyze` passed 11 Debug targets. The full command `./scripts/verify.ps1 -Full -Preset Release -Analyze -Repeat 2` passed all 12 Release targets twice. Formatting and analysis passed. The [four inventory service tests](../tests/inventory_service.cpp) passed 88 assertions. They cover panel and service edits on the same inventory, stale tickets, changed sessions, duplicate keys, invalid sizes and unchanged outputs on failure. See `build/phase6/inventory-20261219-2018/` for the reports and input hashes.

Heating Rework on the working tree based on `80f93cd` passed 31 full Release targets twice. The mock host loaded both DLLs in both orders. The consumer registered 14 definitions. The host used the same consumer adapter to configure and read a mixed boiler plant, pump and exchanger. These are offline checks. The native observer does not create inventories.

## Phase 5 — Offline equipment interface

### Equipment views and actions on 19 December 2026

Use the [panel model](../src/equipment_panel.hpp) with a frozen equipment layout. The layout contains the slot profile, catalog, costs, permitted upgrade labels, property bases and modifier plan. Give each building binding a unique session and building pair. Replace the session key after a republic change or a new binding. Use an instance serial only inside its own inventory.

The overview contains compact slot counts by category. It includes empty groups, items that occupy multiple slots, equipment condition, source, operating status and work progress. The selection page lists choices in identifier order. Each choice includes installation and operating requirements, installation cost and the current decision. A preview uses a copy of the inventory. It combines removal and installation costs. It shows the expected operating status and changes to properties, including effects on dependent equipment.

Use the [dialog controller](../src/equipment_dialog.hpp) to navigate the overview, selection, review and permanent removal warning. Call `synchronize` before drawing. Escape goes back one page. A closed dialog returns the key to the game. A change to the selected building or session closes the dialog. Call `refresh` on a change to conditions or work progress. Supply the complete current work status. A work item can lock its target or the full building. The current equipment remains installed during work.

Submit checks the proposed change again. A changed cost, effect or operating decision invalidates the preview. A rejection leaves the inventory intact. For a missing or incompatible definition, show the preserved name, source, condition and occupied slots. Block replacement. Require a separate warning and explicit confirmation before permanent removal. Give no refund in this case.

**Limits** — The panel owns a private test inventory. Successful actions complete immediately. The work status comes from the caller. The panel does not start construction, transfer goods, withdraw money or change a save. Test native controls, rendering, focus, resizing and interaction with the game before selecting an interface fallback. The public DLL interface remains at version 1. No Heating Rework types or native game calls enter the panel.

### Verification at 20:08 CET on 19 December 2026

On the framework working tree based on `0c025b7`, `./scripts/verify.ps1 -Analyze` passed 10 Debug targets. The full command `./scripts/verify.ps1 -Full -Preset Release -Analyze -Repeat 2` passed 11 Release targets twice. Static analysis initially reported repeated vector growth in the requirement list. The code now reserves storage for all messages. Formatting and analysis passed.

The [15 panel and dialog tests](../tests/equipment_panel.cpp) passed 313 assertions. They cover permissions, multi-slot changes, costs, dependent effects, missing equipment, progress, stale actions, repeat submissions, confirmation and Escape. See `build/phase5/equipment-panel-20261219-2009/` for the reports, hashes and scenario results.

Heating Rework on the working tree based on `80f93cd` passed all 29 full Release targets twice with the rebuilt provider. Both mock loader orders passed. The mock tests still exercise the version 1 registration contract only. They do not operate the new panel across the DLL boundary.

The version 2 service now uses the same inventory as the panel. See the phase 6 entry.

## Phase 4 — Offline companion transactions and building identity

### Save and load sequence

The [file writer](../src/save_transaction.hpp) belongs to a separate test library. The plugin does not call it. The adapter supplies a trusted directory, a slot, a new generation for each save and a list of participants. Each participant supplies its file name stem, data version and a read-only validator. The test client is independent of Heating Rework. Use one writer per slot. Serialize reads and writes.

1. Construct the transaction before the native save. It creates, flushes and checks a pending marker. No companion data moves at this stage.
2. If the native save fails and the old slot is definitely unchanged, call `native_unchanged`. This removes the marker. If the result is uncertain, leave the marker in place.
3. Only after confirmed native success, call `native_saved` with the native identity and all payloads. The writer creates new temporary files beside the destinations. It flushes and reads each one. It verifies the envelope, contents and participant rules before the first replacement.
4. Call `replace_next` once per participant. Each call checks the marker and staged data again. Windows replaces one file with write-through enabled. A single rename cannot commit a pair. Call `finish` to verify all final files and remove the marker.
5. On reload, `load_files` checks the marker and the expected snapshot. It validates each required file before it returns any payloads. Keep activation disabled on error. Do not remove an unresolved marker or use a temporary file as a recovery source. The writer keeps no backup history.

### Building identity

The [identity check](../src/building_identity.hpp) keeps session handles out of the saved records. The versioned building payload contains the identity and inventory for every saved key. The adapter must supply a canonical location and building type. Verify the construction day if recorded. A permanent ID takes precedence. If the saved ID is absent, the synthetic fallback also requires a reliable construction sequence at that site. A day alone cannot exclude a same-day replacement. No native source of this sequence is assumed. Use `match_buildings` after decoding and before applying any equipment. Reject an ambiguous, missing or conflicting match.

### Limits and next work

These tests simulate native success and failure. They do not prove protection against hardware power loss or a game that clears the slot directory during a save. Verify pre-save notification, marker survival, native success and failure events, an independent generation source and instance identity with the owner before connecting the writer. Test recovery of isolated thermal damage separately in the consumer. The current record checksum rejects a damaged envelope. Keep essential data checks separate from any future recovery of optional temperatures. Construction jobs and migration callbacks still need implementation.

### Offline verification on 19 December 2026

On the working tree based on `0c025b7`, `./scripts/verify.ps1 -Analyze` passed nine Debug targets. The full `./scripts/verify.ps1 -Full -Preset Release -Analyze -Repeat 2` passed all ten Release targets twice. Formatting and analysis passed. The first run exposed an unnecessary path copy. LLVM 16 then crashed on optional fields in structured bindings. The implementation now uses references to map entries. All analysis rules remain active.

The [restart test](../tests/save_restart.cmake) uses a new process for each reload. After zero, one or two replacements, the reader rejected both generations. After the final commit it accepted only the new one. Other tests cover a locked destination, changed files and markers, invalid payloads, duplicate names, repeated paused saves, Save As, autosave, an absent client, changed session handles and same-day replacements. See `build/phase4/persistence-20261219-1857/` for the reports and input hashes. Synthetic directories remain under each preset in `save-fixtures/` and `restart-fixtures/`. No DLL interface changed.

## Phase 4 — Property modifiers and companion records

### Property calculation

The internal [modifier plan](../src/modifiers.hpp) compiles after equipment registration. Each property owner supplies the group order and optional final limits. The plan sorts modifiers by their full IDs. Percentage values use fractions. An additive group adds its percentages before multiplication. A multiplicative group applies each factor separately. The strongest method uses the largest absolute change and keeps the first ID on a tie. Diminishing groups apply flat changes in descending order of magnitude and multiply the weight by the retention factor after each change. These two conventions are provisional for author testing.

Minimum groups apply the largest floor. Maximum groups apply the smallest ceiling. An override group accepts one definition. A different mod needs explicit permission for that override. Ordinary groups accept everyone unless the owner supplies a list. Duplicate identifiers and incompatible declarations fail compilation. The cache uses only the base value and relevant operating equipment counts. Use active_equipment after an inventory or condition change. Unavailable or inactive items keep their slots and have no effects. The calculation records group inputs and outputs for diagnostics. A failed custom calculation leaves the previous cached result intact.

### Companion data in memory

The internal [codec](../src/save_codec.hpp) uses length-prefixed binary fields, a format identifier and a CRC-32 check for accidental damage. Provisional guards limit each record to 256 MiB, each key to 4,096 bytes and each equipment collection to one million buildings and one million installed items. The equipment data retains serials, conditions, names, occupied slots, custom settings and opaque state. Unknown modules can survive a round trip.

Each participant has its own data version. Check the exact file set, role, version, slot, native snapshot and shared generation before returning any payload. A pending marker rejects the entire set. Decode each payload and confirm building identities before activation. A matching pair cannot prove freshness when the native snapshot repeats. The synthetic tests supply an independent expected generation. The game has not supplied one yet.

### Initial test plan

Exercise a transaction on disk with disposable fixtures under the build directory. Test interruption before replacement, between replacements and after both replacements. A pending marker must survive a failed commit. Verify that native failure before replacement preserves the previous pair. No native writes, lifecycle guarantees, building identity claims or public API changes are part of the current code.

### Verification on 19 December 2026

On the working tree based on 0c025b7, ./scripts/verify.ps1 -Analyze passed six Debug targets. The full ./scripts/verify.ps1 -Full -Preset Release -Analyze -Repeat 2 passed seven Release targets twice. Formatting and analysis passed. Tests include 120 modifier load orders, failed custom calculations, missing equipment, corrupted data with valid checksums, truncated records, mixed generations and stale pairs. See build/phase4/modifiers-20261219-1846/. The public DLL interface is unchanged.

## Phase 3 — Offline inventory and slot profiles

Use [inventory.hpp](../src/inventory.hpp) for the internal C++ model. The DLL continues to expose API v1. The inventory reads a copy of each selected v1 equipment definition. The owner of a category controls its capacity. Sharing a category permits installation. Capacity extensions require a separate grant. The [profile cache](../src/profile_cache.hpp) uses the building type, definition and declared numeric properties. Resolve it at definition load and when an input changes. Invalidate the affected definition when the profile rules change. Clear the cache when the republic changes.

Use preview for planning. Installation repeats the checks with the latest conditions. Replacement checks the proposed inventory with the old item removed. A failed operation leaves the original item and serial unchanged. Installation predicates see existing compatible records. Operating predicates see the installed set including the current item. A quantity condition checks installation, independent of the operating state. Callbacks must only read their inputs. The caller must suppress effects and resource use when the operating check fails.

Missing equipment retains its serial, name, category, occupied slots, condition, settings and state. A definition with a different category or slot count cannot activate that record. Restored compatible definitions must pass the operating check. Manual removal releases capacity. Serial numbers belong to this building only. They do not prove native building identity.

### Offline verification on 19 December 2026

On the working tree based on `0c025b7`, `./scripts/verify.ps1 -Analyze` passed four Debug targets. The initial analysis reported two unnecessary copies. Both were corrected. The script now selects the compiled sources for each build. The eight inventory tests include a v1 registration, two orders of registration, shared and restricted categories, quantity and conflict rules, rejected replacements, missing definitions, invalid saved records, a failed callback and profile invalidation.

`./scripts/verify.ps1 -Full -Preset Release -Analyze -Repeat 2` passed all five Release targets twice. Formatting and static analysis passed. The SDK test uses a mock host. Local evidence is under `build/phase3/inventory-20261219/`. The current test DLLs remain outside the game.

### Pending work

Profile authoring, repeated operation check caching, public access to the inventory, resource use and construction still require work. Do not infer native restoration from the in-memory constructor. No native save changes are enabled.

The paired consumer build based on `80f93cd` passed 19 Release checks twice with both plugin orders under the mock host. The owner previously verified the 0.1.0 pair with Heating Rework first in the game. The framework alone and the new inventory remain untested in the game.

## Checkpoint 1

The owner accepted the offline feasibility review. TesmioLoader API 4 provides service publication and lookup in separate startup phases. Native equipment jobs, reliable building identity, persistence and construction still require in-game evidence.

## Phase 1 — Repository and build infrastructure

The public service header and CMake target establish the boundary for local consumers. The core includes an initial slot check for installation previews and later package validation. No game code runs during offline tests.

| Target | Acceptance check |
|---|---|
| `mbf_api_test` | Read a C table in C++. Reject missing or truncated tables and incompatible versions. Accept a larger compatible table. |
| `mbf_slots_test` | Check default and multiple slots, full capacity, invalid occupancy, zero requests and integer overflow. |
| `mbf_sdk_test` | Use the optional SDK header to test publication to a mock host. Check missing callbacks, short host tables and refusal by the host. |
| `offline_benchmark` | Measure candidate slot checks in an optional optimized build. |

### Verification

The Debug and RelWithDebInfo builds passed both offline tests. The Release build passed all three tests with `./scripts/verify.ps1 -Full -Preset Release`. Formatting and core static analysis passed. The stability command repeated the two offline tests twice. The benchmark command produced a JSON report. The local consumer compiled against this checkout and passed its four Release tests. The consumer records both revisions under `build/Release/verified.json`.

The first repeated run duplicated developer shell paths. The script now reuses the active x64 environment. No in-game testing occurred.

## Phase 2 — Service and equipment prototype

The provider publishes the v1 table in Init. The table now includes equipment registration and lookup. Older tables with only size and version fail the new size check. The equipment registry copies identifiers and keeps earlier entries intact on duplicate requests. A consumer can register before or after the provider's Start call.

The offline equipment tests cover string ownership, duplicate and invalid definitions, and stable lookup pointers. The SDK test uses the plugin entry points with a mock host. The owner later confirmed native discovery and registration with Heating Rework first. No game state changes are enabled.

### Phase 2 verification

The independent Debug build passed three tests. The Release build passed four tests with `./scripts/verify.ps1 -Full -Preset Release -Analyze`. Formatting and static analysis passed. The consumer loaded both DLLs in both orders under a mock host. It verified registration, lookup, duplicate rejection and handling of missing and incompatible services. The paired revision record is in the consumer repository under `build/Release/verified.json`.

## Phase 2 follow-up

1. Check the framework alone in the game. The paired startup passed. Keep native actions disabled until integrations pass their checks.
2. Confirm the point when all clients have finished registration before adding validation across equipment definitions.
3. Keep the framework and dependent plugins on one save transaction identifier. Repeat the offline interruption, stale record and replacement tests with the owner before restoring equipment in the game.

Keep gameplay rules in the consumer repository. Framework package schemas, a full validator, equipment lifecycle and a Workshop release remain future work.
