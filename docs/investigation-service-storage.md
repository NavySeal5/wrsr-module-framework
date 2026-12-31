# Service, storage and living quality

This report records the investigation before implementation. See the [people guide](native-people.md) and [storage guide](native-storage.md) for current coverage.

Static review, 31 December 2026. All addresses are hexadecimal RVAs in SOVIET64.exe 1.2.0.9, Steam build 26953348. The local SHA-256 matched the private index 3eb4649c01c6. No game test ran. These are findings for the next implementation. No new hooks are active.

## 3 and 5. Service admission and displays

The game uses three different quantities. Keep the current number of visitors, the current ability to serve them, and the maximum at full staffing separate.

| Calculation | Evidence | Action |
| --- | --- | --- |
| Current service capacity | The existing reads at 18ABDB, 1965E3 and 1982FE feed the results at building +DDC at 18AC90, 196648 and 198322. Staffing and utility factors can reduce the result. | Test these paths with full and partial staffing. |
| Admission | 8662A0–8662BD compares the visitor list count with the integer value at +DDC. 868DA3–868DBE subtracts the visitor count from that value. | These paths can already receive the adjusted value. Do not apply a second bonus. Confirm which building types reach each path. |
| Current and excess visitors | 75CE77–75CF7C and 75FC40–75FD49 read +DDC, split the list count into served and excess visitors and pass the calculated limit to the display. | Compare the labels with actual visits before adding display hooks. |
| Percentage | 375518–37556B divides +DDC by the original worker maximum times the original service ratio. | Use the matching full-staff denominator if the label means utilization of the modified building. For 10 workers and a change from 10 to 15 places per worker, a full building can otherwise report 150% of the original capacity. Confirm the label in the game. |
| Prison selection and display | The parser maps PRISON to 4C at 1279B8–1279CF. 871234–8712F7 selects among prisons. It subtracts occupancy from current workers times the original service ratio, then divides by the original full capacity. 720E82–720E98 calls the prison window. 770EAA–770F8F formats occupancy and the original full capacity. | If prisons are eligible, update the score and the label together. Use actual workers for current capacity. Keep the occupancy count. Test a decrease below occupancy. |
| Other design calculations | 7ECF8D–7ECFC1 formats the product of two definition fields. 155E07–155EA0 combines occupancy and staffing ratios. 4ACB10–4ACC4D computes a separate quantity at +10B8 from temperatures and population limits. | Check the context and intended unit first. Keep a design-only view independent of installed modules. |

### Why the other divisors differ

The two reads at 875313 and 8753BD supply divisors at 875327 and 8753CC. Both branches add the calculated amount to a person record at +734 and a balance at +5B0 or +5A8. The game has already compared attendance with +DDC at 875297–8752B4. A change to this divisor would change the amount credited per transaction. It would not add admission places.

The same account pattern occurs in seven more pairs. The service value reads are 18B23A/18B31F, 19C72B/19C7FC, 19D2C8/19D3AA, 19DAEB/19DBBC, 19E89B/19E995, 1EE318/1EE3FA and 1EE70B/1EE7ED. The balance fields also occur in [paid immigration](investigation-admission.md). Keep these calculations separate from slot effects. A larger divisor can reduce a payment.

The reads at 1D5D35 and 1D5E69 also use the nominal ratio. These paths calculate customer and lighting electricity demand. See [electricity](native-electricity.md). Do not apply another slot multiplier there without a separate decision on energy use.

## 4. Storage capacity in the building window

The following notes describe the former capacity investigation. The game controls all storage limits.

For example, 79274A–792797 selects a record from the building store list at +970 with a stride of E0. 792988–7929EB passes it as the third argument. 73CE38 keeps that record in R15. The window can also use other sources. At 74740C–747416 the caller uses a different collection before the call at 74767D. Check ownership on each call.

| Reads of store +8C in 73CDB0 | What the code does |
| --- | --- |
| 73D244, 73D657 | Divide amounts by capacity times the resource conversion factor. Both loops can use either row +8 or row +C. |
| 73F0D4, 73F191, 73F37B | Compare thresholds, divide the capacity into steps and calculate a resource limit from capacity, conversion and allocation. |
| 7403A3, 74083C, 741942 | Read capacity, test for zero and read the class conversion during the resource display. Some branches handle waste. |
| 744E09, 745375, 745471, 7454FD, 745553 | Select step sizes, convert amounts to fractions and calculate changes. The path at 745528 writes a value. Treat this section as an interactive control. |

**Decision.** Leave all storage calculations and display controls to the game. Capacity changes would also require support for distribution offices.

Other paths need separate classification. For example, 7CA32F, 7CA557, 7CAF63 and 7CB2C0 occur in a window with waste operations. The two-row ratios at 771BE1 and 79F815 check specific resource identities. A matching offset alone is insufficient. No evidence yet establishes full coverage of distribution office decisions or every logistics display.

**Owner check.** Use two identical stores. Raise one from 330 to 412.5 units. Check the numeric maximum, bar, allocation steps and deliveries for one resource and a shared store. Apply different conversion factors. Close the window and compare deliveries. Remove the bonus with 360 units in stock. No new deliveries should fit. Withdraw 40 units and check that 10 units fit. Repeat after a folder save and reload. Check that opening a window does not change stock or existing allocations.

## 7. Living quality

Remove 87301A from the list of missing residential reads. Both direct callers at 6BF69E and 6BFB6B pass the world object A1EF20 as the first argument to 872E20. At 872E3E the routine saves this argument in RSI. The branch at 87301A therefore reads world +EB4. It uses a vehicle type, a distance factor and a balance update. Applying a housing module to this path would change an unrelated calculation.

The existing residential paths use the building. For example, 8783B1–8783BD obtains the building and its definition before 878406 reads +EB4. The window uses 7A2508. Check both values after wear, repair and module removal. No additional housing change follows from 87301A. Other possible uses require independent evidence of the object type.
