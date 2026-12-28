# Building modules

## Module Library

Before you build, select the list icon with the **Module Library** label in the left sidebar.
You can use the Library in an empty republic. Enable Vanilla UI Extender 1.21 or later
and keep `ModulesProbe=1` in `ModularFramework.ini`.

1. Select **All categories** to see each loaded module once, under its category heading.
   Select a category such as **Boilers** to see only its modules. Select **Connections** for all networks.
   Each network has a heading in the list. On a narrow screen, select the category above the list.
2. Select **Hide empty** to hide modules with no compatible building and categories that then have no modules.
   The game remembers this choice until you quit. You do not need to build anything for a module to appear.
3. Use **Find a module** to search the selected category by module name or network. For example, enter
   **Power** to find both transformer types. Clear the field to see all modules in the category.
4. Select a module. Read **Effects**, **Installation cost**, **Requirements** and **Compatible buildings**.
   Each building and its mirror count as one. A number in parentheses identifies the
   Workshop item. If the cost changes with the building, the summary shows each different cost once.
   Scroll each column with the mouse wheel or drag its scroll bar.
5. To close the Library, select **Module Library** again, select **x** or press Escape.
   To install a module, open **Modules** in a completed building.

Drag the title bar to move either window. Select **Dark** to change the colours in both windows.
The setting applies until you quit the game.

The Library shows the equipment that plugins and accepted packages registered.
An entry with **None** under **Buildings** has no installation profile. The Library also shows enabled connection
types for which the framework found a compatible point in a valid building file at startup.
Restart the game after you change these files.

The Library creates no orders. The building window checks the actual slots, connection points,
and conditions at the site. A profile can refer to a building that needs a DLC.

### Owner test in a disposable republic

1. Open the Library before construction. Select **Boilers**, a package category and **Connections**.
   Check that each enabled network with compatible points has one heading. Search for a network and clear the field.
   Check that a module for two plants lists both plants once, including when both have mirrored profiles.
   Select **Hide empty**. Check that entries with no building disappear and that the counts change.
   Close the Library and open it again. Clear **Hide empty** and check that all entries return.
   Compare the costs and effects with the installer after construction.
2. Move the pointer from the sidebar to the Library and back. Check that you see only one pointer.
   Select **Module Library** again. Hold the button down and check that the Library stays closed.
   Release the button. Open the Library again and repeat the check during a search.
   Scroll the columns. Drag the title bar. Change the screen size and check **x**. Press Escape during a search.
   Check that the game menu stays closed. Switch to another application and back.
3. Open the Library with a construction tool active. Check that clicks place no building and the mouse wheel
   does not zoom the map. Type in the search field. Check that the game ignores keyboard shortcuts while you type.
   Close the Library and check that the tool and shortcuts work.
4. Load another republic. Check that the Library closes. Open it again and check the costs with maintenance off.
5. Switch to dark mode. Open the installer. Check the theme, building and slot. Scroll the list and the details.
   Check that the buttons stay visible. Select a blocked module and check the reason. Check a replacement
   with a long list of materials. Compare the effects and waste with the current module.

## Install a module

Open a completed small heating plant. Expand **Modules** at the top of the section list.
The building title and some controls can appear above it. If the UI extender
cannot place the section at the top, it skips the section.
Heating Rework registers this profile at startup. You can change the inventory with the trial off.
The standard plant starts with two standard coal boilers, four boiler slots and three auxiliary slots.

- Select **+** in an empty slot. Select a module in the left column. Read its description, installation requirements, dependencies and effects on the right. You can inspect blocked modules.
- If two or more modules fit, use **+** and **−** to change **Quantity**. Select **Max** to use all available space for this module. The cost is for one module.
- Select **Install** to confirm. The first module uses the selected slot. The others use free slots in the same category, in slot number order. Each large module needs adjacent slots. Existing orders and module limits can decrease the maximum quantity. Each module has a separate order if construction is necessary.
- The next time you open this category, the window selects the last module you installed, ordered or used as a replacement. This applies to other buildings until you quit the game. If the list does not contain that module, the window selects the first entry. The quantity starts at one each time. **Cancel** does not change the stored selection.
- Move the pointer over an installed module to see its name and function. The tooltip hides any group heading under it.
- Select **−** at the top right of a module. Select **Remove** to uninstall it. Select **Cancel** to keep it.
- Check the building, group and slot above the list. Scroll the choices and the details separately.
  The action buttons stay at the bottom. Select **Cancel** or press Escape to close the window.
  The removal dialog stays over the grid. Switching away from the game cancels the installer.

