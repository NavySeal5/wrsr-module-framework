# Module Framework 0.6.1 game tests

**Use a new disposable republic.** The test settings affect all saves. Keep your regular republic closed until you restore the original settings. The framework installs modules immediately. Construction office tests are separate.

Start with cases 01–07. Use completed vanilla buildings. Use money to build quickly. Enable water, sewage, electricity, seasons, pollution and waste for the related tests. Supply heat in winter. Save a clean copy before you install any modules. Use two identical buildings where possible. Keep B unchanged.

Use **Modules** in the building window. Remove each part before you try another unless the case says to combine them. Compare equal periods at normal game speed after the simulation stabilizes. Keep staffing, productivity, supplies and free output space equal.

Copy the [results sheet](field-results.csv) for each session. Record the game build, save, settings, before and after values, and any log lines. Use Pass, Fail or Blocked. A preview or an adapter status alone cannot confirm a simulation result. If stock disappears, stop and retain the earlier save and log.

## In-game results

The owner tested all modules and reported no remaining problems. At water treatment, extra workers arrived and throughput stayed at the original limit. The results sheet retains its default values for future sessions. Separate checks, including the T09 overview column and T33 world change, have no recorded result.

## Installed packages

| Local item | Package | Modules | Purpose |
|---|---|---:|---|
| 9100000051 | [sitecheck](../examples/site-check/mbf) | 18 | People, utilities and cargo |
| 9100000052 | [factorycheck](../examples/factory-check/mbf) | 5 | Recipes, pollution and production waste |
| 9100000053 | [fieldcheck](../examples/field-check/mbf) | 7 | Mines, treatment, power and direct waste |
| 9100000054 | [fieldextra](../examples/field-extra/mbf) | 1 | Second package with a coal mine slot and filter |

All four use JSONC. No extra DLL is necessary. For the standard variants, use `distillery`, `coal_mine`, `iron_mine`, `warehouse_open`, `busstop`, `school`, `prison`, `residental_brick_1`, `powerplant_coal`, `water_treatment_small`, `sewage_treatment_small`, `clothing_factory`, `coal_processing`, `road_cargostation`, `containerstorage_big`, `cableway_gravel_loading_big` and `cableway_gravel_unloading_big`.

## Building variants

The examples use the reference designs below. Other original, bundled community and DLC variants can have different starting values. Record the initial value for each role or resource. Apply the module percentage to that value. Round job limits down to a whole number. Use the reference design for a test with an exact number of workers. Workshop buildings are outside these tests.

All nine installed schools have two **Native test** slots and one **Field tests** slot. Test Workers and Educated workers separately, then together. Keep Customers per worker off for this comparison.

| School asset | Ordinary jobs | Teaching jobs |
|---|---:|---:|
| `school` | 10 → 12 | 15 → 18 |
| `CWC_village_school` | 7 → 8 | 7 → 8 |
| `CWC_School1` | 13 → 16 | 13 → 16 |
| `CWC_School2` | 30 → 37 | 30 → 37 |
| `CWC_School3` | 45 → 56 | 45 → 56 |
| `DLC3_school_small` | 10 → 12 | 10 → 12 |
| `DLC3_school_medium` | 25 → 31 | 25 → 31 |
| `DLC3_school_big`, `DLC5_star_school` | 40 → 50 | 40 → 50 |

Use either size of container storage for case 29. Packing and unpacking plants have a different function. For case 28, use a powered warehouse or road cargo station. The basic and muddy open stores have only cargo speed tests.

## First session

