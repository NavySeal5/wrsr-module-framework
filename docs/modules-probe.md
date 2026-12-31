# Small heating plant UI test

This page records an earlier read-only test at the end of the shared layout.
For the current build, use the [Modules and Library checks](building-modules.md#owner-test-in-a-disposable-republic).
It does not read the Heating Rework inventory, change equipment or write save data.

## Installation and removal

With the game closed, copy build/Release/ModularFramework.dll to the game's tesmioloader/plugins folder.
Keep the existing ModularFramework.ini. For a new installation, use the INI in the build folder.
Enable Vanilla UI Extender in the launcher. Restart the game.
To remove the hook, [rebuild and verify the DLL](../BUILDING.md#commands) from a compatible revision without the hook.
Close the game and replace only the DLL.
Do not remove the service while a dependent mod needs it.

## Owner checks

1. Start the game. Check tesmioloader/tesmioloader.log for the active DLL path and
   "ModularFramework UI installed". If the log says "UI disabled", record the reason.
2. Open a completed small heating plant. Scroll to the bottom of the shared sections.
   Look for a plus button and Modules. Check for "UI heating_plant_small drawn" in the log.
3. Click once. Check for a minus button and "Small heating plant (UI test)".
   The log should show "expanded". Click again and check for "collapsed". Hold the button to check for repeated toggles.
4. Pin two plants and change one section. Check the other window. Check a large plant, a residence and an unfinished plant.
   These three must have no Modules header.
5. Scroll the row partly out of view. Check overlap, clipping and click position at two UI scales.
   Check focus and Escape. With a construction tool active, check that the click does not place anything.
6. Reload and change republics. Check that the row still works. Record the game build, DLC, active mods, UI scale and log lines.
   For a fault, disable the probe and keep the log.

## Limits

The [native adapter](../src/native_section.cpp) accepts only the [inspected executable](native-sections.md).
It checks the executable SHA-256, image size, entry bytes and loaded import destinations.
It uses the loader trampoline for the original shared function. It rejects a changed entry.
The native control and text use the current game imports. The service stays available if the probe cannot start.

The filter requires a completed type 70 building with the exact asset name heating_plant_small.
Variants with that same name and type can qualify. The test does not distinguish DLC generations.
The adapter keeps up to 32 window and building address pairs. It stores only the collapsed flag and last draw time.
A new building or more than three seconds without a draw resets the flag. Immediate reuse of both addresses can retain it.
The test does not bind to a persistent building identity. See the [control trace](native-toggle.md).
The [shared sequence](section-inventory.md) can have further caller content after it.
Actual rendering, input, scroll extent and the boundary update require the owner checks above.
