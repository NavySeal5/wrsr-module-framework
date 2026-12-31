# Native lookup benchmark

Build `mbf_native_lookups` in Release mode. The executable takes one site count from 1 to 10000.

```powershell
cmake --build --preset Release --target mbf_native_lookups
./build/Release/mbf_native_lookups.exe 1000
```

The [benchmark](../benchmarks/native_lookups.cpp) creates synthetic records. It uses the native identity, lifetime, inventory and effect lookup functions. A test host accepts the field reads. It cannot install game hooks. The timings exclude game simulation, display work and loader memory checks.

The first run uses empty buildings. The second uses the same buildings with one installed desk at each site. A desk increases the worker count from 100 to 125 and the service ratio from 4 to 6. The program checks the sum of all results and returns a failure code if a check fails. The third run removes the desk from each building. The program checks that the two empty cases skip the loader checks for the building lifetime. The first lookup with equipment creates the snapshot. Each warm measurement uses 50 passes.

## Unrelated requests, 31 December 2026

The program now also checks lighting, factory production and loading. The desk has no effect on these requests. The program checks that they use the original amounts and skip the lifetime reads. After the first installation it checks that the next empty site retains its worker count without a lifetime read.

The table gives median times in nanoseconds per call for five Release runs of `./build/Release/mbf_native_lookups.exe 1000`. This fixture has no external production source, initial equipment or special base production. The system load varied during the measurements.

| State of 1000 sites | Effect lookup | Worker limit | Service calculation | Lighting | Production | Cargo |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Empty | 7 | 11 | 11 | 10 | 20 | 16 |
| With desk | 2192 | 2764 | 3008 | 10 | 15 | 16 |
| After removal | 6 | 11 | 9 | 7 | 20 | 17 |

A separate temporary test compared worker reads in the same process with the same Release objects. The comparison path read the worker data and did a general site lookup without the republic check. For empty sites the median fell from 97 to 12 ns. After removal it fell from 263 to 10 ns. With a desk, the medians were 2978 and 2845 ns. The comparison used five runs. Use an in-game test to measure frame rates.

## Empty buildings and prepared modifiers, 31 December 2026

The table gives median times in nanoseconds per call for five Release runs of `./build/Release/mbf_native_lookups.exe 1000`. The service calculation reads the worker limit and the service ratio.

| State of 1000 sites | Effect lookup | Worker limit | Service calculation |
| --- | ---: | ---: | ---: |
| Empty | 56 | 93 | 86 |
| With desk | 946 | 1173 | 1276 |
| After removal | 137 | 160 | 144 |

A separate allocation check used 14 synthetic buildings and counted calls to C++ `operator new`. The repeated service calculation with a desk used approximately 4 allocations per call. The earlier build used approximately 28. The empty lookup used zero allocations before installation and after removal. In-game frame times require a separate test.

## Earlier service calculation measurements

The service calculation now uses the same immutable snapshot for the worker count and the service ratio. The next call reads the site again. This permits a module or condition change between calls.

| 1000 sites | Previous median, ns per pair | Shared snapshot median, ns per pair |
| --- | ---: | ---: |
| Empty | 2697 | 1473 |
| With desk | 6435 | 3828 |

These are five interleaved runs per version on the local Windows development machine. The comparison used standalone MSVC Release builds of the benchmark, people adapter and service adapter with the same remaining project objects. The results describe one helper call. They do not predict frame time.

## Automatic integrations, 31 December 2026

MBF 0.6.1 at e8abb4c with local changes. These are synthetic Windows Release tests. The tables give medians of three process runs. Each run uses 50 passes for warm calls. The tests exclude rendering, disk saves and the game simulation. A provider update can occur at a different frequency from a rendered frame.

Build with `cmake --build --preset Release --target mbf_native_lookups mbf_provider_sites`. From `build/Release`, run each executable with the site count as its first argument. Run the sizes in ascending, descending and ascending order.

### Native calls

Times are in nanoseconds per call. The worker and service columns use an installed desk. The empty and removed columns measure worker limits without that desk.

| Buildings | Empty | Worker | Service pair | Removed | Unrelated lighting | Unrelated production | Unrelated cargo |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 100 | 7.5 | 994 | 1,105 | 7.3 | 6 | 12 | 9 |
| 1,000 | 7.2 | 1,147 | 1,296 | 7.3 | 6 | 12 | 9 |
| 5,000 | 7.2 | 2,059 | 2,259 | 7.2 | 6 | 13 | 9 |
| 10,000 | 7.3 | 2,085 | 2,295 | 7.2 | 6 | 13 | 9 |

