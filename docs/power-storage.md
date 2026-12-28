# Local electricity storage at a power plant

Study of 27 December 2026. Game 1.2.0.9, Steam build 26953348.
All addresses are hexadecimal RVAs in `SOVIET64.exe`.
SHA-256 `3EB4649C01C6A4E01F86ACE3BD8135D6359EC3774CF93E17AB69C0F1B65E6D28`.

## Recommendation

Test a battery in one module slot of a wind plant. Use the plant's own
electricity connections. Let the grid take power first. Put some of the
remaining generation into the battery. When the wind stops, supply the
connected load until the battery is empty. Keep the original plant and
line limits. Show stored energy, charge rate and discharge rate separately.

The plant already has a small buffer. Its capacity also sets a limit on
how fast the plant can supply the grid. An increase in this capacity can
change both output and voltage behaviour. Keep a separate balance for
the battery. The existing [production effect](effects.md) scales the recipe.
It cannot keep this balance or supply a stopped recipe.

For the first test, define **need** as a shortfall at this plant's outputs.
A battery can then supply a switch before a second plant or an import
connection gets a turn. A rule that waits for all other sources would need
a later check across the network. A plant cannot supply an isolated load
through a broken line. The [game wiki](https://wiki.hoodedhorse.com/Workers_Resources_Soviet_Republic/Electricity)
describes demand and the effect of priority switches.

## What the game does

These results come from static analysis. See also the
[production study](production-study.md#power-plants) and the Waterworks
study in `../wrsr-water/HYDRO-GRID-RESEARCH.md`.

| Step | Evidence in this build |
|---|---|
| Set the rating | The parser uses the worker count when it is positive. For type 17, `132415–132494` adds electricity output divided by 60. At `132A6A–132AF3` the game combines it with a consumption term and makes a type 9 store for `eletric`. |
| Select plants | `152D55` calls `1D20A0` for plants with a positive sun or wind threshold. `152DC5` calls it for the other plants. The type 31 pass at `152E24` follows both. |
| Produce | `1D20D4` calls `1EC7B0`. The usual path uses the simulation step divided by 60 and the production rate. `18ED90` limits the recipe to available inputs and free storage. `193460` applies the result, including the stock change at `193575`. The recipe can run twice in one update. |
| Enable supply | `1ECE1A–1ECEB1` updates ten samples. `1ED040–1ED0BC` clears the source factor and sets it to 1 if the mean is positive or a second recipe check succeeded. That check can omit an electricity row with no storage target at `1ECB18–1ECB71`. |
| Reduce supply | `1D20DF` calls `1D6680`. For a plant with a positive factor and less than half its buffer full, `1D68A7–1D68BF` sets the factor to twice the fill fraction. Thus 20% full gives a factor of 0.4. A zero factor stays zero. |
| Select receivers | The plant builds lists from nearby connections and connected lines. `1D2519` skips another type 17 plant on the line path. `1D2750` propagates a supply factor before `1D2779` calls `1D6F60` to transfer energy. |
| Divide the offer | `1D6FE0–1D7035` sums positive free space in eligible receivers. This is a local request. The transfer path needs a sum above 0.01 and a running simulation. `1D7115–1D7164` requires a positive factor and limits the offer to the smaller of stock and capacity × simulation step for this caller. |
| Transfer | `1D71CA–1D7408` apportions the offer by free space and checks line limits, receiver room and stock. `1D7441–1D7474` multiplies by the source factor, adds the result to the source counter and receiver stock, then subtracts it from source stock. This measures delivery to the next receiver. |

The factor can fall to zero with energy still in the plant. A test that
only adds energy to its buffer can therefore fail after the last positive
production sample expires. A permanent factor of 1 can also energize a
line without a transfer. The code at `1D75BA` has a factor-only path.

### Readings for a test

Find the one record with kind 9 at `+90` in the building vector at
`+970` (stride `E0`). Check the resource pointer against world `+C370`.
Check all four pointers again after a reload. Heating Rework checks the
pointer layout in `src/diagnostics/network_scan.cpp`.

| Building pointer | Expected target | Use |
|---|---|---|
| `+10E0` | First resource row `+8` | Native stock |
| `+10E8` | First resource row `+C` | Supply factor |
| `+10F0` | Record `+A8` | Accumulated transfer at the source |
| `+10F8` | Record `+8C` | Native capacity |

At `1D6471` the game copies `+A8` to `+B0` and clears `+A8` when the
timer at `+AC` passes 1. Sample either side of the **same** transfer call.
Check that the stock decrease agrees with the counter increase. The
line display at `1D74FC` uses transfer divided by (segment limit × step).
It cannot tell how much additional energy the network could accept.

## Proposed experiment

1. Use one completed plant, one receiver and no other supply. First record
   stock before and after production, before and after distribution, and
   the factor at both grid calls. Check the receiver independently. Use a
   second isolated plant as a control. Repeat with no wind for more than
   ten updates, with the line disconnected, and with a restricted line.
2. Charge only from a measured net increase in the plant's own stock after
   normal delivery and local use. Keep at least half the native capacity
   in reserve when charging. Limit the transfer by free battery space and
   charge rate × step. Subtract the same amount from the plant. This makes
   room for the next recipe. A fuel plant could burn extra fuel to refill
   the battery. A rating minus a meter reading cannot establish generation.
3. For the first discharge test, wait for the native factor to reach zero.
   Test whether the battery can offer a limited amount through the same
   plant calls at `1D2750` and `1D2779`. Isolate any remaining plant stock.
   Limit the offer by stored charge, discharge rate × step and the original
   plant limit. Debit only the measured transfer. Restore unspent charge
   and the plant's own state. Check for voltage with no energy. Never
   repeat distribution or count an unused offer as delivered.
4. Test partial output separately. Keep the sum within the original plant
   rating. Verify that native supply gets priority at each receiver. Check
   two branches, priority switches, a second generator and exports. A
   switch can store energy before the final consumer draws it.
5. Keep the module state per plant and installed unit. Start empty. Save
   the balance with the matching republic snapshot and stable identity.
   Check removal, replacement, demolition, ID reuse, Save As, autosave
   and reload. Block operation on invalid data. Check pause, fast speed,
   disabled electricity and disabled equipment. Preserve Waterworks'
   turbine controls and exclude unknown sites.
6. Verify all calls on the active build. Chain to the current verified
   target once. Leave the feature off for unknown code, an alternate
   production path or an invalid storage layout. Keep the game adapter
   separate from the C++ energy calculation. No bindings changed in this study.

### Units and offline example

The installed `powerplant_wind1.ini` has production 15 and no worker
count. This gives a nominal 15 / 60 = 0.25 MW. The solar file gives
8 × 70 / 60 ≈ 9.33 MW. Use the simulation clock. Check the conversion
from recipe units to the displayed MWh against the native meter before
setting a module size. Waterworks also has a separate hydraulic model clock.

Run [the offline example](../scripts/power-storage-study.ps1) with
`./scripts/power-storage-study.ps1`. Its sample battery holds 3 recipe
units and can transfer 0.10 units per simulation time unit. It assumes
no losses. At zero generation it supplied 3 units in 30 time units at
both step sizes, 0.1 and 0.25. With a line limit of 0.04, it spent 0.004
in a step of 0.1. With the line disconnected it spent zero.

The model takes the accepted load limit and source factor as inputs.
It checks conservation for one receiver. It does not simulate the game's
voltage, receiver threshold, routing, speed settings or save process.
The figures are examples for tests. The module settings remain open.
