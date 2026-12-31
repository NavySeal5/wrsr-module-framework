# Native waste addition

The game has separate paths for direct deposits and queued production waste.
Both can select a nearby stand. For the first module removal test, use a
plant with an empty list of nearby stands. Module removal works without waste tracing.

## Building emissions

These bindings apply to game version 1.2.0.9. The framework checks the executable SHA-256 and the instructions at the selected sites. It installs the hooks when a scanned package requests the property. Check the log for each route. The coal mine air test passed. The other routes still need game tests.

The framework reads the active effects of the source building. The game must first issue a request. A module cannot create a new source. A missing inventory, unknown source, invalid factor or consumer-owned production route keeps the original value. These checks also apply to buildings other than factories.

### Physical waste

- **Queued production.** Calls at 191B08, 1923E7 and 19323E use 1A9820. The game applies the input factor to the definition's mixture at 1A99F2. A zero factor skips generation at 1A992A. The later queue and bin operations retain the original game logic.
- **Direct generation.** The calls at 19672C, 196937, 1971E1 and 197BC0 use the school path. The calls at 8648C9 and 864A14 copy a worker or visitor mixture from the definition. The hook at 1B1DEB adjusts the positive factor once. A change to a call or its destination disables this set of direct hooks.
- **Home generation.** The citizen routine clears its temporary list at 87BE59. It adds fresh material at 87CE98, 87CF19 and 87CF38. It copies that list at 87CF5D. The call at 87CF78 supplies the home and a factor of −1. This tells the game to use the mixture as prepared. Only this caller can replace −1 with a module ratio. A ratio of 1 keeps the original sentinel.
- **Zero output.** A nonpositive factor at 1B1E18 skips multiplication and leaves the full mixture in place. For a module that reduces direct generation to zero, the hook goes to 1B28BA instead. The game releases its temporary list without a deposit. The hook does not free any memory.

The direct hook adjusts the waste factor only for the seven verified return addresses. The optional waste probe keeps the original caller for this check. A different hook that replaces a caller can prevent recognition. The game retains its diagnostic override of the direct multiplier. Neither generation hook modifies a stored mixture, an existing queue, waste collection or module removal.

### Air pollution

The framework changes the amount in XMM2 before 4FBDF0. It preserves position, spread in XMM3 and the channel flag. A nonzero channel flag bypasses the adjustment.

| Source | How the framework identifies the building |
| --- | --- |
| Standard building activity | 4FBFD0 reads accumulated activity at +11AC. The framework saves the source for that call on the same thread. Only the call at 4FC077 can use this source. |
| Construction at 15DD4E | R14 supplies the building. The position comes from +320 at 15DCE2. |
| Stored waste at 181824 | RDI holds the placement matrix from 18177E. Subtract 320 hexadecimal to recover the building. |
| Sewage overflow at 1C9F9C and deposits at 1E9BC5 and 1E9D07 | RBX supplies the building. The position comes from +320 at 1C9F6F, 1E9B9A and 1E9CE0. |

The assembly reads these registers at entry, before a compiler can reuse them. The framework checks the five direct calls and the position instructions separately from the standard source. A failed check disables the affected route. An unknown caller keeps the original amount. Position-only calls near 1B2F11 and 1BB3B8, vehicles and other map channels have no verified source binding here. The pollution effect does not change sewage quantities or the amount of waste already present.

### Offline checks on 31 December 2026

The read-only image check used the executable with SHA-256 prefix `3eb4649c01c6`. The mock host accepted the direct waste hook. All seven direct waste calls, the direct multiplier loop and the native cleanup instructions matched. The five air calls and source register checks also matched. Separate checks confirmed the two shared air entries and the queued production entry. No checked range overlapped another range. No indexed external direct branch went into a range interior. These checks do not exercise live hook chains or actual deposits.

### Coal mine air test, 31 December 2026

**Case T22, coal mine only.** The owner ran a disposable republic. The read-only Republic MCP attached to SOVIET64.exe, PID 25424. The executable hash matched the [reviewed build](investigation-special-storage.md). The installation root was `D:/SteamLibrary/steamapps/common/SovietRepublic`. The loader path was `tesmioloader/tesmioloader.dll` (DF8182971F8B). The plugin path was `tesmioloader/plugins/ModularFramework.dll` (C54C026A5426). The loader reported both pollution paths ready. Autosave5 recorded `fieldextra:extra` and `fieldcheck:ore` at coal mine 19. The owner removed only the filter for the second run.