The first lookup with a desk took 13.5 to 15.0 microseconds per building. At 1,000 sites the warm effect lookup took 0.95 microseconds. The separate slot validation benchmark took 265 ns for 100 checks, using the median wall time of five runs.

### Provider updates

Each site has one meter with two counters. Times cover all sites. Capture creates an inventory image in memory. Private memory includes the process heap and cached snapshots. Figures are approximate.

| Sites | Initial binding, ms | Update, ms | Capture, ms | Image bytes | Private memory increase, MiB |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 100 | 0.73 | 0.20 | 0.22 | 24,104 | 1.0 |
| 1,000 | 7.09 | 1.96 | 1.90 | 241,905 | 9.4 |
| 5,000 | 37.51 | 15.54 | 11.35 | 1,213,905 | 42.6 |
| 10,000 | 76.18 | 32.73 | 24.86 | 2,428,906 | 84.7 |

For a separate comparison, keep the same rating effect and use zero, one or both counter bindings in separate copies of the package. Rotate the test order over three runs. With no counters, an unchanged inventory took less than 0.001 ms per update. At 1,000 sites one counter took 0.80 ms and two took 2.06 ms. At 10,000 sites the times were 15.57 ms and 32.27 ms.

A second comparison kept both callbacks. A temporary copy of the example provider read the state and rate and checked the result without writing it. At 1,000 sites the median fell from 1.93 to 0.42 ms. At 10,000 it fell from 32.60 to 13.66 ms. This comparison includes differences in state size and access. It cannot isolate encoding alone. Each changed binding currently copies and encodes the module state in `Live::invoke`. Check this work first during optimization. Keep callback failure isolation and save consistency.

### Repeated installation and reload

From `build/Release`, run `./mbf_provider_sites.exe 1000 100` and `./mbf_provider_sites.exe 250 1000`. The second argument selects the number of cycles. Each cycle advances one day in 16 steps, captures all sites, clears the grid, restores it, checks the two counter values and compares the complete inventory image. It then removes and reinstalls each meter.

- 1,000 sites passed 100 cycles in 9.27 s. The last five samples showed 10,620,928 private bytes.
- 250 sites passed 1,000 cycles in 24.31 s. All samples from cycle 200 through cycle 1,000 showed 3,371,008 private bytes. Each sampled image had 60,404 bytes.

These memory samples showed no continued growth after warmup. They do not exclude leaks in other workloads.

## Faster updates and lookups, 31 December 2026

