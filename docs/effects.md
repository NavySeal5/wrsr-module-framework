# Module effects

## Equipment authors

Use [the factory drive](../examples/equipment.jsonc) without a property plugin. Run
`./build/Release/mbf_validate.exe --equipment sample examples/equipment.jsonc`.
The framework supplies `mbf:production_rate`. Its default base is 1. Its unit is a ratio.
The lower limit is zero. There is no upper limit in the calculation.
The framework applies the result to the supported types. See [native application](#native-application).
Each effect on this property must have the field `electricity`. Other properties do not accept it.

| Value | Electricity consumption |
|---|---|
| `"scale"` | Changes in proportion to the effect of this module |
| `"keep"` | Stays at the native value for this module |

Give each effect a unique ID in the equipment namespace, a property ID, a group ID and a finite value.
Use 0.2 for 20%. The property owner sets the group order. For production, use these groups in this order.

| Group | Calculation |
|---|---|
| mbf:flat | Add the values. |
| mbf:additive | Multiply by one plus the sum of the fractions. |
| mbf:multiplicative | Multiply by each factor of one plus the fraction. |
| mbf:strongest | Add the change with the largest absolute value. |
| mbf:diminishing | Add changes in decreasing order of magnitude. Halve the weight after each change. |
| mbf:minimum | Raise the result to the highest lower bound if necessary. |
| mbf:maximum | Decrease the result to the lowest upper bound if necessary. |
| mbf:override | Replace the value. Only the framework has permission for this group. |

Full modifier IDs determine the order and resolve ties. Each active unit contributes once.
A configured wear curve scales each contribution by its output factor. Zero output disables the contribution.
An override group accepts only one modifier definition. The owner can permit other namespaces explicitly.
For other groups, an empty permission list permits all namespaces. Include only the owner to keep a group private.

[The consumer example](../examples/consumer-effects.jsonc) requires the synthetic heat provider
in [the reference test](../tests/inventory_service.cpp). Declare the provider as a required package dependency.
The standalone validator has no plugin registry. It rejects unresolved consumer properties.
Use the provider test host to validate those groups and permissions. [Package discovery](package-scan.md) runs automatically at startup.
A host that calls loadEquipment supplies the JSONC bytes. No author DLL is necessary.

## Automatic registration

For framework-managed inventories, use the [provider service](providers.md). For a linked simulation, check `mbfLinkedEffects(api)` after you register the properties. Register one set with `registerConsumer`. Call `createBound` with that consumer ID in place of inventory creation. The framework claims the full set before the first delivery. On failure it closes the new inventory. Use the normal inventory functions for the returned handle. Skip the manual claim and dispatch steps below. Use manual claims only for a simulation that manages its own delivery.

Use `mbfBindSite` from [grid.h](../include/mbf/grid.h) to link an inventory to an existing building. Supply the asset, the current generation, X and Z, the expected counts in registration order and a separate output buffer. The helper requires both building and grid services. It checks all counts before and after the link. Allow a missing inventory on the first read only for a new site. Close the handle on failure. A failed second check requires the same cleanup.

## Plugin authors

1. Get API v2 and check `mbfEffects(api)` in [effects.h](../include/mbf/effects.h).
   A null pointer means that the extension is unavailable. Use one simulation thread.
   Keep the provider and callbacks loaded. Never reenter the API from a callback.
2. Register properties before dependent data. Give the owner namespace, qualified ID, unit (1 to 127 bytes),
   default base, finite limits and ordered groups. For custom groups supply a pure function.
   Return MBF_OK and write a finite result. The ordered input array expires at return.
3. Call `loadEquipment` with an independently authorized namespace and UTF-8 bytes.
   Register any additional modifiers after equipment registration. Complete registration before creating inventories.
   Treat a failed registration as a failed dependency. Stop setup for the affected package.
   Namespace checks assume trusted callers. They do not authenticate DLLs.
4. Create one inventory per building and session. Use the same handle for all clients.
   For a supported profile, enumerate its buildings and claim each applicable handle separately.
   Call `claim` with the property ID, a qualified consumer ID, extension version and callback.
   Submit all claims before the first dispatch. A second claim blocks both. An incompatible or null
   binding blocks application. After delivery a late claim returns MBF_STALE.
5. Supply requirement values with `condition`. Only the property owner supplies an unmodified base
   with `setBase`. Update this base when another source changes it. Read `operating` by serial
   after inventory revision changes to control custom behaviour.
6. Call `query` with an inventory preview token or zero for current operation. Read mode, reason,
   unit, base, result and limit flag. Request each contributing group by zero-based index.
   A query never applies a value. Discard stale tickets. Use `invalidate` to clear a calculation.
7. Call `dispatch` after claim collection. The selected callback receives the absolute result once
   per revision. Subsequent inventory, work, wear and condition changes update the callback automatically.
   Replace the previous contribution. Never multiply a modified rate again. Return MBF_OK on success.
   A null result means release the contribution and preserve unrelated changes.
   On callback failure the framework disables the route. No adapter takes over.
8. Close the handle on building removal or before unloading callbacks. Replace inventories on load or
   republic change. Recheck support and submit new claims. The existing save records contain equipment
   and condition. Caches, callbacks, claims, bases and results are transient.

## Native application

The framework applies `mbf:production_rate` to a building if all these conditions are true.

- The building type has an installed feature bit. See [the types](#building-types-that-the-hooks-cover).
- The asset has a module grid. An active module has a production effect, or the
  profile has a `baseProduction` other than 1.
- No consumer registered a production source for the asset or claimed the property.

A grid without a request callback uses the inventory of the framework. A module
with a property condition stays inactive there, because no component supplies the
property. A grid with a callback uses only a linked inventory. If a consumer
claims the property after a delivery, the framework releases its value first.

The framework calculates two factors with the same group rules and the same base.
The base is 1, or the `baseProduction` of a [package profile](profiles.md). A
profile of a plugin always has 1. The
production factor uses all active modules. The electricity factor uses only the
modules with `"scale"`. Both are relative to the native values. Two active
modules with +0.5 in the additive group, one `"scale"` and one `"keep"`, give
production 2 and electricity 1.5.

The factors stay relative to the native values. A base changes only the start of
the calculation. With base 0 and one `"scale"` module with +0.25 in the flat group,
both factors are 0.25. A `"keep"` module does not change the electricity factor.
Thus this factor stays at the base. A percentage group cannot increase a base of 0.

If the module data is blocked, for example after a rejected load, a building with
a base of 1 keeps its native values. A building with a different base gets the
base for both factors. Thus such a plant does not give its full native output.

- The electricity factor changes `CONSUMPTION_PER_SECOND` only. It does not change the
  electricity for each worker, the lamps or the output of a power plant.
- Production factor zero gives electricity zero, also with `"keep"`. A mine is
  different. It uses the native consumption multiplied by the electricity factor.
- The woodcutting post has the same type number as a mine. The framework does not
  change it. A linked inventory can show the mode Framework for it.
- `registerModifier` returns MBF_DENIED for this property. Use `registerProduction`
  from `mbfProductionEffects(api)` with MBF_ELECTRICITY_SCALE or MBF_ELECTRICITY_KEEP.
- The first production effect installs the hooks. Register all effects at startup.

### Owner test

Use the [Debug DLL](../BUILDING.md#developer-diagnostics) and a disposable republic.
The in-game check is pending.

1. Set `ProductionTest=1` in `tesmioloader/plugins/ModularFramework.ini`. Add the line
   to the section `[ModularFramework]` if it is not there. Start the game.
2. Check the loader log for `ProductionTest=1 assets=6` and `production features=15`.
3. Build `coal_processing`. Supply workers, coal and electricity. Record production,
   coal consumption and electricity for equal intervals without a module.
4. Install one module at a time and repeat. Compare with step 3.

| Module | Production | `CONSUMPTION_PER_SECOND` |
|---|---|---|
| Boost, more power | 1.5 | 1.5 |
| Boost, same power | 1.5 | 1 |
| Half rate | 0.5 | 0.5 |
| Both boosts | 2 | 1.5 |

5. Repeat with `water_treatment_small`, `sewage_treatment_small` and `oil_mine`.
6. Repeat with `powerplant_coal` and `coal_mine`. They have no
   `CONSUMPTION_PER_SECOND`, thus the two boosts must give the same result.
7. Make sure that a second building of the same type without modules does not change.
8. Remove the modules. Save and load. Make sure that the values are correct each time.

Use the Debug DLL with `ProductionTest=1` for a save with these modules.
The Release DLL has no definitions for the test modules.

## Recipe scaling of one building

[production.h](../include/mbf/production.h) is an optional extension of API v2.
It is for consumers that calculate the rate themselves. A source has priority
over the module effects of the same asset.
The production interface has no property, group or modifier. A consumer
registers one source for each building type during startup. The source gives
three ratios to the type definition: the factor for the inputs and outputs of
one tick, and the maxima of the input and output rows in the building window.
The framework asks once for each tick and uses the factor for both recipe
calls of that tick.

The first registration installs four features. If one is not available, the
others can operate. SCALING is for factories, power plants and heating plants.
It hooks the recipe function at RVA 0x18FCA0. It changes only the calls
that return to 0x1ECAAB and 0x1ECBEA. DISPLAY patches the window call at
0x720FE8 and the row calls at 0x7DAAAF, 0x7DAB27, 0x7DAC79 and 0x7DACF7.
It patches all five calls or none. It gives the game a temporary copy of the
list. It never writes the shared definition. The framework checks the hash of
the executable and the bytes. It chains to the current target of each call.
TREATMENT hooks 0x192450 for the call that returns to 0x1E93E4. MINES uses the
recipe hook for the call that returns to 0x1CC801. It also hooks the mine
tick 0x1CC4F0 to correct the measured output in the window, and 0x18FB60 for the
electricity of a mine (return 0x1CC812).
A consumer must read `features()` and keep native values when a bit is absent.
Game checks are pending.

### Building types that the hooks cover

Owner decision, 23 December 2026: extend the support to water and sewage
treatment, mines, water wells, power plants and electronics factories. This
replaces the decision to record the missing types only. The woodcutting post
and production lines are possible later additions. Farms and scrapyards are
not in scope. Treatment plants and mines have hooks now. Water wells do not. See the
[production study](production-study.md). This table comes from the disassembly of the same
executable. No type has a game check yet. The first test covers heating
plants only.

| Building type (number) | Tick function | Recipe scaled | Window numbers |
|---|---|---|---|
| FACTORY (6) | 0x1EC7B0 | Yes | Yes |
| POWERPLANT (0x11) | 0x1D20A0, then 0x1EC7B0 | Yes, see below | Yes, see below |
| HEATING_PLANT (0x46) | 0x4ACFD0, then 0x1EC7B0 | Yes | Yes |
| WATER_TREATMENT (0x61), SEWAGE_TREATMENT (0x62) | 0x1E92D0, recipe 0x192450 | Yes, TREATMENT | Yes, same window |
| MINE_OIL, IRON, COAL, URANIUM, BAUXITE, GRAVEL (7) | 0x1CC4F0, recipe call at 0x1CC7FC | Yes, MINES | Measured output, window 0x7C4190 |
| MINE_WOOD (7) | 0x1CC4F0, then 0x1CCAD0 | **No** | No, window 0x7C4190 |
| PRODUCTION_LINE (0x28) | 0x1E42C0, probable recipe 0x191C90 | **No** | No, window 0x7D26F0 |
| SCRAPYARD (0x6D) | 0x1643C0, probable recipe 0x1C8DE0 | **No** | No, window 0x7BEB50 |
| MINE_WATER, MINE_WATER_SURFACE (0x5C) | 0x1A1CE0, then 0x1CA000, no recipe call | **No** | No, window 0x7C4190 |
| FARM (9), STORAGE with a recipe | Not identified | **No** | Not identified |

- MINE_WOOD uses the mine tick, but it does not reach the recipe call.
- Wind and solar plants have no fuel recipe. Their files use
  `PRODUCTION_CONNECT_TO_WIND` and `PRODUCTION_CONNECT_TO_SUN`.
- The two electronics factories are type FACTORY. Their rates change with the
  year (`CONSUMPTION_INCREASE_ACCORDING_YEAR` and
  `PRODUCTION_DECREASE_ACCORDING_YEAR`). The recipe rows contain the year
  factor. The scaling thus includes it once.
- No vanilla STORAGE file has a recipe.
- **Do not register a source for a type without recipe scaling.** The
  interface does not reject it. Check the feature bit for the type. Without
  TREATMENT, a water or sewage treatment plant would show new maxima, but its
  production would not change.
- The electricity output of power plants and `CONSUMPTION_PER_SECOND` are
  recipe rows. The present hook scales them. The window has ten more row calls from 0x7DAF19 to 0x7DB7E9.
  The hooks do not change them.
- The recipe function also has a call at 0x7D78AC in the window code and one
  at 0x7C5208. These calls keep the native amount.
- Equipment from JSONC uses these hooks through [native application](#native-application).

### Electricity consumption

Owner decision, 23 December 2026: the module definition specifies if
electricity consumption increases linearly with production. The field
`electricity` is mandatory. Only the modules with `"scale"` change the
electricity. The field does not include the electricity for each worker.
The values of a consumer source have no electricity choice. They keep the
native behaviour of each type. See the [study](production-study.md#electricity-consumption).

## Production investigation and owner test

Heating Rework at 80f93cd documents the type 70 plant in `docs/code-map.md` and
`src/plugin/trace_hooks.cpp`. The call at RVA 0x1ECA6A enters 0x18E6B0 before fuel and heat transactions.
The original function updates worker accounting. The plant hook checks the enclosing distribution,
caller, source, limit 1 and rate range 0 to 1. This evidence does not establish a factory caller,
the effect of values above 1, or where the game records material and statistics changes.
The read-only check `./scripts/production-evidence.ps1` matched the image in the Heating Rework
plant study. The saved disassembly shows a multiply by the returned rate at 0x1ECA83
and a branch for nonpositive production at 0x1ECA92.
The image has five candidate direct calls to the rate function at 0x164544, 0x1CC71D,
0x1E442B, 0x1E93B0 and 0x1ECA6A. Three candidates call 0x1EC7B0 from 0x1566B8,
0x1D20D4 and 0x4AD034. Byte matches alone cannot identify a factory. A global change
could affect other building types and the Heating Rework callback.
A productivity display cannot verify production. No factory hook or memory write is installed.

1. In a disposable republic, select a vanilla factory with steady staff and power. Stop deliveries
   and exports during each sample. Record game, loader, DLC and mod versions, executable hash,
   building identity, clock interval, staff, inputs, outputs, storage limits and production statistics.
2. Repeat equal intervals with no module and with the drive. Supply research and power in the host.
   Without a feature bit for the type, expect Unsupported and unchanged native output. Record the factory caller,
   arguments, return value and the order of resource and statistics updates with a diagnostic trace.
3. Before enabling an adapter, verify the build, caller and building type. Verify any shared call
   and its current target module. Preserve the chain and worker accounting exactly once.
   Reject unknown patches. Establish safe input, output and workforce limits from measurements.
4. With a verified adapter, repeat from the same save below saturation. Compare 100 and 120 units
   before limits for a base of 100. Reject 144. Check recipe consumption and statistics.
   Repeat with scarce inputs, full storage, reduced staff and a second rate modifier.
5. Cut power, restore power, remove the drive, reinstall, save and reload. Check the original
   base and all other contributions each time. Change republics and check for stale effects.
   Repeat with both DLL load orders and a missing consumer.

Heating Rework must claim production only for controlled plants. Register efficiency, tank capacity,
heat loss and minimum workforce separately. Apply the result once in its integration layer.
Retain its powered 25% minimum at zero workforce, boiler, season, water, fuel and storage checks.
Credit measured heat only. Repeat Heating Rework test 30e and compare with the factory.
