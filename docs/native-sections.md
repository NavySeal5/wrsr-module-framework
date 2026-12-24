# Native building sections, 21 December 2026

## Scope

The installed game is in `D:\SteamLibrary\steamapps\common\SovietRepublic`.
SOVIET64.exe SHA-256 is `3EB4649C01C6A4E01F86ACE3BD8135D6359EC3774CF93E17AB69C0F1B65E6D28`.
All addresses below are hexadecimal offsets from the image base for this build only.
The checks used the installed PE file, the English BTF label table and read-only Republic MCP.
They do not prove which callers execute for each building.

## From the definition to the window

The parser at 1267F0 compares the tokens with the input text. The offsets from RBP below are local to this function.
The temporary definition starts at RBP+1AB0. Its type at RBP+1E18 corresponds to definition+368.

* Electricity. The comparison at 1288D8 sets a temporary flag at RBP-40 for `$ELECTRIC_DISABLE`.
  Code at 13220F clears two floats. The branch at 132247 can skip the calculation that writes them at 132B52 and 132B5A.
  Their offsets are +98C and +990 in the definition. The UI at 72AD44 checks these floats for nonzero values.
  It also allows specific type exceptions when both are zero. The flag alone cannot predict visibility.
* Water. The comparison at 128649 sets RBP+24F0 for `$WATERSEWAGE_DISABLE`.
  The test at 132C38 can skip creation of a record with type 15 decimal at 132E24.
  The UI checks a setting at context+5DC, excludes definition type 22 hex and scans the building range +970 to +978.
  Each entry has size E0. At 72AE5B the UI requires type 15 decimal at entry+90.
  The matching type supports this interpretation. The transfer from definition to active building still needs a trace.

## Shared layout

The code at 72AC60 has 68 candidate direct callers in the file. It uses explicit calls in sequence.
It gets the building at window+240 and its definition at building+318 on the utility path.
The fourth argument points to a float. The routine compares its value before and after each section.
When the value changes, 45C20 appends a value to the array at window+680. This is consistent with vertical section boundaries.

| Call site | Target | Evidence in sovietEnglish.btf and code |
|---|---|---|
| 72ACD0 | 7B2820 | Building maintenance, label 4141. Passes window+30F state to 72AAF0 and stores its result. |
| 72AD04 | 7B2580 | Internal garbage container stand, label 4264. |
| 72AD90 | 7388E0 | Voltage and wattage, labels 588 and 589. Inverts a byte at +306 at 7399B6. |
| 72AE7F | 72AED0 | Water flow and sewage filling, labels 22009 and 549. Click handling cycles a 32-bit value at +67C through 0 and 1 at 72B05F. |

## Proposed test

Use the maintenance call at 72ACD0 as the first candidate. It precedes the utility tests.
Its arguments appear to be context, horizontal position reference, vertical position reference and window.
Confirm their meanings and the thread first. Preserve the current target and call it once.
If maintenance advances the cursor, preserve its separate boundary before adding a row. Let the caller record the final boundary.
Check for duplicate boundaries when maintenance is absent. Never use a native toggle field for Modules.
Reject unknown builds or call forms. Check the loaded target and log the chain before any change.

1. In a disposable republic, open a standard small heating plant and a brick residence. Confirm both reach the call and identify each building after focus changes. Compare a standard and muddy bus stop with the same game settings.
2. Record the cursor, boundary count and toggle fields before and after one click per utility. Confirm the coordinate scale and clipping. Do not write to the fields.
3. Only after these checks, test a fixed, read-only Modules row on the plant. Check the gap, scroll limit and click alignment with maintenance open and closed. Check two plants, a second scale, reload and a republic change.

## Heating Rework

The consumer registers equipment types in `src/plugin/equipment_client.cpp`. It supplies groups when it opens an inventory.
The standard small plant in `src/core/boilers.cpp` has four boiler slots and three auxiliary slots.
Two standard coal boilers use one slot each. Five slots remain, two for boilers and three for accessories.
Early small plants have only two auxiliary slots. The asset name alone cannot select the profile.

In `src/plugin/trial_equipment.cpp`, the trial uses IDs 1 and 3 for optional pump and second exchanger, 2 for the first exchanger and 4 for the plant.
These are trial roles. Do not match them to native indices. A consumer must associate the actual building and session with a verified inventory.
The provider's `bound_panel` is for the simulation thread only. Give the UI a snapshot and discard stale bindings.

## Verification

Republic MCP attached to PID 38456, listed modules, checked the executable and detached.
The loader was `tesmioloader/tesmioloader.dll`. Both plugins were under `tesmioloader/plugins/`.
ModularFramework.dll matched the local Release DLL (SHA-256 `B2EC3AD6CADE110FB00C6BC01BD44667C1F27BFB642E59068FDBAFB46186F8BD`).
HeatingRework.dll matched the consumer log for installed 0.20.0 (`1CADB3D35613D05FE6B20480FE8823C3D3CD6CF7EAC1F95D25BF74D1A8F6C897`).
The current consumer Release output has a different hash. No DLL was replaced.

All 13 samples matched in memory. Each line gives the RVA and the 16 expected bytes for inspect_module.
These samples are for identification only.

```text
128649 48 8d 15 d8 76 7a 00 48 8d 8d 50 4c 00 00 e8 0a
1288d8 48 8d 15 41 75 7a 00 48 8d 8d 50 4c 00 00 e8 7b
72acd0 e8 4b 7b 08 00 f3 0f 10 03 0f 2e c6 7a 02 74 0b
72ad90 e8 4b db 00 00 f3 0f 10 03 0f 2e c6 7a 02 74 0b
72ae7f e8 4c 00 00 00 f3 0f 10 03 0f 2e c6 7a 02 74 0b
7399b6 41 80 bc 24 06 03 00 00 00 0f 94 c0 41 88 84 24
7b2945 41 0f b6 87 0f 03 00 00 88 44 24 20 49 8b d7 48
72b05f 41 ff 87 7c 06 00 00 41 83 bf 7c 06 00 00 01 7e
72ad04 e8 77 78 08 00 f3 0f 10 03 0f 2e c6 7a 02 74 0b
72ad44 f3 0f 10 80 8c 09 00 00 0f 57 c9 0f 2e c1 7a 30
72ae5b 42 83 bc 01 90 00 00 00 0f 74 06 85 d2 75 e6 eb
132247 80 7d c0 00 0f 85 12 09 00 00 83 fb 08 0f 84 09
132c38 0f b6 b5 f0 24 00 00 40 84 f6 0f 85 9d 02 00 00
```
