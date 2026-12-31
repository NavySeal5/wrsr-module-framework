# Connection types

Module connections are available for power, heating, steam, water, sewage,
dry bulk, conveyors and general fluids. The mod author decides where to
use them. This is an owner requirement of 23 December 2026. The owner added
12 of the 14 new types to test buildings. The loader verified each one. Steam
output and sewage output are untested. Complete lines were read for fluid
input, fluid output and bulk output only.

All eight families use the same rules for port placement, construction orders,
removal and save checks. The framework uses the type table in
[`mbf::ports`](../src/connection_spots.hpp) for these checks. The game controls
network flow. Keep existing module IDs and spot IDs when you update a building.
The log prefix `MBF transformer test` applies to all eight families.

## Define connections

Put a `connections` list in `mbf.building.jsonc` beside `building.ini`.
The `powerConnections` list stays valid. A file can have both lists. The rules for
[power connections](transformer-ports.md#define-power-connections) also apply here.

```json
{
  "format": 1,
  "moduleSlots": 2,
  "connections": [
    { "id": "heat", "accepts": ["HEATING_SMALL", "HEATING_BIG"], "position": [8, 1.2, 0], "directionPoint": [7, 1.2, 0] },
    { "id": "oil", "accepts": ["PIPE_OUTPUT"], "position": [-8, 1.2, 0], "directionPoint": [-7, 1.2, 0] }
  ]
}
```

- **Types.** Use one or more of `MV`, `HV`, `HEATING_SMALL`, `HEATING_BIG`,
  `STEAM_INPUT`, `STEAM_OUTPUT`, `WATERPIPE_INPUT`, `WATERPIPE_OUTPUT`,
  `SEWAGE_INPUT`, `SEWAGE_OUTPUT`, `BULK_INPUT`, `BULK_OUTPUT`,
  `CONVEYOR_INPUT`, `CONVEYOR_OUTPUT`, `PIPE_INPUT` and `PIPE_OUTPUT`.
  `PIPE` is for oil, fuel and other fluids. Heating has no direction.
- **Order.** The player selects the spot. If the game view overlay is not
  available, spots with one type fill first, in file order. Shared spots are second.
- **Height.** Y is important for all types except MV and HV. Use a negative Y
  for an underground pipe. MV and HV move to the terrain.
- **Distance.** Keep positions at least 0.15 m apart in the horizontal plane.
  If neither spot accepts MV or HV, a vertical distance of 0.15 m is sufficient.
- **Function.** The port supplies a connection only. The building must also
  have storage or production for the resource.
- **Cableway.** The framework does not add ports to a building with cableway ports.

The framework offers compatible connection types automatically.
Restart the game after you change the building definition.

See the [example](../examples/buildings/mbf_connections/mbf.building.jsonc)
and the [schema](../schema/building.schema.json).

## Construction cost

A connection module has a construction cost. A construction office brings the
materials and does the work. The port appears when the work is complete. Set
`ModuleConstruction=1` (default). With 0, all installations are immediate and free.

### Default costs

Materials are in tonnes.

| Type | Module ID | Workdays | Materials |
|---|---|---:|---|
| MV | `mbf.test_mv` | 6 | steel 0.5, ecomponents 0.2 |
| HV | `mbf.test_hv` | 12 | steel 1.5, ecomponents 0.5 |
| HEATING_SMALL | `mbf.connection.heating_small` | 4 | steel 0.5 |
| HEATING_BIG | `mbf.connection.heating_big` | 8 | steel 1.5 |
| STEAM_INPUT, STEAM_OUTPUT | `mbf.connection.steam_input`, `_output` | 8 | steel 1.2, mcomponents 0.1 |
| WATERPIPE_INPUT, WATERPIPE_OUTPUT | `mbf.connection.waterpipe_input`, `_output` | 4 | steel 0.4, concrete 0.5 |
| SEWAGE_INPUT, SEWAGE_OUTPUT | `mbf.connection.sewage_input`, `_output` | 5 | steel 0.3, concrete 1 |
| BULK_INPUT, BULK_OUTPUT | `mbf.connection.bulk_input`, `_output` | 10 | steel 2, mcomponents 0.3 |
| CONVEYOR_INPUT, CONVEYOR_OUTPUT | `mbf.connection.conveyor_input`, `_output` | 10 | steel 2, mcomponents 0.3 |
| PIPE_INPUT, PIPE_OUTPUT | `mbf.connection.pipe_input`, `_output` | 6 | steel 0.8, mcomponents 0.1 |

### Override in the building file

The mod author can add `connectionCosts` to `mbf.building.jsonc`.

```json
"connectionCosts": {
  "DEFAULT": "FREE",
  "PIPE_OUTPUT": { "workdays": 5, "materials": { "steel": 1 } }
}
```

- A key is a connection type or `DEFAULT`. `DEFAULT` applies to all types of
  this building without their own key.
- A value is `"FREE"` or a bill. `"FREE"` means no materials, no workdays and
  immediate installation. A bill has `workdays` and optional `materials`, as in
  [building profiles](profiles.md). Materials of other mods are possible. See
  [other materials](construction.md#other-materials).
- The loader rejects the file if a key is unknown, a bill is invalid or no spot
  accepts the type.

### Player setting

In `ModularFramework.ini`, section `[ModuleInstallation]`, use the module ID as
the key. The value is a recipe or `free`, for example
`mbf.connection.pipe_output=workdays:5,steel:1`. The `Default` key of this
section does not apply to connection modules. An invalid value gives one log
line and the built-in default. Restart the game after a change.

### Priority

1. The type key of the building file.
2. `DEFAULT` of the building file.
3. The player setting of the module ID.
4. The built-in default.

A building file thus has priority over the player setting.

### Limits

- A mirrored building uses the same building file. The framework negates local Z of all points. Give
  the coordinates of the usual building only.
- A building has one queue for connection orders and module orders. See the
  [installation queue](construction.md#installation-queue). Each queued order keeps
  its spot and its module cell. During a queue, you cannot remove modules or
  connections, and you cannot install a free type.
- The slot of the order shows an overlay. Click it while the game job runs to open the
  reconstruction window. Fund or cancel the order there. Cancel a queued order with the
  cancel icon. The framework drops the started order if the game job is cancelled or
  changed. It drops all orders if the building is removed.
- Removal is immediate. There is no refund.
- A paid type is blocked if a construction office cannot work on the building:
  the construction functions are not available or the building has no maintenance
  (for example `$NO_LIFESPAN`). A free type stays available.
- If the maintenance setting of the game is off, all types are free and immediate. See
  [Maintenance off](construction.md#maintenance-off).
- The order starts immediately if the building has wear. If not, it starts after 5 seconds.
- The port appears at the selected spot. While the line tool uses the building, a
  complete order waits. If the spot is not free or is gone, the
  framework drops the order and writes a log line. There is no refund.
- After a reload, the module cell of a new port can differ from the selected cell.
- With `ModuleConstruction=0`, do not load a save with an
  open order. An active or complete order can wait and block the building. If a
  queued connection cannot be restored, the framework blocks inventory changes.
  Load the original save with the required settings and building files.
- A save with an open connection order has a `MBFL1` part. Each row also has the number
  of module orders of the building that are in front of it. The [connection manifest](transformer-ports.md#save-compatibility)
  checks the bindings of installed ports even when there are no orders.

### Owner test

Use a disposable republic with maintenance on. Use the storage test building
from the [resource flow test](#resource-flow-test) with the current building
files. If the item `9100000035` exists, copy the new `mbf.building.jsonc` into it.
Have a construction office, steel and mechanical components.

1. **Default cost.** Open the installer for a dry bulk input. Check 10 workdays,
   2 t steel and 0.3 t mechanical components. Install it. Check that the panel
   shows the queued order, then the installation. Check the deliveries and the
   work. Check the port at the selected spot after completion. Close the
   building window before completion one time.
2. **Custom cost.** Open the installer for a fluid output. Check 5 workdays and
   1 t steel. Install it.
3. **Free.** Install a conveyor input. The port must appear immediately.
4. **Reload, queued.** Start an order while paused. Save and load. The order
   must stay queued. Run it to completion.
5. **Reload, active.** Save after a partial delivery. Load. Check the same job
   and totals. Run it to completion. The port must appear one time.
6. **Reload, complete.** Keep the line tool on the building until the job ends.
   Save, load and check that the port appears.
7. **Overlay and cancel.** During a job, click the overlay on the slot. Fund one job in the
   reconstruction window. Then cancel a different job there. The framework must drop the order. No port
   must appear. A new order must be possible.
8. **Removal during an order.** Try to remove an installed connection while an
   order runs. It must be blocked.
9. **Queue.** During an order, install a second connection and a normal module.
   Check the places. Check that the used spot and cell are not available. Try a
   free type. It must be blocked. Cancel a queued connection.

Look for `MBF connection order` in the loader log.

## Select a spot

1. Select a module in the installer and select **Install**. The dialog closes.
2. The game view shows a marker for each spot. Bright markers accept the
   module. Grey markers are in use or do not accept it.
3. Click a bright marker for each module. If you set **Quantity** above one,
   the counter shows which spot to select next. Each selected marker turns grey.
   The last click confirms all the spots. Before that click, **Esc** or **Cancel**
   cancels the full selection. You can still move the camera.

Point at an installed module in the **Modules** section to see its spot. An
arrow shows the direction if the spot is not on the screen. The removal dialog
shows the same marker.

A line blocks the removal of its own module only. There is one exception. If
the last port in the list has a line and cannot move safely, the panel names
its spot.

## Evidence

All addresses are hexadecimal RVAs in `SOVIET64.exe`, SHA-256
`3EB4649C01C6A4E01F86ACE3BD8135D6359EC3774CF93E17AB69C0F1B65E6D28`.
Offsets are hexadecimal. Kinds are decimal.

## Port kinds

All types use the port record of 60 bytes (hexadecimal), the definition
list at +300 and the building list at +A10. The live column shows if
Republic MCP found the type in the game.

| Token after `$CONNECTION_` | Kind | +4/+5 | Kind write | Live |
|---|---:|---|---|---|
| PIPE_INPUT, PIPE_OUTPUT (oil, fuel) | 4 | 1/0, 0/1 | 12D35B | Free ports only |
| CONVEYOR_INPUT, CONVEYOR_OUTPUT | 6 | 1/0, 0/1 | 12DAC4 | Free ports only |
| HEATING_SMALL | 11 | 1/1 | 12D654 | Free and connected |
| HEATING_BIG | 12 | 1/1 | 12D6F7 | Free and connected |
| STEAM_INPUT, STEAM_OUTPUT | 15 | 1/0, 0/1 | 12D38E | Absent |
| BULK_INPUT, BULK_OUTPUT | 16 | 1/0, 0/1 | 12DAFD | Free ports only |
| WATERPIPE_INPUT, WATERPIPE_OUTPUT | 19 | 1/0, 0/1 | 12D4F3 | Free ports only |
| SEWAGE_INPUT, SEWAGE_OUTPUT | 20 | 1/0, 0/1 | 12D529 | Free ports only |

Heating has no direction. Byte +4 is the input flag. Byte +5 is the
output flag. The control method gave kind 7 for HV and 8 for MV.

## Native rules

- **Height.** 139CA0 replaces the Y value with the terrain height, unless
  byte +3A is set or the kind is in mask 1B9A50. The mask contains all
  kinds in the table. These ports keep the Y value of the building file.
  Kinds 7 and 8 move to the terrain. The power adapter compares only X and Z.
- **Enable byte.** The partner search at 44875D uses mask 191850. For kinds
  4, 6, 11, 12, 16, 19 and 20 it ignores a port with +40 = 0. Steam is not
  in the mask. All live ports had +40 = 1. The placement loop sets it at 2ED1A9.
- **Save and load.** 206600 has no kind check. 2066D0 has kind rules for
  +3A (kind 2) and for old save versions.
- **Port count.** The load function 455300 repairs a rail pair that has no
  internal link at +20. 45CF6F selects the bridge variant only if the counts at
  definition +300 and building +A10 agree. An added port thus changes only
  this repair. Rail ports with a link are not affected.
- **Cableway tool.** Tool mode 0xC at 52AFFC uses the building port index on
  the definition list (52B38E). It has no count check. No branch in the
  function enters this block from outside. The mode name comes from error texts
  in the block. The filter for the hovered port is unknown. The framework
  blocks new ports if the definition has kind 9. Do not point the cableway tool
  at other buildings with added ports until a game check is complete.
- **Port indices.** 446DF0 builds lists of building pointers and port indices
  at +14530 and +14548 of a manager. It clears them at the start of each call.
  The search found no stored pointer to a port record. The search was
  heuristic and does not prove that none exists.
- **Heating definition.** For building types 47 and 48 the parser looks for
  kind 12 and changes definition +9B8 and +9BC. A port added later does
  not change these values.
- **Function.** A port supplies a connection. The partner search also
  compares the kind with the storage entries at building +970. A building
  without applicable storage probably does not use the port.

## Live samples

On 23 December 2026 Republic MCP read 344 ports on 67 buildings (PID 28932).
Two readings of the buildings, ports and segments agreed. Nothing was written.

- No port had only one of +28 and +30. On all 83 connected ports, +30 matched
  an end node at segment +20 or +28. This covers road, rail, footpath, power
  and heating. No other type had a connected port.
- The first 200 (hexadecimal) bytes of 74 segments and 128 nodes had no
  pointer into a port list. This does not prove that no pointer exists.
- Water and sewage ports were 2 to 7 m below the terrain.
- Definition port lists moved during the session. Do not keep their addresses.
- A small and a big heating port shared one pipe. Do not reject this pair.
- Pointer +20 was set only on road and rail ports.
- Power lines had zero at segment +11C. Do not use length as a free check.
- Source records at definition +300 have FFFFFFFFFFFFFFFF at +20, +28 and
  +30. Clear these fields in a copy.
- One yard had one more port (kind 8) than its definition. This agrees
  with an installed MV module.
- There was no planned pipe and no pipe in demolition.

A later reading (PID 31576) covered the links of the owner. Fluid input,
fluid output and bulk output of the test building used the same link fields.
An input can be at the start or the finish of a segment.

## Move a connected port

The first version refused a removal if the last port in the list had a line.
The owner reported this on 23 December 2026.

- **Stored index.** The node at port +30 has three parallel lists. +70 has
  building pointers, +88 has port indices (int32) and +A0 has the index of a paired
  port or -1. Republic MCP found 90 matches and no mismatch.
- **Use.** 5687AF reads the index and 5687F7 writes the segment to that port.
  A stale index changes the wrong port. The lists are in the save file.
- **Copy.** 3DAFF0 copies the full record, including +20, +28, +30 and +38.
- **Vehicles.** Vehicle +56C and +570 also have port indices. The code that was read
  uses them for roads and rail. The adapter never moves these kinds.
- **Rule.** The adapter checks the nodes of all wired ports before a write. It
  moves only the kinds in the table above, without a pair or an internal link.
  It refuses if the line tool at [A2E8D0] +350 uses the building. It copies the
  record, writes the new index, removes the last record and checks all nodes.

The search for other stored indices was not complete. In the first game check
the adapter moved the connected bulk output from index 11 to 4. The owner
then reloaded and reported no damage.

## Game view camera

The main frame function B5850 uses the camera object at A33D50. The view
matrix is at +0 and the projection matrix is at +C8. The overlay checks the
code at B6961, B69EC, B6A06 and B6AEC and two engine functions at startup. If a
check fails, the overlay stays off and the log shows `MBF connection overlay off`.

## Owner test for the modules

Use a disposable republic. Keep a copy of the save. Install the private item
with `./scripts/transformer-test.ps1 -Connections -Install` while the game is
closed. The positions and heights are estimates.

1. Place **Module Framework - Connections test** on flat ground and complete it. Pause.
   Close the build tool. Open **Modules**. Check for 15 free spots.
2. Select the small heating connection. Check the marker positions from
   different camera angles. Click the bright marker. Check the port with the pipe tool.
3. Point at the module in the panel. Check the marker and the edge arrow.
   Start another installation. Stop it with **Esc** and then with **Cancel**.
4. Load the save with the line at bulk output. Remove a free module that you
   installed earlier. The line must stay. Check `MBF transformer test moved` in the log.
5. Use Save As and reload. Check all lines and modules. Then demolish the line
   of the moved port. Check that no other port changes.
6. Plan and complete a line for each other type. Its module must stay blocked
   until the line is gone. Record a separate result for each type.
7. Set one `Connection...` key to 0 and restart. Check that you can remove an
   existing module of that family but cannot install a new one.
8. On a building with stock MV or HV modules, repeat the
   [transformer test](transformer-ports.md#owner-test).

The test building has no storage for these resources. This test checks the
ports, not the resource flow. Look for `MBF transformer test verified` in the log.

## Resource flow test

Run `./scripts/storage-test.ps1 -Install` while the game is closed. It makes the
private item 9100000035 from stock models. The buildings have storage but no
permanent pipe ports. All flow must thus use a module port.

| Building | Storage | Spots |
|---|---|---|
| Module Framework - Storage test | 500 t each for fluids, gravel goods and dry bulk | 5 fluid, 2 conveyor, 2 dry bulk |
| Module Framework - Water test | 70 of water | 1 input, 1 output, 1 shared |
| Module Framework - Sewage test | 20 of sewage | 1 input, 1 output, 1 shared |

1. Place two storage test buildings. Install a fluid output on the first and a
   fluid input on the second. Connect them with a pipe.
2. Fill the first building with oil by truck. Unpause. Check that the oil goes to
   the second building. Use a stock oil storage as a control.
3. Repeat with gravel and conveyors, and with cement and dry bulk conveyors.
4. Connect the water test building between a water source and a consumer.
   Connect the sewage test building between a sewage source and an outlet.
5. Check the direction. An input must not supply another building.
6. Save and reload during the flow. Check that the flow continues.
7. Remove a free module while another port has flow. Check that the flow continues.

No stock building with several storage types in `$TYPE_STORAGE` was found. If the
storage test building shows only one storage, report it.

## Owner test for the missing evidence

Use a disposable republic. Pause the game before each reading.

1. Connect an output to an input for oil or fuel, conveyor and dry bulk.
   For each type, draw one link from the output and one from the input.
2. Place water, sewage and steam buildings. For each type, connect one
   port and leave one port free.
3. Plan one heating pipe and do not build it. Queue the demolition of a
   second heating pipe.
4. Do the same with one conveyor or fluid pipe.
5. Keep the game open for the Republic MCP reading.
