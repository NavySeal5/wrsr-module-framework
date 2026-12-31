# Built-in properties

## Supported paths

Use [production rate](effects.md) for the existing recipe effect. The independent electricity multiplier uses the same production adapter. It requires the same building support and a recipe electricity input. Verify the result in a disposable republic. A plugin that owns production also controls its recipe.

The following module reduces recipe electricity use by 25% at the same output. The default component is `recipe`. The electricity choice `keep` or `scale` belongs only to `mbf:production_rate`.

```jsonc
{
  "id": "demo:efficient_drive",
  "category": "demo:motors",
  "slots": 1,
  "effects": [
    {"id":"demo:saving", "property":"mbf:electricity_consumption",
     "component":"recipe", "group":"mbf:additive", "value":-0.25}
  ]
}
```

With a separate 20% production increase that uses `scale`, the electricity ratio is 1.20 × 0.75 = 0.90. With `keep`, it is 0.75. The scalar electricity query returns the independent factor, 0.75 in both cases. The native adapter combines the factors once. This change does not affect lights, worker consumption or electricity output.

## Additional slots

Use a structural part in a different category from the slot grant.

```jsonc
{
  "id": "demo:rack",
  "category": "demo:frames",
  "slots": 1,
  "effects": [
    {"id":"demo:extra", "property":"mbf:module_slots",
     "category":"demo:motors", "group":"mbf:flat", "value":2}
  ]
}
```

The profile must contain both categories. The owner of the target category must supply the grant or permit the equipment namespace to extend the category. Only a positive integer in the flat group is valid. The grid permits up to 128 slots in each category. Expansion does not change module count limits. A structural part cannot require an operating condition. Its slots persist until removal. A grant cannot support itself directly or through other categories.

Use a framework-managed grid. An external inventory link or site capacity callback cannot own the same layout. Remove dependent equipment and clear the pending orders before removing a rack. If support is missing after a load, the framework retains the affected records as inactive. Restore the original definitions and reload.

## Combine jobs and production

Use `mbf:worker_slots` alone to increase the job limit. At a staffed coal mine, additional workers can increase output. Empty jobs add no work. Keep the same workforce to test an independent rate change.

This example uses the [field test package](../examples/field-check/mbf) namespace. Add the equipment to the package and list its ID in the coal mine profile. It takes one slot. The installed tests keep the effects separate.

```jsonc
{
  "id": "fieldcheck:shift",
  "name": "Larger mine shift",
  "category": "fieldcheck:parts",
  "slots": 1,
  "effects": [
    {"id": "fieldcheck:shift.jobs", "property": "mbf:worker_slots",
     "group": "mbf:additive", "value": 1.0},
    {"id": "fieldcheck:shift.rate", "property": "mbf:production_rate",
     "group": "mbf:additive", "value": 0.5, "electricity": "scale"}
  ]
}
```

