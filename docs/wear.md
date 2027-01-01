# Equipment condition

## Module maintenance

Each occupied module category has one wear value per building. All modules in
the category use that value. A new module inherits the wear of the category.
When you remove the last module, the framework clears the value. Connection
orders and empty categories do not get maintenance rows.

Enable maintenance in the game and set `ModuleConstruction=1` in the
framework INI. For the building window, use Vanilla UI Extender 1.21 or
later. Restart the game after an INI change.
Check the loader log for `MBF category maintenance ready`.

Open **Module maintenance** below the native maintenance section. Check
the wear, workdays and materials. Select **Service** to request work.
Select **Cancel** to remove a queued request. After work starts, use the
native reconstruction window to pay for work or cancel it.

A building can have one category order at a time. Finish installation,
replacement and connection orders first. The framework stops changes to
the inventory during service. A completed order clears the wear of its
category. Cancellation keeps the wear. Automatic search waits one game
day after cancellation. Manual service remains available.

### Automatic search

Enable automatic search and **Machine replacement** in the construction
office. Set its normal machine wear threshold. A category at or above
that threshold can request service. The framework checks the distance
between the building and office origins against the office range. The
game makes the final assignment. If several categories qualify, the
framework requests the one with the most wear first.

The threshold applies only when automatic search creates an order.
You can select **Service** below the threshold. Once an order exists,
any eligible office with **Machine replacement** enabled can take it,
even if that office has a higher threshold.

The order uses stage 18. The initial search uses class 7 and a score of
100%. The bill uses actual category wear. The native structural wear
test still applies. A new or reconstructed building can wait for wear
above zero. A rounded value of 0% does not always mean zero.

### Wear and cost

Use the registered category ID in the framework INI. The value is the
number of game days from new to full wear. The range is 0 to 365000.
Zero disables the category. The example gives boilers a life of five
game years and other categories a life of ten game years.

```ini
[ModuleMaintenance]
Default=3650
heating:boiler=1825
```

Wear increases with game time, including idle time. It stops while the
game maintenance setting is off or the category has an order. The
framework does not apply production penalties. Existing native repair
cost bindings remain independent. Set the lifetime to zero for a category
that should use only the native repair bill.

The bill is the sum of the installed module recipes multiplied by category
wear and the building cost factor. For example, two boilers each need
8 workdays and 2 t of steel for installation. At 50% wear and the standard
cost factor, service needs 8 workdays and 2 t of steel. The bill must fit
the native limit of nine materials. All installed members need a valid
recipe.

The maintenance section stores positive wear and service orders.
It is empty until a category has wear. Use the current development
format for [inventory tests](save-compatibility.md).

### In-game check for the owner

1. Use a disposable republic. Set a short lifetime for one test category.
   Install two modules in that category and one module in another category.
2. Check the separate section with the native section open and closed.
   Scroll the window. Check the service button at two interface scales.
3. Disable reconstruction at one office. Enable machine replacement.
   Check the category below and above the threshold. Compare an office
   outside the search range and one with machine replacement off.
   Below the threshold, check that no automatic order starts. Select
   **Service**. Check that the enabled office takes the order and the
   bill still matches the wear shown before you selected **Service**.
4. Save during delivery. Reload and finish the order. Check that the
   modules keep their slots and only the selected category returns to
   zero wear. Compare the native structural and machinery wear.
5. Cancel a second order. Check wear and office links. Check a newly
   reconstructed building at exact zero wear and after wear increases.
6. Disable game maintenance. Check that wear stops. Enable it again and
   check that the framework counts only new time.

## Private equipment model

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

| Input | Native job | Native wear | Start of the Debug log line |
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
