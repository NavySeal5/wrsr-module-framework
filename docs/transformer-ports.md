# Transformer connections

## Save compatibility

The [version 2 inventory](save-compatibility.md) records each installed extra port
and each order by building serial and spot ID. The native files keep the physical
ports and network links. The framework checks the port index, type, local position,
direction, contacts and wire status. It also checks the order targets and phases.
Changing the order of the spot declarations alone preserves the binding.

If any check fails, restore the original definitions and a complete save.
The framework cannot rebuild a missing wire from the inventory. Version 1 has
no saved spot manifest. On the first load the framework checks the available
native data and orders. It cannot verify the former definition of an unused spot.

For heating, pipes, conveyors and the other types, see
[connection types](connection-types.md).

## Define power connections

Put `mbf.building.jsonc` beside the Workshop building's `building.ini`.
Use the same local coordinates as the building model. Keep permanent
connections in `building.ini`. Do not repeat them in this file.

```json
{
  "format": 1,
  "moduleSlots": 2,
  "powerConnections": [
    { "id": "west", "voltage": "MV", "position": [-8, 0, 0], "directionPoint": [-7, 0, 0] },
    { "id": "east", "voltage": "HV", "position": [8, 0, 0], "directionPoint": [7, 0, 0] },
    { "id": "south", "voltage": "ANY", "position": [0, 0, -8], "directionPoint": [0, 0, -7] }
  ]
}
```

- Supply one or more spots. There is no fixed spot count. The file limit is 4 MiB.
- Give each spot a unique `id` of 1 to 64 letters, digits, dots, underscores or hyphens.
- Use `MV`, `HV` or `ANY`. Each shared spot accepts one module of either voltage.
- Use local [X, Y, Z] points in metres. Y is height. Set `position` at the cable connection.
  Set `directionPoint` at a second point toward the building. Change X or Z.
  Keep positions at least 0.15 m apart in the horizontal plane.
- To specify wire positions, supply six `mvAttachmentPoints` or twelve
  `hvAttachmentPoints` in native order. Each entry is an XYZ point.
  A shared spot can have both lists. An omitted list adds no attachment points.
  Check the cables against the model in the game.
- Set `moduleSlots` to the number of grid cells for transformers (1 to 128).
  The default is the spot count up to 128. Each module needs one cell and one compatible spot.

