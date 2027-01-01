# ZIP saves for Module Framework

The private build now stages both files before the game collects them.
It reads the pair from the selected ZIP. The temporary folder can contain
files from a different archive. See [ZIP saves](save-compatibility.md#zip-saves)
for the current checks and recovery steps.

## Where the data goes

We checked game 1.2.0.9, Steam build 26953348, on 31 December 2026.
The installed SOVIET64.exe matched the private index `3eb4649c01c6`.
The addresses below are hexadecimal RVAs. These are static checks.
No game test ran.

| Step | Evidence | Effect on the framework |
| --- | --- | --- |
| Select the destination | Autosave calls `450F50` at `3339C9`. The save routine can set `world+14DEE` at `450FD4`. It keeps the original path and sets `world+A20` to `terrain_reload` at `451008`. | Keep the original slot for this call. The flag at entry can be wrong for an autosave. |
| Collect the files | After the last native file, the ZIP branch restores the slot at `4531B5`. At `453279` it calls `278530` to search `media_soviet/terrain_reload/*`. The loop at `4532A0` builds the file list. | Check that the game wrote each required file. The error at `453102` also goes to the ZIP branch. |
| Write the archive | The game calls `DeleteFileW` on `media_soviet/%S.zip` at `4534A7`, calls the archive writer at `45351A`, then calls the cleanup routine `2A6810` at `4535A7`. | The [save hook](../src/native_inventory.cpp) gets control back too late to add files to this list. The flag gives no proof of success. The previous ZIP can already be gone. |
| Check missing items | The menu calls `45FD50` at `84C334`. It calls the extractor `2A81D0` at `45FDB2` and checks `terrain_reload/header.bin`. | An extraction can occur without a world load. It must not activate modules. |
| Load the world | Initialization at `2A83E0` reads the ZIP selection at `9DDC77` and passes the name at `9DECA0` to the extractor at `2A8CA6`. It selects `terrain_reload` at `2A8E01`. The internal reload clears the flag at `333FB6`. | The load flag and the save flag are different. Keep the archive name only for this initialization. Keep the [one-use internal reload](../src/save_slot.hpp) separate. |
| Import | Initialization calls `455300` at `2B000B`. Import calls the same cleanup routine at `45E11B`. | Check the extracted native files before the chained import. Keep owned data in `PendingLoad`. Wait for the normal building checks before activation. |

## What the tests showed

A read-only check of five local ZIP archives found 55 to 57 entries per
archive. All five had the 11 required files and all six network files at the
archive root. All 17 files had nonzero lengths and NTFS write times with
fractional seconds. None of the five archives had either framework file.
The check read archive metadata only. The tests below used synthetic data.

The test host called [the inventory writer and reader](../src/inventory_file.cpp)
with the [fixed inventory](../tests/save_compatibility.cpp) and 17 synthetic
native files. ZIP A held the two companions. ZIP B held the same native files
without the companions. The host used the existing Release libraries.
The local script `./build/zip-investigation/check.ps1` repeats the 7-Zip
checks in a new temporary folder. It deliberately tests the folder reader
on extracted files. The earlier plugin blocked ZIP loads.

| Test | Result |
| --- | --- |
| Use 7-Zip 25.01 to extract A into the empty original folder. | The write times survived. The reader accepted A. |
| Extract B over A without clearing the folder. | **The reader accepted the old modules from A.** The files on disk passed all folder checks. |
| Extract B into an empty folder. | The reader found no inventory. |
| Remove or change `conveyor.bin` from A, or change `header.bin`. | The reader rejected each mismatch. |
| Use .NET ZipFile to make and extract a ZIP in the original folder. | Rounded write times caused rejection. Restoring the original times let the old pair pass again. |
| Extract the .NET ZIP into a different folder and change write times. | The reader accepted matching bytes. It rejected a change to `heating.bin`. |

The [snapshot code](../src/snapshot_files.cpp) records the directory ID.
The reader checks exact write times only for that directory. Keep this
rule for folder saves.
The game installation has `7z.dll` 19.00. The tests do not establish which
files the game leaves behind or which times it restores.

## Implementation checks

The [native binding](../src/native_zip.cpp) checks the selection and the
call that collects the files. The [mock game](../tests/native_grid.cpp)
calls the same save and load hooks as the plugin. The [archive tests](../tests/zip_inventory.cpp)
use synthetic game files. They cover stale files, partial saves, damaged
archives, mixed IDs and changes to network files.

A separate test used 7-Zip 25.01 and the Release libraries. The ZIP reader
accepted A with its original save ID after a change to an extracted file
time. It also accepted A without extracted framework files. It rejected B
over A with the old pair still on disk. A change to the extracted
`conveyor.bin` also caused rejection.

The game packs the two files in a single pass. Versions 1 and 2 of the
[save service](save-events.md) give subscribers a folder name after the
save. They still apply to folders only.

## Custom Fields 0.9.11

Custom Fields redirects the import call at `2B000B` to its own callback.
The callback clears field state, calls the game import at `455300` and
then restores the field outlines from a folder. The original framework
check for a direct call disabled ZIP support when Custom Fields started first.

Module Framework now checks the [call chain](../src/native_calls.hpp) and
leaves this call intact. It still hooks the entry at `455300`. The extractor
at `2A8CA6` must still call `2A81D0` directly. The offline binding check
requires both original targets in the game executable.

If Custom Fields starts first, check the loader log for `ZIP import chain 2B000B`
with `CustomFields.dll`. In either order, check for `ZIP packer chain 453279`.
Verify a ZIP inventory after a restart. Use a separate folder save to check
the field outlines. Custom Fields stores them in `custom-fields.dat`.

## Pending in-game checks

In a disposable republic, check Save As, overwrite while paused, rotating
autosaves, a folder and ZIP with the same name, a renamed ZIP, a fresh
process and a change of republic. Include a failed write, a damaged ZIP,
a ZIP without modules after one with modules, and loads with the framework
disabled. Check equipment, wear, orders, connections and subscriber state.
