# Modular Building Framework design

These confirmed requirements come from the joint Heating Rework design review, points 16.3.1.1 to 16.3.1.17. Keep the decision numbers for cross-project reviews. Use this file for framework development. The [progress log](progress.md) identifies implemented and pending work. References to heating mechanics and recovery rules apply to the consumer.

## Modular Building Framework (point 16.3.1.1)

Use option E if feasible. Develop the framework as a separate plugin with its own version and saved data. Heating Rework depends on the framework. The framework must work without Heating Rework.

Provide slot management, installation and removal, construction and resource delivery, equipment wear, research requirements, a common building interface and generic building property modifiers. Document a public programming interface for custom behaviour. Support registration by multiple mods on the same building. Give each mod, module and slot category a unique identifier. Check plugin compatibility.

Let authors define simple modules, costs, requirements and supported effects in data files without writing code. If this is not feasible, use option D. Retain the programming interface and require plugins to register modules. Keep heating equipment definitions, costs, controls and simulation rules in Heating Rework.

## Slot profiles and compatibility between mods (point 16.3.1.2)

Use option E. Let mods define dedicated or shared slot categories, register compatible equipment in existing categories and specify compatibility and exclusion rules. Accept compatible modules from other mods. Only the category owner can change its capacity unless the owner explicitly permits other mods to extend it.

Each module occupies one slot by default. Allow an author to specify a larger slot count. Count all occupied slots against the capacity of the selected category.

Support profiles based on building type, individual building definition, rated production, building size, construction materials, research and custom plugin calculations. Keep the agreed linear scaling for boiler slots in Workshop heating plants. Calculate and cache profiles when building definitions load. Recalculate affected building instances only when relevant properties change.

## Installation and operating requirements (point 16.3.1.3)

Use option E. Check building and slot compatibility, free slots, quantity limits, research and equipment conflicts during planning and installation. Check operating requirements separately. Allow authors to apply a requirement at installation, during operation or at both stages.

Support equipment dependencies, quantity ranges, mutually exclusive groups and exclusions across categories and mods. Support conditions for rated capacity, connections, construction materials, equipment technology, DLC and other available building properties. Allow AND, OR and NOT combinations, custom checks through the programming interface and messages that explain failed checks.

If an operating requirement fails, keep the module installed. Preserve its condition and occupied slots. Disable its effects and operating resource use. Restore operation automatically when all requirements are met. Allow manual removal. Do not dismantle equipment or refund resources automatically.

Cache stable results. Check affected dependencies when equipment changes and research conditions when research completes. Check resource availability during existing simulation updates.

## Module effects and stacking (point 16.3.1.4)

Use option E. Allow mods to register custom building properties and apply modifiers to shared properties. The property owner defines the calculation order, valid limits and rules for combining named modifier groups. Calculate each group separately. Results must be independent of mod load order. Apply no universal efficiency cap.

Support flat additions, additive and multiplicative percentages, the strongest effect only, diminishing returns, minimum and maximum values and overrides. Make standard methods available to data files. Allow custom calculations through the programming interface.

Cache results and recalculate them when dependencies change. Support optional effect breakdowns in diagnostics and player interfaces. Test the same equipment with the mod load order reversed.

### Effect integration

The framework determines which modules operate. It calculates property values from the base value and all applicable modifiers. The property owner specifies the meaning, unit, source of the base value, calculation order and limits. A mod that supplies a modifier does not acquire control of the property.

Support three types of effects. A module can use more than one type.

