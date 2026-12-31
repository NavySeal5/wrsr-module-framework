# Utility demand at one building

The framework checks the utility hooks on game build `3eb4649c01c6` when a package requires a utility effect. Install the test package and restart the game.
The addresses below are hexadecimal offsets from the game image base.
Static inspection established the data flow. An in-game test is pending.

| Property | Hook | Effect |
|---|---|---|
| `mbf:water_consumption` | `1C97CA` | Scale the water request before the game checks available water. |
| `mbf:sewage_production` | `1C9E45` | Scale the common amount for both sewage components after the water check. |
| `mbf:heating_consumption` | `4AE1BA`, `4AE301`, `4AE741` | Adjust the network target and indoor heat requirement for the selected consumer. |

Each property has a base ratio of 1. The framework uses the active modules at the receiving building.
The framework changes local quantities only. The game makes all changes to utility stocks.
If the lookup fails, the original quantity stays in effect. The installer skips an address if its instructions have changed.

## Water and sewage

The calls at `1A499A`, `1A8B9D`, `1A8CED` and `1EA120` pass water demand to `1C9740`.
The game checks the water option at world offset `5DC`. It copies demand to XMM14.
The definition fields at `A48` and `A4C` select the water and sewage stores.
The game compares the request with supply at `1C99C4` and records consumption at `1C9A05`.
The sewage path uses the same XMM14 and a supply factor in XMM12.
The game adds the two components at `1C9E98` and `1C9EBC`. Its overflow check follows both additions.

A water reduction can also decrease sewage output.
For example, with full supply, a water ratio of 0.5 and sewage ratio of 1.5 give 75 percent of the original sewage.
A sewage modifier alone leaves water demand unchanged.
Production recipe inputs and outputs have separate properties.

## Heating

The game estimates heat demand at `4ACB10`. The transfer routine at `4AE100` calculates its own request from the source fill fraction, the receiving tank capacity, the connection factor and the stored heat. MBF changes the local target in both passes. The first pass adds all positive requests. The second pass calculates each receiver's share.

For a modified consumer, MBF limits the adjusted target to the original tank capacity. The game subtracts the stored heat from this target. A single receiver can get the full available flow even when its request is small. The game adds the transfer at `4AE4D0` without a final capacity check. MBF therefore limits the proposed flow to the remaining space before the pipe and electricity checks. The game subtracts and adds the same final quantity. MBF leaves existing stock, tank capacity, plants, pumps and exchangers unchanged.

At `4AE741` MBF scales the indoor requirement. The game calculates the withdrawal from the current stock and elapsed time. It compares withdrawal with the requirement at `4AE787` to determine the target temperature. A 25 percent demand reduction does not guarantee a 25 percent reduction in consumption on each update. An increase can exceed the available supply and lower room temperature. Heat transfer electricity has no separate modifier.

If any of the three hooks fails, MBF leaves all three calculations unchanged and reports the heating failure to the extender.

## Verification

The offline tests check ratio calculations and invalid inputs.
The MSVC probe passes synthetic values through each assembly bridge.
Its continuation checks the result, the other quantity, the building pointer, carry flag, MXCSR and selected live registers.

For the owner test, use two identical buildings in a disposable republic.
Supply both buildings with water. Compare water and sewage before and after each separate modifier.
Repeat with a water shortage and a full sewage tank.
Test indoor heat during cold weather with partial supply. Compare the indoor temperature targets.
With an increased demand modifier, test a nearly full tank. Check that the incoming quantity fits the free space. Remove each module and check that the original demand returns. Buildings on the same network can receive different shares when one request changes.
