# Save notifications

The optional public service `mbf.save` uses [save.h](../include/mbf/save.h).
It does not change `mbf.framework` version 2. Obtain the table during plugin
startup. Check the version, size and function pointer. Subscribe once. Keep
the callback loaded until the game stops. Both versions share 32 callback slots.
A null address returns `MBF_INVALID`. A duplicate returns `MBF_DUPLICATE`.
A full table returns `MBF_NO_SPACE`.

Both versions send notifications for folder saves only. A ZIP save can
update the verified save ID without a callback. The game has already
closed the archive when the save call returns. Use folder saves if your
mod needs a separate file. Internal reloads also give no callback.

The framework calls subscribers in registration order on the save thread.
The chained native save call must return and the framework must replace
`ModularFramework.inventory` and `ModularFramework.snapshot` first. For an
overwrite, the framework must also remove its `ModularFramework.saving` file.
A partial native save or a different destination gives no callback.
Only plain slot names under
`media_soviet/save` are eligible. The serial number increases for this
process. Do not use it to identify a save after a restart.

Request `MBF_SAVE_VERSION` (2) for UTF-8 folder names. Decode the name as UTF-8
before you use a Windows file function. For example, use `MultiByteToWideChar`
with `CP_UTF8` and `MB_ERR_INVALID_CHARS`. Check the result and reject invalid
paths. The name is valid only during the callback.

An older framework can supply `MBF_SAVE_ASCII_VERSION` (1) only. Both tables
have the same layout. Version 1 receives events for ASCII names only. The
framework logs a missed notification if a version 1 subscriber cannot receive
the name. Choose one version. A callback registered with both versions receives
`MBF_DUPLICATE` on its second registration.

Do not start a game action, register another callback or throw an exception.
A consumer must check the native files, its own state and the framework
inventory. A notification does not guarantee that the consumer can save.
Use a separate temporary file and an atomic replacement. Never replace
the inventory or the native save files.

Check the loader log for `ModularFramework inventory hooks ready`.
Service registration alone does not establish a native binding.
Use a disposable republic to check Save As, overwrite, a running folder
autosave and a full restart with Heating Rework. Verify that the consumer
reports the same slot and that a failed inventory write gives no callback.
Keep the earlier save until both plugins confirm the new save.

## Save and building IDs

The optional `MbfSaveIdentityApi` starts with `MbfSaveApi` in both versions.
Check that `base.structSize >= sizeof(MbfSaveIdentityApi)` before you read the
extension. Check `identityVersion == MBF_SAVE_IDENTITY_VERSION` and the function
pointers. Use the original subscription interface with older providers.

Set `MbfSaveSnapshot.structSize` to the size of your structure and call
`snapshot`. The output belongs to the caller. In the save callback, store the
32-character ID with the consumer data. After load, wait for the framework to finish
its checks. Require the same ID before you apply the consumer data.

| Status | Meaning |
| --- | --- |
| `MBF_SAVE_UNAVAILABLE` | There is no active verified world. |
| `MBF_SAVE_WAITING` | Building checks are in progress. Try again later. |
| `MBF_SAVE_UNMARKED` | No framework file exists in a player folder. Wait for the player. |
| `MBF_SAVE_REJECTED` | The inventory failed a check or the building scan timed out. Stop work even if verified modules appear in read-only recovery. |
| `MBF_SAVE_NEW` | A new world, confirmed first use or internal reload has no committed folder ID. |
| `MBF_SAVE_VERIFIED` | A folder or ZIP save or load passed the checks. The output contains its ID. |

Only the verified status includes an ID. The last successful ID does not signal a new
save. Write consumer data only in the callback. Failed writes give no callback.
An ID lets the consumer detect a mismatch. Each plugin commits its own file.

Call `buildingId(index, &id)` on the simulation thread outside save callbacks.
Use the current index of a complete building. Check for `MBF_OK` before using the
64-bit ID. A missing building gives `MBF_NOT_FOUND`. An unavailable world gives
`MBF_STALE`. A demolition can shift the list before the game assigns new
indices. If the object and its list position disagree, the query returns
`MBF_NOT_FOUND`. Refresh the index and try again after the game assigns it.
A surviving building keeps its ID. A new building gets a new ID even when
the game reuses the address. Discard cached indices on world change.
Compare IDs only within the
same republic and match the [save ID](save-compatibility.md) before restoring data.
