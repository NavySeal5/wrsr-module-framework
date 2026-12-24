# Inventory restoration in the offline model

The [restore interface](../src/inventory_restore.hpp) belongs to the framework core. It does not change the public C interface. Use one simulation thread. Keep building and equipment definitions fixed during a load.

## Save

1. Supply the verified building identities and current building handles for one session. Include all buildings with an inventory, even if they have no equipment. Exclude unrelated buildings.
2. Call `capture_inventories`. This checks the complete session and matches each identity to one building. Capture does not change open panels or outstanding tickets.
3. Call `save::encode_buildings`. Keep the resulting bytes in the required framework record. Protect the entire record. The private BLD3 format includes the occupied slots, machine serials, last serial counter, condition, settings, opaque state and optional work status. A work record gives the stage, completion fraction and affected serial. Zero reserves the whole building. For [framework work orders](construction.md), also store the proposed change, quote, stages, supplies, phase and workdays. The target serial identifies the machine. Only one framework job can reserve the panel at a time.
4. Save the companion set through the transaction. Supply the same independently verified generation to each participant.

## Load

1. Check both the native snapshot and the required companion set. Decode the building data with `save::decode_buildings`. An unknown building, ambiguous identity or invalid equipment reference stops the load.
2. Rebuild the layouts and operational properties with verified current building handles. For a framework job, supply an independently verified construction policy with each rebuilt panel. A different quote, schedule, permission or shutdown rule stops the load. Construct `InventoryRestore` with the previous and destination session numbers. A new destination must be empty. It is also possible to replace the same session.
3. Keep the staged object private. Discard it if another participant fails. No live panel or preview changes during staging. The adapter must keep simulation edits out of the commit interval.
4. When all participants are ready, call `commit` once. The service checks the source handles, panel revisions, pending tickets and handle counter again. Creation of another panel after staging also makes the plan stale. This prevents a handle collision. Rebuild the plan after any such failure.
5. On success, use the returned map from saved keys to new inventory handles. Discard all previous panel pointers for the replaced session. Synchronize open dialogs with the new bindings. The old tickets are invalid. Unrelated sessions keep their panels and tickets.

A missing or incompatible equipment definition leaves the original occupied slots and saved data in place. The panel displays an inactive placeholder. When a compatible definition returns, the panel checks the current operating requirements. Restoration does not charge the original installation cost again.

## Limits

The [offline suite](../tests/inventory_restore.cpp) and [paired probe](../tests/save_probe.cpp) use synthetic identities. A status record alone restores the panel restriction. A full record also restores a simulated order. The framework cannot yet reconstruct native orders, deliveries, resource reservations or parallel queues. The native adapter still needs confirmed save events and independent generation and building identity sources. A cross-plugin activation protocol must keep all participants staged until every participant can commit.
