# Automatic effect providers and reusable behaviours

Use the optional [provider service](../include/mbf/providers.h) version 3 for framework-managed building inventories. A linked simulation that owns an inventory and a request callback can use [automatic linked registration](effects.md#automatic-registration) or manual claims. The managed service skips linked inventories. A provider must stay loaded for the game session.

## Try the operating counter

1. Build the [example DLL](../examples/providers/provider.cpp) with the [full SDK checks](../BUILDING.md#commands). The target is `mbf_example_provider`. Use a disposable republic and folder saves.
2. Place the example DLL in the development loader's plugins folder. Give two local Workshop test items distinct numeric IDs. Copy the contents of [provider](../examples/providers/provider) into the first item's `mbf` folder. Copy the contents of [consumer](../examples/providers/consumer) into the second item's `mbf` folder. The consumer contains no DLL.
3. Restart the game. Confirm that the loader accepted both items. The DLL registers a factory selector, a rating property and a counter behaviour. The empty provider manifest declares the namespace and dependency version.
4. Install one operating counter at a factory. Look for a rating of 120 points in the log. Two counters give 140. The example reports a calculated value only. It leaves the game production rate unchanged.
5. Advance time with the building window closed. Pause and save. Reload. The log shows two elapsed values per meter. The `double` counter should show twice the `elapsed` value. Remove the last meter and check for the release message.
6. Close the game. Repeat a load with the provider disabled. The dependent package must stay inactive. Restore the provider, restart and verify the saved counters.

These are game checks for the owner. The [offline tests](../tests/inventory_service.cpp) use synthetic buildings and the inventory codec.

## Register once during startup

Use `TsmPluginStart` to consume the framework, selector and provider services. Request `MBF_PROVIDERS_VERSION` and check `mbfProvidersReady(api)` before any registration. Stop registration if the check fails. The check requires the exact table size, current version and all four registration functions. Rebuild provider DLLs with the current header. Use qualified IDs and declare package dependencies. The optional selector ID can refer to a named selector or a registered DLL predicate. A missing selector never grants permission. Omit the selector for unrestricted application.

For a numerical property, use the existing effects API to define the property and its calculation groups. Register one application callback per consumer and property. Use an optional base callback to supply the original value. The framework calculates the absolute result when the inventory revision changes. A null result tells the callback to release its contribution. Conflicting providers disable delivery at that site. The service reserves `mbf:` properties for the existing native and manual routes.

For reusable logic, register a behaviour ID, positive state version, event callback and parameter declarations. The parameter type comes from its fallback. A required parameter must occur in the module definition. A module can use the behaviour more than once. Give each use a distinct stable binding name. See [the two counters](../examples/providers/consumer/equipment.jsonc). Parameters can be numbers, booleans or strings.

Call `registerBoundedBehaviour` for numeric limits. Each `MbfParameterBounds` gives a parameter name, inclusive minimum and inclusive maximum. The default and each supplied value must be in range. The service rejects unknown names, duplicate limits and nonnumeric bounds. Use `registerBehaviour` for unbounded parameters.

## Schedule a behaviour

Version 3 requires a schedule in every `MbfBehaviour`. Rebuild each provider DLL.
The development build has no version 2 registration path. Use a disposable republic.
The private behaviour state now includes the clock data for a saved binding.

| Schedule in C or C++ | When the framework calls UPDATE |
|---|---|
| `{MBF_UPDATE_TICKS, 1, 0}` | Each advance of the sampled game clock |
| `{MBF_UPDATE_TICKS, 60, 0}` | Every 60 advances |
| `{MBF_UPDATE_MINUTES, 60, 1}` | Once per game hour |
| `{MBF_UPDATE_MINUTES, 1440, 0}` | Once per game day |
| `{MBF_UPDATE_EVENTS_ONLY, 0, 0}` | Never |

Use a positive integer interval for ticks or game minutes. Use zero only for events.
A tick requires an increase in the sampled game date. Paused samples do not count.
The time between rendered frames can differ from the time between ticks.

Set the last field, `allowOverride`, to 1 to let a module specify a schedule for its binding.
If the field is zero, the loader rejects an override. Omit `schedule` in JSON to use the
registered schedule. Supply exactly one key for an override.

```json
"behaviours": [
    {"id":"meter:hours","binding":"elapsed","schedule":{"ticks":60}},
    {"id":"meter:hours","binding":"double","parameters":{"rate":2},"schedule":{"minutes":1440}},
    {"id":"meter:hours","binding":"passive","schedule":{"eventsOnly":true}}
]
```

The scheduler distributes the first updates across the interval. The first interval
can be shorter. The scheduler checks the next tick and game date for each site.
It visits a site when a deadline expires or the inventory changes. An active
one-tick behaviour keeps its site on the work list. Other bindings there still use
their own deadlines. A game time jump gives one update with all elapsed active days.
Use `elapsedDays` for the calculation. An hour is 1/24 of a game day.

A save records elapsed active time and the remaining interval. Saving does not
trigger an extra update. A load restores the clock for a matching schedule.
A change of republic or a decrease in the game date clears the old queues.
Installation, activation, deactivation, removal and release do not wait for
an update deadline. The schedule does not change property delivery.

## Preview a custom property

The installer compares the active quantities before and after the proposed change. A preview needs exactly one eligible provider for that building. The framework calculates each result from the declared property base. For a first installation or last removal, the side without a modifier uses the base value. For a live base, the preview can use a value from a successful delivery for the same inventory revision. It omits unchanged results and properties without a usable base. Check the delivery status for a provider conflict or a failed update. It does not call `apply`, `base` or behaviour events during a preview.

The default line gives the property ID, both values and the unit. For a custom label, call `registerFormatter(propertyId, callback)` once during startup. The example uses `Meter rating 100.00 to 120.00 points`. Omit the registration to keep the default line.

The callback receives the property ID, two read-only copies of `MbfEffectResult`, an output buffer and its capacity in bytes. Write a single UTF-8 line and a terminating NUL. The current buffer holds 256 bytes including the NUL. Return `MBF_OK` for success. Return `MBF_NO_SPACE` if the line does not fit. The framework copies the text. An invalid line or formatter error selects the default line.

Keep the formatter and custom calculations free of side effects. Do not retain pointers, change inventory or game state, or call other services. An installer can calculate many previews without installing any modules.

## Lifecycle and ownership

The framework discovers completed buildings in bounded scans. Initial modules work without opening the installer. On each sample, the runtime compares inventory revisions and the simulation date. On game 1.2.0.9 the framework samples the simulation date after the native world update. It calls the previous target first. If the binding fails, the log reports a refresh fallback. That fallback samples the date during input refresh and inventory retries. The fallback can combine several simulation steps.

| Event | Provider action |
| --- | --- |
| INSTALL | Initialize a binding with no saved record. |
| MIGRATE | Convert a previous binding version. Return an error if unsupported. |
| LOAD | Read a restored binding after any migration. |
| ACTIVATE | Start operation once requirements pass. |
| UPDATE | Advance by `elapsedDays`. The game date must advance. |
| DEACTIVATE | Stop operation. Keep persistent state. |
| REMOVE | Release the removed module after deactivation. Replacement starts with a new serial. |
| RELEASE | Drop transient references when the site or session closes. |

Calls run under the inventory lock. Do not call other framework services or change the grid in a callback. Queue external work if necessary. Only call the supplied state functions during the behaviour callback. Never save a pointer or a runtime anchor. A callback failure disables the binding for that session. Return `MBF_OK` for each handled event. Reject an unknown migration.

## Measure provider cost

Run the following commands from the project root after a full Release build. Use a developer shell with CMake and Ninja.

```powershell
cmake --build --preset Release --target mbf_provider_sites
Push-Location build/Release
try {
    foreach ($count in 100, 1000, 5000) { ./mbf_provider_sites.exe $count }
} finally { Pop-Location }
```

Each synthetic site has one meter with two counters. The test measures setup, initial binding, 50 paused calls, 50 updates and one save capture. The paused and update values are averages per call across all sites. The test excludes native discovery, rendering and disk access.

The benchmark reports process private memory after capture and after the snapshot lookup. Both readings include heap overhead. The second delta measures the cost of the snapshots. A separate calculation compares a worker limit of 100 with a modified limit of 125. Each run checks both results. The benchmark does not start the game.

To compare schedules, run these commands from `build/Release` after you build the benchmark.

```powershell
foreach ($ticks in 1, 10, 60, 300) {
    ./mbf_provider_sites.exe 200000 ticks $ticks
}
foreach ($minutes in 60, 1440) {
    ./mbf_provider_sites.exe 200000 minutes $minutes
}
./mbf_provider_sites.exe 200000 events 0
```

Each process uses two counters per site. The test checks 50 paused samples and
times 300 advances of 0.01 game day. It checks the elapsed time per call, callback
counts and the saved values of both counters after reload. The first 50 advances
also give a comparison with the shorter test. The timer includes the checks in the
callback. It excludes setup, initial activation, saving and loading.

The scheduler skips a repeated date if no inventory changed. A change can activate or release a binding on the same date. The runtime keeps the decoded state until the inventory revision changes. Successful writes still update the saved bytes immediately.

## Save data

The framework stores data in the existing installed module state field. The key consists of the building, module serial, behaviour ID and local binding. Changing the binding selects different data. This leaves unknown bindings intact. The grid retains ownership of its placement settings.

Use `read` with parameter 1 for immutable parameters or 0 for private saved values. The supported saved types are finite doubles, signed 64-bit integers, booleans, strings and bytes. Use bytes for custom serialization. Write portable fields and lengths. Never save a C++ object image or a pointer. A null value removes a key. The provider owns its internal byte format.

The current limits are 256 bindings per module, 256 keys per binding, 127 bytes per key and 64 KiB for the complete encoded module state. A failed callback, failed migration or invalid frame cannot replace the original saved bytes. Keep state small. The framework commits successful changes in memory. Folder and ZIP saves include this data. Use a separate simulation file for large network data.
