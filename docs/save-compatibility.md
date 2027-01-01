# Development inventory and recovery

**Use a new test republic or a save that has never used the framework.**
The development DLL accepts one inventory format. Earlier development
saves have no migration path. Keep each previous test save with its
matching build. Do not remove the companion files to force first use.

## Recover a save

Back up the complete ZIP or save folder. The framework does not
make backup copies. Older recovery folders stay on disk. The framework
does not read, change or remove them.

To restore a backup, close the game. Copy the complete folder or ZIP
to `media_soviet/save` under a new name. Keep the ZIP intact. Install the matching module packages and
DLLs. Load the copy and check modules, condition, orders and connections.

## Overwrite a damaged folder

From a republic with a working inventory, select **Save As**, turn off ZIP
compression and select the old slot. Do not delete the inventory, snapshot,
temporary files or save marker. Overwriting replaces the old contents.
It cannot recover equipment from the old republic.

| Previous inventory | Message after a successful overwrite |
| --- | --- |
| Unsupported format or version | **Incompatible save replaced** except for numbered autosaves |
| Invalid data, a missing companion or mismatched files | **Damaged save replaced** |
| An unfinished write left a save marker or temporary file | **Interrupted save replaced** |

An interruption takes priority over an old format. The framework identifies
autosaves by the name `autosave` followed only by digits. For example,
`autosave5` qualifies and `autosave5_manual` does not. Failed saves still
give a warning. Loading an incompatible save still gives an error.

For an invalid destination the framework holds the contents of its own
files in memory during the save. After a complete native write, it checks
that the active republic and these files still match. Only then can it
replace an old interruption marker and remove stale temporary files.
A marker stays in place until the inventory and snapshot are complete.

If the live inventory is blocked or the native write is incomplete, the
framework stops the inventory write. The game can still write its native
files. Keep the last good save. Use a new folder for the next save after
you correct the problem.

## What the warnings mean

The framework shows notices near the top of the game screen. You can keep
the Modules panel closed. Check `tesmioloader.log` for technical details.

- **Red.** Keep the original save. Select **Dismiss** if available to hide
  the notice. This leaves modules inactive. A successful save clears a
  previous save failure. It does not repair the earlier save.
- **Amber.** Read the instructions, then select **Acknowledge**. This
  closes one warning. It does not change module data or start repairs.
  The next warning appears if there is another one.
- **Blue.** A status message appears for 10 seconds after a successful
  retry, a successful save after a failure, first use or module recovery.

A change of republic clears the notices. If the framework can receive input
but cannot show the overlay, it uses a Windows message box. If the input
binding also fails, check the loader log and the Modules panel.

### Actions

- **Waiting for building IDs.** Automatic checks stop after 30 seconds.
  Open **Modules** and select **Retry load** to start a new check. A change
  of republic cancels the retry.
- **Read-only recovery.** The framework can show modules for verified
  buildings. It stops edits, work orders and inventory writes. A missing
  building with saved equipment, an invalid work section or a failed
  connection check can cause this condition. The log gives the reason.
  Restore the original definitions or a complete save. Do not overwrite
  the source. A missing identity without equipment or connections does
  not stop the other buildings if verified matches remain.
- **Inventory unavailable.** A damaged file, an invalid identity table or
  a mismatched native save can prevent all recovery. Use a complete copy.
- **Inactive modules.** The log separates missing definitions, incompatible
  modules and modules outside the current capacity. These records stay in
  the inventory. Restore the package or capacity to use them again.

## ZIP saves

**Use a disposable republic until the in-game checks pass.** Manual ZIP
saves and ZIP autosaves include `ModularFramework.inventory` and
`ModularFramework.snapshot` at the archive root. The game deletes the old
ZIP before it writes the replacement. Keep a separate backup.

- **Cannot verify ZIP module data.** Keep the last good save. Use **Save As**
  with compression off. Restart the game and check the new folder.
- **ZIP module data missing or invalid.** Modules stay inactive. Load a
  complete backup. A ZIP without the two files cannot restore equipment.
  First use and reset apply only to folders.
- **Other mods may need a folder save.** The framework saved its data.
  Versions 1 and 2 of the [save service](save-events.md) notify subscribers
  only for folder saves. Turn off ZIP for manual saves and autosaves if a
  mod needs those notifications.

**Custom Fields 0.9.11** can share the import call with Module Framework.
Use folder saves to keep the separate field outlines in `custom-fields.dat`.
Custom Fields writes that file after the game finishes the save.

