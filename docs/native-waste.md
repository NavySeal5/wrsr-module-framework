# Native waste addition

The game has separate paths for direct deposits and queued production waste.
Both can select a nearby stand. For the first module removal test, use a
plant with an empty list of nearby stands. The diagnostic is optional. Keep
`WasteProbeBuilding=-1` for removal tests.

## Configure module removal

The framework reads the republic's waste management setting when you
confirm removal. When the setting is off, the module disappears without
waste. This works even if the building has no bin or the recipe is invalid.
A linked removal also succeeds for an unknown module, or if the framework
does not know the building type yet. It does not call the deposit.
When the setting is on, the confirmation window shows the total in tonnes.
The framework checks the setting again when a linked removal commits.

To override the default, add a line for the registered module ID in
`plugins\ModularFramework.ini`. Merge the lines from all module authors.
Use ASCII without a byte order mark. Restart the game after changes.

```ini
[ModuleRemovalWaste]
Default=waste_other:0.100
heating:plant.efficiency=waste_steel:0.075,waste_other:0.025
```

This example adds 75 kg of steel scrap and 25 kg of other waste for an
efficiency module. All other modules use the default of 100 kg of other
waste per module, regardless of slot count. Missing or invalid defaults
use the same built-in quantity. The framework reads the default at startup
and resolves module overrides when profiles register. Each number is a positive mass in
tonnes. Use a decimal point. Separate components with commas. Omit spaces.
Use each name once. Keep the value below 511 bytes. The supported names are
`waste_gravel`, `waste_steel`, `waste_aluminium`, `waste_plastic`,
`waste_bio`, `fertiliser`, `waste_burnable`, `waste_toxic`, `waste_other`
and `waste_ash`. Omit the module line to use the default.

With waste management enabled, each removal requires one local
mixed waste bin with sufficient free capacity. MBF does not redirect waste
to stands. Invalid module overrides and failed bin checks prevent removal. Check
`tesmioloader.log` for `removal denied`, `removal waste added` or `removal without waste`.
The removal applies to a grid action or a linked inventory removal.
Installation, replacement, initial equipment and save restoration do not
generate waste.

### Test in a disposable republic

1. Enable the example. Open a small heating plant with an efficiency module.
   Check the log for inventory load errors. Record the bin masses while paused.
2. Remove one module. If the panel waits for the simulation, let it process
   the request and pause again. Compare the steel and other waste changes
   with the example. Check that the module count decreased by one.
3. Save and reload. Check that the masses persist without a second deposit.
   Remove an unconfigured module and verify the default mass and type.
4. Repeat with less than 0.100 t free. Check that both the bin and module
   count stay unchanged. Repeat with waste management disabled. In this
   case removal must succeed without a deposit.

## Run the diagnostic

