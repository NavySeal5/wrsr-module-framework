# Save notifications

The optional public service `mbf.save` version 1 uses [save.h](../include/mbf/save.h).
It does not change `mbf.framework` version 2. Obtain the table during plugin
startup. Check the version, size and function pointer. Subscribe once. Keep
the callback loaded until the game stops. The service accepts 32 callbacks.
A null address returns `MBF_INVALID`. A duplicate returns `MBF_DUPLICATE`.
A full table returns `MBF_NO_SPACE`.

The framework calls subscribers in registration order on the save thread.
The chained native save call must return and the framework must replace
`ModularFramework.inventory` first. Only plain slot names under
`media_soviet/save` are eligible. The serial number increases for this
process. Do not use it to identify a save after a restart.

The slot name is borrowed ASCII text. Copy it before return if necessary.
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
