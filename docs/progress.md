# Development log

## Checkpoint 1

The owner accepted the offline feasibility review. TesmioLoader API 4 provides service publication and lookup in separate startup phases. Native equipment jobs, reliable building identity, persistence and construction still require in-game evidence.

## Phase 1 — Repository and build infrastructure

The public service header and CMake target establish the boundary for local consumers. The core includes an initial slot check for installation previews and later package validation. No game code runs during offline tests.

| Target | Acceptance check |
|---|---|
| `mbf_api_test` | Read a C table in C++. Reject missing or truncated tables and incompatible versions. Accept a larger compatible table. |
| `mbf_slots_test` | Check default and multiple slots, full capacity, invalid occupancy, zero requests and integer overflow. |
| `mbf_sdk_test` | Use the optional SDK header to test publication to a mock host. Check missing callbacks, short host tables and refusal by the host. |
| `offline_benchmark` | Measure candidate slot checks in an optional optimized build. |

### Verification

The Debug and RelWithDebInfo builds passed both offline tests. The Release build passed all three tests with `./scripts/verify.ps1 -Full -Preset Release`. Formatting and core static analysis passed. The stability command repeated the two offline tests twice. The benchmark command produced a JSON report. The local consumer compiled against this checkout and passed its four Release tests. The consumer records both revisions under `build/Release/verified.json`.

The first repeated run duplicated developer shell paths. The script now reuses the active x64 environment. No in-game testing occurred.

## Next actions

1. In Phase 2, test actual service registration and lookup in both plugin orders. Confirm the point when all clients have finished registration. Keep native actions disabled until integrations pass their checks.
2. Verify a missing framework or an incompatible service disables only the dependent functions. Confirm that the framework works without Heating Rework.
3. Keep the framework and dependent plugins on one save transaction identifier. Test interrupted writes, stale record pairs and building replacement before restoring equipment in the game.

Keep gameplay rules in the consumer repository. Framework package schemas, a full validator, equipment lifecycle and a Workshop release remain future work.
