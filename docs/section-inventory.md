# Building window section inventory

This report applies to the [inspected executable](native-sections.md). Addresses are hexadecimal RVAs.
The [call list](section-calls.csv) contains direct call sites, not building counts.
A section can have many labels. A label, a warning or a button alone does not establish a separate section.

## Complete sequence in 72AC60

These are all six content calls in this routine, in code order. Conditions can skip a call.
The other calls to 45C20 record boundaries. There is no loop over registered section types here.

| Call | Function | Content | Expansion evidence |
|---|---|---|---|
| 72ACA5 | 7AF980 | Assigned distribution offices | Calls the assignment list at 7A3EA0. It uses +2FB. |
| 72ACD0 | 7B2820 | Building maintenance, wear, reconstruction and machine replacement | Shared toggle at 7B2957 |
| 72AD04 | 7B2580 | Internal garbage container stand | Calls storage at 7B276E |
| 72AD90 | 7388E0 | Electricity, voltage, wattage, interior and hot water temperature | Local toggle at 7399BF |
| 72AE7F | 72AED0 | Water and sewage, pressure, flow, quality, pollution and filling | Local mode change at 72B05F |
| 72AEAF | 7E0940 | All related vehicles and related lines, including vehicle groups | Two header calls and nested lists. Requires window+24C equal to 2 on this path. |

## Other uses of expandable controls

The following table accounts for all 27 direct calls found to 72AAF0. Each address is a call site.
Some entries also appear in the shared sequence above. The names describe the surrounding controls.
The final three belong to the line interface. They do not establish that a building can display the line editor.

| Calls | Content |
|---|---|
| 73CF95 | Storage, including import, export and the internal garbage stand |
| 755DEB | Vehicles inside a building |
| 77A8CD, 77C6DE | Office tasks and individual connections |
| 77E573, 77EAD3, 780AAF | Wagons, rail office tasks and individual connections |
| 782065, 783AA9 | Forklift tasks and individual connections |
| 786584 | Winter maintenance priorities |
| 78ED97 | Launch pad entries in the space program interface |
| 797C3F, 7995F8 | Traffic light cycle settings and individual cycles |
| 7B2957 | Building maintenance |
| 7C083C | Vehicle for scrapping |
| 7E0B25, 7E0BC5 | All related vehicles and related lines |
| 7E2046 | Dynamic groups. Labels 1973 to 1977 and 3058 cover vehicles moving inside, waiting at stations, heading to the building, scheduled to visit, heading for fuel and inside the building. |
| 7E24F1, 7E2652 | Vehicles inside and vehicles heading to the building |
| 7E5B2F | Vehicles in the repair interface |
| 807ED0, 80900B, 809B9E | Cableway engine and system data, cabins in station and passengers |
| 8105CE, 811D1E, 8128F7 | Line stations, line detail and vehicles on the line |

### Additional local switches

These paths invert a byte after input. Verify the visible effect in the game. A switch can change a list view.
The same field can have different functions in different windows.

| State write | Context |
|---|---|
| 7A4110 | Assigned distribution, demolition or construction offices, or assigned farm |
| 7A4F0B | Crime cases, investigation and trial |
| 7A8C2D | Assigned fields, demolition jobs or construction jobs |
| 7AE236 | Sources of resources and workers, or office building management |
| 7E2AC7 | Vehicle and mechanism lists. The 28 call sites include vehicles for purchase, vehicles in storage, emergency services, police, forklifts, construction machinery, farm machines, ships, parked cars, rocket parts and cableway cabins. |

## What this means for Modules

All 68 direct calls to 72AC60 have a later candidate float store to +250 in a linear scan before the next return.
This does not prove that the store runs on every branch or that it sets the scroll limit.
At 7C861A, 7C90DE and 7C9D55 the caller draws additional sewage information before that store.
At 7D0709 the caller processes further layout data. The end of the shared sequence is not always the bottom of the window.

Four sites call maintenance outside the shared routine (79B0AB, 7E08AC, 7E8AC6 and 807849).
Parking also calls electricity directly at 7E08BF. Check coverage by building before choosing a single integration point.
Prefer a test at the end of the shared sequence. Check that later content moves with the cursor, including the sewage rows.
Keep unsupported windows unchanged.

## Method and limits

Read the mapped PE file with pefile and decode x64 instructions with Capstone.
Find direct relative calls by checking the instruction address plus five plus its signed displacement against the target.
Check nearby label loads against the English BTF table and the lookup through 8B1930.
Inspect writes to the window state near the known toggle fields and the separate water mode.
For the CSV, scan up to 2800 bytes forward from each shared call to the first float store to +250 or return.
Check the code again for a different build. Indirect calls, different implementations and other windows can contain additional controls.
No live click tests were performed for this inventory.
