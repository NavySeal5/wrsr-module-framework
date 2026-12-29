# Modular Building Framework

Select **Module Library** in the left sidebar to [inspect modules before construction](docs/building-modules.md#module-library).
Browse all modules by category. Select a module to see its effects, costs and compatible buildings.
You can [add PNG icons](docs/building-modules.md#png-icons) to a Workshop item for modules and connections.

Enable Vanilla UI Extender 1.21 or later for the Library. The **Modules** section in a building requires version 1.7 or later.
Leave `ModulesProbe=1` for both controls. The equipment service and inventory hooks can run without the UI plugin.

This private project provides the foundation for reusable building equipment in Workers & Resources: Soviet Republic. Each mod owns its equipment and simulation rules. The framework will manage common functions such as installation, construction and storage of equipment state.

## Private prototype

Run `./scripts/verify.ps1` from the repository root in PowerShell. See [Build instructions](BUILDING.md), [Framework design](docs/design.md) and [Progress](docs/progress.md).

The framework works without Heating Rework. The core checks slot capacity and stores equipment definitions for the current process. The offline inventory tests install equipment in memory. See [the package validator](docs/packages.md), [equipment definitions](docs/definitions.md), [construction](docs/construction.md) and [machinery condition](docs/wear.md) for private test procedures. The [module grid](docs/building-modules.md) stores `ModularFramework.inventory` and `ModularFramework.snapshot` in each save folder. Keep the two files with the native files. The native format stays the same.

**Use folder saves.** ZIP archives omit module data. If the ZIP warning appears,
select **Save As**, turn off ZIP compression and use a new folder. Turn off ZIP
compression for autosaves too. Keep the last good folder until you check the new save.

Version 0.5.2 supports [UTF-8 save notifications](docs/save-events.md).
Use ASCII folder names if a dependent mod still uses version 1 of that service.

**Before you update**, back up the complete save folder. Version 0.5.2 can read matching files from 0.4.1, 0.5.0 and 0.5.1. Use **Save As** for the first new save. Versions before 0.5.1 cannot read the current save marker. If `ModularFramework.saving` or a framework temporary file remains after you close the game, restore a complete backup. If both files are absent, [check for a backup before you confirm first use](docs/save-compatibility.md).

### Test a private build

1. Install TesmioLoader separately. Use the reviewed API 4 loader. This prototype has no Workshop item.
2. With the game closed, copy `ModularFramework.dll` and `ModularFramework.ini` from the full Release build to `tesmioloader\plugins`. Keep your existing INI file when you update the DLL.
3. Restart the launcher and game. Check `tesmioloader.log` for the expected plugin path and `ModularFramework  published mbf.framework v2`. First test without dependent plugins.
4. Close the game. Add a dependent plugin. Restart the game and check the registration result in the log. Use a disposable republic.
5. To disable the service, set `Enabled=0` under `[ModularFramework]` in the plugin INI file and restart the game. The loader can report that initialization failed. Required consumers must stay inactive. Restore `Enabled=1` and restart to enable the service.

To use an earlier DLL, [build and verify the Release version](BUILDING.md#commands) from the required source revision. Close the game and replace only the DLL. Keep the installed INI file.

To remove the prototype, close the game and remove its DLL. Keep the INI file for later use.

Module authors can [set removal waste](docs/native-waste.md#configure-module-removal)
in `[ModuleRemovalWaste]`. Specify tonnes per component for each module ID.
With waste management on, a module without a recipe adds 0.100 t of other
waste to the local bin by default. With waste management off, removal
needs no bin and produces no waste.

The [waste diagnostic](docs/native-waste.md#run-the-diagnostic) is off by default.
Use it only in a disposable republic. It records game deposits in the loader log.

## Use the public interface

Point `MODULAR_FRAMEWORK_ROOT` at a local framework checkout. Include [the CMake entry point](cmake/ModularFrameworkApi.cmake) in the consumer project.

```cmake
include("${MODULAR_FRAMEWORK_ROOT}/cmake/ModularFrameworkApi.cmake")
if(NOT MBF_API_VERSION EQUAL 2)
    message(FATAL_ERROR "Expected framework API 2 in ${MODULAR_FRAMEWORK_ROOT}")
endif()
target_link_libraries(my_consumer PRIVATE ModularFramework::Api)
```

Include [mbf/api.h](include/mbf/api.h). The target provides headers only. Keep the framework implementation private.

See [module effects](docs/effects.md) for the optional effects v1 interface, data examples and production checks.

The initial service name is `mbf.framework`. The table starts with its size in bytes and the API version. A consumer must call `mbfApiCompatible` before using the table. The caller must receive a null pointer or a pointer to a readable size field. Check the size of each future extension before use.

The provider publishes during `TsmPluginInit`. Consumers query and register on the loader thread during `TsmPluginStart`. Do not assume that all other consumers have registered. The provider has no final registration callback in this prototype.

```cpp
// Use a checked host with a valid consume function.
const auto* api = static_cast<const MbfApi*>(host->consume(MBF_SERVICE_NAME, MBF_API_VERSION));
if (!mbfApiCompatible(api) || !api->registerEquipment || !api->findEquipment) {
    return 1;
}
const MbfEquipment part{sizeof(MbfEquipment), "sample:lamp", "shared:fixture", 1};
return api->registerEquipment(&part) == MBF_OK ? 0 : 1;
```

Use the format `namespace:name` for both identifiers. Use up to 127 bytes per identifier. Use lowercase ASCII letters, digits, dot, underscore and hyphen in each part. Set a positive slot count. The provider copies the strings. A lookup returns a read-only pointer valid for the process lifetime, or null if no result is available. Do not free the pointer.

Registration returns `MBF_OK`, `MBF_INVALID`, `MBF_DUPLICATE` or `MBF_ERROR`. A duplicate leaves the stored definition intact. A successful registration has no rollback. Check required dependencies before registration. The API version, release version, definition format and save format have separate compatibility rules.

## Equipment inventories

The current private build publishes service version 2. Use a matching consumer. Version 1 of the inventory table has its own size and version. Check `mbfInventoryCompatible(api->inventory)` after you check the main table. Leave the feature inactive if a required callback is absent.

1. Complete registration on the loader thread. Serialize inventory requests on one thread. Use a nonzero session and building pair for each inventory. Keep handles, revisions and tickets in memory only.
2. Call `create` once with an array of slot groups and the allowed equipment IDs. Use the exact size of `MbfSlotGroup` for each element. The framework copies the selected definitions. A category accepts equipment from its own namespace in this first adapter.
3. Set `structSize` on all records. Read `state` and use the returned revision for every `item` call. Discard the whole read on a stale revision. Each returned item contains its own strings.
4. Call `preview` with that revision. Use zero for the serial to install equipment. To replace equipment, supply the existing serial and the new ID. To remove it, supply the existing serial and a null ID.
5. Apply only the latest successful ticket for the same handle. A new valid preview request supersedes the previous ticket even when the equipment check fails. The provider checks the panel again on submission. The current offline operation completes immediately. The separate [staged construction model](docs/construction.md) is available in the offline core only. Resource transfers and native construction are pending.
6. Call `close` before the building or session ends. Closing invalidates every outstanding ticket. Close all bindings before provider shutdown.

The inventory calls return the registration status codes above plus `MBF_STALE`, `MBF_NOT_FOUND`, `MBF_NO_SPACE` and `MBF_DENIED`. Inspect the status before you use an output. A failed call leaves output storage unchanged. See [the C++ tests](tests/inventory_service.cpp) for complete call sequences.