- **Recipe scaling.** `mbf/production.h` lets a consumer scale the recipe and the window maxima of its buildings. It does not apply `mbf:production_rate`. See [effects](effects.md#recipe-scaling-of-one-building).
- **Standard property.** The framework supplies the definition and a native adapter for supported buildings. Authors can specify effects in JSONC without a plugin. Use production rate for the first native investigation. Verify each property and building type before enabling native changes.
- **Consumer property.** A consumer registers a property through the public C interface. Other authors can supply permitted modifiers in JSONC. The framework calculates the value. The consumer uses it in its simulation.
- **Custom behaviour.** The framework supplies module status and changes in status. The consumer implements functions such as automatic temperature control. Stop the function when the module cannot operate.

Select one application mode for each building and property. Keep the property definition independent of this selection.

| Mode | Who applies the result |
|---|---|
| Framework | The verified framework adapter applies the result to the game. This is the default for supported standard properties. |
| Consumer | One registered consumer uses the result. Disable framework application for this building and property only. |
| Unsupported | No component applies the effect. Show the reason in the module interface. |

Resolve claims before application. Reject conflicting claims independent of load order. If a required consumer or binding is unavailable, keep the affected effect inactive. Do not silently transfer control. Check support again on reload or a change of republic.

Use the same calculation for previews, diagnostics and operation. Never use a previous modified result as the new base. When a module stops or is removed, recalculate with the remaining contributions. Preserve changes from other sources. Test that a single 20% increase gives 120% of the base before limits in both supported modes. Check that the two components cannot apply it twice.

**Production scope.** Owner decision, 23 December 2026. After factories and heating plants, support these types only: water and sewage treatment, mines, water wells, power plants and electronics factories. The woodcutting post and production lines are possible later additions. Do not add farms or scrapyards. See [building types](effects.md#building-types-that-the-hooks-cover).

**Electricity.** The module definition specifies if electricity consumption increases linearly with production. The framework must not select this for the author. The field is mandatory for each production effect. Only the modules that select the increase change the electricity. The choice does not include the electricity for each worker. See [native application](effects.md#native-application).

Keep native adapters separate from the C++20 core. Expose property registration, application modes, capability checks, results and failure reasons through the versioned C interface in point 16.3.1.9. Provide a standalone factory example and a consumer example. The framework must operate without Heating Rework.

## Missing module definitions (point 16.3.1.5)

Use option D. If an installed module definition is unavailable, keep an inactive placeholder. Preserve the occupied slots, condition, settings and saved module state. Disable effects and resource consumption. Show the original module name and source mod when available. Restore the module automatically when a compatible definition returns. Check operating requirements before activation.

Allow permanent manual removal. Warn the player that removal releases the slots and prevents automatic restoration. Give no material refund if the original resource information cannot be verified. Retain the existing heating equipment recycling rules and the essential save requirements in points 14.5 and 15.25.

## Module installation and construction (point 16.3.1.6)

Use option E if feasible. Provide standard installation and dismantling procedures. Let each module specify materials, costs, workdays, machinery, delivery and shutdown requirements. Follow native construction difficulty settings.

Separate planning, delivery, preparation and dismantling, installation and activation. Allow each stage to specify resources, workforce and operating restrictions. Support custom stages through the programming interface. Allow restrictions on individual equipment or the entire building. Preserve the existing exchanger output during machinery replacement until the work finishes.

Support cancellation and resource recovery under the applicable recycling rules. Where feasible, integrate native construction offices, allow installation during initial building construction and support independent installation queues.

If option E is infeasible, use option C. Retain the standard procedures, native difficulty settings and configurable requirements for each module. Do not require custom stages or separate queues.

## Equipment wear and maintenance (point 16.3.1.7)

Use option D. Let authors exempt equipment from wear, use native machinery condition, share condition within an equipment group or track condition for each module. Select how wear accumulates separately from how equipment shares condition. Support elapsed time and actual use for framework calculations. For example, a group can share one condition value based on combined use.

Allow configurable deterioration curves and effects on output, efficiency and resource use. Run extra wear calculations only for equipment that uses them. Preserve all confirmed heating equipment wear rules. Defer the extended maintenance functions in option E, including custom repair procedures, thresholds and maintenance facility integration.

### Building wear and repair costs

The owner added these rules on 23 December 2026.

Let authors bind a module to the structural wear of its building. This is separate from native machine wear. The module always has the same wear as the building. A new or replaced module takes the current building wear. A module order does not repair the building. Reconstruction of the building restores all modules with this binding. Each module type keeps its own performance curve. Account for native productivity penalties once.

A module that is bound to building or machine wear increases the cost of the applicable repair. Add the installation cost of the module × its wear × a share. The default share is 25%. An author can set a different share from 0 to 100% for each module. The cost includes materials, workdays and money.

| Module condition | Repair that includes the extra cost |
|---|---|
| Building wear | Building reconstruction |
| Native machine wear | Machine replacement |
| Time, use or no wear | None |

Calculate the extra cost when the repair starts. A later change to the modules does not change that bill. Do not add it to orders for new modules. Show it in the Modules section before the repair starts if the native estimate does not include it.

## Framework user interface (point 16.3.1.8)

Use option E if feasible. Integrate the interface into native building windows where possible. Otherwise use a separate framework window. Support custom tabs, collapsible sections, layouts, plugin components, graphs and shared warnings. The framework manages navigation, input validation and common equipment information. Dependent plugins provide specialized controls, calculations and displays.

Use option D if E is infeasible. Provide standard controls and displays that authors can register through data files or the programming interface. Include sliders, toggles, lists, numeric fields, progress bars, indicators, buttons, tooltips and property tables.

Require at least option C. Generate a default interface with slot grids by category, equipment condition and status, costs, requirements, progress, compatibility checks, reasons for unavailable choices, effect previews and controls for installation, upgrades, replacement and removal. Show essential information first. Keep details expandable and diagnostics separate.

## Public API and plugin services (point 16.3.1.9)

Use option E. Provide a versioned public programming interface with direct queries and commands, state change events, plugin identifiers, capability checks and standard error handling. Document the interface and supply example plugins.

Let dependent plugins publish their own services through a shared registry. Keep simulation rules in the plugin that provides each service. Define registration and initialization phases. Resolve required and optional dependencies during initialization. Reject circular mandatory dependencies. Allow plugins to run without optional services.

Cache frequently used service references. Use direct calls for frequent calculations and events to notify subscribers when relevant state changes.

## Framework and plugin save data (point 16.3.1.10)

Use option E. Save equipment automatically. Provide optional storage for custom module and building data. Let dependent plugins use framework services for separate files or manage their own storage. Support separate data versions, optional migration functions, recovery notifications and preservation of unknown module data.

Use ModularFramework.dat for slots, equipment, condition, construction progress and module settings. Use HeatingRework.dat for heating simulation state, networks, thermal data, controls and statistics. Give both files the same save identifier. Coordinate save and load phases where feasible. Validate each file against the native save and detect missing or mismatched files. Apply points 14.5, 15.25 and 16.3.1.5.

## Mod conflicts and compatibility (point 16.3.1.11)

Use option E. Give each mod a unique namespace. Allow identical local names in different namespaces. Support required and optional dependencies, version ranges, conflicts, replacements and extensions. Require explicit permission from the owner to replace a property, service or other registration. Allow third-party compatibility patches in plugins or data files under the same rules.

At registration and initialization, check for duplicate identifiers and services, missing or incompatible dependencies, mandatory dependency cycles, conflicting overrides and unauthorized slot capacity changes. Apply the agreed stacking rules to compatible modifiers. Never resolve conflicts by load order or silently overwrite registrations.

Disable only the affected registration or optional integration when safe. Prevent activation of plugins with unsatisfied mandatory dependencies or mandatory dependency cycles. Apply point 16.3.1.5 to missing equipment definitions. Summarize significant conflicts for players and provide detailed diagnostics for authors.

## Data-driven definitions (point 16.3.1.12)

Use option F. Read UTF-8 JSONC with quoted property names, single-line and block comments, and optional trailing commas in arrays and objects. Accept standard JSON without conversion. Keep player settings and existing building overrides in INI files.

Provide JSON Schema files for supported definitions. Validate parsed data strictly. Report the file, location and reason for each error. Test standard JSON, both comment forms, trailing commas and invalid definitions.

## Package discovery and distribution (point 16.3.1.13)

Use option E if feasible. Discover packages at startup. Support local framework packages first, then definitions in Workshop building packages, then standalone Workshop equipment packages where possible. Verify that Workshop retains the files and that the framework can find subscribed packages without a building.

Use manifest.jsonc to identify a package, its version, dependencies and definition locations. Allow a single definition file for small packages. Support multiple building definitions, slot profiles, compatibility patches, shared assets, icons and localization. Validate each package, detect duplicates and support disabled package lists and local development packages.

If the full package system is infeasible, use option D. Keep the same definition format and validation rules across all supported locations. The framework reads only declarative definitions and assets from Workshop packages. TesmioLoader discovers and loads executable plugins under point 16.3.1.17.

## Localization and translation (point 16.3.1.14)

Use option E. Offer localization as an optional service to all dependent plugins. Accept plain text without separate language files. Support namespaced keys in separate JSONC language files, shared framework terms, dynamic values and independent translation packages. Support Workshop translation packages where feasible.

Use the current game language where available. For each missing translation, try the package default language, English, inline text and then the equipment identifier, in that order. Report missing translations in diagnostics. Use native translations and handle language changes without a restart where feasible. Cache translated text and refresh it when the language or relevant values change.

## Development tools for mod authors (point 16.3.1.15)

Use option B. Provide API and troubleshooting documentation, example packages, commented JSONC templates and JSON Schema files. Provide a standalone command-line validator that uses the framework parser and validation rules.

Check package structure, syntax, required properties, resource identifiers, dependencies, cycles, equipment compatibility, duplicate identifiers, translations and assets. Report errors and warnings with file locations where available. If a check requires unavailable game or plugin data, identify it as unverified. Do not report it as passed.

## Framework versioning and compatibility (point 16.3.1.16)

Use option D. Version the framework release, programming interface, JSONC definition format and save format independently. Check each dependency against the interface or format it uses. A release number change alone does not require updates to dependent mods.

Allow breaking changes during development. Avoid unnecessary breaks during beta. For stable releases, preserve compatibility within each major version. Provide explicit compatibility checks and migration guidance for major updates. Reconsider option E later, including automatic migrations, deprecation warnings and published support periods.

## Plugin distribution and dependencies (point 16.3.1.17)

Publish Modular Building Framework and Heating Rework as separate TesmioLoader plugins on Steam Workshop. List the framework as a required item for Heating Rework. Put each DLL and its matching INI file in the plugins folder of its Workshop item. Steam downloads subscribed items. Use TesmioLoader for automatic discovery and loading. Document the separate TesmioLoader setup. Do not require manual plugin copying or a project installer.

Verify discovery with both subscriptions on a clean TesmioLoader installation. Test a missing or incompatible framework and report the required action before heating activation.
