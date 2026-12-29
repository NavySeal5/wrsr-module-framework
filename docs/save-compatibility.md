# Save compatibility in 0.5.2

The file formats are the same as in 0.5.1. [Save notifications](save-events.md)
can now include accented folder names.

## ZIP saves

ZIP archives omit the two framework files. After a manual ZIP save or a ZIP
autosave, a warning appears for 15 seconds. Select **Save As**. Turn off ZIP
compression and use a new folder. Use folder autosaves too. Keep the last good
save until you load the new folder and check your modules.

On game 1.2.0.9, the save function tests the ZIP flag at `world+14DEE` at
`450FDA` and `453198`. The framework checks both instructions and reads the
flag after the game returns. The game sets it inside the call for autosaves.
An internal reload through `terrain_reload` does not trigger this warning.
If the display is unavailable, check the loader log.

## Before the first save

Keep a complete backup of the original folder. Load the original with its
usual mods. Use **Save As** and a new folder. Restart the game and check the
new save before you replace a previous save. Keep the two framework files,
all native files and all consumer files together.

- A new game on blank terrain or a map starts with default modules.
- A player save with neither framework file can be an old unmodified
  republic or a damaged save. If you have used modules, restore a backup.
  For a republic that has never used the framework, open **Modules** on a
  supported building. Select **First use in this republic**, then **Confirm**.
  This enables defaults for the entire republic. It writes no files until
  you save. This step requires the building panel and a compatible UI plugin.
- If only one of the two new files is present, the framework blocks the
  inventory. If a framework `.tmp` file or `ModularFramework.saving` remains
  after the game stops, the framework also blocks the inventory.
  Do not remove a file to force a new inventory. Use a complete backup.
- If the checks fail, the game can still save native data. Do not overwrite
  the last good save. Check the loader log. If a changed building definition
  caused the problem, restore the compatible definition and load again.

## File versions

| Input | Check and action |
| --- | --- |
| `mbf.grid` version 1 without a marker | Require the original folder name, native hashes, write times and exact building keys. Read the original equipment and orders. Upgrade only on a successful new save. |
| `mbf.grid` version 2 with `mbf.snapshot` version 1 | Check both records, their common ID and the inventory checksum. Match the four native file hashes. A full folder copy can have a different name and dates. |
| `mbf.grid` version 2 with `mbf.snapshot` version 2 | Check both records and the extended native file record. For the original folder, also compare the file write times. |
| A partial pair, a mixed pair, a damaged record or an unsupported version | Stop module and connection changes. Keep the original data. |
| `terrain_reload` | Use a matching in-memory image once. Do not write folder companions or issue a save notification. A ZIP archive alone cannot supply this image. |

The file names are `ModularFramework.inventory` and `ModularFramework.snapshot`.
Keep a separate backup for each older version. Version 0.5.0 cannot read a
version 2 marker. Version 0.4.1 cannot read a version 2 inventory. Loading
an older version does not change the files. A successful new folder save
writes the current versions and gets a new 128-bit ID, even during a pause.

## How the framework checks a save

Both files use the `MBF1` envelope and a checksum. The inventory uses the
`MWF2` frame. The marker contains the inventory checksum. In marker version 2,
a separate `mbf.native` record also has the same ID and its own checksum.

- The original four hashes cover `header.bin`, `buildings.bin`,
  `buildings_game.bin` and `vehicles.bin`.
- The new record requires seven more files. They are `heating.bin`, `stats.ini`,
  `toolvr.bin`, `replace_history.bin`, `usedveh.bin`, `toolco.bin` and `windows.bin`.
- It also records the presence and content of `electro_high.bin`,
  `electro_low.bin`, `pipe.bin`, `waterpipes.bin`, `factoryconnection.bin`
  and `conveyor.bin`. A missing network file must stay absent for that save.

The framework checks the SHA-256 hashes on load. In the original folder,
it also checks the last write time of each file. A rename on the same volume
usually keeps the folder ID. A copy to a different folder can change the
write times. All recorded files must still match. When you restore a backup,
copy the complete save into a new folder. Do not mix files from two saves.

Before the game overwrites an existing folder, the framework writes
`ModularFramework.saving` with a new ID. The game creates new folders itself.
The framework requires one matching destination and a new write time for
each file in the save. It stages both framework files, flushes them and
checks the bytes. It replaces the marker first and the inventory last.
It removes the temporary ID before it sends a [save notification](save-events.md).
If the game did not change any monitored file, the framework removes its
temporary ID and sends no notification. A failed or partial write can leave
the temporary ID in place. Use a known good backup.

**Limit.** The game has no verified independent save number for this check.
If you restore the older pair, all matching native bytes and their original
write times together, the framework cannot distinguish that save from the
original. In another folder, matching bytes alone are sufficient. An older
marker has only its original checks. Each consumer must compare its saved
ID or its independent inventory digest. There is no separate save history.