The mine had a pollution coefficient of 12.200001. Both optional mode flags were zero. The game divides the coefficient by 65 for each standard deposit. The expected amount was 0.1876923 per event. The filter should reduce it to 0.1407692.

Read the mine activity at +11AC and the second channel in the nearby pollution cells about every 0.1 seconds. Compare the cell values immediately before and after each activity reset. The game selects a random destination. Use the increase in that cell, even when it already contains pollution. Exclude events if the cell reaches its limit, changes from other sources overlap or the source cannot be identified. No game memory was changed by the observer.

| Local time | Filter | Activity before → after | Cell | Increase |
|---|---|---|---|---:|
| 09:31:53.885 | On | 10.01393 → 0.04134 | 37, 67 | 0.14076924 |
| 09:32:14.831 | On | 9.97350 → 0.01395 | 38, 68 | 0.14076924 |
| 09:33:11.246 | Off | 9.99479 → 0.04482 | 36, 68 | 0.18769231 |
| 09:33:35.097 | Off | 9.99464 → 0.02595 | 38, 67 | 0.18769231 |

**Pass.** The measured ratio was 0.75000005. Removal restored the original deposit amount. This result covers the coal mine's standard air deposits only. It does not measure total pollution over time, physical waste, iron mine emissions or the other deposit paths.

### Verification in a disposable republic

1. Use two buildings with the same design. Install the module in one building. Compare new emissions at equal activity. Test a reduced amount, an increased amount and zero output.
2. Repeat with a home, a school and a production building. Record the original quantity in each bin and nearby stand. Check the change once per event. Repeat with waste management off and with a full bin.
3. Check that pollution spread and the other map channel stay unchanged. Compare the waste amount before and after a pollution-only change.
4. Remove the module and check the removal recipe separately. Save and reload. Check that no previous deposit repeats.

## Configure module removal

The framework reads the republic's waste management setting when you
confirm removal. When the setting is off, the module disappears without
waste. This works even if the building has no bin or the recipe is invalid.
A linked removal also succeeds for an unknown module, or if the framework
does not know the building type yet. The framework skips the deposit in this case.
When the setting is on, the confirmation window shows the total in tonnes.
The framework checks the setting again when a linked removal commits.

Package authors can set `removalWaste` on an equipment
definition in `equipment.jsonc`. Earlier readers reject this field.

```json
"removalWaste": {"waste_steel": 0.075, "waste_other": 0.025}
```

Give a positive mass in tonnes for each waste type. Use each name only once.
An empty object, an unknown type or an invalid mass prevents package loading.

The framework first checks for a module ID in the `[ModuleRemovalWaste]`
section of `plugins\ModularFramework.ini`. If the ID is absent, it uses the
equipment recipe. If both are absent, it uses `Default` from that section.
To override a recipe, add a line for the registered module ID.
Use ASCII without a byte order mark. Restart the game after changes.

```ini
[ModuleRemovalWaste]
Default=waste_other:0.100
heating:plant.efficiency=waste_steel:0.075,waste_other:0.025
```

This example adds 75 kg of steel scrap and 25 kg of other waste for an
efficiency module. The default here is 100 kg of other waste per module,
regardless of slot count. Missing or invalid defaults
use the same built-in quantity. The framework reads the default at startup
and resolves module overrides when profiles register. Each number is a positive mass in
tonnes. Use a decimal point. Separate components with commas. Omit spaces.
Use each name once. Keep the value below 511 bytes. The supported names are
`waste_gravel`, `waste_steel`, `waste_aluminium`, `waste_plastic`,
`waste_bio`, `fertiliser`, `waste_burnable`, `waste_toxic`, `waste_other`
and `waste_ash`. Omit the module line to use the default.

With waste management on, the framework sends the recipe to the game's
direct waste routine once. The game selects the destination. It can sort
the waste, use a connected stand, overfill a bin or leave waste unstored.
A full or missing bin does not prevent removal. The framework does not
choose a bin order, divide the load or repeat the request.

