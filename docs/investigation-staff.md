# Staff limits and the building window

Static investigation on 31 December 2026. Game 1.2.0.9, Steam build 26953348. The installed SOVIET64.exe SHA-256 matched the private index `3eb4649c01c6`. Addresses are hexadecimal RVAs. The checks used targeted searches of that index and reads of three floating-point constants from the executable. No game test ran. See [current coverage](native-people.md).

## Result

The base game stops counting work at the selected staff limits. The [factory hooks](../src/staff_recipe.cpp) now use the effective selections in both recipe paths for type 6. They retain the original design denominators. With 100 design jobs, 100 equally productive staff can reach 100% and 150 can reach 150% if the selection permits it. The game still applies the other staff requirement, supplies and operating conditions. Production effects apply separately.

## Where the values diverge

| Step | Evidence | Consequence |
| --- | --- | --- |
| Initial counts | The definition at building +318 has the original maxima at +A1C and +A20. 2F22E3–2F2300 copies these into building +DEC and +DF0. | The building holds selected counts. The same definition can serve many buildings. |
| Search | 86752A and 8670C0 subtract staff and reservations from the selected counts. 867655 reads the worker limit for a ratio. The framework adjusts these reads. | Keep subtraction of existing reservations. An expanded maximum keeps the selected fraction. A reduced maximum caps the count. |
| Assignment | 86F488–86F5AC reads both unadjusted limits, counts staff by citizen byte +94, checks the educated vacancy and compares staffing ratios. It writes the resulting role flag at +94. The recipe loops test the same flag at 18E7BE, 1EA3EC and 1EA56B. | The [role checks](../src/staff_roles.cpp) now use the same effective selections as the search. |
| Recipe | The two calculation paths compare the number already counted with +DEC and +DF0 at 18E87A and 18E7F1, and at 1EA43B and 1EA5BA. They skip the next contribution at the selected limit. | More arrivals alone do not add more work. The hooks change the limits for both staff types. |
| Save and load | 208DC1–208DD3 copies the two selections into the save record. 20D0ED–20D100 restores them. | A saved count above the design maximum can outlive a removed module. The current [limit function](../src/native_people.cpp) bypasses above-design selections. Do not write larger values into those fields without a recovery rule. |

## Production and staffing

The recipe dispatcher at 1EC7B0 has two paths. At 1EC82D it calls 1E9EC0 when both flags at context +9 and A9EC7A permit this. The other path calls 18E6B0 at 1ECA6A. The earlier call at 1EC92F does not compute the staff factor. A live trace must establish which path runs for each test.

- At 1EA713–1EA752, the game divides the weighted contribution of each applicable staff type by its original design maximum. With both types present, the lower ratio wins. At 1EA796–1EA79C the game limits this factor. The default ceiling is 1.0 from 1E9F5A–1E9F63. Type 11h can have a lower ceiling. Types 11h and 46h double ratios below 0.5 and use 1.0 at or above 0.5 before this limit. Constants at 951500, 95136C and 951838 are 1.0, 0.5 and 2.0. Other supply and operating factors still apply.
- At 18E927–18E995 the primary path divides by design maxima. The caller passes the upper bound at 1ECA60. The game applies it at 18ED16. The result feeds the production calculation at 1ECA83–1ECAA6.
- Schools use selected denominators at 1965C5, 196E88 and 197893. See [service capacity](../src/service_capacity.cpp).

## Specialized production

The shared staff routine at 18E6B0 also receives calls from 1CC71D for mines, 1E93B0 for treatment and 1ECA6A for power and heating plants. The [staff adapter](../src/staff_recipe.cpp) applies the selected limits to both roles. It raises a standard 1.0 ceiling only for factories, staffed mines other than woodcutting and sewage treatment plants.

- Power (11h), heating (46h) and water treatment (61h) double the ratio below 0.5 and reach the full staff factor at 0.5. The adapter retains the curve at 18EA64–18EA96. A lower selection can limit output. Additional workers cannot raise that curve above its native maximum. Weather, transfer and storage limits still apply.
- The alternate plant path uses the adjusted worker count at 1EA4FF as well as the contribution checks. The alternate treatment path calls 1E6280 at 1E9313. Its staff checks are 1E645A and 1E655A. Its conditional worker ratio uses 1E66EC. The adapter retains the native power and treatment checks.
- Wells and surface intakes (5Ch, subtypes 8 and 9) have a separate check at 1CA1AE. The adapter changes only the worker limit. The calculation at 1CA817–1CA836 still uses the original design denominator. An unstaffed well has no staff benefit. Woodcutting posts (7, subtype 4) bypass the mine recipe and keep the original staff calculation.
- See [recipe rows](native-recipes.md#mines-and-treatment-plants) for the separate resource effects.

## Controls and labels

The ordinary worker controls subtract at 73171B and add at 731D9B. They clamp at zero and the design maximum. Both paths recalculate the educated count at 731739–731768 and 731DBD–731DEC. The result is the integer part of the selected worker fraction times the educated maximum. Changing one maximum independently can therefore change both selections.

The separate controls at 7320E5 and 732394 require an ordinary maximum below one and a positive educated maximum. They change +DF0 at 732317 and 7325C7–7325E8. The control at 78A53F–78A561 instead caps +DF0 against +A1C and calls 1C53E0. Its purpose needs a separate trace. Do not classify it by field offset alone.

There are 32 direct calls to the shared formatter at 7A6140. Two confirmed callers, 77877E and 77891B, pass ordinary and educated counts respectively. The [caption hook](../src/native_people_hooks.cpp) verifies both arguments against the building. When the two roles have equal values, the caller distinguishes them for 30 direct design reads. Two other callers require a unique match.

## Owner test

In a disposable republic, compare two copies of a factory, a mixed-staff service building and an educated-only building. Test zero, partial, original full and expanded full selections. Record arrivals, roles, counted work, output and both captions. Include equal maxima with different modules, a reduction below occupancy, save and reload, module removal and package loss.
