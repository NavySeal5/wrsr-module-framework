# Building profiles

Use [selector contributions](selectors.md) to add modules across several designs or share one building with other packages. The explicit profile rules below describe the base layout.

A building profile tells which modules a building offers and how many slots it has. You write it in a JSONC file. You do not need a DLL.

The framework finds package files during the automatic [package scan](package-scan.md) at startup.

Use [the example package](../examples/package/buildings.jsonc) and [the profile schema](../schema/profiles.schema.json) together. The equipment comes from [equipment files](definitions.md). A [manifest](packages.md) names both types of file in `definitions` and `buildings`.

## Example

```jsonc
{
    "version": 1,
    "profiles": [{
        "asset": "coal_processing",
        "type": 6,
        "groups": [{
            "category": "sample:machine",
            "label": "Machines",
            "capacity": 4,
            "initial": {"equipment": "sample:drive", "count": 1},
        }],
        "modules": [{
            "equipment": "sample:drive",
            "details": "Output +20%. Electricity use goes up.",
            "effects": ["Output +20%"],
            "bill": {"workdays": 4, "materials": {"steel": 1.5}},
        }],
    }],
}
```

Run one of these commands.

```powershell
./build/Debug/mbf_validate.exe examples/package/manifest.jsonc
./build/Debug/mbf_validate.exe --profiles examples/package/buildings.jsonc
```

The first command checks the profiles against the equipment. The second command checks the structure only.

## Fields