The grid has four columns. Each cell measures 132 by 66 game units. The pitch is 140 by 72 units.
The game scale applies to the grid. Removal keeps the other modules in their slots.

## Replace a module

You can replace an installed module with another module of the same slot group. There are no levels.

- Select the module card or its corner icon. Select **Replace**. Select a new module.
  Compare the effects with **Current module**. Check the removal waste and the replacement cost.
  Select **Replace** to confirm.
- The new module starts at the first cell of the old module. A larger module needs free cells after the old module. It never moves to a different cell.
- The rules for a new choice apply without the old module. You cannot replace a module if another installed or ordered module then loses a dependency. The window shows `Required by` and a name.
- With `ModuleConstruction=1`, the replacement is a queued order. The old module stays installed and active until the order is complete. If you cancel the replacement, the old module stays. The framework removes unpaid orders that the cancellation makes invalid. While the order waits, its cells take no other order.
- The old module goes to the bin with its removal recipe at the exchange. If the bin does not accept it, nothing changes. A completed order tries again.
- While the building has an order, you cannot remove a module. You can replace other modules.
- A profile can give a separate bill for a pair of old and new module. Else the usual bill of the new module applies.

A simulation with a linked inventory must register `MbfReplacementApi` in [grid.h](../include/mbf/grid.h). Get it with `mbfReplacement(api)` and call `configureReplacement` for each asset. The callback replaces one unit with one inventory change that has the serial of the old item. Without the callback, a linked inventory has no replacement. An inventory without a link needs no call. If the old module of a paid order is no longer there, the framework asks the simulation to install the new module with the usual request.

A save with a replacement order uses the order format `MBFI3`. A save without one keeps `MBFI2`. An older framework version cannot load `MBFI3`.

### Owner test for replacement in a disposable republic

1. Set `ModuleConstruction=0` and waste management on. Put a waste bin on a plant. Replace a module. Check the slot, the new module and the waste in the bin.
2. Fill the bin. Replace a module. The old module must stay.
3. Replace a one-slot module with a larger module, with and without free cells after it. Then replace a large module with a small module. Select the second cell of the large module.
4. Set `ModuleConstruction=1`. Order a replacement. Check the overlay, the line `Replacing` and the old module in operation. Cancel the order. Nothing must change.
5. Order a replacement again. Save and reload while it waits and while it is in progress. Complete it. Check that the bin gets the old module one time.
6. Keep the bin full at the completion. Check that the order waits. Empty the bin. The exchange must occur.
7. With Heating Rework, start the trial and replace a boiler. Check that the simulation continues and uses the new boiler. Repeat with a full bin.
8. Check the popup and the window at two UI scales.

## PNG icons

Put each PNG in the `media_soviet/gui/mbf/` folder **inside a Workshop item**.
For local tests, use `<game>/media_soviet/workshop_wip/<item>/media_soviet/gui/mbf/`.
Restart the game after you add or change a file. You do not need to change the DLL or JSONC files.

For a module, replace the colon in its ID with a slash. Keep the dots in the ID.
For example, the file for `heating:boiler.standard_coal` is
`modules/heating/boiler.standard_coal.png` under that folder.

For a connection, use the type name in lower case. Put the file in `connections/` under the same folder.
You can change each icon separately.

| Network | First file | Second file |
| --- | --- | --- |
| Power | `mv.png` | `hv.png` |
| Heating | `heating_small.png` | `heating_big.png` |
| Steam | `steam_input.png` | `steam_output.png` |
| Water | `waterpipe_input.png` | `waterpipe_output.png` |
| Sewage | `sewage_input.png` | `sewage_output.png` |
| Dry bulk | `bulk_input.png` | `bulk_output.png` |
| Conveyor | `conveyor_input.png` | `conveyor_output.png` |
| Fluid | `pipe_input.png` | `pipe_output.png` |

