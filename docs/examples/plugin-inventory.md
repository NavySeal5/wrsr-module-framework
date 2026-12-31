# Register a fan and check its inventory from C++

Use this example in a TesmioLoader plugin. Register a fan, install it in
a temporary inventory and read its serial number. This test uses one slot.
It creates no building window, work order or save file.

## Add the public headers

Set `MODULAR_FRAMEWORK_ROOT` to this checkout. Add these lines after you
create your plugin target. Replace `my_plugin` with the target name.
The target also needs the [TesmioLoader API 4 header](../../BUILDING.md#commands).

```cmake
include("${MODULAR_FRAMEWORK_ROOT}/cmake/ModularFrameworkApi.cmake")
if(NOT MBF_API_VERSION EQUAL 2)
    message(FATAL_ERROR "This plugin requires Module Framework API 2")
endif()
target_link_libraries(my_plugin PRIVATE ModularFramework::Api)
```

The [CMake target](../../cmake/ModularFrameworkApi.cmake) supplies headers
only. At run time, TesmioLoader supplies the service pointer.

## Register the fan once

Keep the host pointer from `TsmPluginInit`. Call `registerFan(host)` from
`TsmPluginStart` on the loader thread. Check the main table and the inventory
table separately. Keep the feature off if the function returns `nullptr`.

```cpp
#include <cstddef>
#include <mbf/api.h>
#include <tesmio_api.h>

const MbfInventoryApi* registerFan(const TsmHost* host) {
    if (!host || host->apiVersion < TSM_API_VERSION ||
        host->structSize < offsetof(TsmHost, consume) + sizeof(host->consume) ||
        !host->consume) {
        return nullptr;
    }
    const auto* api = static_cast<const MbfApi*>(
        host->consume(MBF_SERVICE_NAME, MBF_API_VERSION));
    if (!mbfApiCompatible(api) || !api->registerEquipment ||
        !mbfInventoryCompatible(api->inventory)) {
        return nullptr;
    }

    const MbfEquipment fan{sizeof(MbfEquipment), "vent:fan", "vent:motor", 1};
    return api->registerEquipment(&fan) == MBF_OK ? api->inventory : nullptr;
}
```

Use `namespace:name` for the equipment ID and the category. Use lowercase
ASCII letters, digits, dots, underscores or hyphens. The maximum length
of each ID is 127 bytes. Set the slot count to at least one.

The framework copies the strings. A duplicate ID gives `MBF_DUPLICATE` and leaves the
first definition in place. Check dependencies before registration. You cannot
undo a successful registration. Other plugins can still register later.
For a lookup, check `api->findEquipment` before you call it. The result is
null or a read-only record that the framework owns. Never free it.

## Install the fan and read the result

Put this code after `registerFan`. Call `checkFan` after registration.
Pass the inventory table by reference and a local `MbfInventoryItem` for
the result. Run all inventory calls on one thread. The example uses
index 0 because the inventory is empty before the installation.

```cpp
uint32_t installInEmptyInventory(const MbfInventoryApi& inv, uint64_t handle,
                                 MbfInventoryItem& item) {
    MbfInventoryState state{sizeof(MbfInventoryState)};
    auto status = inv.state(handle, &state);
    if (status != MBF_OK) return status;

    const MbfInventoryChange add{
        sizeof(MbfInventoryChange), handle, state.revision, 0, "vent:fan"};
    MbfInventoryTicket ticket{sizeof(MbfInventoryTicket)};
    status = inv.preview(&add, &ticket);
    if (status != MBF_OK) return status;

    status = inv.apply(handle, ticket.token);
    if (status != MBF_OK) return status;

    status = inv.state(handle, &state);
    if (status != MBF_OK) return status;
    item.structSize = sizeof(MbfInventoryItem);
    return inv.item(handle, state.revision, 0, &item);
}

uint32_t checkFan(const MbfInventoryApi& inv, MbfInventoryItem& item) {
    const MbfSlotGroup group{sizeof(MbfSlotGroup), 1, "vent:motor"};
    const char* ids[] = {"vent:fan"};
    const MbfInventorySpec spec{
        sizeof(MbfInventorySpec), 1, 101, 42, &group, 1, ids};
    uint64_t handle = 0;
    const auto opened = inv.create(&spec, &handle);
    if (opened != MBF_OK) return opened;

    const auto result = installInEmptyInventory(inv, handle, item);
    const auto closed = inv.close(handle);
    return result == MBF_OK ? closed : result;
}
```

Expect `MBF_OK`, `item.id` equal to `vent:fan`, `item.slots` equal to 1
and a nonzero `item.serial`. The item contains copies of the strings.
You can read them after `close`. Ignore the output if a call fails.

## Use the same calls for a building

Replace the test values 101 and 42 with a unique pair of nonzero session
and building IDs. Create one inventory per pair. Keep it open until the
building or session ends. Call `close` before you release the building or
change the republic. Never save handles, revisions or tickets.

| Action | `serial` in `MbfInventoryChange` | `equipmentId` |
| --- | --- | --- |
| Install | 0 | New equipment ID |
| Replace | Current item serial | New equipment ID |
| Remove | Current item serial | `nullptr` |

Read `state` before each change. Use its revision for the whole list of
items, from index 0 to `count - 1`. A new preview for the same handle
cancels the previous ticket even if the equipment check fails. Apply the
latest successful ticket once. If you get `MBF_STALE`, discard the old
list and ticket. Read the state again before you retry.

For player orders, [configure and link the building grid](../building-modules.md#consumer-interface).
For more test cases, see the [inventory tests](../../tests/inventory_service.cpp)
and the [public API](../../include/mbf/api.h).