The [save hook](../src/native_inventory.cpp) checks the fresh game files
in `terrain_reload` before the game collects them. It writes the two files
there for the native ZIP writer. After the game returns, the framework
checks the new save ID and the contents of the completed ZIP.

On load, the [ZIP reader](../src/zip_inventory.cpp) reads the pair directly
from the selected archive. It verifies the native file hashes in the ZIP
and in the extracted files before the game removes them. The ZIP evidence
uses `mbf.zip.native.v1` in place of the folder ID. Extraction can change
write times. The reader ignores these times and any old module files in
the temporary folder. The normal building checks still apply.

The reader accepts flat archives with stored or deflated files. It rejects
duplicate names, unfinished saves and encrypted files. Limits are 4096
entries, less than 4 GiB per file, 8 GiB total uncompressed and 256 MiB
per framework record. See [the ZIP investigation](investigation-zip-saves.md).

## Before the first folder save

Keep a complete backup of the original folder. Load the original with its
usual mods. Use **Save As** and a new folder. Restart the game and check the
new save before you replace a previous save. Keep the two framework files,
all native files and all consumer files together.

- A new game on blank terrain or a map starts with default modules.
- A player save with neither framework file can be an old unmodified
  republic or a damaged save. If you have used modules, restore a backup.
  Select **Initialize inventory** in the notice or **First use in this
  republic** in the Modules panel. Select **Confirm** to use defaults.
- If only one of the two new files is present, the framework blocks the
  inventory. If a framework `.tmp` file or `ModularFramework.saving` remains
  after the game stops, the framework also blocks the inventory.
  To discard rejected data, select **Reset module data**, then **Confirm**.
  This option also applies to damaged, incompatible and mismatched files
  if the framework can verify the folder. After **Dismiss**, select
  **Review module data** in the Modules panel to open the notice again.
- Both actions apply defaults to all buildings. Previous module choices,
  wear and orders are lost. Confirmation changes only the active inventory.
  The next folder save, including an autosave, can replace the old data.
  Select **Cancel** to keep modules inactive. Restore a complete backup
  if you need the previous inventory.
- If the checks fail, the game can still save native data. Do not overwrite
  the last good save. Check the loader log. If a changed building definition
  caused the problem, restore the compatible definition and load again.

## File versions

| Input | Check and action |
| --- | --- |
| Current inventory and snapshot | Require the same save ID, all required sections and matching native files. |
| Any earlier development format | Stop the load of module data and report an unsupported format. |
| A partial pair, a mixed pair, a damaged record or an unsupported version | Stop module and connection changes. Keep the original data. |
| ZIP load through `terrain_reload` | Read both records from the selected ZIP. Require matching extracted game files. |
| Internal reload through `terrain_reload` | Use a matching in-memory image once. Do not write folder companions or issue a save notification. |

The file names are `ModularFramework.inventory` and `ModularFramework.snapshot`.
Both records use version 1 during development. The first release will
establish the compatibility baseline. Until then, a change to the format
can invalidate a development save. Each successful folder or ZIP save gets a new
128-bit ID, even during a pause.

## How the framework checks a save

Both files use the `MBF1` envelope and a checksum. The marker contains
the inventory checksum. A separate `mbf.native` record also has the same ID and its own checksum.

The container, each section and each installed module state have separate
versions. All current versions are 1. Change the container version only when
the structure of the container changes. For a change to one section, update
its entry in [the section table](../src/save_codec.cpp) and its reader and writer.
A change to the format of a module's custom state can use its own
`stateVersion`. The current reader accepts only version 1 for known sections
and module states. There are no migrations for development saves.

The `MWF1` frame contains a section count, then up to 1024 sections.
Each section has a name, a positive version, a required flag (1 or 0),
a byte count and the data. A section with no data still has a version.
The six required sections store building identities, ports, equipment,
connection orders, maintenance and module orders.

- Reject duplicate names, invalid flags and missing or unknown required sections.
- Reject a known section if its version, required flag or data format is incorrect.
- Keep the name, version and bytes of each unknown optional section when
  you save the republic again. Section order can change. Use optional
  sections only for data that can safely remain unchanged during play.
- Give a new optional section a safe default for saves that omit it.

The optional `mbf.inactive` section uses version 1. It records one character
per module in equipment file order. A value of `1` identifies an inactive
module. A value of `0` identifies an active module. On load, the framework
uses the building identity and module serial to count modules that became
active again. Missing history gives no count. Invalid history gives a
warning. History cannot activate a module or change the slot checks.

The framework checks the native files as follows.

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

