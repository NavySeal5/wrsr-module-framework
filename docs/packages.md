# Local package validator

See [power connection definitions](transformer-ports.md#define-power-connections) for the building file and the `mbf_validate --building` command.

Build the validator with `./scripts/verify.ps1`. The console program runs without the game, loader or a dependent plugin. It only reads the files you supply and the definition files that a manifest names. It does not install or activate anything. The framework runs the [package scan](package-scan.md) automatically at startup.

From the framework root, run one of these commands.

```powershell
./build/Debug/mbf_validate.exe examples/manifest.jsonc
./build/Debug/mbf_validate.exe --equipment sample examples/equipment.jsonc
```

Use the first command for a [manifest](../examples/manifest.jsonc). Supply the paths to all mandatory packages in the same command. Their order on the command line does not matter. The second command checks one or more [equipment files](definitions.md) for a single namespace. It cannot verify package dependencies. In manifest mode, the validator also checks the [building profiles](profiles.md). Use `mbf_validate --profiles file.jsonc` to check the structure of profile files only.

| Exit code | Meaning |
|---|---|
| 0 | All applicable offline checks passed, or the program displayed help. Read the warnings and the list of unverified checks. |
| 1 | The program could not read or validate the input. Correct the first reported error and repeat the check. |
| 2 | Arguments are missing. Use `--help` for the command syntax. |

## Manifest fields

Use UTF-8 JSON or JSONC. The [manifest schema](../schema/manifest.schema.json) is for editors. The validator uses the same JSONC reader as the equipment catalog. File and field diagnostics use one-based line and character numbers. Dependency errors identify the corresponding list in the manifest.

| Field | Required information |
|---|---|
| `format` | Use 1 for the private manifest format. |
| `id` | Use one namespace of 1 to 125 lowercase ASCII letters, digits, dots, underscores or hyphens. Every equipment ID in this package must start with this namespace and a colon. |
| `version` | Supply three unsigned decimal numbers separated by dots. Each must fit in 32 bits. Omit leading zeros. This is the package release. The framework API, definition format and save format have separate versions. |
| `definitions` | Required. Give distinct paths of equipment files from the manifest directory. Use forward slashes and the extension `.json` or `.jsonc`. Do not use absolute paths, parent directories or links. The list can be empty. |

The optional fields are `$schema`, `buildings`, `requires`, `optional` and `conflicts`. The `buildings` list gives [building profile files](profiles.md). Its paths follow the rules of `definitions`. A path cannot be in both lists. A manifest with an empty `definitions` list and no `buildings` declares the namespace and version of a plugin. The validator ignores the schema path after it checks the string. The first two dependency lists accept objects with a package ID and optional bounds. For example, the following requirement accepts version 1.2.0 and excludes version 2.0.0.

```json
{"requires": [{"id": "drive", "min": "1.2.0", "before": "2.0.0"}]}
```

A missing or incompatible required package prevents validation. A missing or incompatible optional package gives a warning. Only required edges determine the order. The `conflicts` array contains package IDs. The resolver excludes both sides of a conflict. It ignores all declarations from duplicate package IDs and blocks packages that require them. It checks long chains without recursion. If the graph has errors, the command stops before it reads the equipment files. The private resolver still identifies independent packages.

## Scope

Use local files in a stable directory. The Windows validator rejects reparse points, alternate streams and network drives. It limits each file to 4 MiB. It does not monitor file changes during a run. Keep executable content separate from declarative files.

Use `mbf_validate --scan GAME_DIRECTORY manifest.jsonc [...]` to check the package set against installed designs. Supply the directory that contains `SOVIET64.exe`. The tool reads the base game, DLC and configured local and Workshop sources. It lists matching designs, categories, modules, permission errors and effect warnings. It does not start the game or run DLL code.

Use `mbf_validate --design ASSET INI [--source vanilla|workshop|dlc] manifest.jsonc [...]` to check a single design. The default source is vanilla. The tool reads the adjacent `.bbox` file if present. It applies the package dependency order and the same category rules as the framework. The output gives each selector, its location and the match on the final design. For a mismatch, check the reported field, rule, alternatives, exclusions or range. A match does not grant permission to add slots. A rejected contribution causes an error. A design without a match is valid. The tool cannot load a DLL selector or a live layout. See the [extension example](../examples/expansion).

This version checks the manifest, dependency graph, equipment namespaces, duplicate IDs, supported equipment fields and building slot profiles. External property providers, asset existence, native building types, game state and translations remain unverified. The validator does not search Workshop folders. The [package scan](package-scan.md) does this at game start. To check the schemas independently, run `./tests/manifest_schema.ps1` and `./tests/equipment_schema.ps1` with PowerShell that supports `Test-Json -Options`.
