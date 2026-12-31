# Capacity of water, sewage and waste stores

Static review of SOVIET64.exe 1.2.0.9, Steam build 26953348. The installed SHA-256 matched `3eb4649c01c6a4e01f86ace3bd8135d6359ec3774cf93e17ab69c0f1b65e6d28`. All addresses are hexadecimal RVAs. No game test ran.

The framework leaves all storage limits to the game. This investigation describes the separate cargo paths.

## Water and sewage

Classes F and 10 use two resources. At 1A7AB0 the game checks the class, the row count and both resource pointers in order. At 1A7B00 it sums both amounts. The capacity helper receives the world and a record. A building address is necessary to select the correct module inventory.

| Read | Evidence |
| --- | --- |
| 1A1356 | The loop obtains the building store list from RBX at 1A12CE. |
| 1E6F39 | The game subtracts the paired stock at 1E6F46. The world is in R12. Check the owner of the record in R11. |
| 5DB6AA and 5DBA16 | The game obtains the list from the building at stack offset 98 and selects an entry at 5DB693 or 5DB9FF. |
| 6C1016 | The vehicle update selects the paired store from RSI and an index. Check the selected station and store before any change. |
| 1A307A, 1A33AA, 1A3AF8 and 1A3DAD | Class F branches also read the capacity field directly. |
| 1A362B, 1A400C, 1A410D, 1A4301, 1A43FE, 1A45F1, 1A4691 and 1A4E32 | Class 10 branches also read the capacity field directly. |
| 1C9EE2 | The sewage overflow calculation compares combined stock with a fraction of capacity. It subtracts quantities from both components at 1C9F35 and 1C9F60. |

A change to the shared helper alone can leave a lower overflow threshold. Verify each endpoint of transfers between two buildings. Preserve both stocks, the mixture ratio and the native overflow rules after removal and reload. Test a full source and a nearly full destination in both directions. Check what happens when water simulation is off.

## Waste

Class 11 hexadecimal is 17 decimal. The branch at 4489F3 skips the general goods capacity calculations. The store transfer at 444C76 and the vehicle transfer at 445273 check this class. Both read the target capacity directly at 444CB0 or 4452B4 and call 446120. The bin selection at 44D31E compares against the record capacity. Some stands contain several zero-capacity entries. Do not assign new capacity to these entries.

Before adding a waste route, verify bin purpose, owner and filter at each destination. Check internal bins, external stands and vehicle transfers with the same load. A capacity change must preserve separate filters and the occupied volume of each bin. Verify full bins after module removal and reload. Keep cargo transfer speed and the vehicle phase timer separate from bin capacity.
