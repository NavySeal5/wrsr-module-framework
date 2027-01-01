# Equipment work orders

For category service and automatic search, see [Module maintenance](wear.md#module-maintenance).

Set `ModuleConstruction=1` in the [framework INI](../config/ModularFramework.ini).
Restart the game. Check for `MBF module construction ready` in the loader log.
Use a disposable republic until the native tests below pass. Keep maintenance
on for work orders. See [Maintenance off](#maintenance-off). Use a completed building that supports reconstruction. Connect it to
a construction office. Enable reconstruction and automatic search at the
office. Supply workers and all specified materials.

For a currency test, check for `MBF installation funding ready` in the
loader log. Select one currency on the native work order. The game
controls the cost and construction speed. If the funding check is
unavailable, use the construction office.

The **Install** button reserves one slot or a group of adjacent slots.
A building can have more than one order. See [Installation queue](#installation-queue).
Other buildings have their own queues. The module has no effect until the game finishes the
work and the framework accepts the inventory change. For a linked building, the
framework keeps the completed order until the consumer confirms the
inventory change. A busy consumer can delay activation. The setting does
not change initial equipment or removal. Use `ModuleConstruction=0` for
immediate installation. Finish all orders before you disable construction.

## Specify the requirements

For a plugin that uses the grid or installer API, add a line with its
registered module ID to the following section. Use tonnes for materials.

```ini
[ModuleInstallation]
Default=workdays:2,steel:0.2
example:fan=workdays:3.6,steel:0.9,bricks:0.5
example:inspection=workdays:1
```

Use a decimal point. Do not insert spaces. Specify workdays once.
Use each material once at most, and at most nine materials. Use finite values
greater than zero and at most 1000000. The construction offices deliver `steel`,
`bricks`, `boards`, `prefabpanels`, `concrete`, `gravel`, `asphalt`,
`mcomponents` and `ecomponents`. See [other materials](#other-materials). An
invalid recipe prevents installation of that module.
The built-in default is 2 workdays and 0.2 t of steel.

A DLL can register a default recipe with `mbfRecipeDefaults(api)->setDefault(id, recipe)`.
Check that the optional interface exists. Register the equipment first and supply the
default before configuring the grid. A numeric construction bill has first priority.
Next the framework checks the player setting for this module, the registered default,
the general player setting and the built-in default, in this order.
Heating Rework now supplies its five boiler and auxiliary module defaults. Existing
per-module settings still apply.

For a new plugin, use the optional [construction API](../include/mbf/grid.h).
Register the equipment first. Supply one bill per grid part in the same
order. Each ID must match. This example uses one registered part.

```c
const MbfConstructionMaterial items[] = {{"steel", 0.9f}, {"bricks", 0.5f}};
const MbfConstructionBill bills[] = {{"example:fan", 3.6f, 2, items}};
const MbfConstructionApi* ext = mbfConstruction(api);
if (!ext) return MBF_INVALID;
return ext->configureConstruction(&profile, parts, 1, request, NULL, bills);
```

Use zero and NULL for a bill without materials. The framework copies
the data. Numeric bills take priority over the INI. An invalid bill
rejects the registration. The optional fifth argument supplies installer
details. The installer shows the numeric requirements in place of cost
estimates when construction is on.

## Other materials

A bill can use each material name of 1 to 31 characters `A-Z`, `a-z`, `0-9`,
`_`, `.` and `-`. Use the internal name of the game, for example `wood`,
`plants` for crops or a resource of a mod. The names `workdays`, `workers`,
`eletric`, `heat`, `vehicles` and `trains` are not materials.

The offices deliver such a material only with the plugin Construction Resources.
The framework requests all non-native materials of the registered bills, the
recipe settings, the accepted packages, the connection settings and the building
files of Workshop items. You do not have to change a setting of that plugin.
Its requests close before the game loads the buildings. Thus a new material in a
file or in the INI needs a game restart.

| State of a material | Installer | Order |
| --- | --- | --- |
| Native, or Construction Resources delivers it | Usual line. | Usual. |
| The game knows it, but the offices do not deliver it | `Aluminium 2 t (no delivery)` | Possible. Pay with currency. |
| The game does not know it | `modstuff 2 t (unknown)` and `Unknown material` | Refused. |

- With maintenance off, and with `ModuleConstruction=0`, the costs of an order do
  not apply. Then no state blocks a change.
- A saved order with an unknown material waits in the queue. The panel shows
  `Unknown material. Cancel the order.` Restore the mod or cancel the order.
- The repair cost of installed modules also uses the bills. The framework leaves
  out each material that is unknown or that the offices do not deliver, so that
  it does not stop the reconstruction.

The loader log has these lines:

- `ModularFramework  requested construction resources: <names>`
- `ModularFramework  Construction Resources refused: <names>`
- `ModularFramework  offices cannot deliver: <names>. Install or enable Construction Resources.`
- `ModularFramework  building costs read files=<n> rejected=<n> ms=<n>`
- `MBF installation waits, unknown material module=<id> id=<n>`

The offline tests use a mock host and synthetic memory. No game test covers this
function.

## Maintenance off

If the maintenance setting of the game is off, each installation, replacement and
connection is free and immediate. The costs of the module definition, the INI and
the building file do not apply. The reason is that the game does not give work to
offices for a completed building with this setting off.

- The framework reads the setting every 250 ms. You do not have to restart the game.
- The rules for slots, dependencies, limits and waste do not change.
- If you set maintenance to off while orders wait, the framework completes them in
  queue order without cost. It starts 2 seconds after the change. A started order
  also completes. The game cancels its job and releases the offices.
- If you set maintenance to on again, new orders have their usual cost.
- If the framework cannot read the setting, the usual costs apply.

A building without maintenance, for example with `$NO_LIFESPAN`, does not get this
rule while the setting is on.

### Owner test

1. Start a disposable republic with maintenance off. Install, replace and remove a
   module that has a cost. Each change must be immediate. The installer must show no cost.
2. Install a paid connection. The port must appear immediately.
3. Set maintenance to on, if the game permits it. Order two modules and start the
   first one. Set maintenance to off. The two modules must become active, and the
   offices must become free. Set maintenance to on. No job must continue.
4. Save and load with maintenance off. The modules must stay.

## Installation queue

Each building has one first-in, first-out queue for module orders and connection
orders. The framework manages the queue. The game runs one job at a time.

### Rules

- The head is the started order. Without a started order, it is the oldest order.
  Only the head can start.
- A new order uses the inventory and the ports as they are after all earlier
  orders. A queued order keeps its slot or spot. It counts for limits and
  conflicts. A queued module satisfies a dependency of a later order.
- The panel shows **Queued N** on each waiting slot. N is the place in the queue.
  If a slot is unavailable, the panel shows the order below the slots.
  The order waits until the slot returns or you cancel the order.
  The cancel icon removes a queued order. Nothing is paid. You cannot cancel a
  started order in the panel. Use the reconstruction window for that.
- The framework checks waiting orders in sequence after a cancellation or a load.
  If you cancel a replacement, the old module stays. The framework removes unpaid
  orders that now conflict with that module or require the new module. Independent
  orders keep their sequence, including connections. Work that has started keeps
  its recovery rules.
- The framework drops a queued order if its dependency or its room is gone. This
  can occur after a lost job or a change of a linked inventory. Look for
  `MBF installation dropped from queue`.
- If a started job is lost or cancelled, only that order stops. The next order
  waits until the building is free.
- A busy building makes the queue wait.
- Close the line tool before you add or remove a port on the same building.
  A completed connection order waits until you close the tool.
- Removal of a module and free installation wait until the queue is empty.
  Without `ModuleConstruction=1`, no order can join a queue.
- A replacement of an installed module is also an order. It holds the cells of
  the larger of the two modules. The old module stays active until the order is
  complete. The framework drops a queued replacement if the old module is gone,
  if the exchange does not fit or if it breaks a dependency. A started
  replacement stays. If its old module is gone at the completion, the new module
  goes to another free cell, and no module is removed. See
  [replacement](building-modules.md#replace-a-module).
- A completed module uses a different slot if its slot is in use. It does not
  take the slot of a queued order if a different slot is free.

### Priority

1. The active job. The framework does not stop it.
2. Reconstruction of the building by the game (job kind 18).
3. Machine replacement by the game (job kind 19).
4. The queued orders.

Before it starts the head, the framework finds the construction offices that want
the building. It uses the options, thresholds and wear values of the game. The
order waits while such an office has not scanned. A scan without a job releases
that office. The log shows `MBF installation hold` with the reason. The panel
shows the reason below the queue line.

The hold ends after 240 seconds of real time. Pauses do not count. This limit stops a
permanent block by an office that cannot take the building.

The game refuses all offices at zero wear. A scan at zero wear does not release an
office. The order then waits for the wear or for the time limit.

The game starts reconstruction or machine replacement. The framework does not
start them. If an assigned office waits for reconstruction and the game starts
machine replacement, the framework changes that start to reconstruction. This
occurs only for a building with a module order. A start with the player button
does not change.

During a hold for machine replacement, the game needs wear above zero. If the
wear is zero and the collected wear is not, the framework calls the game function
1C0470 with zero seconds. This adds no wear.

### Limits

- The framework records construction offices when it loads the inventory.
  It uses the list only after the game assigns stable building IDs.
  For a new map or a save without module data, it reads the building list
  once when the module data becomes available.
- Construction and demolition cause a check of the live list. The framework
  checks up to four pending addresses per input refresh. It confirms the ID,
  type and completion of an office before it uses the office.
- The maintenance search also corrects the office list. It checks up to
  64 entries or eight matching profiles per input refresh, with a limit of
  1024 entries per 250 ms. If the first search fails, the queue waits for this
  search to finish. The normal queue interval stays at 250 ms.
- The maintenance search and waiting orders use the same office data for one
  input refresh. The framework checks a matching office again before it places
  a service order. It reads the new settings on the next refresh.
- The hold uses the scan timer of the office. It does not know the distance or
  the capacity of the office.
- If the priority bindings do not match, the queue works without the priority.
  The log shows `MBF native priority disabled`. An active game job still blocks
  the next order.
- A save keeps the queue order of each building. An older framework version
  keeps one module order for each building and drops the other queued orders. It cannot
  load a save with an open connection order.

### Evidence

All values are hexadecimal RVAs on build 26953348. Building +EC8 is the
structural wear and +EB8 the deferred wear. 1C31B0 returns the machine wear.
A construction office has type 0xC at definition +368. It has progress +604,
demolition +EA8, range +FC8, scan timer +FC0, reconstruction option +11BD,
machine option +11BC (0 is enabled) and thresholds +E50 and +E54. The checked
code is at 15EC34, 15EC3E, 15EC4D, 15EC5B, 15F73F and 1622F0. The world building
list is at +11BB8, the game speed at +5CC and the maintenance setting at +5E4.
The assigned offices of a building are at +880. The normal reconstruction start
returns to 1C1B01. `./scripts/binding-check.ps1` compares the bytes with the game file.

### Wear during an active order

The game function 1C0470 adds wear. If it adds one day of wear or more, it calls
1C12F0 at 1C05D0. That function calculates the bill of an active job of kind 18 again
from the wear. It changes the required amounts and adds the missing materials. A module
order also uses kind 18. Without a correction, the reconstruction bill replaces the
module bill and the order is lost.

The framework hooks 1C12F0 and does not call the original for an active module order.
The wear itself still increases. An ordinary reconstruction keeps the game behaviour.
For such a job, the new bill does not contain the extra repair cost of installed modules
for the materials that the game changes. This is a known limit.

The game completes a job at 0.9999 of the work. The framework uses the same limit for
workdays. Materials must be complete.

### Owner test in a disposable republic

The game tests for the queue are not done. Use a building with three free slots
and a construction office with materials and workers.

1. Start the game. Check for `MBF native priority ready`.
2. Pause. Install five modules. Check **Queued 1** to **Queued 5** and the text line.
3. Cancel a queued order with the cancel icon. Cancel one that a later order needs.
   Check that the later order goes.
4. Run the simulation. Check that the orders complete one at a time and in order.
5. Save and reload with a queue, one time paused and one time during a job.
   Check the log for `MBF construction offices ready`. Check the first order
   after the load. Build an office, then remove an earlier building. Check
   that the remaining offices can still take work.
6. During a module job, let the building wear above the office threshold. Check
   that the module completes and the reconstruction starts next.
7. Repeat for machine replacement. Then make both due. Check that reconstruction
   starts first.
8. Disable automatic search at the office. Check that the queue does not wait.
9. Keep an office that wants the building busy. Check the status text. Pause for
   some minutes. Check that the pause does not end the hold.
10. During a module job, increase the wear with the wear button of the game. Check
    that the module job continues and that the log shows no `MBF installation lost`.
11. Press the replacement button of the game on a building with a queue. Check
    that the game does what the button says.

## Save and reload

The `MBFO1` header records the building key, type, module ID, replacement,
slot category, position in the category, width, phase and original bill.
An unavailable paid target can wait until a compatible profile returns.

A change to a recipe affects only new orders. The game saves deliveries,
worker progress and vehicle assignments. Keep the framework and module
plugins enabled when you reload an active order. See [save compatibility](save-compatibility.md).

## Native test

1. Start a boiler order at one small heating plant. Start a tank
   controller order at another. Check each bill and office assignment.
2. Save during delivery or work. Reload. Check both buildings and slots.
3. Finish one order. Check that the other order keeps its progress.
   Check structural wear, office release and one activation per module.
4. Repeat with steel and bricks in one bill. Check delivery of both
   materials. Test an order with workdays only. Check normal repairs
   at a third building.
5. Pay for a boiler with dollars at fast speed. Pay for a workforce
   module with rubles at normal speed. Use a separate order for each.
   Check the log for `release` with `funded=1`, then `verified=1` with
   `funded=1`. Check for one activation per order. Save and reload.
   Check that both parts remain in their slots.
6. Cancel an incomplete order. Check that the slot remains empty.
   Start a new order. Stop steel delivery to the construction office.
   Check that the slot stays empty until all materials and work arrive.
   Resume delivery. Check for `verified=1`, `full=1` and `funded=0`.

## Implementation limits

The order starts if the stored wear (+EC8) or the collected wear (+EB8) is more
than zero. If both are zero, the order starts after 5 seconds. The game then
refuses an office until the wear is more than zero. Funding is possible. The
framework does not change wear to start work. The native worker limit uses whole
workdays. The bill keeps fractional workdays.

The adapter calls 1C1A50 with search enabled on the input refresh path.
During this request only, it substitutes the bill after 1C0A30 and sets
the local class 6 candidate score from 216300 to 1. It keeps the office
reconstruction option and native routing checks. The score applies only
to the initial search. An office outside the search area or unavailable
at that time might require manual assignment. Native type 18 also means
the game displays reconstruction and can reduce productivity temporarily.

### Native completion

At the repair call from 1C23DF, the adapter checks the active reservation,
building identity, job kind and exact bill. It skips that repair for the
matching order. An office order requires all materials and workdays.
Loss of the job without a completion signal cannot grant a module.
If bill substitution fails after start, a normal reconstruction job can
remain in the game.

On build 26953348, the currency path checks building bytes +608 and +609.
The game updates the material counters with the previous progress value
at 17405C. It adds the last work increment and writes workdays at 17475B.
The native completion test at 174792 uses a fraction of 0.9999.
At 179F71, native cleanup can clear both currency flags before repair.

The framework reads the flags on entry to 179D70 only for the completion
call at 174A51. It requires one currency, an active type 18 order, the
correct bill and the native work threshold. It keeps this result on the
current thread. At repair, it checks the same building, stage, reservation
generation and all bill values again. A new release or the repair check
discards the result. The save file contains no funding result.
The framework makes no change to currency balances or material counters.

The completion log gives the result of the full bill check and the funding
check. Item 0 gives the workdays. The other items follow the material
order in the bill. Each line gives the supplied and required amounts.

## Construction office diagnostic

Use the [Debug DLL](../BUILDING.md#developer-diagnostics) and a disposable republic.
In the `[ModularFramework]` section of `tesmioloader/plugins/ModularFramework.ini`,
set `ConstructionProbeAsset`. Restart the game after each change.

The probe changes the shared construction start function for all buildings.
The asset name filters the log only. Waterworks rejects that change and disables
paid dam refits. Use the Release DLL or set `ConstructionProbeAsset=off` in Debug
before you test refits. Check the log for `Waterworks refit orders ready.`

| Value | Scope |
|---|---|
| `off` | Default. No construction trace. |
| `heating_plant_small` | All standard small heating plants, including idle plants. |
| Another exact asset name | All buildings with that asset. Omit the .ini extension. |
| `*` | All three call types for all assets. Discover active targets only. |

The probe also logs office searches for module orders and the callers of
the first 20 restarts for the selected assets. With the probe off, the log
still shows the bill, supplied work, changes to the order and failures.

No building or office ID is necessary. The probe reads the building table
in groups of 128 per input frame. It checks each index against the current
building ID. It keeps copies of measurements and resolves the building again
before each sample. It does not write to the job, inventory or save.

1. Check the loader log for `MBF construction` and
   `start=1 assign=1 release=1`. A zero indicates an unavailable hook.
   With an exact asset name, wait for `discovered` while paused.
2. Start normal reconstruction. Check `start` (1C1A50) and each
   `assign` (17A5E0). Match before and after lines by call number.
   Calls can occur inside other calls. The return RVA points to the
   instruction after the call. For start, the flags are the job selector
   and search flag. For assignment, they are arguments five and six.
3. Check the office ID and both link indices. A nonnegative index
   identifies a link. Minus one means absent. Minus two indicates an
   invalid or unreadable list. Compare target and value counts. A call
   alone does not prove acceptance. Remove an office and check `release`
   (17ACB0), then assign it again. Keep the second office as a control.
4. Run through delivery, worker arrival and completion. Compare the first
   job bill with the display. Resource addresses identify entries within
   a session. Check the work candidate against displayed workdays.
   BC0 and C20 are list counts. Confirm their meaning in the game.
   Check for cleared links, an empty bill and the final wear value.
5. Reload a save with an active job. Check discovery without a new start.
   Repeat with a zero-wear control. A rejection before 17A5E0 can produce
   no assignment event. Check the selection screen separately.

The input hook checks up to 64 targets every 250 ms and reports state
changes. Sampling can miss short transitions. It does not intercept the
completion function or each vehicle dispatch. It records at most 32 bill
entries per job. A negative item count indicates invalid or excess data.
The limits per game process are 1024 matching calls and 4096 samples.
The trace does not enable custom jobs or change eligibility.

## Native test plan

First determine if the game can give a completed building a separate work order.
Use reconstruction as the first candidate. The job must accept a specified bill
and work total. It must keep the building identity, condition and normal inventory.
Reject this method if it resets wear, replaces the building or adds repair costs.
Do not change the building type to start construction.

### Findings from local files

- [Grid change](../src/grid.cpp) stages a copy for a consumer callback or changes
  the inventory immediately. The callback gets the handle, part ID and action.
  It does not get the selected slot or serial. Keep these in the order. The
  pending copy alone cannot identify a native job.
- [Inventory service](../src/inventory_service.cpp) saves panel orders and
  restores them with a trusted policy. Its apply function changes equipment
  immediately. Verify the grid save path separately before using panel orders.
- Heating Rework supplies display strings in src/plugin/plugin.cpp. Use its
  temperature controller as the first example. Supply 0.2 t of steel and
  2 workdays as numbers. Generate the preview from those numbers. Accept only
  standard materials with a verified game resource ID. Reject unknown IDs.
  The wall_steel and tech_steel values in buildings_types/heating_plant_small.ini
  are automatic cost factors. Do not use them as tonnes.
- The reviewed Tesmio header has no dedicated job or garbage operation.
  Vanilla UI Extender BUILDING-LAYOUT.md identifies the assignment list and
  garbage display. These show where to observe results. They do not establish
  how to create a job or deposit waste.

### Owner test in a disposable republic

1. Record the game hash, loader and plugin versions. Use a completed building
   that qualifies for reconstruction. Record its ID, wear, production and bins.
   Start reconstruction and assign one construction office manually. Compare
   the assignment with a new construction site. Identify the job ID, target,
   access point, stage, remaining materials and workdays for each.
2. Withhold steel, then allow delivery. Withhold the worker bus, then allow it.
   At each stop record truck cargo, site stock, workers and remaining work.
   Compare with the game display. Check whether ordinary plant workers count.
   Record the last work step and job removal separately. Repeat with cancellation.
   A missing job alone cannot prove completion.
3. Save and reload after partial delivery and during work. Locate the objects
   again. Verify the same job and totals. Check automatic office assignment
   separately. Stop if the target or job cannot be identified.
4. Observe ordinary mixed waste production and collection with an isolated
   building bin. Repeat with a nearby collection point. Identify which store
   changes, its units, free capacity and waste type. Confirm that a truck can
   collect the increase. A shared store does not prove a local bin exists.

### Custom installation order and native offices

The framework can own a separate installation order. Keep the module ID, reserved
slot, numeric bill, work requirement and completion status in that order.
The game must see a compatible work target to dispatch trucks and workers.
A framework order alone does not register a target. Use a single source for
delivered quantities and completed work. Never change real wear to qualify.

Static inspection of the [checked executable](native-waste.md#evidence)
identified these candidate paths. All addresses are hexadecimal RVAs.
Live calls and the custom target still need verification.

- The calls at 7B36C4 and 7B3937 pass different third arguments to
  1C1A50. It sets the two observed flags and calls 1C0A30 with the
  destination at building +610. The latter selects 18 or 19 and builds
  the maintenance bill. Use a separate material definition for installation.
- At 1C22B8 the game calls 17A5E0. For a completed building, 17A622
  through 17A65C check world +5E4, building +EB2 and positive wear at
  +EC8 before the office list at +F90. This can prevent an office from
  accepting a new plant even when the plant has a bill.
- At 174B43 the game calls 1C2390. The path tests for machine replacement
  (19) via 1C2B20. It can reset wear via 1C0880 or 1C0950 before clearing
  job records at 1C241E. A new job number alone does not bypass repair.

First prove that an office can accept a separate work target for an
unworn small plant. Use the temperature controller, 0.2 t steel and
2 workdays. Verify deliveries, work, release of both office links and
unchanged wear before enabling activation. Repeat with maintenance off.

### Office assignment at zero wear

These results apply to the same executable. They come from static inspection.
Addresses and field offsets are hexadecimal. Job numbers are decimal.

1. **Selection.** One manual path at 1F4655 through 1F466C requires
   building wear or the machine value from 1C31B0 to exceed 20% for
   a completed maintenance target. See constants 951260 and 951658.
   The click path at 1F492D and the list path near 611744 can start
   real maintenance if there is no active job. Test these paths separately.
2. **Automatic search.** The search near 1C21D7 checks office options
   at +11BD and +11BC and thresholds at +E50 and +E54. Other scans near
   15EBB2 and 15FED0 can skip initial thresholds for active jobs of
   type 18 or 19. They still call the shared assignment routine.
3. **Acceptance.** There are 21 direct calls to 17A5E0. The test at
   17A622 through 17A65C applies when target +604 is at least 1.
   It requires world +5E4 above zero, target +EB2 set and double
   +EC8 strictly above zero. Check the stored value even if the UI
   shows 0%. The manual call at 1F495A clears both final flags.
   The fifth argument can skip later category checks only. Automatic
   assignment can also start real maintenance at 17AA25.
4. **Registration.** Check target +879, one target in office +F90,
   one corresponding float in +FA8 and one office in target +880.
   The meaning of the float needs verification. Check the notification
   via world +48 at 17A928. Removal at 17ACB0 updates all three lists
   at 17B20E through 17B333. Do not edit the lists directly.
   The alternative routine 17AA50 has no wear test. It calls 17ACB0
   for previous offices at 17AC0F through 17AC27. It can replace
   assignments and omits the normal active flag and notification steps.
   Exclude it from the first test.
5. **Work.** 1C2A40 checks world +5E4, active state, completion and
   a first record of type 18 or 19. 1C2E00 checks the type again and
   divides the supplied amount by the required amount for the resource
   at world +C368. Confirm its identity against workdays. The path at
   165D80 can fall back to +604, which already shows completion.
   Worker counts at 16BC30 depend on the type. The code at 16C32D
   repeats the type test directly. A new job number can therefore
   fail after successful registration.

#### First native test

Trace a normal type 18 job from assignment through release first. Record
the caller, flags, paired float, links, bill, worker counts and cleanup.
Then test one eligible office selected by the framework. Keep automatic search off
for this test. Use a separate framework order ID and a type 18 record with
the controller bill. Reject concurrent maintenance. Permit zero wear only
for the exact pending order and office during registration. Preserve all
other checks. Do not change +604, wear or global settings.

Before running the custom job, isolate repair from job cleanup. Check
productivity because ordinary reconstruction can limit output to 70%.
Stop if the native bill replaces the custom bill or if the game applies
maintenance effects. Confirm the office keeps both links after a scan,
delivers steel and workers, counts work and releases the job once.
Keep activation disabled. Use an unmodified zero-wear plant as a control.
Then test automatic search, two offices, removal of one office and reload.
With maintenance off, check the separate world gate in 1C2A40. If it
blocks work, investigate a separate construction target with road access.

### Machine replacement and the zero-wear prototype

Static results for the checked executable follow. The earlier live iron
plant test started with 37% building wear and 27% machine wear. It proves
that the two meters are independent. It does not test zero building wear.

| Step | Building reconstruction | Machine replacement |
|---|---|---|
| Start call to 1C1A50 | 7B36C4, selector 0 | 7B3937, selector 1 |
| First job kind (decimal) | 18 at 1C0F41 | 19 at 1C0B25 |
| Office search classification | 21673E sets 6 | 21679A sets 7 |
| Score | +EC8 at 216744 | 1C31B0 at 2167A3 |
| Office option and threshold | +11BD and +E50 | +11BC and +E54 |
| Completion side effect | 1C0880 repairs building | 1C0950 resets machines |

1C31B0 checks definition +A01 and +A08. With a valid machine lifetime,
it returns one minus the ratio of remaining time (+ED8) to 0.85 times
the definition life. It limits the ratio to the range 0 to 1. This
calculation does not read +EC8. 216300 supplies the class and score
to the search at 1C2096. The periodic scan at 15FD30 also compares both
meters and can discard targets before assignment.

**The final check is separate.** 17A602 clears XMM0. At 17A653 the
game compares zero with building +EC8 for a completed target. At 17A65C
it exits if wear is zero or negative. The first job-specific checks
follow at 17A766 and 17A77E. Neither selecting 19 nor passing the manual
arguments changes this order. Check +EB8 as well as +EC8 in a live
control. Start calls 1C0470 with zero elapsed time at 1C1B1F. That
routine can consume positive deferred time at 1C0510 and change +EC8
before the office sees the target.

**Prototype boundary.** Use a separate framework installation order. Test one
ordinary construction office with maintenance enabled. Keep the public
interface and player saves unchanged for the first disposable test.

1. Intercept the opted-in add request before the immediate commit in
   grid::change. Validate the same proposed inventory. Reserve the exact
   site, revision, slot and module. Delay both the direct inventory change
   and the linked profile request until completion. Keep removal unchanged.
   The existing pending inventory serves the linked callback. Give the
   construction order its own lifetime. Use a numeric WorkPolicy.
2. First build a private test bill for 2 workdays and 0.2 t steel, both
   supplied amounts zero. Validate resource identities from the current
   world. Do not copy addresses from a previous run. 1C0A30 clears the
   destination at 1C0AD4. Its native record insertion uses 21F6D0 and
   224990. Verify allocation, copy and destruction with a separate
   destination before publishing anything. Never copy a live 8632-byte
   record as an owning object. Check +628 and the effects of 17FFA0.
3. Use type 18 only as a candidate for vanilla work accounting. 1C2A40
   recognizes active 18 and 19 without reading wear. A separate framework
   identity must distinguish the order from maintenance. Reject existing
   maintenance, demolition, stale IDs, and any unverified office type.
4. First request the verified office explicitly from the framework. This avoids
   dependence on a wear-based candidate list. Keep the normal entry and
   the existing Earthworks office filter in the call chain. Test a scoped
   exception at the wear decision only for a matching request on the
   simulation thread. Require a live order, exact world, target, office
   and job identity, valid links, maintenance enabled and +EB2 set.
   Preserve the self and duplicate checks. Expire the request on return.
   The existing entry hook alone cannot alter an internal branch. Verify
   loader support for this interception before implementation. If unavailable,
   keep registration disabled. Never jump directly into 17A662 or 17A7F6.
   The function needs its own stack frame and saved registers.
   The API 4 header documents prologue relocation. The comparison and
   conditional branch occupy 15 bytes together. Length alone does not
   establish safe relocation of a branch inside this function.
5. Compare the result with the manual trace. Require one reciprocal pair,
   one float of zero, and the world notification at 17A928. Use native
   release for removal. Keep the order when the last office leaves. For
   automatic search later, use a separate installation eligibility rule
   and retain office options, range, access and routing checks. Changing
   only the final check cannot make a rejected candidate appear.

   A second option is a framework registration routine for an explicitly
   selected ordinary office. First test it on synthetic lists. Validate
   both list lengths and both link directions. Reject partial links.
   Plan capacity for all three lists before publishing any change.
   Verify native allocation and rollback before a live test. The normal
   path uses 054B60 for pointer capacity and 045C20 for the float entry.
   A separate routine would need to respect other plugins' exclusions.
   The local Earthworks source filters its own offices at the entry.
   Do not assume that a missing link means only a wear rejection.
6. Prevent maintenance effects before advancing time. 1C066B through
   1C0684 apply a type 18 multiplier. 1C303D also tests the active flag.
   At 1C2390 separate the repair branch from cleanup starting at 1C241E.
   Verify any accounting before that call and the job reset after it.
   Compare wear with an idle control over equal simulation time. Require
   actual delivery and work, office release and exactly one activation.
   Test interrupted saves and reload before enabling persistent orders.

**First discriminating test.** On an industrial building with worn machines,
measure exact +EC8 and +EB8 before start. Use the existing asset filter
or wildcard. Compare the start and assignment log lines while paused.
If +EC8 remains exactly zero, distinguish no assignment call from a call
with no links. If a link appears, trace the caller before assuming that
the shared gate applies to every route. No additional heating plant
reconstruction cycle is needed for this control.

### Proposed first implementation

Reserve one slot for one order per building on the simulation thread. Let the
game dispatch vehicles, consume materials and count labour. Read native totals.
Do not debit supplies again or run a second work clock. The offline model
requires all deliveries before work and consumes materials at stage boundaries.
Compare this rule with step 2 before reusing it. Save the job identity with the
order. On confirmed completion, check the building, slot and requirements again.
Activate once. If validation fails, keep the completed order for review.
On cancellation let the game settle deliveries and release the reservation
after confirmation. Keep the module inactive throughout construction.

For removal, use the [module waste recipe](native-waste.md#configure-module-removal) in tonnes per module.
The current activation result contains recoverable materials. Do not also
credit these materials. Check the original serial. With waste off, skip
the deposit. Do not require a demolition office.

Prepare the inventory change before the deposit. With waste on, send the
recipe once to the game's direct waste routine. The game selects the
destination. Complete removal even if a bin is full or the game stores
no waste. Commit the prepared change in the same simulation step.
Test full bins, missing bins, duplicate clicks and reload before and after
removal. Check that each removal deletes one serial and sends one request.

## Offline model

Use [Construction](../src/construction.hpp) on the simulation thread. It implements the offline procedures for point 16.3.1.6. Use one order per building. All stages preserve the original inventory until activation. The public C service still uses immediate completion.

## Start work

1. Prepare an equipment panel with fixed module definitions and a verified inventory. Set installation and removal costs separately. Set recoverable quantities for the original equipment. Each quantity must fit within its original material bill.
2. Get the preview from the panel. Submit it to `Construction::plan` with the construction settings from the adapter. Require explicit permission before removing a placeholder. A missing definition gives no recovered materials.
3. Supply the complete material and money requirements with one or more calls to `deliver`. Use the latest panel key for every change. An invalid resource, extra quantity or stale key rejects the complete delivery. Only the adapter can confirm a paid automatic purchase. It must check the native difficulty setting.
4. If the order requires manual approval, call `approve` after delivery. Otherwise the first stage starts automatically.
5. Call `advance` with the workdays actually completed, available workers and available machinery. Advance one stage per call. Split work at the end of each stage. Supply zero workdays for a zero-duration inspection. Check the stage requirements even for these inspections.
6. Call `activate` when all stages are complete. A fresh preview checks the current requirements. If activation fails, the original equipment stays in service and the order stays available. A successful replacement assigns a new serial. An individual machine starts at full condition. A new group member uses the [shared condition](wear.md). No operation changes the building structure.

## Stages and cancellation

Standard replacement includes dismantling and installation. Set zero material requirements for dismantling if a module needs only labour. A trusted module can supply custom stages for preparation, work and inspection. The stage totals must match the original quote. The model accepts small relative differences from floating point addition. Each stage can stop the target machine or all equipment in the building. For equipment that must stay in service, leave shutdown at `none`. Use the panel operation result or check `WorkOrder::stops` in the adapter. The raw inventory has no construction restrictions. Power and other operating requirements still apply.

Call `cancel` before activation to release the reservation. The offline model consumes supplies at each stage boundary. The result separates unused supplies and unspent money from waste. The original equipment remains in the inventory. Only successful activation can generate waste from the original equipment. With waste management off, the model omits waste. Never credit the player again for materials sent to recycling. A second settlement fails.

## Save and integration limits

Use [inventory restoration](inventory-restore.md) for all panels. Obtain the current requirements from the adapter before restoration. An order snapshot omits session handles. Do not retain a panel or order pointer after changes. Obtain a new revision after each successful operation.

The [tests](../tests/construction.cpp) use synthetic resources. The current model delays consumption until a stage ends. Test this assumption against native construction before connecting a resource ledger. Native delivery, recycling, cancellation, simultaneous jobs, initial building construction and paid purchase require further checks. The public service and the game cannot initiate these offline orders.

## Order overlay on the slot

While a module installation order exists, the affected slot shows the icon of the
module, a dark overlay and a band. The band shows **Queued N** for a waiting order
and **In progress** for a started order. A large module marks all its slots.

Click the overlay to open the vanilla reconstruction window. Use that window to
fund or cancel the order. A queued order has no job, so only its cancel icon
reacts. The overlay also does not react while the module installer is open.
An ordinary reconstruction shows no overlay.

At start, the framework compares the two vanilla call sites. If a comparison
fails, the overlay shows but does not react. Check the loader log for
`ModularFramework order overlay ready`. If it is disabled, the line names the call site.
After a change to a pattern, run `./scripts/binding-check.ps1`. It compares each pattern
with the game file. The unit tests cannot find a wrong pattern.

### Evidence

All values are hexadecimal RVAs on build 26953348. The vanilla gates are world
+5E4, window +248, building +EB2 and 1C2A40 (7B28A8 to 7B28E3). Vanilla opens the
window with 7242F0 (7B2BEC). The owner used this call in the game on
24 December 2026 through the previous heading button.

### Owner test in a disposable republic

1. Start the game. Check the loader log for `ModularFramework order overlay ready`.
2. Pause the game. Start a module installation. Check that only the selected slot changes.
3. Run the simulation. Check that the band changes from **Queued 1** to **In progress**.
4. Check the position of the band text at different UI scales.
5. Point to the overlay. Check the tooltip. Click it. The reconstruction window must open.
6. Fund the order in that window. Check that the module replaces the overlay.
7. Start a second order. Cancel it in the reconstruction window. The slot must become free.
8. Repeat with a connection module and with a module that uses more than one slot.