The player selects the spot in the game view. See
[select a spot](connection-types.md#select-a-spot). Removal deletes exactly the
port of the selected module. It stops if that port has a cable.

The loader checks `media_soviet/workshop_wip/<item>/<folder>` first.
If the building is absent, it checks `steamapps/workshop/content/784150/<item>/<folder>`
in the game library. Restart the game after edits. Check the loader log for
`MBF power definition`. Keep the geometry stable for existing saves.
The adapter uses the saved port positions to identify spots. If they do not
match, restore the original file before you remove the modules.

See the [yard example](../examples/buildings/mbf_yard/mbf.building.jsonc)
and [editor schema](../schema/building.schema.json). Check the file with the runtime parser.

```powershell
./build/Release/mbf_validate.exe --building examples/buildings/mbf_yard/mbf.building.jsonc
```

### Owner test

Use a disposable republic.

| Building | Module slots | Spots in file order |
|---|---:|---|
| MBF - Transformer test | 3 | MV, HV, ANY |
| MBF - Transformer shared | 3 | ANY, ANY, ANY |
| MBF - Transformer fixed | 3 | MV, HV, MV |
| MBF - Transformer yard | 4 | MV, HV, ANY, MV, MV |


1. Complete the buildings on flat ground. Do not mirror them. Pause and
   close the build tool. Open **Modules**. Check the spot status line.
2. On the mixed building, select slot 3 and MV. Check that spots 1 and 3 are
   bright and spot 2 is grey. Click spot 3. Install a second MV module at spot 1.
   Slot 2 must now accept only HV.
3. Plan a line at spot 3. The module at spot 3 must stay blocked. Remove the
   module at spot 1. The line and spot 3 must stay. Cancel the line. Remove
   the module at spot 3.
4. On the shared building, install three MV modules in any order. Remove them
   and repeat with HV. Mix the voltages.
5. On the fixed building, install one HV module. Check that another HV
   module is unavailable while both MV spots remain free.
6. On the yard, install four modules. Check that each module uses the spot that
   you selected.
7. Connect a source and a load. Check power delivery. Use Save As and
   reload. Check the physical spots, cables and module counts. The
   display rebuilds the slot order from the native list after reload.
   Gaps in the display can close. Queue demolition. Check that removal
   stays blocked until the cable is gone.

The test uses the normal grid, installer and removal dialog. With
`ModuleConstruction=1`, an installation has a
[construction cost](connection-types.md#construction-cost). Set
`ModuleConstruction=0` for immediate steps in this test. Removal is immediate.
No equipment record, waste or Heating Rework registration is necessary.

Look for `MBF transformer test ready` in the loader log. A successful
change logs `MBF transformer test verified` and the module ID
(`mbf.test_mv` or `mbf.test_hv`). The total port count includes the
two roads. Expect 2 to 5 on the first three buildings and 2 to 6 on the yard. A failed check after a write disables
further test changes for the session. No automatic rollback is
available. If the check fails, exit without saving and keep the log.

### Advanced Map Generator 0.30.6

Keep Advanced Map Generator enabled for the compatibility test. If it
loads first, look for `MBF transformer test terrain chain` and then
`MBF transformer test ready`. Without it, the direct engine import
needs only the ready message. A rejected import includes its RVA and
target in the log. The Modules panel reports an unavailable test
separately from a failed building check.

The first test on build 26953348 used the private DLL with SHA-256
`26B5618187849EB819CDA45E887CB44633553AF5843128E2747589AD6E26557F`.
The inventory and input hooks loaded. Vanilla UI Extender registered
the section. The adapter rejected the terrain import before it read
the building. Republic MCP found a completed test copy with two road
records in both lists. The four game function entries matched.

Republic MCP read the height import at SOVIET64.exe +8B1060. It
pointed to AdvancedMapGenerator.dll +41940. The loaded file was
`steamapps/workshop/content/784150/3843110144/plugins/AdvancedMapGenerator.dll`,
SHA-256 `8381B72B9E211E42C05C2A56729BA94611B80059BEFCDCDF4A470E5C23E6B161`.
The loader logged the original target at C3DDLL64.dll +F6A00.
Inspection of the installed file confirmed the entry and the indirect
call at +41AEA. The call reads the original address at +1A6D20.
The game closed before a live read of that last address.

The local build of Advanced Map Generator 0.30.6 uses a different entry.
On 27 December 2026, Republic MCP read the height import on game build
26953348. It pointed to `tesmioloader/plugins/AdvancedMapGenerator.dll`
at +66A70. The file SHA-256 was
`93FB6CBEAF6E9A308BF056032FE790D65FAE782C5B21DC0767F4F965CC1E4DF9`.
The indirect call at +66C1D reads the address at +22B6E0. The value in
the running game matched C3DDLL64.dll +F6A00.

A second local build of the same version moved the entry to +66B00.
Its SHA-256 was
`06F14E246C0AA0ECDFD2EB55868DA88ED5351DFEDE5C2006AA417DFD3B35769B`.
Republic MCP confirmed that the indirect call at +66CAD uses the pointer
at +2336E0. It still pointed to C3DDLL64.dll +F6A00.

The [import check](../src/terrain_import.hpp) follows the live height
import at startup and before each change. It checks the entry code and
the argument moves at entry +1A4 or +1A7. It reads the displacement of
the indirect call to locate the saved pointer. Both the code and the
pointer must be in the loaded Advanced Map Generator image. The pointer
must match the engine export. A change to the DLL layout can move the
code and the data independently. A change to the instructions requires
a new check. The adapter calls the current import. Other engine functions
still require direct exports.

### Install the private buildings

Run `./scripts/transformer-test.ps1` to generate the local copy under
`build/transformer-test`. With the game closed, use
`./scripts/transformer-test.ps1 -Install` for a new private item.
Use `-Variants -Install` for the shared and fixed copies. Use `-Yard -Install` for the yard.
For an existing test copy, add `-DefinitionsOnly` to install a missing definition.
The script checks the building and keeps existing files. Keep these local assets private.
Remove the buildings from the republic before you remove the private items
`9100000031`, `9100000032` and `9100000033` from `media_soviet/workshop_wip`.

## Evidence from build 26953348

On 2026-12-22, Republic MCP read the running game (PID 9660). No player
action was requested. No game data changed as part of this check.
The game folder was `D:\SteamLibrary\steamapps\common\SovietRepublic`.
The paths below start in that folder.

| Loaded file | SHA-256 |
|---|---|
| `SOVIET64.exe` | `3EB4649C01C6A4E01F86ACE3BD8135D6359EC3774CF93E17AB69C0F1B65E6D28` |
| `tesmioloader\tesmioloader.dll` | Path check only |
| `tesmioloader\plugins\ModularFramework.dll` | `574A045C9BD6F78671E85EC66844596C1548B2422D38427395E9BAEED9860998` |
| `tesmioloader\plugins\HeatingRework.dll` | `9616B2CC5C9FE32F790B14711542C05885464C136BB41477C6559D6A1AA97EB5` |

Both plugin file hashes matched the local Release files. The working
copies had base revisions MBF `0c025b7` and Heating Rework `80f93cd`.
The hashes do not identify all local source changes.

### From the definition to the building

See `media_soviet/buildings_types/eletric_transformator.ini`, lines
55–129. Each of six MV outputs and one HV input has two XYZ points.
This asset also gives wire attachment points with
`$CONNECTION_ADVANCED_POINT`. The border asset
`eletric_transformator_customin.ini` omits these extra points.

The executable contains a native parser and a loop that copies ports.
All addresses below are hexadecimal RVAs. Republic MCP checked the
live bytes at 12D842, 12D98D, 2ED1B4 and C8E24. All four matched.
The other steps come from inspection of the executable on disk.

| RVA | Operation |
|---|---|
| 12D756–12D89C | Read `$CONNECTION_ELETRIC_HIGH_INPUT` and related output and `_ONLY` forms. Set kind 7 (HV). |
| 12D8A1–12D9E7 | Read the corresponding `LOW` forms. Set kind 8 (MV). |
| 12D7CD, 12D7EE, 12D918, 12D939 | Ordinary input and output forms both set bytes +4 and +5 to 1. The `_ONLY` branches use separate flags. Test direction in the game. |
| 2ED111–2ED1E3 in function 2D77C0 | Iterate the source list at +300. Copy each record with C9DD0. Use the building matrix at +320 and call 139CA0. Append to the building list at +A10. |
| C8D70 | Append a record. The function can increase capacity through C94F0. The end advances by 60 hex bytes. |

### Placement and construction

The game creates the ports at placement. The owner placed two switches
and controlled the following test. Republic MCP read the game after
each step. The indices in this table start at zero.

| Action | Result |
|---|---|
| Place both switches before work starts | At 0%, `eletric_switch_low_big` had five MV ports and one road. `eletric_switch_high_big` had six HV ports and one road. All electrical links were clear. |
| Place one line of each type | MV index 4 and HV index 3 each had a segment and the first end node. Two new 0% construction records at +5D0 referenced those segments. Both segment lengths at +11C read zero. |
| Cancel only the MV line | Its references cleared. The HV segment and node stayed the same. The HV construction record moved from index 34 to 33. |
| Complete both switches and the HV line | Both fractions at +604 reached 1. Both buildings and port lists kept their addresses. The HV segment and node stayed the same. The separate line construction record disappeared. |
| Save As and reload | Both building and list addresses changed. All port kinds, both XYZ points per record and all 30 extra MV points matched bit for bit. HV index 3 referenced a new segment address and its first node. The HV list kept seven records. Its capacity fell from nine to seven. |
| Queue HV demolition | The segment and node remained. A new job at +5D0 referenced the same segment. Block removal. |
| Finish HV demolition | The job disappeared. All three references at +20, +28 and +30 were null. The port count and geometry stayed the same. |

The placement code sets the definition at 2EC947 and initializes +604
at 2EC9A8. It copies ports before it appends the building pointer to
the world list at 2F3001–2F300C. No completion script is necessary
for these two assets. Do not call the full placement function to add
a single port. The observations establish timing. They do not trace
the exact caller during the test.

### Native save and load

The game uses the instance list for `buildings_game.bin`. These
operations are visible in the executable.

| RVA | Operation |
|---|---|
| 452B33 → 208840 | Calculate the port count from +A10 and +A18 at 208BC5. Write each port at 20A275 → 206600. |
| 206600 | Write 3C hex bytes per port. Include kind, flags, both XYZ points, identifiers for +20, +28 and +30, and bytes +38 and +40. |
| 209752–209774 | Store each additional XYZ point with its port index. |
| 457617 → 20B790 | Resize the list to the saved count at 20CF43. Read each record at 20E291 → 2066D0. Resolve segment and node references. |
| 20FFA2–20FFB2 | Find the port by index. Append the saved point to its list at +48. |

An added port can remain in the native save without the plugin. Test
this before release. On reload, match existing ports before adding any.
If the module record is missing, preserve a wired port and report the
conflict. Do not delete it during recovery.

### Live connection check

Use the building lookup in `src/native_inventory.cpp`. For a test before
completion, inspect the list before the +604 completion filter. Check
the building ID and definition again on each read. All offsets are hex.

| Object | Fields |
|---|---|
| Building | +318 definition pointer, +A10 first record, +A18 end, +A20 capacity end |
| Definition | +300 source list in the samples |
| Port (stride 60) | +0 kind, +8 first point, +28 segment pointer, +30 node pointer |
| Segment | +20 and +28 end node pointers |

Of 50 electrical ports, 39 had two null pointers. For the other 11,
the node matched one end of the segment. An MV port on a border
transformer and an MV port on a pedestrian substation shared one
segment. Their nodes matched opposite ends. One HV record on the
transformer had both references and zero at the candidate length field
(+11C). Do not use length or current power to decide if a port is free.

The border definition had eight records. One instance had six.
Its first points matched source indices 0, 1, 2, 3, 5 and 7 after the
matrix transformation (tolerance 0.05 m). A second instance did not
give the same position matches. The cause is unknown. A substation
matched all four positions. Do not assume that a runtime index is a
definition index. Never save a pointer.

## Runtime adapter

The earlier test used stock switches. It did not add or delete a port.
The [private adapter](../src/native_transformer.cpp) queues the change
for the next input refresh. It resolves the building again, checks
the current slots and verifies the result. World changes clear the
queue. The owner confirmed both voltages and the removal checks on the two-slot version. The file-based version needs a new test. Republic MCP matched 18 additional
instruction samples at 2EC947, 2EC9A8, 2ED111, 2ED1A4, 2ED1A9,
2ED1C8, 2ED27D, 2F3001, 139DAC, C9E4D, 20A275, 2066A8, 209752,
20CF43, 20E291, 20FFAB, 21C5E7 and 44875D.

### Add one port

1. Start with one module on a completed test building. Use a verified
   local template with clear network references. Specify the points for
   this building model. Keep the shared definition unchanged.
2. The test uses a local array for the temporary XYZ points at +48.
   C8D70 calls C9DD0 to copy the record and its points into game storage.
   The temporary has no game allocation. Never release the local array
   through the game.
3. Follow 2ED182–2ED1CF. Apply 139CA0 with the building transform.
   It transforms both points, clears +20, +28 and +30, and transforms
   the extra points. Set +40 to 1. Calculate +3C with the terrain query
   at 2ED210–2ED27D before the append.
4. C94F0 can relocate the list through C9810. The adapter checks
   the slot indices, geometry and occupied states again after the
   change. The wire tool and the network might keep references to
   the old list. Keep the game paused and close the tool for this test.

Do not use +40 as an electrical switch. The mask 191850 at 44875D
excludes kinds 7 and 8 from the +40 check at 448843. The second list
at +A28 comes from definition +318 in a separate loop at 2ED290.
Do not assume it mirrors +A10.

### Remove one port

Heating Rework already checks supplied cable bits in
`src/plugin/equipment_client.cpp` in `preview_transformer` and
`apply_transformer`. Its capacity rules can keep a port active after
removal or replace two MV ports with HV. A dedicated module port needs
its own identity even if the remaining capacity is sufficient.

1. The test maps the building and voltage slot to one live port.
   Check its kind and position. Block a change if the match is uncertain.
2. Read every affected port at preview and again immediately before
   the native change. The private test uses the Modules panel only.
   Block removal if +28 or +30 is
   present. Treat a partial pair, an unexpected +20 reference or a
   failed read as unsafe. A planned line and a demolition order both
   count as connected.
3. For the first test, remove only the last record. Verify that the
   module owns it. The shrink branch at 21C5D3–21C5EC calls C9BF0
   to release the removed point lists and updates the end pointer.
   This is a storage operation. It does not check network ownership.
   Never decrement the end pointer alone.
4. If the target precedes the last record, 3DAFF0 copies the last port over
   the target. The adapter then removes the last record. This keeps both road
   indices fixed. A connected last port also needs a
   [new index in its node](connection-types.md#move-a-connected-port).

## Next checks

Check the native calls, allocation failure handling and the timing
of the input refresh in the private test. Test a new port beside an existing wired
port. Check snapping, power delivery, a cable added after preview,
removal, Save As and reload with and without the plugin. Compare a second
instance of the same model. Stock switch tests do not establish that
a heating plant will accept power through a new connection.
