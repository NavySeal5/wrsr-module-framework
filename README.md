# Modular Building Framework

This private project provides the foundation for reusable building equipment in Workers & Resources: Soviet Republic. Each mod owns its equipment and simulation rules. The framework will manage common functions such as installation, construction and storage of equipment state.

## Phase 2 prototype

Run `./scripts/verify.ps1` from the repository root in PowerShell. See [Build instructions](BUILDING.md), [Framework design](docs/design.md) and [Progress](docs/progress.md).

The framework works without Heating Rework. The core checks slot capacity and stores equipment definitions for the current process. The prototype does not install equipment, change buildings or write saves.

### Test a private build

1. Install TesmioLoader separately. Use the reviewed API 4 loader. This prototype has no Workshop item.
2. With the game closed, copy `ModularFramework.dll` and `ModularFramework.ini` from the full Release build to `tesmioloader\plugins`. Keep your existing INI file when you update the DLL.
3. Restart the launcher and game. Check `tesmioloader.log` for the expected plugin path and `ModularFramework  published mbf.framework v1`. First test without dependent plugins.
4. Close the game. Add a dependent plugin. Restart the game and check the registration result in the log. Use a disposable republic.
5. To disable the service, set `Enabled=0` under `[ModularFramework]` in the plugin INI file and restart the game. The loader can report that initialization failed. Required consumers must stay inactive. Restore `Enabled=1` and restart to enable the service.

To remove the prototype, close the game and remove its DLL. Keep the INI file for later use.

## Use the public interface

Point `MODULAR_FRAMEWORK_ROOT` at a local framework checkout. Include [the CMake entry point](cmake/ModularFrameworkApi.cmake) in the consumer project.

```cmake
include("${MODULAR_FRAMEWORK_ROOT}/cmake/ModularFrameworkApi.cmake")
if(NOT MBF_API_VERSION EQUAL 1)
    message(FATAL_ERROR "Expected framework API 1 in ${MODULAR_FRAMEWORK_ROOT}")
endif()
target_link_libraries(my_consumer PRIVATE ModularFramework::Api)
```

Include [mbf/api.h](include/mbf/api.h). The target provides headers only. Keep the framework implementation private.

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
