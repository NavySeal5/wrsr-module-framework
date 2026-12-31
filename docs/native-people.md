# Workforce, service and living quality

The experimental adapter changes local values at 92 game instruction ranges. The framework selects it when a package requires one of the properties below. For a test, install the package, restart the game and use a disposable republic.

## What changes

| Property | Effect | Code |
|---|---|---|
| `mbf:worker_slots` and `mbf:educated_worker_slots` | Change the staff controls, vacancies, assignments, labels and contributions. | [Controls](../src/staff_controls.cpp), [roles](../src/staff_roles.cpp), [factory](../src/staff_recipe.cpp), [services](../src/service_staff.cpp) |
| `mbf:resident_capacity` | Change housing searches, paid immigration, relocation, demolition checks, initial occupancy and availability. | [Housing](../src/housing.cpp) |
| `mbf:passenger_capacity` | Change four station searches and the crowding warning. | [Station](../src/station_warning.cpp) |
| `mbf:living_quality` | Use current quality after wear in the citizen calculation and one display. | [People](../src/native_people_hooks.cpp) |
| `mbf:service_slots` | Change places per staff member. Use the adjusted full capacity for the overview calculation, prison selection and the prison label. | [Service](../src/service_capacity.cpp) |

## Staff and output

A type 6 factory with 100 design jobs and 150 selected jobs can reach 100% with 100 equally productive workers. With 150 such workers it can reach 150%. Both recipe paths use the original design counts as divisors. When both staff types are necessary, the lower ratio limits production. A job slot alone supplies no work. The game still applies supply and operating limits. Production modifiers apply separately. Staffed mines except woodcutting and sewage treatment plants can also exceed the original production limit. Power, heating and water treatment plants retain the original limit at half staff. For wells and intakes, only the staff contribution changes. See the [staff calculations](investigation-staff.md).

The game saves each selection within the design range. For an increase, multiply the saved count by the new maximum and divide by the design maximum. Round down. For example, 50 of 100 selects 75 of 150. A click can change the count by more than one. For a decrease, keep a lower selection and cap higher selections. The controls link educated staff to the selected fraction where the game links the two roles. Vehicle-derived controls for types 1A and 1C keep their original calculations.

The school draws its Teachers row separately. At 766A46 the [teacher hook](../src/native_people_hooks.asm) adjusts the selected and maximum teacher counts for display. It keeps the actual attendance, controls and saved selection unchanged. The other specialist windows that draw their own rows need separate checks.

The label at 7A61A7 checks the selected count and maximum against the building at window +240. The caller identifies 26 ordinary and four educated design reads. This resolves equal values for the two roles. For other callers, the adapter requires a unique match.

## Admissions and services

The housing checks use the design for paid immigration and the live candidate for relocation. Initial occupancy can change only if the site already has active effects. Float comparisons accept whole counts from 1 to 16,777,216. The game retains its payment calculations, actual occupancy and integer conversions. The station warning at 80AE1C keeps both lists and the original 95% test.

Sixteen service loops use the selected count for the applicable role. Schools, universities and hospitals retain both original staffing divisors. The game compares the actual work in each role with its original selection. The lower fraction determines how many specialist places the building can use. At full selection and normal productivity, a school with 13 workers, 13 teachers and 12 pupils per teacher has 156 places. A limit of 16 for only one role still gives 156. With 16 present in both roles, capacity reaches 192 before other game factors. The church calculation uses selected workers and the service ratio. Prison selection uses actual staff and occupancy. The calculation at 37552E uses the adjusted full capacity. Check which column shows this value in the building overview. See [T09](field-tests.md). Visitor admission still reads the current result at +DDC once. Transaction values and utility calculations retain their original divisors.

See the investigations of [workforce and output](investigation-staff.md), [admission and occupancy](investigation-admission.md) and [service and quality](investigation-service-storage.md). These reports distinguish direct reads of design values from paths that already receive the adjusted result.

## Evidence and limits

Addresses are hexadecimal RVAs in SOVIET64.exe, version 1.2.0.9, Steam build 26953348. The local SHA-256 was `3eb4649c01c6a4e01f86ace3bd8135d6359ec3774cf93e17ab69c0f1b65e6d28`. Each group checks its instruction signatures before installation. The framework checks seven groups separately. They control living quality, housing, passenger admission, crowding warnings, services, workforce and production staff. The warning requires passenger admission. Production staff require the workforce group. If the production staff checks fail, affected plants keep the original staff limits.

The adapter gets the active modules for each site. Only a staff control action writes the selection. The shared definition stays unchanged. A change to admission can affect the republic.

- The parser uses RBP +1AB0 as the definition base (131216). The building pointer at +318 refers to this definition. At 129CF5 and 129E02 the parser reads the two worker counts at definition +A1C and +A20. At 2F22E3–2F2300 the game copies them to building +DEC and +DF0. An absent staff category stays absent.
- The housing paths check type 2 and read building +970, then record +8C. The station paths check type 1 (126CFC–126D01 and 127292–1272A9). They read definition +3A8, then record +8C. The game compares or subtracts current occupancy after the read. A decrease can stop admissions. The adapter never removes an occupant.
- The game reads the service count at definition +A24 (129E34). The adapter rounds down to a whole person per staff member. It keeps the original value for invalid counts, a zero divisor or an unsafe integer product. The game applies its own staff factors and utility penalties. For example, 1965E3 uses two staff ratios and 19F06D uses an integer product for a church. The divisor at 875327 affects an account balance. Leave it unchanged for a slot effect.
- The game copies the nominal quality from definition +890 to building +EB4 at 2ECC3C–2ECC49. The routine at 1C0470 applies wear and other factors. The adapter uses the result each time to prevent repeated application of the same effect.

## Offline checks

`native_people::read` accepts copies from one site. Supply at least A28 bytes for the definition and EB8 bytes for a residence. The reader checks buffer sizes and values. It cannot verify the origin of a copy. `native_people::project` calculates the two staff counts, the service ratio and quality. This calculation can retain a fractional service ratio before the native conversion.

The tests use synthetic records. They check the original 33 paths after an incomplete installation and test the additional paths in separate executables. They cannot verify the game simulation.

## In-game checks for the owner

1. Compare two factories with the same asset. Check full, partial and zero selections, equal staff limits and module removal. Measure output at 100 and 150 workers. Check a school, a shop and a prison with partial staffing.
2. Fill a station and a residence. Reduce capacity. Check the existing occupants and the next admission after a departure. Repeat after module removal.
3. Check residential quality after wear and a maintenance reset. Compare the citizen result and the display.
4. Save and reload. Change republics and repeat on an identical building without modules. Record the loader version, other mods, DLC and any difference in performance.
