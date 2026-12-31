# Equipment definitions for offline tests

Use [the example](../examples/equipment.jsonc) and [the equipment schema](../schema/equipment.schema.json) together. The example uses a two-slot drive and a one-slot controller. A research property permits installation. A power property permits operation. The controller requires a drive when the player installs it.

## File format

Save the file as UTF-8. A leading byte order mark is optional. Use standard JSON syntax. You can also add line comments with `//`, block comments with `/* ... */` and a trailing comma after the last item in an array or object. Keep property names in double quotes. The reader accepts up to 4 MiB per file for these tests. This limit is provisional.

Set `version` to 1 and supply a nonempty `equipment` array. The optional `$schema` string helps editors. The reader does not open that path. It checks these fields directly.

| Field | Rule |
|---|---|
| `id` | Required. Use the authorized namespace and an equipment name, separated by one colon. |
| `category` | Required. Give the slot category ID. The building profile controls access. |
| `slots` | Required. Give the number of slots that one unit occupies. |
| `effects` | Optional nonempty array. An effect on `mbf:production_rate` needs the field `electricity`. See [module effects](effects.md). |
| `wear` | Optional object. It adds a part of the installation cost to a native repair bill. `input` is required: `machine` (machine replacement) or `building` (reconstruction). `repairShare` is optional, from 0 to 1, default 0.25. An older framework rejects a file with this field. See [repair costs](wear.md#repair-costs). |
| `name` | Optional display name. |
| `removalWaste` | Optional object. Give the mass in tonnes for each [waste type](native-waste.md#configure-module-removal) for one module. |
| `subgroup` | Optional heading in a Module Library category. Players can search for this text. It has no effect on slot compatibility. |
| `limit` | Optional maximum number of units in one building. |
| `exclusiveGroup` | Optional group ID. Equipment in the same group cannot operate as separate installations in one inventory. |
| `excludes` | Optional list of distinct incompatible equipment IDs. |
| `installation` | All conditions in this list must pass before installation. |
| `operation` | The panel checks these conditions on refresh. A failed check leaves the equipment installed. |

Use lowercase ASCII letters, digits, dots, underscores or hyphens on each side of the colon. The complete ID can contain up to 127 bytes. Use positive integers through 4,294,967,295 for slots and limits.

Each condition needs a nonempty `message`, either a `property` ID or an `equipment` ID, and at least one of `min` and `max`. Both bounds are inclusive. Use finite numbers for properties. Use nonnegative 32-bit integers for equipment counts. A missing property fails the check. A missing equipment type has count zero.

## Registration

A game plugin calls `loadEquipment(owner, bytes, size)` from [effects.h](../include/mbf/effects.h). It registers one complete package or nothing. The source name in a message is `<owner>/equipment.jsonc`. Each failed call writes one line to the loader log: `ModularFramework  equipment rejected: <reason>`. A parse error has the line and the column. The return codes do not change.

The module grid applies `limit`, `exclusiveGroup`, `excludes` and `installation` when the player selects a new module. The lower of the plugin limit and the registered limit applies. A blocked choice shows the conflicting module or the message of the requirement. An inventory without a link has no properties, thus a property condition fails. A linked inventory uses the conditions of its inventory. Saved modules, linked modules and paid orders stay installed also if they do not agree with these rules. The player cannot remove a module if a requirement of another installed module holds now and does not hold without it. The framework checks each requirement separately, and the module does not count for its own requirements. A requirement that is already broken does not block a removal. A property condition, a maximum count and `excludes` never block a removal. Make an installation requirement only for a dependency that must stay while the module is installed.

A replacement of an installed module uses the same rules, but the old module does not count. Thus, you can replace a module with another module of its `exclusiveGroup`. A replacement is not possible if another module then loses a dependency. Equipment files have no field for levels or replacement. A [building profile](profiles.md#replacement-bills) can give a separate bill.

The steps for the private provider are as follows.

1. Obtain the authorized namespace independently of the definition file. Call `read_definitions(file, bytes, owner, existing)` for a temporary catalog. The original catalog does not change.
2. To register a complete file in the private provider, call `register_definitions(file, bytes, owner)` on the registration thread before creating inventories. It checks existing IDs and stages all new entries before publication. Keep the existing C registration path available. Use a single registration path for each ID.
3. On `DefinitionError`, use the source name, one-based line and character column and the first error message. The reader rejects unknown or duplicate keys, invalid UTF-8, invalid escapes, incomplete data, invalid ranges, unauthorized IDs and conflicts with existing entries. The schema checks the document structure. The reader also checks the namespace, existing entries and relationships between bounds.
4. Supply allowed IDs and categories when you create a building inventory. The inventory uses the registered rules. Use the effects API to supply operating conditions.

Run `./scripts/verify.ps1 -Analyze` to test the parser, example and service integration. Run `./tests/equipment_schema.ps1` for separate schema checks with a PowerShell version that supports the `Test-Json` options for comments and trailing commas.

The [package scan](package-scan.md) reads equipment files of Workshop items with the same reader. It publishes all files of one package together. The reader handles only the equipment fields above. Replacement permissions, localization and custom logic require separate processing. No native save, INI or Workshop file is an input to the tests of this reader.