1. Close the game. Keep a backup of the installed DLL and INI. Use the
   [private installation instructions](../README.md#test-a-private-build)
   with the Release DLL. Keep the existing INI when you update.
2. Under `[ModularFramework]` in `ModularFramework.ini`, set
   `WasteProbeBuilding=39` for the iron plant in the test republic.
   The number selects a source building, including after a republic change.
   Confirm the ID after a reload. Use only a disposable republic.
3. Restart the launcher and game. Look for `ModularFramework waste probe ready`
   and `ModularFramework waste production ready` in `tesmioloader.log`.
   Check for `counters=all` on both lines. Each binding can fail independently.
   The probe works independently of the Modules panel.
4. Record the bin contents. Let the plant operate with workers. Pause after
   the bin quantity changes. Compare log lines with the same event number.
   A truck is unnecessary. For the stand test, repeat with the residential
   source ID 14 and monitor stands 30 and 31.
5. To stop tracing, set `WasteProbeBuilding=-1` and restart. This is the
   default. Restart to remove both hooks. Do not unload the DLL while the game runs.

Each path counts every entry before filtering. The counters cover one game
process. Read `path=deposit` and `path=production` separately. The log shows
the first four calls of each outcome, powers of two for total and outcome
counts, and the first 64 matches per path. Only the first 64 matches get
detailed traces. The last logged count can lag the actual count.

- `worldMismatch` counts calls with an unexpected world pointer.
- `unreadable` counts failed building ID reads. These and world mismatches
  have `source=-1`. `other` counts other readable building IDs.
- `matched` counts selected source calls, including those after the detail limit.
- `returnRva` identifies the return site in the executable. Zero means the
  caller was outside the executable. Concurrent calls may overlap in the log.

For production, group by `production` number. The probe compares list lengths
before and after the call and reads only new records from the current list.
It checks up to 4096 records and decodes additions of up to 32 records per
call. A queued mass is a request. Verify the actual change in the destination
bin separately. The original deposit trace uses `event` numbers.

The log gives the incoming factor and nonzero input masses before the game
can release the input. Each changed bin line gives the destination ID,
zero-based storage slot, kind, capacity, component, before and after masses
and difference in tonnes. The masses are observations across one call.
Check the sum across all destinations. A concurrent change can affect it.

- `template=0` means the game resource table could not be verified.
- `input=0` means the input could not be decoded. It does not mean zero mass.
- `bins=0` means the comparison was incomplete. The probe checks up to 16
  nearby stands, 64 storage records per building and 32 bins in total.
- `no observed change` means no measured bin changed. If the bin grows
  without any matching event, check the source ID and other game routines.

The probe forwards each call once with its original arguments, including
when a read fails. It keeps no game object pointers between calls.

## Evidence

Executable SHA-256 `3EB4649C01C6A4E01F86ACE3BD8135D6359EC3774CF93E17AB69C0F1B65E6D28`.
All code locations are relative to the executable base. Use the same hash
for the addresses below. The local baseline lists loaded modules in
`build/reconstruction-baseline.json`.

The investigation used MSVC 14.38 in the repository directory.

```powershell
Get-FileHash D:\SteamLibrary\steamapps\common\SovietRepublic\SOVIET64.exe
dumpbin.exe /disasm:nobytes /out:build/waste-disasm.txt D:\SteamLibrary\steamapps\common\SovietRepublic\SOVIET64.exe
```

Republic MCP inspect_module matched seven 24-byte samples against the file.
They cover two calls (19672C, 197BC0), entry (1B1D80), storage selection
(1B2740), addition (1B2826), follow-up (1B286A) and cleanup (1B28D3).
These checks do not show which path ran.

## Storage observed in the paused republic

The range at building +970 to +978 contains E0-byte records. All offsets
in this section are hexadecimal. The UI at 7B2662 selects kinds 5 and 6
at record +88. The addition path also checks for 11 at +90. Capacity is
a float at +8C. The range at +0 to +8 contains ten 16-byte entries.
Each entry has a resource pointer at +0 and mass in tonnes at +8.
The second range at +18 to +20 has a different purpose. Do not write to it.

| Building ID | Kind | Capacity in tonnes | Nearby stand IDs at +1140 |
|---|---:|---:|---|
| 39 iron processing | 6 | 24.50 | None |
| 16 small heating plant | 6 | 6.50 | None |
| 14 residential | 5 | 0.12 | 30, 31 |
| 30 container stand | 5 | 2.16 in first record | 31 |

Republic MCP read_memory confirmed that resource pointers matched the
world list at A1EF20 + 12130 in the same order on all four buildings.
The order was waste_gravel, waste_steel, waste_aluminium, waste_plastic,
waste_bio, fertiliser, waste_burnable, waste_toxic, waste_other, waste_ash.
Resolve the resources again after a reload. Do not assume a fixed bin index.

## Iron processing and queued waste

Static inspection of the hashed executable found the following path.
The counter build observed production calls from RVA 191B0D.

1. The DLC3 iron plant definition in `media_soviet/dlc3/buildings/iron_processing/building.ini`
   consumes `rawiron`. The branch at RVA 1AEA14 in 1ADD00 looks up this
   exact string at 8D3EF0. With the fourth argument zero and the resource
   matched, it selects world +C468 (gravel), +C470 (steel) and +C4A8
   (other). The float constants at 951260, 9511F8 and 9513F4 are 0.2,
   0.1 and 0.7. These proportions match the observed 0.221035 t increase.
2. Routine 1AAC70 builds a list at definition +8F8. Calls at 1AB5AC,
   1AB852 and 1AC0C6 use 1ADD00 with the fourth argument zero.
3. Calls at 191B08, 1923E7 and 19323E use 1A9820. This second probe
   expects world in RCX, building in RDX, factor in XMM2 and a work object
   in R9. The routine matches definition +8F8 entries to world +12130
   and scales them at 1A99F2. Calls to 21A1F0 append 56-byte records
   to work +38. Each record includes a composition at +8, a candidate
   destination building at +20 and a storage pointer at +28.
4. The loop at 193980 passes that storage and composition to 445790.
   The call at 44587B leads to 4458A0. A nonzero direction byte selects
   addition at 44594A. Zero selects subtraction at 445961. The caller
   can also run 1AD280. This path can bypass 1B1D80 entirely. The arithmetic
   routine alone does not check capacity. Its success cannot establish
   that the game recorded all side effects.

## Candidate direct deposit path at 1B1D80

1. The calls at 19672C and 197BC0 follow a copy at 21D0E0. The inferred
   inputs are world (RCX), building (RDX), temporary composition (R8)
   and a float factor (XMM3). Verify these inputs on the simulation thread.
2. At 1B1E40 the game can multiply each input mass by a factor. Check the
   factor before using a module definition in tonnes. The routine checks for
   toxic waste and reads the stand list at building +1140. An empty list
   takes the local path at 1B264F. Other paths can select a nearby stand.
3. The local fallback at 1B2740 checks the record type. At 1B27CC the
   game compares the destination, world and input entry counts. It checks
   for a positive total. At 1B2826 through 1B2834 it adds each mass by
   index. A sparse list can fail the count check. An incorrect order can
   put mass in the wrong category.
4. The path calls 1AD280 after the loop. Its effects are unverified.
   At 1B28BA the routine can release the input allocation via 001A90 and
   clear its three pointers. Never pass plugin memory or the live bin as
   the temporary input. Do not call the inner loop separately.

## Removal binding

The queued path at RVA 1939EB follows the call to 445790. That wrapper
can report success after a failed addition. MBF calls 4458A0 directly.
The helper checks the lengths against the world list and requires a
positive input mass. It returns zero on failure at 4459A6. With the fourth
argument set to one it adds the masses at 44594A and returns one at
445994. It does not allocate or free storage. MBF supplies a temporary
three-pointer range of ten entries. It checks the executable, entry bytes,
addition instructions, building anchor, resource order and capacity.
The waste mode check follows the production gate at 191AF1.
MBF omits the separate follow-up at 1AD280. Its effects on statistics
remain unknown. Test the actual bin change, simulation timing and save
persistence in game.

## Further diagnostic tests

Confirm the current plant ID before tracing an ordinary waste event. Compare the incoming composition,
factor, destination and all ten mass changes. Check whether a caller uses
this routine or another source of waste. Repeat with residence 14 and stands
30 and 31. Check a full bin and disabled waste management separately.
The direct deposit path has no visible capacity clamp. For the removal
prototype, verify the exact amount accepted in game. A failed or uncertain
deposit must not trigger a second deposit.
