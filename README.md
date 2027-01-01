# Module Framework

Module Framework lets mods add equipment and network connections
to individual buildings in *Workers & Resources: Soviet Republic*. Two coal
processing plants can use the same building model and have different drives.

A mod supplies the equipment and the rules for its use. The framework checks which modules
fit, manages installation orders and saves the equipment in each building.
Define modules in JSONC files (JSON with comments) or use the C API for a
custom simulation. Heating Rework is optional.

**Development build.** See the [implementation status](docs/module-implementation-plan.md) and [game test checklist](docs/release-0.6.2.md). There is no Workshop release. Use a disposable
republic for game tests. [ZIP saves](docs/save-compatibility.md#zip-saves) need an in-game test.

## Tools for mod authors

- Combine [independent contributions](examples/extensions) in one building profile.
- Check [slot extensions and permissions](examples/expansion) for one design with `mbf_validate --design`.
- Register a [property or behaviour](docs/providers.md) once. A JSONC package can use the behaviour and supply its parameters.
- Check the [built-in property list](docs/builtin-properties.md) before using an effect. Check the supported buildings, filters and settings for each effect.
- Follow the [implementation plan](docs/module-implementation-plan.md) for the remaining checks.

## What you can do

- **Plan a building.** Open the [Module Library](docs/building-modules.md#module-library)
  in the left sidebar. Compare costs, effects and compatible buildings before construction.
- **Change equipment.** Open **Modules** in a completed building. Install, replace
  or remove modules. The framework checks free slots, limits and dependencies.
  If a mod is missing, the framework keeps its [inactive modules](docs/building-modules.md#missing-modules) in the save.
- **Set costs and effects.** Specify [work and materials](docs/construction.md),
  [repair costs](docs/wear.md#repair-costs) and [removal waste](docs/native-waste.md#configure-module-removal).
  Change production and electricity use on [supported building types](docs/effects.md#native-application).
- **Add connections.** Define [connection points](docs/connection-types.md)
  for power, heating, steam, water, sewage, dry bulk, conveyors and fluids.
  You can [supply PNG icons](docs/building-modules.md#png-icons) for modules and connections.
- **Connect a plugin.** Supply [slot limits and costs for each site](docs/profiles.md#slots-for-each-building),
  manage inventories, subscribe to [inventory events](docs/inventory-events.md)
  or receive [save notifications](docs/save-events.md).

## Examples

| Guide | What you will do |
| --- | --- |
| [Add modules to a coal processing plant](docs/examples/factory-package.md) | Give a plant four slots, install a drive by default and find a slot error. |
| [Replace the main drive](docs/examples/replace-a-drive.md) | Remove a controller that needs the old drive. Check the replacement cost. |
| [Add a water connection](docs/examples/water-connections.md) | Let the player choose an inlet or an outlet at the same spot. |
| [Use the inventory API from C++](docs/examples/plugin-inventory.md) | Register a fan, install it and read its serial number. |

### Require a drive

In [equipment.jsonc](examples/package/equipment.jsonc), this field on `sample:control`
requires a **Main drive** before the player can install **Drive control**.

```jsonc
"installation": [
  {"equipment": "sample:drive", "min": 1, "message": "Install a drive."}
]
```

### Explain a site requirement

In a [building profile](docs/profiles.md#custom-requirements), add text under
**Requirements** in the Module Library and installer. The text explains a rule.
Use an equipment condition or a plugin to enforce the rule.

```jsonc
"requirements": ["Use a large bay.", "Keep the inlet clear."]
```

### Set an installation cost

In [buildings.jsonc](examples/package/buildings.jsonc), this field on `sample:drive`
sets the cost of one new drive. It requires four workdays, 1.5 t of steel
and 0.2 t of mechanical components.

```jsonc
"bill": {"workdays": 4, "materials": {"steel": 1.5, "mcomponents": 0.2}}
```

## Try the examples offline

[Prepare the build tools](BUILDING.md#prepare-the-workstation-once).
Run these commands in PowerShell from the repository root. You do not need
the game, the loader or a mod DLL.

```powershell
./scripts/verify.ps1
./build/Debug/mbf_validate.exe examples/package/manifest.jsonc
./build/Debug/mbf_validate.exe --building examples/buildings/mbf_water/mbf.building.jsonc
```

The [validator](docs/packages.md) checks three equipment definitions and one
building profile in the first example. It finds three connection spots and
three slots in the second. It does not install files or check resource flow.

## Test a private build

Use the [four test packages and test cases](docs/field-tests.md) to compare buildings in a disposable republic.
Follow the [installation and update guide](docs/private-build.md).
Use TesmioLoader API 4 and Vanilla UI Extender 1.21 or later for both windows.
The framework finds [JSONC packages](docs/package-scan.md) at startup and checks the game functions that their effects need.
Restart the game after package changes. Use the [settings](config/ModularFramework.ini) to change construction, costs, wear or removal waste, or to exclude a package.

The loader shows **Module Framework**. The DLL, INI file and save files keep the `ModularFramework` name.
The public API still uses `mbf` and `MBF_`.

Manual ZIP saves and ZIP autosaves include the module inventory. Use folder
saves if another mod needs save notifications. Back up the complete ZIP
or save folder before an update. See [save compatibility and recovery](docs/save-compatibility.md)
before you test a new development build. Earlier development inventories are unsupported.

[Developer diagnostics](BUILDING.md#developer-diagnostics) require the Debug DLL.
Release ignores the construction and waste trace settings and the test production modules.
Keep the Debug DLL and `ProductionTest=1` for saves that contain those modules.

## Use the public interface

Module Framework publishes `mbf.framework` version 2 through the [public C API](include/mbf/api.h).
After the [startup checks](docs/examples/plugin-inventory.md#register-the-fan-once),
register a fan that uses one motor slot.

```cpp
const MbfEquipment fan{sizeof(MbfEquipment), "vent:fan", "vent:motor", 1};
const auto status = api->registerEquipment(&fan);
```

### Equipment inventories

After `MBF_OK`, a plugin can [create an inventory](docs/examples/plugin-inventory.md#install-the-fan-and-read-the-result)
and preview a change. Apply the preview once. The inventory changes immediately.
Use the [building grid](docs/building-modules.md#consumer-interface) for player
controls and construction orders.

See the [framework design](docs/design.md) for requirements and the
[development log](docs/progress.md) for test results and open work.
