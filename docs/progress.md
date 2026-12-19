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

## Phase 2 — Service and equipment prototype

The provider publishes the v1 table in Init. The table now includes equipment registration and lookup. Older tables with only size and version fail the new size check. The equipment registry copies identifiers and keeps earlier entries intact on duplicate requests. A consumer can register before or after the provider's Start call.

The offline equipment tests cover string ownership, duplicate and invalid definitions, and stable lookup pointers. The SDK test uses the plugin entry points with a mock host. Native loader discovery and registration remain pending. No game state changes are enabled.

### Phase 2 verification

The independent Debug build passed three tests. The Release build passed four tests with `./scripts/verify.ps1 -Full -Preset Release -Analyze`. Formatting and static analysis passed. The consumer loaded both DLLs in both orders under a mock host. It verified registration, lookup, duplicate rejection and handling of missing and incompatible services. The paired revision record is in the consumer repository under `build/Release/verified.json`.

## Next actions

1. Confirm loader discovery and registration in the game. Check the log with the framework alone and with Heating Rework. Keep native actions disabled until integrations pass their checks.
2. Confirm the point when all clients have finished registration before adding validation across equipment definitions.
3. Keep the framework and dependent plugins on one save transaction identifier. Test interrupted writes, stale record pairs and building replacement before restoring equipment in the game.

Keep gameplay rules in the consumer repository. Framework package schemas, a full validator, equipment lifecycle and a Workshop release remain future work.
