# Package scan

A mod author can add modules to a building with JSONC files only. The player gets a Workshop item. The game shows the modules after a restart. No author DLL is necessary.

Status on 24 December 2026: work packages 1 to 4 are complete with offline tests and SDK mock host tests. No in-game test was done. The scan is off by default.

This version covers the first two locations in the [design](design.md#package-discovery-and-distribution-point-163113). It does not include localization, custom icons, replacement permissions or changes during a game session.

## Settings

Set these keys in the `[ModularFramework]` section of `ModularFramework.ini`. Restart the game after a change.

| Key | Meaning |
|---|---|
| `PackageScan` | 0 or 1. Default 0. Use 1 only in a disposable republic until the in-game test passes. Keep 1 for saves that contain package modules. |
| `DisabledPackages` | Package IDs with commas between them. Default empty. A package that requires a disabled package does not load. |

## Locations

Each item has one fixed path: `<item>/mbf/manifest.jsonc`. The scan does not search other folders.

| Order | Item folders |
|---|---|
| 1 | `media_soviet/workshop_wip` |
| 2 | `steamapps/workshop/content/784150` |

If you set `workshop_path` under `[tesmioloader]` in
`tesmioloader/tesmioloader.ini`, the framework uses that folder for location 2.
A relative path starts at the game folder. Restart the game after a change.
Buildings, costs, connections, packages and icons use the same two locations.
The [icon reader](building-modules.md#png-icons) checks subscriptions first.

- The name of an item folder has 1 to 20 digits. The scan reads the items in ascending numeric order.
- If both locations have the same item, the scan uses the first folder only. This also applies if that folder has no manifest or a rejected manifest.
- Definition paths are relative to the folder of the manifest.
- The scan rejects links, network drives and files larger than 4 MiB.
- A missing location or an item without a manifest is normal. It gives no log line.

`mbf.building.jsonc` for connection positions uses the same two locations. Its function does not change.

## Stages

| Stage | Time | Work |
|---|---|---|
| Prepare | `TsmPluginStart` of the framework | Find and read the manifests. Remove disabled packages. Check the dependency graph. Read all files into memory. Parse each file alone. |
| Commit | First world initialization, before the native function | All plugins have started. Check and register each package in dependency order. |

The commit occurs one time in each game process. A second world uses the same registry. If an accepted package changes the production rate, the framework installs the production hooks during `TsmPluginStart`.

The commit rejects a package in these conditions.

- A required package did not load.
- A required plugin declaration has no registered equipment or property in its namespace.
- The equipment files of the package do not agree together or with the registry. An effect on a property of another namespace needs that namespace in `requires`.
- A building profile is incorrect. See [building profiles](profiles.md). Unknown equipment of a plugin is now an error.
- An asset already has a profile. A plugin has priority. Between two packages, the first one in the commit order wins. Packages without a dependency between them load in the order of their IDs.

A rejected package registers nothing. The other packages continue. The namespace `mbf` is reserved.

## Log

- One line for each accepted package: ID, version, number of equipment definitions, number of profiles and manifest path.
- One line for each rejected file or package. A file error gives file, line, column and reason.
- A summary with counts and time after each stage.
- One line for each asset if a profile has a `type` that differs from the type of the game.

If the framework cannot install the world initialization hook, it loads no package and writes the reason.

## Plugin declarations

A plugin author can put a manifest with an empty `definitions` list and no `buildings` in the Workshop item of the DLL. It gives the namespace and the version. Packages can then require the plugin.

## Missing packages

The save data keeps each unknown record. See [building modules](building-modules.md) and [inventory restore](inventory-restore.md).

- If another profile remains for the building, an unknown module shows as an inactive placeholder in its slots. The player can remove it.
- If no profile remains, the building shows no module window. The framework keeps its records and writes them again at each save. The modules return with the package.

If you remove a package that was the only profile of a building, you see no placeholders. The load line in the log gives the number of inactive modules and their namespaces.

## Owner test procedure

Use a disposable republic. Keep a copy of the current `ModularFramework.ini`.

1. Close the game. Install the new framework DLL. Run `./scripts/package-test.ps1 -Install`. Add `-Force` to replace an installed test item. It makes item 9100000036 in `workshop_wip`. The item has no building of its own.
2. Set `PackageScan=1`. Start the game. Check that the game accepts the item without a building.
3. Start or load the disposable republic. Check the log: `packages read accepted=1`, then `package mbfpkg 1.0.0 accepted equipment=3 profiles=3`.
4. Build a brick factory (`brick_factory_v2` or `DLC3_brick_factory_small`). The old asset `brick_factory` also has a profile. Open its Modules window. Check the group `Package line` with 4 slots.
5. Check the bills. `Package line boost`: 4 workdays, steel 1.5 t, mechanical components 0.2 t. The other two modules: 2 workdays, steel 0.2 t.
6. Before you install the boost, check the reason of `Package line control`: `Install the line boost first`.
7. Install the boost, then the control. Check the reason of `Package manual post`: `Conflicts with Package line control`.
8. Open the removal dialog of the boost. Check `Cannot remove Package line boost` and `Required by Package line control`, and no `Remove` button. Remove the control. Check that you can now remove the boost. Then install both again.
9. Check the production rate and the electricity use against the module texts.
10. Save and load. Check that the modules stay.
11. Close the game. Move folder `9100000036` out of `workshop_wip`. Load the save. The brick factory has no Modules window. Check the log line `Inactive modules=` with the owner `mbfpkg`.
12. Save with a new name. Close the game. Put the folder back. Load that save. Check that the same modules are in the same slots.
13. To check a placeholder, remove only the `control` entry from the modules in `mbf/buildings.jsonc` and from `mbf/equipment.jsonc`. Load the save. Check the inactive placeholder. Then restore both files.

## Open points

- In-game test of the scan, of the commit time and thread, and of a profile without `type` (work package 5).
- The game and the loader with an item that contains only `mbf` files and `workshopconfig.ini`.
- Steam retention of the `mbf` folder. A private Workshop item needs owner authorization (work package 6).
- Steam can keep the files of an item after the player unsubscribes. Find how TesmioLoader selects Workshop items, and use the same rule if possible.
- Extension of an existing profile needs the permission rules from the design.
