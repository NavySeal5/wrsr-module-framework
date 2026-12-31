# Module Framework 0.6.1 game test checklist

See the [implementation status](module-implementation-plan.md) and [field results](field-tests.md#in-game-results). The owner reported that all test modules worked. Use a fresh checklist for the build under test. Record each result separately. Keep the build private pending publication approval.

## Additional checks for the eight priorities

- [ ] Compare the grid status with the startup log. Exclude one independent package with `DisabledPackages` and restart. In a new disposable republic, check that unrelated effects still work. Clear the exclusion and restart.
- [ ] Compare the validator matches with the package list in the game. Check live provider previews before and after a successful update and a change to inventory.
- [ ] Compare staff selection, output and recipe inputs in two identical mines and treatment plants. Check the original limits for power and heat.
- [ ] Check that cargo speed effects leave storage limits unchanged.
- [ ] Compare new air pollution and direct waste with an unchanged building. Check existing stock, transfer and removal.
- [ ] Check service use and admission in a school, church and prison after a module change and a reload.

Record the date, candidate revision and DLL SHA-256, game and loader versions, DLC, plugin versions, load order and settings. For each box record pass, fail or blocked. For a failure, keep the steps, expected result, actual result, screenshot and log excerpt. Stop if a save changes unexpectedly. Keep the original folder.

## Framework rework

- [ ] Check the acceptance criteria in the [implementation plan](module-implementation-plan.md) on the revised build. Include multiple packages on one building, selector exclusions, automatic registration, behaviour state recovery, verified effects and consumer migration.
- [ ] Record all unsupported effects and pending research separately from the supported features.

### Combined profiles and provider version 2

1. Rebuild any provider DLL with the current headers. Check that the [provider example](providers.md) gives one activation per binding and advances both counters while the installer is closed. Pause the game. Change equipment while paused and check that elapsed days stay constant.
2. Use the [extension packages](../examples/expansion) on two matching steel plants. Check the original two slots and the additional slot with the supplied test design in the validator. For an actual plant, use its worker count to calculate the result. Check that a denied contribution supplies no equipment. Reverse package order and repeat.
3. Compare library estimates for the default layout with the installer after a queued change. Check installation, replacement and removal. Compare each value with the applied change. Test scrolling and cancel removal.
4. Start a Heating Rework plant trial. Verify the six counts before and after the link. Test a failed link, a saved order and a restart. Repeat with Waterworks loaded and check turbine limits on two different dams.

### Experimental building effects

1. Close the game. Use a separate numeric local test item with [the site check package](../examples/site-check/mbf). Copy its mbf folder into the test item. Use a new disposable republic and folder saves.
2. Restart with the default framework INI. Check that the framework accepts `sitecheck`. Record the build and the status of each effect. Check the log for binding failures.
3. Build two copies of each test building. Use one as a control. Match staffing, supply and game conditions. Install only one test module at a time. Compare actual operation and the UI.
4. Test vacancies for both staff groups at a school. Check service with partial staffing. Compare housing vacancies and living quality at brick residence 1. Check passenger admission at a bus stop. Verify occupied buildings after removal. Check the station warning above 95% occupancy. Use the distillery to check 100 and 150 jobs. Compare actual production at equal productivity with sufficient supplies. At the prison, check that 70 guards give 280 places with the module and 210 without it.
5. Measure water and sewage separately at the school. Check heat demand in cold weather. Limit the supply below the adjusted request. The withdrawal must not exceed the stock. Compare indoor temperatures under limited supply.
6. Test loading and unloading at an open warehouse and road cargo station. Compare vehicle stock and building stock. Repeat with nearly full and nearly empty stores. Compare open and general vehicles with the same cargo. Check family filters separately for water, sewage and mixed waste. Use the large container storage for whole objects. Check both large gravel cableway terminals separately. Compare the amount per step and the final stock.
7. Check the [four electricity components](native-electricity.md) individually. Check partial power before combining a speed bonus with a power reduction.
8. Check that the open warehouse retains its original limit when you install or remove Loading speed.
9. Save, reload, remove the module and check the same measurements. Demolish and rebuild at the same location. Switch republics. Check that effects never move to the control building. Restore the original settings after the test.

### Factory checks

1. Use a disposable republic and folder saves. Put [the example mbf folder](../examples/factory-check/mbf) in a separate numeric local test item. Restart the game. Check the log for `factorycheck`, `factory pollution ready` and `factory waste ready`.
2. Compare two clothing factories with the same staffing, stocks and output space. Install one test part at a time in the first plant. Expect 10% more clothes or 25% less fabric at the same operating rate. Follow the [shortfall checks](native-recipes.md#checks).
3. At a coal processing plant, test the 20% reduction in timed recipe electricity. Record other electricity use separately.
4. With air pollution enabled, compare repeated normal emission samples with the air filter installed and removed. Expect half the new amount per emission. The distribution is random. A single map reading cannot confirm the ratio.
5. With waste management enabled, compare total new queued waste at equal production. Expect half the original request with the waste module. Include nearby stands. Keep existing stocks separate. Repeat each check after reload and removal.

### Checks for the new services

- [ ] Use the [four packages](selectors.md#try-four-packages). Check six slots on each of two plants. Install a drive in one. Check that the other plant stays empty. Remove the drive package with the game closed. Load a copy, check inactive records, restore the package and reload.
- [ ] Run the [operating counter](providers.md#try-the-operating-counter). Keep the installer closed. Compare elapsed days at each speed and during pause. Save and reload. Check both named bindings. Demolish and rebuild at the same location. Check for fresh counters.
- [ ] Compare two identical plants with the same staffing and stock. Use the [electricity example](builtin-properties.md) on one. Expect 75% of the control recipe electricity at equal output. Repeat after reload and after removal.
- [ ] Install the [slot expansion](builtin-properties.md#additional-slots). Reserve an extra slot. Check that removal fails. Repeat with an occupied slot. Clear both the order and the equipment. Check that removal succeeds.
- [ ] Test all five Heating Rework default bills with fresh settings. Repeat with a player override. Check a saved order and the four plant effects. Load the plugins in both orders. Check Waterworks site limits in the same republic.

## Before you build the release DLL

- [ ] Check the [inventory format version](../AGENTS.md#inventory-format-versions). Keep version 1 for the first public release. For each later release, compare the inventory format with the previous release tag. Increase the version once only if the reader needs it to distinguish the formats. Record the version and the reason for the decision.
- [ ] Build and test the DLL from the same revision that you will use for the Steam Workshop update and the Git tag.

## 1. Start with a disposable republic

- [ ] Use game 1.2.0.9 and TesmioLoader API 4. Turn off ZIP for manual saves and autosaves. Use a new republic. Keep a separate control save. Close the game before you change plugins or settings.
- [ ] Start with the framework alone. Check the DLL path and version 0.6.1 in tesmioloader.log. Check for `published mbf.framework v2`, `inventory hooks ready`, `building lifetime hooks create=1 destroy=1` and `order overlay ready`. No duplicate plugin may load.
- [ ] Enable Vanilla UI Extender 1.21 or later. Check Modules and the Module Library. Test search, scrolling, Escape, keyboard focus, clicks with a game tool active and two UI scales. Check that the selected building receives the change.
- [ ] Follow the [Library checks](building-modules.md#owner-test-in-a-disposable-republic). Check Hide empty, mirrored profiles, category counts and a single pointer. Compare prices before and after construction.
- [ ] Check automatic package discovery with the default INI in a fresh republic. Check the brick factories in test item 9100000036 and the dam package 9100000345. Keep the packages installed for those saves.

## 2. Make a control save

- [ ] With the game closed, copy the prepared test folder 9100000038 from build/owner-test to media_soviet/workshop_wip if the number is free. Restart and check for `package sample 0.1.0 accepted equipment=3 profiles=1`. Keep this test item out of the release. With maintenance on, follow the [coal plant example](examples/replace-a-drive.md). Check that the controller blocks replacement. Remove it. Expect 3 workdays and 0.4 t of mechanical components for the turbine.
- [ ] Queue a wide module and a connection. Check reserved slots, costs and queue order. Click the progress band. Fund one order and cancel another in the reconstruction window. Check delivery, progress and release of reserved slots. Cancel a replacement and check that the old module still works.
- [ ] Complete a replacement. Check that the old module works until the exchange and the new one takes effect once. Check [wear and repair costs](wear.md). Repeat an installation with maintenance off. It must finish immediately at no cost.
- [ ] Check [replacement with waste](building-modules.md#owner-test-for-replacement-in-a-disposable-republic) with an empty and a full bin. Test a wider and a smaller replacement. A full bin must permit the exchange. If a dependency blocks a change, the old equipment must stay in place. Finish all orders before changing ModuleConstruction. Restore it to 1 after the test.
- [ ] Use two identical buildings. Leave paid work, an open slot, installed equipment and a wired port on one. Record both layouts, bills, wear, wires and progress. Save to a folder.

## 3. Check saves before long tests

Use [the recovery procedure and ID checks](save-compatibility.md#owner-checks-in-disposable-republics). Use a separate copy for each fault.

- [ ] Test Save, Save As, two paused overwrites, a running autosave, a renamed folder and a restart. Check each recorded value and both companion files. Check that each write changes the save ID and reload keeps it. No temporary file may remain.
- [ ] Make a folder save with this build. Use **Save As** to make a second copy. Restart and check both copies against the control. Earlier development inventories are unsupported.
- [ ] Test a missing inventory, missing snapshot, damaged file, mixed pair, older pair with newer game files, leftover .tmp and .saving files. Check that unsafe changes and inventory writes stop. With both files absent, cancel first use. Check that a republic change clears the prompt. Confirm only on a fresh test copy.
- [ ] Demolish and rebuild at the same spot immediately and after a delay. Repeat with a mirrored building. Expect new IDs and no old jobs. Remove an earlier building in the list. Save and reload. Check the surviving building and its wires.
- [ ] Reorder and shrink slot groups on test copies. Restore them. Check inactive equipment, wide modules and paid orders. Reorder ports, then change a used or reserved spot. A mismatch must block edits and preserve the wire.
- [ ] Test a missing module package, then restore it. Check inactive records and recovery. Load a separate copy with dependent plugins and the framework disabled. Keep the control save unchanged.
- [ ] With Heating Rework, save to café and restart. Check both plugins. Test manual ZIP and ZIP autosave on throwaway copies. Expect a warning until acknowledgement and no subscriber save. Return to folder saves. Check folder autosave and internal reload for false warnings. Switch republics during the warning.

## 4. Check connections and simulation

- [ ] Use [transformer items](transformer-ports.md#owner-test) 9100000031–33. Test MV and HV snapping and power delivery. Add a wire after removal preview. Confirm that removal is blocked. Remove a free port beside a wired port. Check the remaining wire after Save As and reload.
- [ ] Use items 9100000034–35. Follow the [cost tests](connection-types.md#owner-test) and [flow tests](connection-types.md#resource-flow-test). Test small and large heating pipes and both directions for steam, water, sewage, bulk, conveyors and fluid pipes. Include steam and sewage outputs. Check all 16 icons. Check the [HV icon and fallback](building-modules.md#check-the-icons-in-a-disposable-republic) on a separate test copy.
- [ ] Follow the [spot selection checks](connection-types.md#owner-test-for-the-modules). Check camera movement, multiple selection, Escape and Cancel. Disable one connection family. Existing ports must remain removable. New installations must stop. Restore the setting.
- [ ] Check a planned line, an active line and a line pending demolition. Test a free port during flow. Check direction, flow, costs and connections after reload. Record missing test buildings. See [measurements still needed](connection-types.md#owner-test-for-the-missing-evidence).
- [ ] Compare output and electricity use before installation, after installation, after a power cut and after removal. Repeat after reload. Check that each effect applies once. Test low supply, full storage and reduced staff.
- [ ] With Heating Rework, test both load orders and a missing framework. Check the warning or safe shutdown. Check heat, fuel, workforce and repair with the framework present. Check the controls of three small plants. Leave one window closed until reload. Check that the inventories remain independent. Test delivery of a nonstandard material with Construction Resources present and absent.

## 5. Check Waterworks and waste

- [ ] With dam package 0.5.7, search for small and large bays. Check both headings and all ten turbines. Check Bulb and Pelton requirements before construction, during installation and during replacement. Reject an incompatible site. Check cost and power after reload.
- [ ] With waste on and no nearby stands, pause and record local bin contents. Remove a Small Kaplan with at least 0.5133 t free. Check for 0.2667 t gravel, 0.2333 t steel, 0.0050 t plastic and 0.0083 t other waste.
- [ ] Remove a high-head Francis with less than 6.4416 t free. Check that removal succeeds and the log shows one submission. Repeat with sufficient capacity. Expect a request for 6.4416 t. Check for 2.5333 t gravel, 3.2000 t steel, 0.5333 t aluminium, 0.0417 t plastic and 0.1333 t other waste. Cancel a removal and check that the bin stays unchanged. With no bin and no linked stand, check that removal succeeds without waste.
- [ ] Test the default 0.100 t recipe and an INI override. With waste off, remove a module without a bin. Expect no waste. Restore the original settings.

## 6. Check distribution

- [ ] Test the unpacked candidate with the default INI. Isolate other test items that supply the same icons. Confirm that the package alone supplies all connection icons.
- [ ] After a private Workshop item is available, test a clean subscription without a local override. Check the loaded DLL path, default and configured Workshop paths, packages, building definitions and icons. Test with Heating Rework and both subscriptions. Restart after an update and check saved settings and a copy of the control save.

Keep public release on hold for lost data, wrong building identity, broken wires, incorrect charges, crashes or blocked critical tests. Record the result of each retest before approval.
