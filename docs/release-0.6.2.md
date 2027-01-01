# Module Framework 0.6.2 game tests

Use game 1.2.0.9, TesmioLoader API 4 and Vanilla UI Extender 1.21 or later.
Record the DLL hash, plugin versions, load order, settings and DLC.
Use a new disposable republic. Keep a separate control save.

- [ ] Check the active DLL path and version 0.6.2 in the loader log.
- [ ] Complete an installation and start a repair. Check the completion
      summary. The Release log must omit bill items and repair quantities.
      Cancel an active native job. Check that `MBF installation lost` gives
      the building and module IDs without the native state dump.
- [ ] Add and remove a connection. Check for one `MBF connection verified`
      message per change, with `action=add` or `action=remove`.
- [ ] Initialize a folder save. Install equipment. Save an open order.
      Restart and check the equipment, condition, connections and order.
      Check office assignment after load, demolition and construction.
- [ ] Test Save As, overwrite and autosave with ZIP enabled. Check both
      [inventory files](save-compatibility.md#zip-saves) in each ZIP.
      Restart and load each copy. Compare it with the control.
- [ ] Repeat with Custom Fields 0.9.11. Check the log for
      `ZIP packer chain 453279`. Use folder saves to keep field outlines
      and to test Heating Rework save notifications.
- [ ] Test missing and damaged data on copies. Check that modules stay
      inactive. Test confirmed reset in a folder. Reload a separate copy
      with the framework disabled.
- [ ] Rebuild providers for version 3. Test ticks, minutes and events only.
      Pause and resume. Check elapsed time and saved state after reload.
- [ ] Repeat the [earlier game checks](release-0.6.1.md) that apply.
      Use the versions and ZIP results above for this build.
