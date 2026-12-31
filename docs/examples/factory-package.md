# Add modules to a coal processing plant

Use the [sample package](../../examples/package) to give each `coal_processing`
plant four machine slots. Start each plant with one main drive. Let the player
install a controller or replace the drive. You need three JSONC files and no
DLL of your own.

## Check the package

[Prepare the build tools](../../BUILDING.md#prepare-the-workstation-once).
Run these commands from the repository root in PowerShell.

```powershell
./scripts/verify.ps1
./build/Debug/mbf_validate.exe examples/package/manifest.jsonc
```

Expect exit code 0, three equipment definitions and one building profile.
Use the manifest **inside** `examples/package`. The separate
[examples/manifest.jsonc](../../examples/manifest.jsonc) also uses the ID
`sample`. It has no building profile. Do not load both packages together.

## Follow one module through the files

1. Open [manifest.jsonc](../../examples/package/manifest.jsonc).
   The package ID `sample` supplies the first part of each equipment ID.
   The file paths start at the folder that contains the manifest.

   ```jsonc
   {
     "format": 1,
     "id": "sample",
     "version": "0.1.0",
     "definitions": ["equipment.jsonc"],
     "buildings": ["buildings.jsonc"]
   }
   ```

2. Open [equipment.jsonc](../../examples/package/equipment.jsonc).
   Find `sample:drive`. One unit needs two adjacent slots of category
   `sample:machine`. The limit is one unit per building.

   ```jsonc
   {
     "id": "sample:drive",
     "category": "sample:machine",
     "name": "Main drive",
     "slots": 2,
     "limit": 1,
     "effects": [{
       "id": "sample:drive_boost",
       "property": "mbf:production_rate",
       "group": "mbf:additive",
       "value": 0.2,
       "electricity": "scale"
     }]
   }
   ```

3. Open [buildings.jsonc](../../examples/package/buildings.jsonc).
   Find the `coal_processing` profile. The `groups` array gives the
   capacity and initial equipment. Each entry in `modules` identifies
   equipment that the player can select. Include the initial drive in this list.

   ```jsonc
   {
     "category": "sample:machine",
     "label": "Machines",
     "capacity": 4,
     "initial": {"equipment": "sample:drive", "count": 1}
   }
   ```

The `effects` array in **equipment.jsonc** changes the calculation.
The `effects` array in **buildings.jsonc** supplies the text in the installer.
If you change a value, update the text and `details` too.

## Calculate the result

The main drive adds 20% to the base rate. One `sample:control` adds 5%.
Both effects use `mbf:additive`, so the framework adds the two percentages.
Both drives use `"electricity": "scale"`. The controller uses `"keep"`.

| Active modules | Free slots | Production factor | Electricity factor |
| --- | ---: | ---: | ---: |
| Main drive | 2 | 1.20 | 1.20 |
| Main drive and one controller | 1 | 1.25 | 1.20 |
| Turbine drive alone | 2 | 1.30 | 1.30 |

These factors assume a base of 1 and no other effects. The electricity
factor applies to the [supported recipe consumption](../effects.md#native-application).
Staff, supplies and storage can limit actual output.

## Find a slot error

1. Copy the three files from `examples/package` to a new folder,
   `build/factory-example`.
   Change `capacity` in the copy of `buildings.jsonc` from 4 to 1.
2. Run both checks from the repository root.

   ```powershell
   ./build/Debug/mbf_validate.exe --profiles build/factory-example/buildings.jsonc
   ./build/Debug/mbf_validate.exe build/factory-example/manifest.jsonc
   ```

   The first command checks the profile structure. It cannot check the
   width of a drive. The second command also reads the equipment file.
   It reports
   `sample:drive does not fit in its group`. Expect exit code 1.

3. Set `capacity` to 3 in the copy. Run the manifest check again.
   Expect exit code 0. The drive and one controller now fill the group.

The validator cannot check the game asset or its native type. Use the
[original four-slot package in a test republic](replace-a-drive.md) for
that check. For other modules, see the [equipment fields](../definitions.md#file-format)
and [profile rules](../profiles.md#rules-between-files).
