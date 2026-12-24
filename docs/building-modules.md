# Building modules

Open a completed small heating plant. Expand **Modules** at the top of the section list.
The building title and some controls can appear above it. If the UI extender
cannot place the section at the top, it skips the section.
Heating Rework registers this profile at startup. You can change the inventory with the trial off.
The standard plant starts with two standard coal boilers, four boiler slots and three auxiliary slots.

- Select **+** in an empty slot. Select a module in the left column. Read its description, installation requirements, dependencies and effects on the right. Select **Install** to confirm. You can inspect blocked modules.
- Move the pointer over an installed module to see its name and function. The tooltip hides any group heading under it.
- Select **−** at the top right of a module. Select **Remove** to uninstall it. Select **Cancel** to keep it.
- Use **Cancel** or Escape to close the menu. The installer opens in a separate window at the center of the game screen. Drag its title bar to move it. Use **Previous** and **Next** for more than four choices. The grid keeps its height. The removal dialog stays centered over the grid. Switching away from the game cancels the installer.

The grid has four columns. Each cell measures 132 by 66 game units. The pitch is 140 by 72 units.
The game scale applies to the grid. Removal keeps the other modules in their slots.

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
2. Supply a short printable ASCII name and description, a count limit and a 12 by 10 icon per part.
   Supply 120 characters in row order. Use a dot for transparent pixels and digits for palette colors.
   A null icon selects the framework spare part.
3. Read counts in registration order. MBF_NOT_FOUND permits initial simulation settings.
   Stop recovery on a rejected inventory.
4. For a linked simulation, queue the requested change. Do not call the framework from the callback.
   Apply the change to the linked inventory. The grid shows the result after synchronization.

Heating Rework supplies two coal boiler types, an efficiency module, a temperature control and a tank.
With `ModuleConstruction=1`, the construction office supplies materials and workers.
Each building can have one order. The grid shows the installed module after completion.
With `ModuleConstruction=0`, installation is immediate. The efficiency module requires an installed boiler
at installation. Removing the last boiler leaves existing modules in place.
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
framework uses another free slot of the same group.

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
