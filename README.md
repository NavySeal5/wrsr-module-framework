# Modular Building Framework

This private project provides the foundation for reusable building equipment in Workers & Resources: Soviet Republic. Each mod owns its equipment and simulation rules. The framework will manage common functions such as installation, construction and storage of equipment state.

## Phase 1

Run `./scripts/verify.ps1` from the repository root in PowerShell. See [Build instructions](BUILDING.md), [Framework design](docs/design.md) and [Progress](docs/progress.md).

The offline targets work without Heating Rework. The core checks whether a module fits the available slots. The public header defines the first two fields of the service table. Tests cover C and C++ compatibility, table size, interface version and slot arithmetic. An optional SDK test uses a mock host.

There is no game DLL to install in this phase. Plugin discovery, equipment registration and game behaviour still require verification.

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

The planned provider publishes during `TsmPluginInit`. Consumers query during `TsmPluginStart`. Keep the table valid for the process lifetime. The API version, release version, definition format and save format have separate compatibility rules.