| ID | Site | Action | Expected result |
|---|---|---|---|
| 01 | Startup | Load a new disposable republic. Open the Module Library. Check tesmioloader/tesmioloader.log after the world loads. | Find sitecheck, factorycheck, fieldcheck and fieldextra accepted. Search for Raw coal +50% and Factory jobs +50%. Other packages can also appear. |
| 02 | Distillery × 2 | Finish two distilleries. Set both to 100 jobs. Open Modules at A. Preview Factory jobs +50%, then cancel. | Preview shows 100 → 150. Both sites stay at 100. No order appears. |
| 03 | Distillery A | Install Factory jobs +50%. Close and reopen both building windows. Check the maximum and move the slider. | A has 150 jobs immediately. B has 100. No construction order. At half selection A has 75. Return A to full. |
| 04 | Save and reload | Save as MBF-01. Reload. Check both distilleries. Remove the module from A and reopen the window. | Only A kept the module. Reload did not apply it twice. Removal returns A to 100. |
| 05 | Coal and iron mines | At the coal mine open Field tests. Install Raw coal +50% and Mine dust filter -25%. Try Test jobs +100%. Compare the iron mine. | Coal has two slots from two packages. A third part cannot fit. Iron has one slot and Air pollution -50% only. Remove both coal parts. |
| 06 | Open warehouse | Use an empty warehouse without bins or stands. Record the limit. Install Loading speed and remove it. | The original limit stays at 330 storage units. Removal succeeds without waste. |
| 07 | Bus stop | Install Passengers. Queue passengers if a route is available. Compare the warning threshold and remove the part. | 200 → 250 places. More than 200 can wait. The crowd warning uses 95% of the new limit. Removal does not delete passengers. |

## People

| ID | Site | Action | Expected result |
|---|---|---|---|
| 08 | School | Try Workers and Educated workers separately. Use the maximum selection. Check the labels and vacancies for each role. | The selected job limit increases by 25%, rounded down. The other limit stays unchanged. Check actual arrivals. |
| 08A | CWC_School1 | Use full selection. Compare no module, Workers only, Educated workers only and both modules. Record actual attendance and productivity. | At 100% productivity, 13/13, 16/13 and 13/16 give 156 places. Both modules with 16/16 give 192. With 16/14 present expect 168. |
| 09 | School | Fit Customers per worker. Compare pupil counts at full and partial staffing. In the building overview, record the column name and value if a percentage appears. Compare no module, an unrelated module and Customers per worker at equal staffing. Record if no percentage appears. | 12 → 15 places per staff member. A staff shortage still limits admissions. The displayed count agrees with actual use. |
| 10 | Prison | Fit One more place per guard with 70 guards. Check admission above 210 and remove the part. | 210 → 280 places. After removal the lower limit blocks new admissions until there is space. Existing prisoners remain. |
| 11 | Brick residence 1 | Use residental_brick_1. Fit Residents. Admit people above the old limit. Remove the module. | 20 → 25 places. Existing occupants remain. No new admissions above the restored limit. |
| 12 | Brick residence 1 | Fit Living quality. Compare two identical homes with equal wear. Reopen the window twice. | Quality is multiplied by 1.10. A base of 87% gives 95.7% before rounding. Reopening does not increase it again. |

## Production

| ID | Site | Action | Expected result |
|---|---|---|---|
| 13 | Distillery | Fit Factory jobs +50%. Supply crops, water, power, transport and output space. Compare 100 and 150 equally productive workers. | 100 workers can achieve the original rate. 150 can reach 150% under ideal conditions. Empty jobs add no output. |
| 14 | Coal mine | Check Test jobs +100% separately. Keep the mine running with free storage and steady staff. Record production per workday and stock flow before, during and after Raw coal +50%. Wait for the average to stabilize each time. | Job maximum 220 → 440. With only the coal part and equal conditions, workday output and stock gain rise by 50% and return to baseline after removal. The 4.2 → 6.3 coefficient is before deposit quality and productivity. |
| 15 | Small water treatment | Try Test jobs +100%, then Chemicals -50% alone. Keep water quality, supply and settings fixed. | 5 → 10 jobs. The original half-staff limit remains. Chemical coefficient 0.05 → 0.025. The part leaves water balance and quality rules unchanged. |
| 16 | Small sewage treatment | Try Test jobs +100%, then Chemicals -50% alone. Compare equal throughput. | 10 → 20 jobs. Extra staff can raise output with sufficient flow. Chemical coefficient 0.032 → 0.016. Check inlet and outlet volumes. |
| 17 | Coal power plant | Use powerplant_coal. Try Test jobs +100%, then Power plant coal -50% alone at equal grid demand. | 20 → 40 jobs. Power retains the original half-staff limit. Coal coefficient 1.2 → 0.6. Compare coal per unit of power. |
| 18 | Clothing factory | Try Clothes output, then Fabric use alone. Compare identical working intervals. Repeat with low fabric stock. | Output per unit of work ×1.10 or fabric use ×0.75. No negative stock or extra output with no supply. |
| 19 | Coal processing | Fit Timed electricity. Compare the same operating time and load. | Timed recipe electricity ×0.80. Other electrical loads can change the total reading. |