Repeated the [automatic integration benchmarks](#automatic-integrations-31-december-2026) with the same fixtures, size order and three Release runs. The previous DLL had hash prefix 69975CDD. The new DLL has prefix E5D2FEE9. The benchmarks link the corresponding Release objects. The two sets ran at different times under variable system load. Figures are medians. These tests do not measure frame times.

| Buildings | Two counters per building, ms per update | Worker limit, ns per call | Service pair, ns per call | Warm effect lookup, ns per call |
| ---: | ---: | ---: | ---: | ---: |
| 100 | 0.198 → 0.027 | 994 → 333 | 1,105 → 514 | 820 → 221 |
| 1,000 | 1.957 → 0.355 | 1,147 → 436 | 1,296 → 553 | 948 → 234 |
| 5,000 | 15.538 → 6.247 | 2,059 → 1,286 | 2,259 → 1,628 | 1,375 → 301 |
| 10,000 | 32.731 → 10.597 | 2,085 → 1,346 | 2,295 → 1,565 | 1,413 → 512 |

At 10,000 sites, initial binding took 83.79 ms compared with 76.18 ms before. Capture took 27.75 ms compared with 24.86 ms. At 1,000 sites, the same measurements went from 7.09 to 7.44 ms and from 1.90 to 2.55 ms. Capture size stayed the same at every tested scale. The site lookup table reserves 512 KiB on x64. The identity table also retains each tracked building's placement and anchor.

The update list keeps active bindings in module order until the next inventory revision. A single write to an existing value of the same type and size can update its saved bytes after the callback succeeds. The framework rebuilds the frame for structural changes, multiple distinct fields or a version change. Callback frequency and save format stay the same.

Both repeated installation tests passed. The 1,000-site test completed 100 cycles and the 250-site test completed 1,000 cycles. Each reload checked both counters and the complete captured inventory. The tests ran during static analysis, so their times are excluded from the comparison.

## Mixed population, 31 December 2026

Run `./build/Release/mbf_native_lookups.exe 10000 --mixed`. The test equips every tenth building with one desk. All 10,000 buildings have the same eligible design. The desk affects worker and service checks. The benchmark measures the same 9,000 empty buildings before installation, with 1,000 desks active, after opening the empty building views and after removal of all desks. Each run also measures the full interleaved population and the 1,000 equipped buildings separately.

Medians of seven Release processes. Each timed helper uses 50 passes after initial lookup. The last column is the median of the two helper times added within each run for the indicated population. The helper loops run separately.

| Population | Worker limit, ns per building | Service pair, ns per building | One call of each, ms per pass |
| --- | ---: | ---: | ---: |
| 9,000 empty, no desks anywhere | 6.9 | 7.5 | 0.129 |
| 9,000 empty, desks elsewhere | 120.9 | 123.1 | 2.197 |
| 10,000 interleaved, including 1,000 desks | 158.1 | 172.0 | 3.332 |
| 1,000 equipped only | 424.2 | 532.3 | 0.957 |
| 9,000 empty with inventory records, desks elsewhere | 69.8 | 70.5 | 1.262 |
| 9,000 empty after all desks were removed | 6.9 | 7.6 | 0.131 |

The paired increase for 9,000 empty buildings was 2.067 ms per pass, with a range of 1.976 to 2.273 ms. The reference uses the same helpers with MBF loaded. This test cannot determine the game call frequency or frame cost. Separate population timings need not sum to the interleaved result.

The empty checks returned 100 jobs and a service ratio of 4. No empty site required a full lifetime check. With desks elsewhere, the framework must check the profile and find each site. A missing store requires a map search. An existing empty store can use the site cache. Unrelated lighting, production and cargo calls stayed near 6, 13 and 9 ns each.

## Unmatched designs, 31 December 2026

Run `./build/Release/mbf_native_lookups.exe 10000 --split`. Each group of ten buildings contains one equipped factory, two eligible empty factories and seven factories without a registered profile. All use the same native type and base values. This models the result of selector matching at startup. The timed calls do not run the selectors. There are two designs and one registered profile.

Medians of seven Release runs with 50 warm passes per helper. The combined column uses the median of each run's sum of the two helper times across the stated population.

| Population | Worker limit, ns per building | Service pair, ns per building | One call of each, ms per pass |
| --- | ---: | ---: | ---: |
| 7,000 unmatched before installation | 6.4 | 7.1 | 0.095 |
| 7,000 unmatched with desks elsewhere | 41.6 | 43.3 | 0.595 |
| 2,000 eligible empty | 139.2 | 139.6 | 0.557 |
| 1,000 equipped | 428.9 | 537.3 | 0.968 |
| 10,000 interleaved | 107.1 | 119.6 | 2.280 |
| 7,000 unmatched after removal | 6.5 | 7.1 | 0.095 |

The paired increase for the 7,000 unmatched buildings was 0.500 ms per pass (range 0.494 to 0.523 ms). The reference uses MBF with no active desks. Unmatched sites kept their original values and skipped lifetime checks. The profile lookup returns before the store search. Separate timings can differ from the interleaved pass. The game call frequency and frame cost remain unknown.

## Multiple modules per building

Run each command seven times. Change the starting count each round.

```powershell
./build/Release/mbf_native_lookups.exe 10000 --split 1
./build/Release/mbf_native_lookups.exe 10000 --split 3
./build/Release/mbf_native_lookups.exe 10000 --split 6
```

All three cases use the same six slots and six available modules. Each case has 7,000 unmatched buildings, 2,000 eligible empty buildings and 1,000 equipped buildings. One module changes worker and service limits. Three modules also change water and sewage. Six also change heat demand, pollution and solid waste. Pollution and waste use the effect calculation only. The test excludes deposit operations, resource filters, multiple modifiers on one property and custom DLL callbacks.

The table gives median times in ms for 1,000 equipped buildings. The first lookup includes preparation of the effects after installation. The benchmark measures this group before the mixed pass. Each subsequent value uses 50 passes. The last two columns sum the separate call times within each run before taking the median. The last column includes the worker and service calls.

| Modules | First lookup | Repeat lookup | Worker and service | All active calls |
| ---: | ---: | ---: | ---: | ---: |
| 1 | 16.54 | 0.256 | 1.007 | 1.007 |
| 3 | 28.56 | 0.256 | 1.048 | 1.874 |
| 6 | 48.80 | 0.260 | 1.061 | 3.408 |

For the 2,000 eligible empty buildings, the worker and service calls took 0.563 to 0.567 ms across the three medians. After the panel created empty inventory records, the same calls took 0.296 to 0.301 ms. The current site cache retains successful searches only. The difference gives a reference for a test that caches failed searches.

For all 10,000 buildings together, the worker and service calls took 2.354, 2.371 and 2.383 ms. The full sets of two, four and seven calls took 2.354, 4.444 and 7.824 ms. The game can request each property at a different frequency.

## Six performance changes

Build the Release target and run the applicable command three times per change.

```powershell
cmake --build --preset Release --target mbf_native_lookups
./build/Release/mbf_native_lookups.exe 10000 --split 6
./build/Release/mbf_native_lookups.exe --cargo
./build/Release/mbf_native_lookups.exe --recipe
```

The population has 7,000 unmatched buildings, 2,000 eligible empty buildings and 1,000 buildings with the same six modules. The table gives median times in ms. The two lookup columns apply to the 1,000 equipped buildings. Each other column gives the sum of seven separate checks per building in that group. The mixed pass includes all 10,000 buildings. The program measures each group separately. Do not add the columns.

| Version | Empty | First lookup | Repeat lookup | Equipped | Mixed |
| --- | ---: | ---: | ---: | ---: | ---: |
| Original | 1.946 | 48.740 | 0.251 | 3.285 | 7.941 |
| 1. Empty site index | 0.679 | 48.265 | 0.246 | 3.226 | 6.179 |
| 2. Direct lookup | 0.775 | 60.477 | 0.188 | 2.810 | 7.074 |
| 3. Numeric keys | 1.437 | 81.687 | 0.269 | 2.182 | 7.261 |
| 4. Shared effects | 0.790 | 6.250 | 0.186 | 1.410 | 4.371 |
| 5. Cargo rates | 0.743 | 6.386 | 0.184 | 1.386 | 4.454 |
| 6. Combined reads | 0.743 | 6.324 | 0.182 | 1.364 | 4.257 |

The time for an unchanged lighting check varied from about 5 to 11 ns across runs. System load can affect the measurements. The differences between adjacent rows include this variation. The first direct lookup version still made a temporary copy of the building identifier. That version took 0.243 ms per repeat lookup pass. The final direct path compares the identifier in place. If it cannot confirm the identity, it uses the standard lifetime check.

### Separate operation tests

Each time is the median of three runs. The seven checks above do not include these operations.

| Operation | Before, ns per operation | After, ns per operation | Change |
| --- | ---: | ---: | ---: |
| Cargo calculation, step 5 | 6332.88 | 57.60 | 99.1% less time |
| Staff selection, step 6 | 355.36 | 218.20 | 38.6% less time |
| Six recipe rows, step 6 | 961.81 | 515.05 | 46.4% less time |

- The [cargo test](../benchmarks/cargo_lookups.hpp) checks 100,000 transfers per run. It includes resource and family rules, overlapping rules, no match, water, sewage, waste and vehicles. It starts with prepared effects. It excludes building identification and the native transfer. A direction with more than 128 prepared rates or 256 rules uses the full calculation.
- The staff test checks both limits and a selection of 80% in the building window. It measures the read operations for a click. It excludes rendering.
- The [recipe test](../benchmarks/recipe_lookups.hpp) checks 200,000 results per run. It uses one design from 1,000 available designs. It checks outputs, regular and timed inputs, and electricity in both directions.

### Cache limits

The site index can reject an empty bucket. When sites share a bucket, MBF checks the full site key. Dynamic capacity still requires a fresh check. Each profile can retain up to 512 keys for shared effects. A key contains the active counts after MBF applies the building conditions. The cache keeps weak references. Each building keeps its inventory and behaviour state. A change to registered modifiers clears the prepared data.

These offline tests do not measure frame time, hook frequency, game simulation or custom DLL callbacks. Buildings with different active module combinations can require separate calculations.
