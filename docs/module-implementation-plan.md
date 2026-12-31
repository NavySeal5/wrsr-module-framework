# Module Framework implementation plan

The [decision record](module-extension-review.md) defines the scope. See the [design](design.md) for the contracts and the [implementation log](progress.md) for changes and test evidence.

## Implementation status

This build is private. The owner tested the modules in the [four field packages](field-tests.md) and reported no remaining problems. At water treatment, more workers arrived and throughput stayed at the original limit. The report does not include measurements for each case. The building overview column in T09 and the change of republic in T33 still need separate checks. Run the [game test checklist](release-0.6.1.md) on the build intended for release.

| Phase | Implemented | Open checks and work |
| --- | --- | --- |
| 0 | API v2 and inventory format 1. The provider service requires version 2. | Use the current SDK. Test folder saves in a disposable republic. |
| 1–2 | [Selectors and merged profiles](selectors.md), category dependencies, private categories and static DLL layouts | Verify DLC and Workshop design facts. Dynamic and linked layouts stay under the control of their owner. |
| 3–4 | [Provider registration and behaviour state](providers.md), simulation clock, parameter bounds, active inventory index and read-only shutdown | Verify discovery, demolition, world changes and all game speeds. A missed clock binding can combine updates. |
| 5 | [Built-in calculations](builtin-properties.md), [shared recipes](native-recipes.md), resource and cargo families, heat demand, emissions, people, utility and [cargo speed](native-storage.md) adapters | Check each enabled path in the game. Goods capacity and heat transfer electricity are out of scope. |
| 6 | Modules panel and Library, numerical previews, provider formatting, shared ports, Heating Rework registration and count checks | Check construction costs, saved orders, the linked plant and Waterworks turbines in the game. |
| 7 | [Design validation and examples](../examples/expansion), test suites and [site benchmark](providers.md#measure-provider-cost) | Run the [game checklist](release-0.6.1.md). Compare costs in the same republic. |

## Rules for authors

- Build DLL providers with the current SDK. Earlier development inventories are unsupported. Use a new disposable republic and folder saves.
- Use Vanilla UI Extender for the panel and Library. The framework finds JSONC packages automatically. Restart after a package change. Keep the [test modules and diagnostic probes](../BUILDING.md#developer-diagnostics) that require Debug out of Release.
- Select designs by type, recipe, asset or other [design facts](selectors.md). A DLL can supply a custom selector. Exclude instance identifiers. Two buildings of the same design can have different inventories.
- Add equipment and slots through contributions. Keep one owner for each category. Test two independent extensions on the same building in both load orders. Check private categories, missing dependencies and conflicting owners.
- Register a property provider or a reusable behaviour once. Use a separate binding for each use of a behaviour. Each installed module has separate state for each binding. Check repair, replacement, reload and a missing provider. Use the simulation clock for updates. Use [inventory events](inventory-events.md) to observe changes.

## Native effects

Change the applicable input where possible. Keep the game rules for productivity, supplies and physical limits. Check the [property list](builtin-properties.md) for supported combinations. The [storage investigation](investigation-special-storage.md) describes the logistics limits.

| Group | Scope | Required check |
| --- | --- | --- |
| 5A | Production rate, independent electricity consumption and component filters. | Change power use at fixed output. Combine with existing scale and keep rules. Count each change once. |
| 5B | Individual recipe outputs, inputs, per-second consumption, heating demand, water use and sewage generation. | Change one input without changing another. Check actual stocks and rates with full and partial staffing. Keep existing production type limits until verified. |
| 5C | Worker slots, educated worker slots, service capacity per staff member and living quality. | Compare shops, schools and hospitals with different staff mixes. Verify the effect on actual service. |
| 5D | Separate resident and passenger capacity. | Keep existing occupants when a limit falls. The game controls goods storage. |
| 5E | Loading and unloading speed, pollution emissions and physical waste generation. | Check both transfer directions. Change new emissions and new waste independently. Preserve existing waste and pollution. |
| 5F | Module slot expansion with category permissions. | Prevent an expansion from supporting itself. Block voluntary removal if occupied or reserved slots depend on it. Test involuntary loss of capacity and recovery. |

**Pass each group separately.** Compare two identical buildings. Equip one, measure both, save, reload, remove the module and repeat. Check partial operation, combined modifiers and player displays. Record verified and unsupported combinations. Check that a failed binding leaves the affected game calculation unchanged.

**Research only.** Test water pump throughput, conveyor and liquid transfer speed, and sewage lift separately. Use the [investigation procedure](module-extension-review.md#range-and-throughput-investigation). Do not expose a common engine speed. Keep general range and effect strength deferred. Exclude vehicle slots, network pressure, transmission ratings, route losses, attractiveness, loyalty, water quality, waste recovery and maintenance or construction modifiers. Keep existing maintenance and construction management.

## Verification before release

1. Record the revisions and local changes in Module Framework, Heating Rework and Waterworks. Follow the [build instructions](../BUILDING.md). Check both Release and Debug with the current SDK. Record analysis failures and blocked tests.
2. Run the [examples](../examples/expansion), including the invalid package. Test the paired save with the current consumer builds. Verify provider conflicts, missing packages and recovery from damaged inventories.
3. Check the [field cases](field-tests.md) and the [release checklist](release-0.6.1.md) in disposable republics. Record the game build, plugin versions, settings and results for each case. Include order costs, construction, removal waste, saved connections and the linked plant.
4. Compare startup time, memory, save size and simulation time in the same republic with equal building and module counts. The [lookup benchmark](native-lookup-benchmark.md) measures local calls only.

## Implementation decisions

| Phase | Question | Decision |
| --- | --- | --- |
| 1 | Do secondary outputs count? | Match any declared recipe output. Keep inputs separate. |
| 1–2 | What happens when a reference is missing or circular? | Reject the affected contribution. Report the dependency. Keep unrelated contributions. |
| 2 | How do explicit profiles and slot formulas combine? | Keep explicit base settings. Allow compatible additions. Round down before applying minimum and maximum bounds. |
| 3 | Can providers overlap? | A property can have one delivery route at a site. Competing managed providers disable delivery for that property. |
| 4 | How should repeated behaviours work? | Use a unique local binding name for each use. Keep the module serial on repair. A replacement gets a new serial. |
| 5D | Should modules change goods capacity? | No. This would require support for distribution offices and other logistics systems. Keep read-only building selectors. |