## Waste and pollution

| ID | Site | Action | Expected result |
|---|---|---|---|
| 20 | School and brick residence | Test New waste -50% and New waste off separately at each building. Use equal occupancy. Stop collection briefly. Include nearby stands. | The affected new waste is halved, then zero. Existing waste stays. After removal new waste resumes. Check each source separately. |
| 21 | Clothing factory and coal processing | Fit Waste reduction at each site. Record bin and stand changes at equal production. Exclude collection and module removal. | New production waste ×0.50. Existing stock is unchanged. Check that collection works after the test. |
| 22 | Iron mine and coal mine | Try Air pollution -50% at iron and Mine dust filter -25% at coal. Keep production equal. Check new emissions over equal periods. | New source amounts ×0.50 and ×0.75 respectively. Map color alone cannot confirm a numeric result. Mark unmeasured values Blocked. |
| 23 | Clothing factory | Fit Air filter. Compare a distant control at the same rate. Remove the filter. | New source pollution ×0.50. Existing pollution does not disappear. Removal restores the source rate. |

## Utilities

| ID | Site | Action | Expected result |
|---|---|---|---|
| 24 | School and brick residence | Fit Water use and Sewage output separately. Use equal occupancy. Check inlet and outlet changes. | The selected quantity ×0.75. Reduced water use can also affect sewage. The sewage part alone must not reduce water demand. |
| 25 | School and brick residence | In winter fit Indoor heat demand. Compare tank levels and room temperature with a matched building at full and partial supply. Remove the module and allow the tank to refill. | The network target and indoor requirement use ×0.75. The game controls withdrawal. Compare temperatures after several updates. Check the extender for hook failures. |
| 26 | School | Try Lighting electricity at night and Living electricity separately. Keep activity and occupancy constant. | The selected electricity component ×0.75. A meter that shows only total demand cannot prove the component ratio. |

## Cargo

| ID | Site | Action | Expected result |
|---|---|---|---|
| 27 | Open warehouse and road cargo station | Check the extender for hook failures. Try each direction separately with the same truck and cargo. Repeat at full and partial power and with limited free space. Compare a matching and an excluded resource or family. | The selected station factor increases by 25%. The game controls the gain at partial power. The other direction and excluded cargo stay unchanged. Vehicle and building stock balance. |
| 28 | Open warehouse and road cargo station | Use Loading electricity and Unloading electricity separately. Match the truck, cargo and transfer rate. | Only the selected electrical component ×0.75. Check the amount transferred. |
| 29 | Large container storage | Fit Whole object transfer +25%. Load and unload identical containers. | Both station factors increase by 25%. Check progress at full and partial power. Each object moves once. Contents and ownership remain correct. |
| 30 | Large gravel cableway terminals | Use Loading speed at the loading end and Unloading speed at the unloading end. Test each end separately. | Selected increment ×1.25 once. Cabin and terminal totals balance. No change to cabin capacity. |

## Recovery

| ID | Site | Action | Expected result |
|---|---|---|---|
| 33 | World change | Keep a module in MBF-01. Load a second disposable world with an identical building. Return to MBF-01. | No module crosses between worlds. The first world retains its saved installation exactly once. |

## Restore normal play

Keep the disposable saves separate. Close the game. Run this command in PowerShell 7 from the framework checkout.

```powershell
./scripts/field-test.ps1 Restore
```

The script restores the original INI from `tesmioloader/mbf-field-test/original.ini`. It moves the four test items to a private archive under `tesmioloader`. It stops if the active INI has changed. Keep any later edits separately before you restore the saved settings. Use `./scripts/field-test.ps1 Check` to validate the examples. Use `./scripts/field-test.ps1 Install` for another session after restoration.

These cases do not cover custom DLL callbacks, construction orders, or every native code path. See the [full release checklist](release-0.6.1.md) for additional tests.