## What survives an update

- **Buildings.** The `MBFA1` section holds a counter and a serial for each
  complete building in the scan. Addresses stay in memory. An exact native
  key has priority. If the index changed, require one match for the asset,
  type and five placement values. A missing or ambiguous match stops the load.
  A constructor or destructor call retires the previous serial at that
  address immediately. A second check looks for missing and incomplete
  buildings at intervals of at least one second. A surviving building keeps
  its serial when the game moves it in the list. The next save uses the
  new index for the building, equipment and both types of work order.
  The counter includes retired serials. The game has no verified permanent
  building ID for a path that skips both calls and all intervening checks.
- **Modules.** The `INV1` records keep each module serial, category, width,
  name, condition and state. A new slot uses `slot1:` and the zero-based
  position in its category. A change to a preceding category cannot move
  the module into another category. If its slot no longer fits, it stays
  inactive. The old absolute position needs the original layout for a
  guaranteed conversion. Load and save before changing the layout.
- **Work.** The reader accepts `MBFI1` through `MBFI4`. New module orders
  use `MBFI4` with the category, offset and width. A paid order can finish
  and wait for its target to return. An invalid unpaid module order follows
  the existing cancellation rules. Check the loader log.
- **Connections.** The `MBFP1` section identifies each extra port and each
  pending connection by the building serial and spot ID. Check port type,
  index, position, direction, contacts, wire status and the order sequence.
  If a wire or an order cannot be verified, the framework does not move it
  or recreate it. A version 1 file has no previous spot geometry. Check
  [native connections](transformer-ports.md#save-compatibility) before you
  change definitions.

## Owner checks in disposable republics

Use test copies only. Keep the original control save unchanged. Use folder
saves. ZIP archives do not include the framework files.

You can read both IDs with the [save service](save-events.md). For a file
check after the game stops, open a copy of `ModularFramework.inventory`
version 2 in a read-only hex viewer.

- Find the owner field `mbf.grid`. Skip its four length bytes immediately
  before the name. The preceding 32 ASCII characters are the save ID.
- Find `MBFA1`. Locate the row with the asset name and placement of the
  test building. The hexadecimal number after the last `#` is its serial.
  The third field is a list index. That field can change.

1. With 0.4.1, save a plant with installed modules, an open slot, paid work,
   a connected port and a second connection order. Record the layout, progress,
   bills and wires. Close the game.
2. With 0.5.2, check the loader log for
   `ModularFramework building lifetime hooks create=1 destroy=1` and
   `ModularFramework inventory hooks ready`. Load the original folder.
   Use **Save As**, exit and reload the new folder. Check all recorded
   values. Repeat with a running autosave, two
   paused overwrites and a renamed copy. Check that the ID changes on each
   write and that the ID after a restart matches the last write.
   Repeat with a 0.5.0 save. Check that the normal save leaves no
   `ModularFramework.saving` or framework `.tmp` file.
3. On separate copies, remove each companion in turn, mix generations and
   leave a temporary file. Test a leftover `ModularFramework.saving` file
   separately. For the rollback check, first save twice in the same test
   folder while paused. Keep a copy of the first pair before the second
   save. Restore just that pair to the same folder. Keep the second native
   files. Check that edits and inventory writes stop when a native write
   time or a recorded file differs.
   Remove both files only on a disposable copy. Check that first use needs
   confirmation, that Cancel leaves it blocked, and that a change of republic
   cancels a pending confirmation.
4. Demolish the plant and rebuild at the same place. Test a rapid rebuild and
   a rebuild with a pause after demolition. Check for a different instance ID,
   default modules and no old work. Repeat with a mirrored building.
   Then demolish an earlier building in the list. Save immediately. Reload
   and check that a surviving plant keeps its ID, equipment, work and wires.
5. Reorder groups, shrink a group and restore it. Check installed modules,
   inactive records, wide replacements and paid work. Reorder connection
   declarations. Change an occupied spot or a reserved spot on a test copy.
   Check that a mismatch stops changes and that the native wire stays intact.
6. Repeat with a consumer and with the framework disabled on a test copy.
   Check the consumer's matching file and the log. Test the internal reload
   separately. Report any mismatch before release.
7. With a version 2 subscriber, save to a folder such as `café`. Restart
   and check both plugins. Test one manual ZIP save and one ZIP autosave.
   Check for the warning and no notification to the subscriber. Verify
   that a folder save, a folder autosave and an internal reload cause no
   ZIP warning. Change republics while the warning is visible.

## Offline reference

[The fixed compatibility vectors](../tests/save_compatibility.cpp) include
a version 1 inventory and its expected version 2 image. They use synthetic
file identifiers. Keep those bytes unchanged when adding a new writer. Add
a separate fixture for a new version. Run both verification commands in
[the build instructions](../BUILDING.md).