With 220 equally productive workers, the rate effect can give 1.5 times the original output. With all 440 jobs filled, output can reach 3 times the original amount. Supply, deposit quality and available storage still limit output. Power plants, heating plants and water treatment plants reach their maximum staff factor at 50% effective staffing. Extra jobs can help when productivity is low. They cannot raise that maximum. See [staff and output](native-people.md#staff-and-output).

The [production rate](effects.md) affects the recipe. Choose `"electricity": "scale"` or `"electricity": "keep"` for this effect. To increase only raw coal yield, replace the rate effect with `mbf:production`, specify `"resource": "rawcoal"` and omit `electricity`.

## Recipe and emission effects under test

These five effects require a framework-managed inventory. The first three apply to supported recipe rows. The last two require a known source building. See the limits below. A registered production source retains control of its own building. See the [field results](field-tests.md#in-game-results) for the scope of the game tests. Use [the test package](../examples/factory-check/mbf/manifest.jsonc) in a disposable republic.

| Property suffix after `mbf:` | Scope |
| --- | --- |
| `production` | Positive output rows in the shared recipe |
| `consumption` | Ordinary inputs identified by the original design |
| `consumption_per_second` | Timed inputs identified by the original design |
| `pollution_production` | New air pollution from identified building sources |
| `waste_production` | New queued production waste and direct generation at supported sources |

The [recipe adapter](native-recipes.md) supports the shared recipe for factories, power plants and heating plants. Use percentages or flat changes to the original recipe coefficients. Select a resource, a resource family or both. A flat change requires an unambiguous original coefficient. If a resource has both ordinary and timed inputs, the adapter leaves its input unchanged. A family filter needs an unambiguous family. The adapter also supports mine rows except woodcutting and selected treatment inputs. It leaves water, used water and treatment outputs unchanged to preserve the quality calculation.

The [emission adapters](native-waste.md#building-emissions) use two independent ratios. A value of `-0.5` in the additive group halves the selected new amount. Existing pollution, stored waste, demolition and removal waste stay unchanged. These hooks require a package that declares the applicable property.

## Automatic native effects

At startup, the framework selects the adapters that the packages need. Each adapter checks the game build and its bindings before use. Restart the game after a package change. Use a disposable republic for tests. The framework reads active equipment from the managed inventory of the current building. A linked simulation retains control of its own inventory. The adapter leaves shared building definitions unchanged.

| Game system | Properties | Limits |
| --- | --- | --- |
| [People](native-people.md) | `worker_slots`, `educated_worker_slots`, `service_slots`, `resident_capacity`, `passenger_capacity`, `living_quality` | Staff controls, role assignment, factory and selected plant output, service, housing and passenger admission. See the staff limits for each plant type. |
| [Utilities](native-utilities.md) | `water_consumption`, `sewage_production`, `heating_consumption` | Heating scales the network target and indoor requirement. The game controls withdrawal. The original tank capacity limits incoming heat. A water change can also affect sewage. |
| [Cargo](native-storage.md) | `loading_speed`, `unloading_speed` | Single-resource transfers accept a resource, vehicle family, both or neither. The same rule applies to cabin replacement amounts. Water, sewage, mixed waste and whole objects accept only a family or no filter. Use `vehicles` for whole objects. |
| [Electricity](native-electricity.md) | `electricity_consumption` | Lighting, living, loading and unloading have separate paths. |

See the [18 test modules](../examples/site-check/mbf/equipment.jsonc) and [owner checks](release-0.6.1.md#experimental-building-effects). Check effect availability in the Modules panel. Use the [field cases](field-tests.md) to check each effect.

## Units and limits

Use the [stacking order](effects.md#equipment-authors) and finite values. An additive value of `0.1` increases a positive base by 10%. The lower limit is zero. Each active unit contributes once. Removing a unit removes its contribution from the next calculation. A removal cannot undo past production, stock movements, emissions or admissions.

| Property group | Base and unit | Limits |
| --- | --- | --- |
| Production rate, electricity, utility demand, cargo speed and emissions | Ratio of 1 for the original amount | The game still applies supply and space limits. A ratio is independent of the building's absolute consumption. |
| Recipe rows | Design amount for each resource, per second for timed inputs | Only flat, additive and multiplicative changes reach the shared recipe. |
| Workers, residents and passengers | Original maximum in people | Round down. The native adapter keeps the original value for a result below 1 or outside its integer range. A lower player staff limit can still apply. |
| Service slots | Original customers per staff member | Round down in the native calculation. Keep the original value if the staff count or result is invalid. |
| Living quality | Current quality fraction after game wear | The preview uses design quality. The game adapter skips unsafe display values. |
| Module slots | Base category size in slots | Add whole slots only. Keep enough slots for installed and reserved units. |

The calculation API accepts wear weights. The package grid uses active counts for these native effects. Its preview does not predict wear or supply during the next game update.

## Read the preview

The [preview](../src/effect_preview.cpp) compares module counts and active effects before and after the proposed change. It uses design values and ratios. The grid shows the adapter status separately. A calculated result does not confirm that the game applied the change. Check the required setting and the startup log before you test the result in the game.

- A component percentage applies only to that part of consumption. A change from 100% to 75% for lighting reduces lighting demand by one quarter.
- Recipe results use design coefficients. Cargo speed uses a ratio for the filter. Actual throughput also depends on supply, staffing and free space.
- Service slots show customers per staff member. A design value does not include live wear.
- `no design value` means the preview lacks a usable base. A [custom provider](providers.md) can supply display text. A preview never activates a behaviour.

## Calculation only

The [property registry](../src/builtin_properties.cpp) supports calculations for the heating component of electricity and unsupported filter combinations. The game charges [electricity for heat transfer](native-electricity.md#electricity-for-heat-transfer) at the source. The framework excludes this small charge. Omit `component: "heating"` from electricity effects. Use `mbf:heating_consumption` for indoor heat demand. The scalar API cannot resolve filtered targets.

## Cargo filters

Use `resource` and `family` for [cargo speed](native-storage.md). For example, use `{"resource":"coal","family":"aggregate"}` for coal in an aggregate vehicle. The game controls storage limits. The [building selectors](selectors.md) can still read original storage properties.
