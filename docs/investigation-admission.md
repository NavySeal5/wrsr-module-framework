# Admission and capacity displays

This report records the investigation before implementation. See the [people guide](native-people.md) and [storage guide](native-storage.md) for current coverage.

31 December 2026. Static review of game 1.2.0.9, Steam build 26953348. The installed executable SHA-256 matched the private index for `3eb4649c01c6`. Addresses are hexadecimal RVAs. I checked the [existing hooks](native-people.md), the relevant indexed instructions and the short dispatcher missing from the index. No game test ran. This review adds no hooks.

## Housing

A residence has two sources for capacity. The building stores the live value in its first store at +970, then +8C. The definition has its own value at +3A8, then +8C. The framework adjusts selected reads. It leaves both fields unchanged. The loops below count occupants without a +C8 link. Preserve that rule. Counting every entry can give a different result.

| Operation | Evidence | Consequence |
| --- | --- | --- |
| Existing searches | 8718C1 and 871EA1 read integer limits. Six reads at 8769CB through 877037 compare floating point limits. | The framework covers these eight reads. They cannot establish coverage of all moves. |
| Paid immigration | The type 2 branch at 7346DE counts occupants at 73470C–73477A. The USD option reads definition capacity at 734E82 and 735018. The ruble option uses 735376, 735503 and 73571F. The expert option uses 735AB5 and 735C4D. | All seven reads use the original limit. The later tests gate the purchase and creation calls. A bonus can leave new places inaccessible. A reduction can still permit a purchase above the new limit. |
| Manual move | 2D5A14 checks type 2. 2D5A56–2D5AB2 counts destination occupants. 2D5AB4–2D5AC9 rejects a full destination. 2D5B17–2D5B3F calculates remaining places before the batch limits and calls at 2D5C1B and 2D5C99. | Both checks need the same adjusted limit. Keep the existing batch and subtype rules. |
| Other relocation searches | The type 2 branch at 181B33 checks candidates from the local list at +CA8 at 181DDD and 181FA8. The wider search uses the world list at +11BB8 at 1821E5 and 1823C3. There are calls to 87DCC0 at 181FD7 and 1823F1 and to 87E180 at 18243F. | All four reads use the original limit. Verify the triggering action before assigning these paths to a specific population event. |
| Demolition check | 3CC42F, 3CC545 and 3CC656 call 178C00 near the demolition confirmation. The helper passes the source and a required count to 178CE0. The search skips the source and subtype 1. It subtracts the number of free places in other eligible homes at 178E21–178E45. | The check can disagree with the actual relocation search. Compare both before changing this gate. |
| Population creation | 17535D selects type 2 and excludes subtype 1. 17539C–1753AB multiplies capacity by a percentage before creation calls at 1754B5, 1754F5 and 17565E. | Check when this path runs and whether the site already has an inventory. Do not retroactively generate residents. |
| Housing window | 721125 calls 79E790 for type 2. 7A0E64 supplies the adjusted capacity. The selection at 7A0E8A–7A0E97 can use the actual filtered list count instead. | Keep actual counts on filtered views. |
| Other readouts | Mode 8 at 4CB4B0–4CB55A computes free places for completed type 2 buildings. 7EC48F and 7EC6E9 divide two positive values by housing design capacity. | The free-place calculation still uses the original value. Identify the visible control and confirm whether the ratios describe a particular site before changing them. |

## Passenger stations

The existing four checks are in four separate search functions. They subtract the present list at +BC0 from the integer design limit. Only the first check also subtracts the list at +C08. The purpose of the second list needs confirmation before any change to occupancy accounting.

| Search entry | Adjusted capacity read |
| --- | --- |
| 865F70 | 867DA9 |
| 868900 | 869099 |
| 869C40 | 86ABEA |
| 86B820 | 86DB1E |

The vehicle passenger loops at 6BF69E and 6BFB6B call 872E20. This routine calls 865E70 at 872EB8 or 872ED7. A targeted `dumpbin /disasm:nobytes /range` check of 865E70–865F6F confirmed that the dispatcher can select any of the four searches or reject the request. The passenger state affects this choice. The vehicle paths can therefore reach checks that the framework already covers. The searches can also choose other destinations. A direct call alone cannot prove that each trip checks a station limit.

The type 1 branch at 86F2CD–86F2F3 adds an entry to +BC0. This branch has no local capacity test. Do not reject an insertion here without checking the earlier decision, any reservation and the removal from the source vehicle. A late refusal can leave the passenger in an inconsistent state. Test simultaneous arrivals and a reduction while passengers are in transit.

The ordinary station window at 7211CB calls 80A180. At 80ADED–80AE46 it compares the combined lengths of +BC0 and +C08 with the original definition capacity multiplied by 0.95 and truncated to an integer. The coefficient at 9514C8 was checked in the installed executable. The comparison uses **greater than**. Another flag can also select the message at 80AE82, text ID 718. A station with a base limit of 100 and an adjusted limit of 150 can thus trigger the occupancy branch at 96 instead of 143. This is a display threshold. The separate list at 80B175 filters actual people by category. The review found no independent capacity field for each category here.

The cableway subtype uses a separate window. The parser identifies it at 12834C–128363. The branch at 72116F–72118F calls 8078F0 for subtype 20. The list at 80907E counts people. A corresponding warning threshold there remains unconfirmed.

## Implementation and owner checks

1. Use one effective site limit for the seven immigration reads and both manual move reads. Preserve the game's original counts, payment checks and batch limits. Test an ordinary home one place below, at and above both the original and modified limits. Check balances after refused purchases.
2. Check local and wider housing searches, the demolition check and the free-place display together. Verify which searches handle young adults and automatic moves. Test subtype 1 separately. Remove a bonus while the house is full. Existing occupants must remain. Save, reload and repeat.
3. At a station, change only the warning threshold after identifying the site. Keep the user filters and actual passenger counts. Test walking arrivals, normal and forced transfers, two vehicles at once and cableways. Record both lists before selection and after insertion. Repeat with a reduced limit. Only add an admission check if a trace confirms a missing decision.