Use a transparent background. We recommend 96 by 96 pixels. The windows keep the image proportions.
The maximum dimensions are 1024 by 1024 pixels. The maximum file size is 4 MiB.
Keep the path after `media_soviet/` to 127 ASCII characters or fewer. Do not use `..` or linked files.

The framework checks subscribed items first, then items in `workshop_wip`.
It checks numeric folder names in number order before other names in text order.
The first file for an ID has priority. If this file is invalid or fully transparent,
the framework uses the pixel icon. If the module has no pixel icon, the framework shows the spare part.
Missing modules in saved games always show the spare part.

The framework loads up to 256 PNG icons at startup. The building grid uses the
shared texture list in Vanilla UI Extender 1.21 or later. If registration fails
or the canvas is unavailable, the grid uses the pixel icon. The Library and installer
can still show the PNG.

### Check the icons in a disposable republic

1. Add `connections/hv.png` to a test item. Leave `connections/mv.png` out.
   Use a building that accepts both types. Restart the game.
2. Select **Connections** in the Library. Check the HV image and the original MV icon in both themes.
   Check the same icons in the installer.
3. Order the HV transformer. Check its icon in the queue, the cancel dialog and the completed slot.
4. Remove the test PNG. Restart the game and check that the original HV icon returns.

## Consumer interface

Pass the original v2 service pointer to [mbfGrid](../include/mbf/grid.h).
An older provider can return no grid. Use the [building profile](../include/mbf/buildings.h) for a text display in that case.

1. Register each equipment definition. Use `mbfConstruction(api)` for numeric
   [material and work requirements](construction.md). Pass the bills as the last
   argument to `configureConstruction`. For installer v1, use `mbfInstaller(api)`.
   Call `configureInstaller` with the profile, parts, count, optional simulation callback and one
   `MbfInstallation` per part in registration order. Match each ID. Supply one or two cost lines,
   one dependency label and one or two effect lines. Use up to 28 printable ASCII characters per line.
   A non-null requiredCategory requires an installed item from that group at installation.
   The framework checks this rule when it builds the list and again when it applies the change.
   If the extension is absent, use grid v1 configure without installation metadata.
