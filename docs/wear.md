# Equipment condition

Use the private [wear model](../src/wear.hpp) on the simulation thread. It implements point 16.3.1.7. The public C service does not yet expose these controls. It can read the [building wear](#read-building-wear) and bind [repair costs](#repair-costs).

## Prepare a layout

1. Register all equipment in the catalog. Create a `WearPlan` from that catalog and the rules for the layout. Assign it to `EquipmentLayout::wear` before you bind the panel. Keep the plan and definitions fixed for the session.
2. Select an input for each machine. Omit a rule or select `exempt` to skip wear. Use `native` for a verified building machinery reading. Use `building` for the structural wear of the building. Select `elapsed` for condition loss per game day or `use` for loss per unit of actual use. Define the quantity and its unit in the adapter.
3. Leave the group empty for separate condition records. Modules with the `building` input always share one record and cannot have a group name. Use a qualified group name to give all members one condition per building. Members must have the same input and rate. They can have different performance curves.
4. To change performance, supply a sequence of points from zero wear to full wear. Start with all factors at one. Use increasing wear values and linear interpolation between them. Output and efficiency can decrease. Resource consumption per unit can increase. Use a constant factor of one where no effect applies.

## Update condition

Pass the current panel key to `WearBinding::advance`. Give the elapsed game days and the quantities used since the previous update. A native value of one means new machinery. A value of zero means full wear. Omit the reading if it is unavailable. Pass structural condition only as `building_condition`. Never use it as the machinery reading. Never infer usage from rated output.

- The model adds actual use across a group. It counts elapsed time once per group. It skips groups without eligible members. A disabled member cannot report positive use. If another member operates, all members retain the shared group condition.
- The model checks operating requirements on inventory changes and panel refresh. Refresh the panel when a dependency changes. Construction shutdown takes effect at the current stage. Zero elapsed time consumes no usage or time.
- Invalid readings reject the complete interval. A successful change returns the number of affected instances and invalidates outstanding previews. Get the new key before the next operation.
- Read `WearPlan::performance` for eligible equipment. The adapter applies the selected factors once. It must account for native penalties already present. The framework does not modify native ratings or combine these factors with property modifiers.

## Building wear

Modules with the `building` input follow each reading. This includes inactive modules and modules in a replacement order. A repair of the building increases their condition. A new module takes the condition of the other modules with this input. If there are none, supply the building reading immediately after activation.

## Read building wear

[wear.h](../include/mbf/wear.h) is an optional extension of API v2. Get the table with `mbfWear(api)`. A null result means that the framework does not supply it.

1. Find the building in the current world on the simulation thread. Do not keep the pointer for a later call.
2. Set `structSize` to `sizeof(MbfWear)`. Call `read` with the pointer, the asset and the position of the building.
3. Use `building` only after `MBF_OK`. Zero means new. One means fully worn. On a failure, do not apply a penalty.

The result is structural wear only. It does not include machine wear. The value was compared with the game for a small heating plant and an iron plant. Verify it for each other building type.

## Repair costs

A module can follow one native wear value. There are two ways to bind it.

- JSONC: set the field [`wear`](definitions.md#file-format) of the equipment, for example `"wear": {"input": "machine", "repairShare": 0.25}`. `input` is `machine` or `building`. `repairShare` is from 0 to 1. The default is 0.25.
- C interface, for building wear only: get the table with `mbfWearRules(api)`. A null result means that the framework does not support it. At startup, after `registerEquipment`, call `bindBuilding` with the equipment ID and a share from 0 to 1. Use 0.25 for the default share.

One equipment ID follows one input with one share. A different second binding gives `MBF_DUPLICATE`. Thus `bindBuilding` gives this result for an ID with `"input": "machine"`. A binding does not change the performance of a module.

| Input | Native job | Native wear | Start of the log line |
|---|---|---|---|
| `building` | Reconstruction of the building (kind 18) | Structural wear | `MBF repair cost id=` |
| `machine` | Machine replacement (kind 19) | Machine wear | `MBF repair cost machines id=` |

When the player or an office starts one of these jobs, the framework adds installation cost × wear × share for each installed module with the applicable input. The two bills never mix. The game preview shows the same total. The cost comes from the installation recipe of the module. A material that the native bill does not contain becomes a new row. The building needs a module profile (`mbfGrid`). Module orders do not get this cost. If a value is not valid, the native bill does not change.

The machine wear comes from the game function 1C31B0. The framework calls it only if the bytes of the [native priority](construction.md#evidence) bindings are correct. This check does not need `ModuleConstruction`. A building without a machine life has a machine wear of zero and gets no cost.

The check of a machine replacement bill with module costs is offline only. No test in the game shows the preview, the deliveries or the completion of such a bill.

In the offline model, call `repair_surcharge` with `building` before a reconstruction, or with `native` before a machine replacement. The result is the sum of installation cost × wear × `repair_share` for the applicable modules. The default share is 0.25. The function does not change the panel or a native bill. The native bill does not use this function.

For example, four boilers at 50% wear each cost 2 t of steel and 8 workdays. They add 1 t of steel and 4 workdays.

## Replacement and recovery

The rules in this section apply to the `native`, `elapsed` and `use` inputs.

Keep a machine and its group at their original condition during a replacement or upgrade. Other groups can continue to wear. Power and shutdown rules remain independent. Cancellation leaves the old machine in place. Successful activation creates an individual machine at full condition. A new member of an existing group inherits the surviving members' condition. To renew all native machines, supply a verified new condition after the native job finishes.

The existing inventory record stores each machine's condition. Rebuild the groups from the current layout when loading. Reject inconsistent saved conditions within one group. Preserve missing definitions as inactive placeholders. The model stores no additional clocks. At load, supply zero elapsed time and no usage.

The [tests](../tests/wear.cpp) use synthetic readings. Check the native machinery value, update timing, overrides during replacement and successful renewal in a disposable republic before activation.