The file format is the same as for [equipment files](definitions.md#file-format). The reader rejects unknown and duplicate fields.

| Field | Rule |
|---|---|
| `$schema` | Optional string for editors. |
| `version` | Required. Use 1. |
| `profiles` | Required. Give one or more profiles. |
| `asset` | Required. Give a game asset name with `A-Z`, `a-z`, digits, `_`, `.` and `-`, or a Workshop asset `<item>/<folder>`. Use at most 63 bytes. |
| `type` | Optional native building type from 0 to 4,294,967,295. Without it, the profile takes the type of the game at its first use. If you give a type that the game does not report, the modules do not show. The log then gives both numbers. |
| `baseProduction` | Optional number from 0 to 1. The default is 1. It is the value of `mbf:production_rate` before the module effects, for production and for electricity. With 0, a power plant gives no output without modules. See [native application](effects.md#native-application). |
| `capacityProvider` | Optional service name for a site with a variable number of slots. Use 1 to 21 characters from `a-z`, digits, `.`, `_` and `-`. |
| `groups` | Required. Give 1 to 32 slot groups. |
| `category` | Required in a group. Give the slot category ID. Use each category one time in a profile. |
| `label` | Required in a group. Use 1 to 31 bytes of printable ASCII. |
| `capacity` | Required in a group. Give 1 to 128 slots. |
| `initial` | Optional. Give `equipment` and `count` for the modules that the building has at the start. |
| `modules` | Required. Give 1 to 128 modules. Use each equipment ID one time. |
| `equipment` | Required in a module. Give the equipment ID. |
| `details` | Required in a module. Use 1 to 59 bytes of printable ASCII. |
| `effects` | Optional. Give one or two texts of 1 to 28 bytes. These texts do not change the game values. Equipment files give the effects. |
| `requirements` | Optional. Give 1 to 8 [lines of text](#custom-requirements). Use 1 to 160 printable ASCII characters per line. Each line must contain a character other than a space. |
| `bill` | Optional. Give `workdays` and, optionally, `materials` in tonnes. Each number is more than 0 and at most 1,000,000. |
| `replacements` | Optional nonempty array in a module. Each entry gives the old module in `equipment` and a `bill` for the replacement of the old module with this module. Both fields are required. |

A bill has at most nine materials. The offices deliver `steel`, `bricks`, `boards`, `prefabpanels`, `concrete`, `gravel`, `asphalt`, `mcomponents` and `ecomponents`. Other names, also of mods, are possible. See [other materials](construction.md#other-materials). `mbf_validate` gives a warning for a name that the framework does not know.

## Custom requirements

Module Framework can show site and operating limits under
**Requirements**. Add `requirements` to an entry in `modules` in the building
profile. For example, a turbine can have these limits.

```jsonc
{
    "equipment": "sample:turbine",
    "details": "For a large flow and a low drop.",
    "requirements": [
        "Use a large turbine bay on a river barrage.",
        "Operating drop 4-18 m. Minimum flow 20 m3/s per unit."
    ]
}
```

The installer shows the lines for the selected building when you install or
replace a module. It keeps the slot and dependency messages. The Module
Library shows each different line once. If the lines differ by building,
the heading shows **varies by building**. Long lines wrap in both windows.

The text has no effect on installation, cost or operation. Use
[installation and operation conditions](definitions.md) or the
[site service](#slots-for-each-building) to enforce the rules.
Profiles without this field still work. Earlier framework versions reject
profiles with the field. Restart the game after you change a profile.

## Slots for each building

A profile with `capacityProvider` needs one group, no initial modules and one slot per module. The group capacity sets the maximum. The library shows that maximum. The building window shows the number of slots that the service supplies for that site.

For example, `"capacityProvider": "dynamicrivers"` uses the TesmioLoader service `mbf.slots.dynamicrivers`. Publish the [service](../include/mbf/capacity.h) during plugin initialization. Use version 1 (`MbfCapacityApi`) for the slot count alone. Use version 2 (`MbfCapacityFitApi`) to limit the module selection at each site. The functions receive the asset name and the native X and Z coordinates. They can run on different threads. Read an immutable copy of the site data. Do not call the framework from these functions.

For version 2, return 1 from `accepts` only if the specified module fits the site. The framework checks new installations and replacements. If the site changes, orders for modules that do not fit wait. The player can remove or replace an old module that does not fit.

A missing service or a result above the maximum gives zero slots. The framework keeps saved modules outside the available slots. They have no production or repair cost until their slots return. Orders for unavailable slots wait.

Version 3 (`MbfCapacityCostApi`) adds `costPermille` to the version 2 checks. Set the base size to `sizeof(MbfCapacityCostApi)` and the version to `MBF_CAPACITY_COST_VERSION`. Return 1000 for the published bill, 500 for half or 2500 for 2.5 times the bill. Return zero if the site is unknown. A zero value blocks new paid orders. Versions 1 and 2 keep the published bill.

The Module Library shows the base bill. The installer uses the site multiplier for all materials and workdays, including a separate replacement bill. A change to this factor cancels the validity of an open quote. A queued or active order keeps its original bill after a reload. The module share of a repair uses the current site multiplier. The building and connection bills stay unchanged.

When slots return, the framework checks the available modules in installation
order. The same check applies when you load a save. If two modules conflict
or exceed a limit, the older module has priority. The other record stays
inactive. It contributes no production or repair cost. You can cancel an
unpaid order for an unavailable slot in the building window.

## Replacement bills

The player can replace an installed module with each other module of the same category. Without `replacements`, the usual bill of the new module applies.

```jsonc
{"equipment": "sample:turbine", "details": "A larger drive.",
 "replacements": [{"equipment": "sample:drive", "bill": {"workdays": 2, "materials": {"steel": 0.5}}}]}
```

The old module must be a different module of the profile with the same category. Give each old module one time.

## Rules between files

- Each module and each initial item must be in an equipment file of your package or of a required package.
- The category of each module must be a group of the profile. A private category and its equipment must have the same namespace. This namespace is your package or a required package.
- One unit of each module must fit in its group.
- The equipment `name`, if you give one, must have at most 35 bytes of printable ASCII.
- Each initial item must be in `modules`. Its category must be the category of the group. The validator installs the initial items in group order. It applies `limit`, `exclusiveGroup`, `excludes` and `installation`. A building has no properties at the start. Thus a property condition fails.
- Each asset can have one explicit base profile. Several packages can add selector contributions.

## Plugin equipment

A plugin author can give a manifest with an empty `definitions` list and no `buildings`. It declares the namespace and the version of a DLL. If your package requires it, the validator gives a warning for unknown equipment and properties of that namespace. It does not check their slots, names or rules. All other unknown IDs are errors.

The validator cannot check that an asset exists or that its type is correct. At game start, all plugins have registered. Then unverified equipment is an error.

## In the game

- A mirrored building uses the profile of the usual building. The game puts `MIRRORZ_` before its name. A vanilla building can have a different profile for the mirrored building: use the prefixed name in `asset`.
- The module name is the `name` of the equipment. Without a name, the framework makes one from the ID, with at most 35 bytes.
- The limit of each module is the `limit` of the equipment, from 1 to 4,096.
- Without `effects`, the module window shows `See module details`.
- If no module of a profile has a `bill`, the recipes of `ModularFramework.ini` apply. If one or more modules have a `bill`, the other modules get the default bill: 2 workdays and 0.2 t of steel.
- All modules use the framework icon.
- A plugin profile for the same asset has priority. The framework then rejects the full package.