2. Supply a short printable ASCII name and description and a count limit per part.
   You can supply a 12 by 10 pixel icon as a fallback for the [PNG icon](#png-icons).
   Supply 120 characters in row order. Use a dot for transparent pixels and digits for palette colors.
   A null icon selects the framework spare part.
3. Read counts in registration order. MBF_NOT_FOUND permits initial simulation settings.
   Stop recovery on a rejected inventory.
4. For a linked simulation, queue the requested change. Do not call the framework from the callback.
   Apply the change to the linked inventory. The grid shows the result after synchronization.

Use one inventory handle for one asset and one location. You can repeat the link
for the same site. A second site returns `MBF_DUPLICATE`. A mirrored asset has
its own site. Close the inventory or reset its profile to release the link.

If a grid load is pending or the framework rejected the save, `link` returns
`MBF_STALE`. Check the generation and wait for a valid inventory before you try
again. A display profile without a grid can still show the inventory.

Heating Rework supplies two coal boiler types, an efficiency module, a temperature control and a tank.
With `ModuleConstruction=1`, the construction office supplies materials and workers.
Each building can run one order at a time. The grid shows the installed module after completion.
With `ModuleConstruction=0`, installation is immediate. The efficiency module requires an installed boiler
at installation. You cannot remove the last boiler while the efficiency module is installed.

You cannot remove a module while another installed module depends on it. The removal dialog shows
`Required by` and the name of the first such module. Remove that module first. A dependency is a
`requiredCategory` or an installation requirement that holds before the removal and not after it.
For example, you can remove one of two modules if one is sufficient. Maximum limits, property conditions,
`excludes`, inactive modules and requirements that are already broken do not block a removal.
A change by a simulation through the linked inventory does not use this rule.
Heating effects require the single-plant trial. The two-plant simulation has no grid link.
The current asset profile cannot distinguish DLC generations that use the same name.

## Storage

The framework saves every completed building with a registered grid profile, including unopened buildings.
It writes ModularFramework.inventory in the save folder after the four native save files change.
Keep the complete save folder together. The framework checks the slot, timestamps, file hashes,
and record integrity during import. It checks building identity and slot placement after
world initialization returns and each occupied building list entry has its index as its ID.
If an ID is temporary, the Modules section shows **Waiting for building IDs.**
The framework checks again on input refresh, even while paused. Checks are at least
100 ms apart. Opening the building panel or saving also triggers a check.
Leaving the republic cancels the pending load.

The framework blocks inventory edits and writes until the checks pass. For a saved
inventory, expect `inventory deferred`, an optional `inventory waiting for building IDs`,
then `inventory scan` and `inventory loaded`. A valid ID that differs from the saved ID
still causes rejection. If the waiting message persists, keep the original save and
check the loader log for the first index and observed ID.
A missing file permits a new inventory. A rejected file disables editing. Keep the previous save if a write fails.
A new game on a map starts with an empty inventory. A map path is a path that is not a save folder or a reload
folder. If its folder contains ModularFramework.inventory, the framework rejects the load.
Check the loader log for inventory saved, loaded, rejected or disabled messages.

If the panel shows **Inventory does not match this save**, the inventory belongs to a different
snapshot. This can occur when an autosave slot is reused. The log shows separate checks for the
folder, content and timestamps. A value of 0 means the check failed. The framework blocks inventory
edits and inventory writes for that session. Native saves can still run. An inventory capture refusal
after the rejection is a consequence of this block. Restore a complete matching save to keep previous
module choices. To test default modules, use a disposable republic without an inventory file.

The save, import, world initialization and release hooks accept the original game entries and recognized Tesmio jumps.
Other plugins are optional. An unknown entry disables inventory editing.
ModulesProbe controls the panel. Storage runs independently when the framework is enabled.

## Missing modules

A saved module can be unknown in this session, for example after you remove a mod. A mod update can
also change the category or the slot count of a module, or make a group smaller. Such data does not
block the inventory. The framework keeps each affected record with its condition, settings and state.
It saves the record again while the building exists.

An inactive module has no effect and uses no resources. It does not count for simulations, production,
dependencies or repair cost. The grid shows it in its saved slot with the name, the default icon and
the cause. You can remove it there. This gives no refund and no waste, and the module cannot return.
When the mod returns, the next load makes the module active again. If its saved slot is in use, the
framework uses another free slot of the same group. Profiles with a
[capacity provider](profiles.md#slots-for-each-building) keep the original slot number.

A building without a module profile keeps all its saved modules until a profile returns.

A module order that is not started is discarded if its module or profile is missing. Nothing is paid
at this time. A started order continues. If it is complete and its module is missing, or if construction
is off, the framework keeps the order. A later load can install it.

Limits:

- A record shows only if its saved slot is inside the group and no active module uses that slot.
  Saved slot numbers count across all groups. Thus, a new group size can hide a record. Hidden records
  stay in the save data.
- Each building can run one order. Other kept orders for that building wait for a later load.
- A started order that was kept while construction was off can find no native job when construction
  is on again. The framework then stops the order.
- A demolished building loses its records.
- A saved building that the game does not list as a complete building still blocks the inventory.
- A version of the framework without this function cannot load a save that has inactive modules.

The load writes the counts of inactive modules, buildings and orders to the loader log. It also writes
the namespaces of unregistered modules.

## Owner test in a disposable republic

1. Keep the trial off. Build three small plants. Leave the third window closed.
2. Install different modules in the first two plants. Check the tooltip, cancel and confirm removal.
   Check the free counts, empty slots, scrolling and independent windows at two UI scales.
3. Save, exit and reload. Check all three plants. Test Save As and autosave separately.
4. Demolish a plant and rebuild at the same location. Check for the default inventory.
5. Start the single-plant trial with a compatible layout. Check that the simulation uses the stored counts.
   Change a module, stop the trial and check the layout again.
6. Repeat with other save plugins absent and present. Check the loader log for each chain.

## Mirrored buildings

The game puts `MIRRORZ_` before the asset name of a mirrored building. The framework tries the full name
first, then the name without the prefix. One registration thus covers the two buildings. You can also
register the prefixed name. That registration then has priority for the mirrored building.

Callbacks receive the full name. Pass the full name to `link`, `counts` and the wear reader.
`reset` with a prefixed name resets the shared profile if the prefixed name has no profile.