An invalid recipe, an unknown building or an unavailable game function
can still prevent removal. Check `tesmioloader.log` for `removal denied`,
`removal waste submitted` or `removal without waste`. The submitted mass
is the requested mass. The game does not report how much it stored.
For a linked inventory, the framework checks the request first. It sends
the waste only when the inventory changes. A replacement submits the
old module's waste at the exchange.
Initial equipment, installation in an empty slot and save restoration do not generate waste.

### Test in a disposable republic

1. Enable the example. Open a small heating plant with an efficiency module.
   Check the log for inventory load errors. Record the bin masses while paused.
2. Remove one module. If the panel waits for the simulation, let it process
   the request and pause again. Compare the steel and other waste changes
   with the example. Check that the module count decreased by one.
3. Save and reload. Check that the masses persist without a second deposit.
   Remove an unconfigured module and verify the default mass and type.
4. Fill the internal bin. Remove a module. Check that removal succeeds
   and that the log shows one submission. Repeat at a building without
   a waste bin or stand. Record the actual changes in waste and statistics.
5. Connect large and small container stands. Leave less than 0.100 t free
   in each bin. Repeat removal. Record the destination that the game selects.
   Check that the framework makes only one request even if some waste is lost.
6. Replace a module with a linked inventory. Repeat with a paid replacement
   order and a full bin. Check for one submission when the inventory changes.
   Save and reload. Check that the submission does not repeat.
7. Disable waste management. Check that removal and replacement succeed
   without a deposit.

## Run the diagnostic

1. Close the game. Install the [Debug DLL](../BUILDING.md#developer-diagnostics).
   Keep the existing INI when you update.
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
The game reads the filter range at +18 to +20 in 44D4B0. The first entry
with a value of at least 1 selects a resource. The diagnostic leaves
the filter unchanged.
The checks at 1B3787 and 1B37B1 exclude stands with a nonzero byte at
+11BF or less than full construction progress at +604. The diagnostic
identifies large bins by kind 6 and small bins by kind 5. The game selects
the destination during module removal.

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

## Direct deposit path at 1B1D80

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
4. The path calls 1AD280 after the loop to update separate resource totals.
   At 1B28BA the routine can release the input allocation via 001A90 and
   clear its three pointers. Never pass plugin memory or the live bin as
   the temporary input. Do not call the inner loop separately.

## Removal binding

The framework follows the game calls at 87CF5D and 87CF78 in version
1.2.0.9. The executable hash, entry instructions and cleanup instructions
must match the reviewed build. An entry can also use a recognized jump
to a loaded module. In this case the call follows that jump.

1. Check the building identity and the order of the ten resources in
   the world table. Set the mass of each component from the removal recipe.
2. Call 21D0E0 with an empty destination and the temporary source range.
   The game allocates its own storage at 21D108 and copies the entries at
   21D11B. Check the returned range before use. The framework retains the
   source. Only the game copy goes to the deposit function.
3. Call 1B1D80 with the world, the source building, the game copy and
   the factor −1 from 95294C. This factor keeps the prepared masses.
   The removal call is outside the seven callers for production effects.
   The game can release its copy at 1B28D3, even if it stores nothing.
4. Finish removal when the call returns. Do not retry or inspect the
   released copy. The call does not confirm the stored mass.

Direct generation can separate materials at 1B20C7 and clear a component
at 1B23EB. For the remaining mixture, 1B245B calls 1B36C0. At 1B3915 and
1B3923 the game compares the stored mass with capacity. It does not
include the incoming load. A bin with any space can pass. The fallback
at 1B2503 checks for positive capacity and a suitable filter. At 1B261F
or 1B282D the game adds the mixture to one bin without a capacity limit.

The direct call at 1B286A passes category 1 to 1AD280. That routine sums
the mixture at 1AD325. It calls 31C090 for the world table at +11520
and for a table at +158 on the object reached through the source building
at +108 and then +1B8. The call at 1939EB for production is conditional.
The game controls these updates during removal. Compare the bin change,
statistics and saved masses after normal waste generation and after
removal in a disposable republic.

## Further diagnostic tests

Confirm the current plant ID before tracing an ordinary waste event. Compare the incoming composition,
factor, destination and all ten mass changes. Check whether a caller uses
this routine or another source of waste. Repeat with residence 14 and stands
30 and 31. Check a full bin and disabled waste management separately.
Check the number of removal calls separately from the mass stored.
One removal must issue at most one deposit request.
