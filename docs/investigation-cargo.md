# Specialized cargo transfers

This report records the investigation before implementation. See the [people guide](native-people.md) and [storage guide](native-storage.md) for current coverage.

Static review, 31 December 2026. SOVIET64.exe 1.2.0.9, Steam build 26953348. The installed SHA-256 matched `3eb4649c01c6a4e01f86ace3bd8135d6359ec3774cf93e17ab69c0f1b65e6d28`. All addresses below are hexadecimal RVAs. No game test ran. This review excludes individual ingredients in mixed loads.

## What uses the station update

The parser at 68B08F–68B19D assigns vehicle types. The dispatch at 69F89B–69FA74 reads the type from vehicle definition +2B8. The following paths call the same station routine at 6BDD00.

| Vehicle | Type | Update or branch | Call to station routine |
| --- | --- | --- | --- |
| Road and road service | 1, 2 | 6CCDC0 | 6CE523 |
| Rail wagon, locomotive and rail service | 3, 4, 5 | 69F8F7–69F9A0 with stop checks | 69F9A0 |
| Ship | 6 | 713890 | 71609C |
| Airplane | 8 | 7021C0 | 702A84 |
| Helicopter | A | 70F730 | 70FF65 |

These calls confirm a common entry point. They do not establish which transfer branch runs at each stop. The [six existing cargo hooks](native-storage.md#live-cargo-speed) adjust ordinary goods, water or sewage, and mixed waste in both directions. Keep these shared hooks. Test each vehicle type before adding a second multiplier. The vehicle type differs from the transport class at vehicle definition +8650. The latter selects the cargo family.

## Uncovered paths

**Whole objects.** Vehicle type 9 is a container. The station update checks that type at 6C2AC2, 6C3D18, 6CA0DD and 6CA43F. It looks up the resource `vehicles` at 6C2DDF, 6C3940, 6C9934 and 6CB938. Separate branches use the station loading or unloading factor to advance progress at vehicle +1834. They test progress against a completion threshold. The existing [storage adapter](../src/native_storage_hooks.cpp) has no hook at these seven additions.

| Direction | Station factor reads | Progress additions |
| --- | --- | --- |
| Load | 6C8C43, 6C958B, 6CA2D4, 6CAACC | 6C8CC5, 6C960D, 6CA360, 6CAB60 |
| Unload | 6C2CF3, 6C3E09, 6CB720 | 6C2DB9, 6C3EDA, 6CB862 |

The exact assignment of each branch to purchases, stored vehicles, containers and individual carriers still needs a trace. Use separate tests for a loaded container and a carried vehicle. Record the station, carrier and object type at each addition. If a module applies, scale only the current increment. Keep the accumulated progress, threshold, resets, space checks and object ownership intact. Do not select a whole container by its contents.

**Cableway cabins.** The parser assigns type 7 at 68B143–68B156. The ordinary loading hook at 6C7D1E affects the amount calculated at 6C7EFA. A subsequent type 7 branch at 6C7F12–6C7F36 can replace that amount before the minimum at 6C7F46. The bonus can therefore disappear. The unload branch at 6C1F67–6C1F8A selects the cabin amount before the existing hook at 6C1FA8. Check both directions. Apply the load multiplier once after the final rate selection and before the stock limit if a trace confirms the overwrite.

**Garbage collection.** The mixed waste hooks at 6C6222 and 6C181D change the transfer budget. Class 17 decimal also has separate progress checks at 6C525A–6C52D1 and 6CB525–6CB5C5. Vehicle +1348 uses the vehicle definition values at +7878 and +787C. See 6C64C4, 6C6BE0, 6CB581 and 6C1A7F. The vehicle parser reads the garbage loading and unloading speeds at 40DDF9 and 40DF49. The progress can delay a phase change. A larger budget does not guarantee a shorter stop. Compare a collection stop and a transfer station. Measure the stock change and the time until departure separately. Do not scale the animation or phase timer without confirming which one limits the transfer.

## Other cargo systems

**Conveyors, dry bulk and oil pipes.** The parser assigns type B to `$TYPE_ENGINE` at 127325 and reads `$ENGINE_SPEED` at 129E98. In the installed building definitions, conveyor_engine, bulk_engine and pipe_pumping_station use 10. The corresponding conveyor_engine_3in_e, bulk_engine_3in_e and pipe_pumping_station2 use −10. The update at 156A39 calls 1CE280 for type B. The sign of definition +A28 at 1CE305 selects the negative branch at 1CFA70. The two paths use the magnitude in a time step calculation at 1CE357 and 1CFB20. They read the magnitude again for a ratio at 1CE7AF and 1CFF8E. The vehicle station factors at +A34 and +A38 do not control this calculation. Keep engine throughput separate. Preserve the sign and trace the ratio and actual stock movement on each path before adding any effect.

**Factory connections.** The engine update uses the building connection list at +A10, storage at +970 and the resource helper 4444C0. Examples include 1CE3A4, 1CED11, 1CF408 and 1CF44B. This does not establish a common speed for a direct factory connection or a forklift. Compare a direct connection, a forklift route and a vehicle stop with the same resource. Check the source and destination stocks. A shared resource helper is too broad a target for a station speed effect.

## Test order

1. Compare two stations of the same design with one speed module at only one site. Use the same cargo, power supply, vehicle, stop order and available space. Verify that ordinary road, rail, ship and aircraft operations reach the expected shared branch once per transfer step.
2. Check the cabin overwrite and the seven whole-object additions. Repeat with nearly full storage and with the module removed during a transfer. For whole objects, count the objects at both ends after save and reload.
3. Check garbage stock and phase timing. Retain the current family filters for mixtures.
4. Keep network throughput and direct factory connections under separate investigation. Test both signs of engine speed. Do not infer flow rate from a display or an animation.