For a folder overwrite the framework writes `ModularFramework.saving`
with a new ID before the native write. An interrupted destination keeps
its existing marker or temporary files during the native write.
The game creates new folders itself.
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
original. In another folder, matching bytes alone are sufficient. Each consumer must compare its saved
ID or its independent inventory digest.

## What survives an update

- **Buildings.** The `MBFA1` section holds a counter and a serial for each
  complete building in the scan. Addresses stay in memory. An exact native
  key has priority. If the index changed, require one match for the asset,
  type and five placement values. A missing or ambiguous match cannot receive the saved serial.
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
  inactive. Absolute slot numbers are invalid in the file.
- **Work.** Module orders use `MBFO1` with the category, offset and width.
  A paid order can finish
  and wait for its target to return. An invalid unpaid module order follows
  the existing cancellation rules. Check the loader log.
- **Connections.** The `MBFP1` section identifies each extra port and each
  pending connection by the building serial and spot ID. Check port type,
  index, position, direction, contacts, wire status and the order sequence.
  If a wire or an order cannot be verified, the framework does not move it
  or recreate it. Check [native connections](transformer-ports.md#save-compatibility) before you
  change definitions.

## Owner checks in disposable republics

Use test copies only. Keep the original control save unchanged. Use folder
saves except for the ZIP checks.

You can read both IDs with the [save service](save-events.md). For a file
check after the game stops, open a copy of `ModularFramework.inventory`
version 1 in a read-only hex viewer.

- Find the owner field `mbf.grid`. Skip its four length bytes immediately
  before the name. The preceding 32 ASCII characters are the save ID.
- Find `MBFA1`. Locate the row with the asset name and placement of the
  test building. The hexadecimal number after the last `#` is its serial.
  The third field is a list index. That field can change.

1. With the development DLL, save a plant with installed modules, an open slot, paid work,
   a connected port and a second connection order. Record the layout, progress,
   bills and wires. Close the game.
2. Check the loader log for
   `ModularFramework building lifetime hooks create=1 destroy=1` and
   `ModularFramework inventory hooks ready`. Load the original folder.
   Use **Save As**, exit and reload the new folder. Check all recorded
   values. Repeat with a running autosave, two
   paused overwrites and a renamed copy. Check that the ID changes on each
   write and that the ID after a restart matches the last write.
   Check that the normal save leaves no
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
7. Test a new ZIP, a paused overwrite and a rotating ZIP autosave.
   Check the two archived files and a new ID each time. Restart and check
   the equipment, wear, orders and connections. Repeat with a renamed ZIP
   and a folder with the same name. Load a ZIP with no inventory after a
   good ZIP. Check that the modules stay inactive. Test an internal reload.
   With a version 2 subscriber, save to a folder such as `café` and check
   both plugins. A ZIP save must show the subscriber warning and give no
   callback. Return to folder saves and check the next notification.

8. Give a module category some wear. Start a service order. Save to a
   new folder. Record the bill and wear. Complete the order. Overwrite
   the folder. Reload and check that the service is complete. Check the
   bill, modules, serials, wear and wires.
9. On a disposable copy, change the definition of an occupied connection.
   Load the save. Check that the warning stays visible, the verified
   modules appear and the controls cannot change an order. Restore the
   original definition and reload the unchanged folder.
10. Measure the overwrite time and free disk space on a large republic.
    Compare a new save, a folder overwrite and a folder autosave.

11. With Modules closed, load a disposable copy with a missing snapshot.
    Check for a red notice. Load a good copy and check that the notice clears.
12. Save with a module package absent. Check the inactive count. Select
    **Acknowledge**. Restore the package and load the new folder. Check the
    blue notice and the original slot. Use a disposable save for this test.
13. Check the warning button at two window sizes. Make sure a click does
    not place a building or operate a control behind the button.

14. Load a healthy disposable republic. Use **Save As** to overwrite a test
    folder with an interrupted inventory. Check for **Interrupted save replaced**.
    Check that no recovery folder appeared and that no temporary files
    remain in the slot. Restart and load the replacement.
    Check the modules, condition, orders and connections.
15. Let the game overwrite a numbered autosave from an incompatible build.
    Check for a log entry without a replacement message. Repeat
    with a damaged and an interrupted autosave. Check the message in each case.

## Offline reference

The [inventory tests](../tests/save_compatibility.cpp) include one fixed
development image with synthetic file identifiers. The tests verify the
current format and reject retired formats. Run the offline and SDK checks
in the [build instructions](../BUILDING.md).
