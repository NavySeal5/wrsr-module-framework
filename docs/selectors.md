# Add modules with selectors

Use a selector in a profile to contribute equipment to matching designs. The framework creates the profile when needed. It keeps a separate inventory for each building. Restart the game after you change a package. Use a disposable republic.

## Try four packages

Run this command from the project root after an offline build.

```powershell
$files = (Get-ChildItem examples/extensions/*/mbf/manifest.jsonc).FullName
./build/Debug/mbf_validate.exe @files
```

The [motors](../examples/extensions/motors/mbf/buildings.jsonc), [filters](../examples/extensions/filters/mbf/buildings.jsonc) and [controls](../examples/extensions/controls/mbf/buildings.jsonc) packages each add a two-slot category to `coal_processing`. The [drives](../examples/extensions/drives/mbf/buildings.jsonc) package requires motors and adds a second choice to its shared category. The plant should have six slots and four choices across the categories. For a game test, use a separate numeric Workshop test folder for each package. Each folder contains one `mbf` directory. The samples have no custom simulation.

Use `./scripts/check-extension-examples.ps1 -Preset Release` after a full Release build. It checks all 24 manifest orders, the missing dependency, the provider example and [category expansion](../examples/expansion/README.md). The validator checks declarations. The SDK test checks the provider callbacks and saved values.

## Select factories that produce steel

In a profile file, put `selectors` next to `profiles`. Replace the equipment ID and namespace below with your own. The equipment file must define that ID with the category shown.

```jsonc
{
  "version": 1,
  "selectors": {
    "industry:steel": {
      "type": "factory",
      "produces": "steel",
      "exclude": {"asset": "1234/small_plant"}
    }
  },
  "profiles": [{
    "selector": "industry:steel",
    "groups": [{
      "category": "industry:motor",
      "label": "Motors",
      "capacity": {"basedOn": "workers", "per": 50, "min": 1, "max": 8},
      "shared": true,
      "allowExtensions": ["upgrade"]
    }],
    "modules": [{"equipment": "industry:drive", "details": "Steel plant drive."}]
  }]
}
```

Divide the original worker count by 50. Round down, then limit the result to one through eight. If the required value is unavailable, the contribution is skipped. A fixed integer capacity is also valid.

Set `shared` to true to allow modules from another package. The other package must require the category owner. Its module can then use `industry:motor` without a new group definition. The owner can separately permit capacity increases with `allowExtensions`. For example, package `upgrade` can add a profile entry with `"selector": "industry:steel", "extraSlots": {"industry:motor": 1}`. The group limit is 128.

## Check a design offline

The [expansion example](../examples/expansion/README.md) includes a small factory design and three packages. Run the owner and the permitted extension together.

```powershell
./build/Debug/mbf_validate.exe --design steel_works examples/expansion/steel.ini --source vanilla `
    examples/expansion/industry/mbf/manifest.jsonc examples/expansion/upgrade/mbf/manifest.jsonc
