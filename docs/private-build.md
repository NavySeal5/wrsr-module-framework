# Install and test a private build

Use a disposable republic. The native features of Module Framework 0.6.2 target
*Workers & Resources: Soviet Republic* 1.2.0.9. The framework checks the
game executable before it enables these features. A successful service
registration alone does not confirm that the game features work.

## Check hook failures

If a hook fails, Module Framework sends the affected feature names to Vanilla UI Extender with `reportProblem`. The framework groups failures at startup. It reports later failures when they occur.

Check `tesmioloader/tesmioloader.log` for the failed check. The log also records a failure if the extender cannot accept the report.

## Install the plugin

1. Install TesmioLoader with API 4 separately. This development build has no
   Workshop item. For the [Module Library](building-modules.md#module-library),
   enable Vanilla UI Extender 1.21 or later. The **Modules** section alone
   requires 1.7 or later. The equipment service and inventory storage can
   run without the UI plugin.
2. Follow the [build instructions](../BUILDING.md). Run this command in
   PowerShell from the repository root.

   ```powershell
   ./scripts/verify.ps1 -Preset Release -Full
   ```

3. Close the game. Copy `ModularFramework.dll`, `Dear-ImGui-LICENSE.txt`
   and `miniz-LICENSE.txt` from `build/Release` to `tesmioloader\plugins` in the game folder.
   Copy `ModularFramework.ini` only if the destination has no copy.
4. Restart the launcher and the game. First test Module Framework without
   dependent plugins. In `tesmioloader.log`, check the path of the DLL for
   `Module Framework 0.6.2`. Look for `ModularFramework  published mbf.framework v2`
   and `ModularFramework inventory hooks ready` before you test saves.
5. Close the game. Add a dependent plugin or [load the sample package](examples/replace-a-drive.md#load-the-example).
   Restart the game and check the registration result in the log.

## Category maintenance on main

The development build adds [Module maintenance](wear.md#module-maintenance)
after the native maintenance section. Use a disposable republic and a new
folder save. Use only saves from the current development format.
Keep the installed INI. The default lifetime applies if the file has no
ModuleMaintenance section.

## Set the options

The framework finds [JSONC packages](package-scan.md) at startup and checks the game functions that their effects need.
The building definitions determine which connections are available.
To change a default, edit the [INI file](../config/ModularFramework.ini) beside the active DLL. Restart the game after a change.

| Default | Function |
| --- | --- |
| `[ModularFramework]` `DisabledPackages=` | Exclude package IDs for troubleshooting. Separate IDs with commas. The default excludes none. |
| `[ModularFramework]` `ModuleConstruction=1` | Use [construction orders](construction.md) with maintenance on. With maintenance off or this key set to 0, installation is free and immediate. |
| `[ModuleInstallation]` `Default=workdays:2,steel:0.2` | Allow two workdays and 0.2 t of steel for a module without its own bill. [Connection costs](connection-types.md#construction-cost) have separate defaults. |
| `[ModuleMaintenance]` `Default=3650` | Set the number of game days to full wear. Use 0 to disable category wear. |
| `[ModuleRemovalWaste]` `Default=waste_other:0.100` | Set the waste type and mass in tonnes for removal. |

Finish all orders before you disable construction.
With waste management on, removal sends 0.100 t of waste to the game by default.
You can [change the type and mass of waste](native-waste.md#configure-module-removal).
The game selects the destination. A full or missing bin does not stop removal.
The game can overfill a bin or leave some waste unstored.
With waste management off, removal needs no bin and produces no waste.

[Developer diagnostics](../BUILDING.md#developer-diagnostics) require the
Debug DLL. Release ignores settings for construction tracing, waste tracing
and test production modules. For saves with those test modules, keep the
Debug DLL and `ProductionTest=1`.

## Protect the save

- Test [manual ZIP saves and ZIP autosaves](save-compatibility.md#zip-saves)
  in a disposable republic. Use folder saves if another mod needs save
  notifications. If ZIP verification fails, use **Save As** with compression
  off. Reload the new folder and check the modules.
- Back up the complete ZIP or save folder before each update. Keep
  `ModularFramework.inventory` and `ModularFramework.snapshot` with the game
  files and the files of other mods. Never mix files from different saves.
- If a plugin uses version 1 of the [save service](save-events.md), use
  ASCII folder names. Version 2 supports UTF-8 names.
- If one file is missing, restore a complete backup. Do the same if
  `ModularFramework.saving` or a framework `.tmp` file remains after you
  close the game. If both files are absent, [check for a backup before you
  confirm first use](save-compatibility.md#before-the-first-save).

## Update, disable or remove the plugin

Close the game before you change the installation.

- **Update** the plugin by replacing only the DLL. Keep your INI file.
  Earlier development inventories are unsupported.
  Use **Save As** for the first new save. Check the new folder before
  you replace the previous save.
- **Return to an earlier version** by [building and verifying that revision](../BUILDING.md#commands).
  Check the [inventory format](save-compatibility.md#file-versions).
  Keep a compatible save for each version.
- **Disable Module Framework.** Close the game. In the TesmioLoader launcher, disable dependent plugins first.
  Then disable Module Framework. To restore it, enable Module Framework and its dependent plugins before you start the game.
- **Remove Module Framework.** Remove its DLL. Keep the INI file for later use.
  Keep dependent plugins off while the framework is absent.