```

Expect `Category industry:motor slots 3`. The formula gives two slots for 125 workers. The extension adds one slot. Both drives are available. Substitute the unauthorized package for the upgrade package to test the permission check. The validator must report `cannot extend industry:motor`.

Use `--design ASSET INI` with a building asset ID and the path to its definition. Set `--source` to `vanilla`, `dlc` or `workshop` as applicable. A Workshop asset ID includes the item ID and folder. The result applies only to the specified design.

## Extend an existing profile

Use explicit profiles for a fixed base configuration. Only one explicit profile can own the asset. A selector can add modules to that base. A static DLL grid can accept separate categories before use. Its categories stay private and its original count order stays intact. A linked grid or a callback that controls layout or installation keeps ownership. The framework skips incompatible contributions and reports the asset. It does not merge two explicit profiles.

Bundled community buildings use `source: "vanilla"` and the game asset ID `CWC_<folder>`. Keep the original folder spelling. For example, `{"type":"school","source":["vanilla","dlc"]}` selects original, community and DLC schools.

## Match rules

All fields in one selector must match. A list of values for a text field accepts any listed value. Use `anyOf` with an array of selectors for alternatives. A matching `exclude` selector takes precedence. A string selector refers to a named selector. Declare a required dependency for a name from another package.

| Fields | Values |
| --- | --- |
| `asset`, `workshop`, `source` | Exact game asset or item/folder, numeric item ID as a string, or vanilla, dlc or workshop |
| `type`, `subtype` | [Building tags](building-type-reference.md) without the prefix, such as factory or technical |
| `produces`, `consumes`, `stores` | Recipe output, recipe input or explicit or inferred storage resource |
| `producesFamily`, `consumesFamily`, `storesFamily` | Storage class, such as aggregate or open. Recipe families use the design mapping and known game resources. |
| `hasCategory`, `hasProperty`, `hasStorage`, `hasConnection` | Qualified category or property ID, storage purpose or connection tag suffix |
| `usesWater`, `usesHeating`, `usesElectricity` | Boolean based on utility disable flags. These flags do not measure actual demand. |
| `workers`, `educatedWorkers`, `residentCapacity`, `storageCapacity` | Inclusive min or max values from the original definition |
| `productionCapacity`, `powerConsumption`, `footprint` | Sum of declared production coefficients, electrical consumption per second or horizontal model bounds in square metres |

The scan reads original building files. It uses the known transport classes and recipe restrictions for generic stores. It cannot infer arbitrary mod resources, actual daily production or unavailable model bounds. Storage capacity excludes passenger places and utility buffers. A missing numeric value fails a positive range check. The package validator checks selector syntax and named dependencies. Use `--design` to check matches and resolved slot capacities for one input file. Test the full asset set and live DLL callbacks in the game. Use operating conditions for current stock, power availability and staffing.

A `hasCategory` rule can depend on a later contribution. The framework resolves categories for each design before it publishes the profile. It rejects unresolved category cycles and named selector cycles. Only successful contributions add categories. Declare required package dependencies for shared content. The game scans packages once per process.

## Match a property of the original design

Use `{"hasProperty": "mbf:production_rate"}` to match designs with a production process. Add `"type": "factory"` to restrict the result to factories. A match identifies a design capability. It does not check the installed game version, native hook coverage, current utility settings or actual demand. For example, an ash producer can match a waste selector even if the native waste effect cannot change that process. Check [property coverage](builtin-properties.md) before you choose a target.

Use the `mbf:` prefix with each name in the table.

| Property | Evidence in the building file |
| --- | --- |
| `production_rate` | A production row, or a factory with an input recipe. This includes sorting plants without a standard output row. |
| `production`, `consumption`, `consumption_per_second` | The corresponding resource row. Special waste rules do not add recipe rows. |
| `worker_slots`, `educated_worker_slots`, `service_slots`, `living_quality` | The design declares workers, professors, citizens served per staff member or quality of living. |
| `resident_capacity`, `passenger_capacity` | Passenger storage in a home or another building, respectively. `$STORAGE_LIVING_AUTO` also matches resident capacity. It supplies no numeric count for a range or slot formula. |
| `loading_speed`, `unloading_speed` | A positive vehicle loading or unloading factor. |
| `pollution_production` | A small, medium or high pollution tag. Sewage pollution is separate. |
| `waste_production` | Residents, staff, customers, production or ash. Each waste disable tag excludes its source. `$WASTE_DISABLE` excludes all sources. A waste bin alone does not qualify. |
| `electricity_consumption` | People, an `eletric` input, or a power factor for a component. An electricity output alone does not qualify. |
| `heating_consumption` | People, explicit heating enablement or a heating factor. |
| `water_consumption` | People, a water or usagewater input, or a fill request from a substation. |
| `sewage_production` | People, a water input or an industrial sewage declaration. A production-only exclusion leaves demand from people in effect. |

For utility checks, people means a positive staff or service count or a residential store. Utility disable tags take precedence. `$WATERSEWAGE_DISABLE` excludes both water and sewage. `$SEWAGE_DISABLE` excludes only sewage. The three utility flags check enablement alone. A design can have `usesWater` set to true and have no declared demand.

Module slots come from profiles. Use `hasCategory` to match a category in a profile. The original building file cannot declare `mbf:module_slots` or properties from a DLL.

## DLL selector service

Request `MBF_SELECTOR_SERVICE` at `MBF_SELECTOR_VERSION` from [selectors.h](../include/mbf/selectors.h). Check the returned pointer, structure size, version and function pointer. Call `registerSelector` once during startup with a unique qualified ID and a callback. Keep the DLL loaded. Do not retain borrowed strings, re-enter framework services or change game state from the callback. Return 1 to match or 0 to reject. The framework caches provider matches.

Declare a DLL package with an empty definitions list. A dependent package can then use the registered ID in `selector`. A missing provider blocks the dependent package. Recheck the selected buildings in a disposable republic before distribution.

## Check a missing dependency

Run the following command with only the drives package. The validator must reject it because the motors package is absent.

```powershell
./build/Debug/mbf_validate.exe examples/extensions/drives/mbf/manifest.jsonc
```

Include all four manifests to correct the error. The validator checks the declarations. Use the game to test the resulting slots in an existing plant and in a new plant.
