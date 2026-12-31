# Module extension decisions

These notes record decisions and open questions for future work. The [design](design.md) contains the agreed requirements. The [implementation plan](module-implementation-plan.md) gives the order of work and acceptance checks.

## Extension decisions

### 1. Several mods on one building

The [package loader](package-scan.md#stages) rejects a second profile for an asset. Design points 16.3.1.1 and 16.3.1.2 already require support for several mods and shared categories. Only the category owner can change capacity unless it gives permission.

**Decision B.** The framework creates a profile when the first applicable contribution needs one. No author has to supply a base profile. Combine compatible contributions from all mods. Keep a separate inventory for each building. Leave buildings with no matching contributions unchanged.

- How should an explicit profile and contributions from other mods interact?
- If two contributions conflict, which parts of each package can still load?
- Test a motor, a filter and a controller from three packages on one plant. Reverse the load order. Remove one package, save, then restore it. Check the other modules and the original slot limits.

### 2. Automatic registration of effect providers for buildings

**Decision C.** A DLL registers each property provider or reusable behaviour once. The provider can specify an optional building selector. Without a selector, the provider imposes no building restriction. A module can restrict the selection further. The framework checks both selectors. A module cannot override a provider restriction.

A DLL author can give a behaviour a unique ID and define its parameters. Other authors can use this ID and supply parameter values in JSONC without writing a DLL. For example, two generators can use the same behaviour with different power ratings and fuel consumption.

Today a [provider](effects.md#plugin-authors) claims a property for each inventory and starts delivery. Under this decision, the framework finds applicable buildings and manages registration, updates and cleanup automatically.

- For a calculated property, combine the applicable modifiers for each building. Send the initial result and subsequent changes to the provider.
- For active behaviour, call the provider for each active module during simulation updates. Stop updates when the module becomes inactive. Keep the inventories of individual buildings separate.
- Test two modules that use the same behaviour with different parameters. Check that the provider restriction applies even when the module selector is broader.
- How should automatic registration interact with explicit claims and native effects?
- Check existing buildings, new construction, demolition, reload and republic changes. Apply each result only once. Test two providers for the same property.

### 3. Built-in effects

**Decision.** Aim for comprehensive support for vanilla building properties. Verify each property for each applicable building type before enabling it. The [building type list](building-type-reference.md) includes the installed DLC for comparison. The list does not change the current production scope.

Production rate already supports proportional or unchanged electricity use. Consider independent electricity use first. A motor could reduce power demand at the same output.

The following decisions define the scope for built-in effects. They do not confirm implementation.

| Group | Decision |
| --- | --- |
| 1. Workforce and services | Include worker slots, highly educated worker slots and the number of people each staff member can serve. Verify how each service uses the two staff groups. |
| 2. Production and consumption | Include overall production rate, output quantity, input quantity and consumption per second. Allow selection of individual resources. |
| 3. Capacity | Keep resident and passenger capacity separate. Exclude goods capacity. |
| 4. Vehicle handling | Include loading and unloading speed. Exclude vehicle slots. Do not assume that an increase in the vehicle limit creates parking positions. |
| 5. Utilities | Include electricity use by component, heating demand, water consumption and sewage production. Check for overlap with recipe inputs. |
| 6. Pollution, waste and water quality | Allow changes to pollution and physical waste generation only. |
| 7. Quality and attractiveness | Include only living_quality. Exclude attractiveness and loyalty effects. |
| 8. Maintenance and construction | Exclude these modifiers from the built-in effect library. Keep existing management functions. |
| 9. Range and throughput | Defer general range modifiers. Investigate pump throughput, transfer speed and sewage pump lift. Exclude network pressure, transmission ratings and route losses from the initial scope. |
| 10. Framework properties | Expose additional module slots. Defer effect strength because of balance risks. It remains an open question. Exclude the other management modifiers. |

#### Storage selection

Use original storage properties to select buildings. The game controls goods capacity and distribution office decisions. Modules can change cargo loading and unloading speed.

#### Pollution and waste

Allow increases and decreases in the amount generated. Use separate targets for pollution emissions and physical waste. A filter can affect one without changing the other. Exclude treatment, recovery and water quality from this decision. Test the rate of new emissions or waste. Leave existing pollution and stored waste unchanged.

#### Range and throughput investigation

The local game definitions and existing studies give the following results. No test has yet shown that a module can change these limits for one building independently.

| System | Evidence | Recommendation |
| --- | --- | --- |
| Water pumps | The small and large pumps set $ENGINE_SPEED to 60 and 120. Reservoirs can use the same type with zero speed. [Water flow](https://wiki.hoodedhorse.com/Workers_Resources_Soviet_Republic/Water) also depends on pressure, elevation and pipe capacity. | Test pump throughput first. Exclude reservoirs and switches. Do not treat the values as measured flow rates. |
| Conveyor engines, dry bulk engines and liquid pumps | The definitions use $ENGINE_SPEED values of 10 and -10. [Player tests](https://steamcommunity.com/app/784150/discussions/0/4039230033351414170/) suggest an engine limit. | Test transfer in each direction and preserve the sign. Check each system separately. |
| Sewage pumps | The three variants set $ENGINE_SPEED to 5, 10 and 15. [Sewage pumps](https://wiki.hoodedhorse.com/Workers_Resources_Soviet_Republic/Sewage) overcome height differences. | Investigate lift separately. A flow bonus cannot be inferred. |
| Electricity | [Substation coverage and line ratings](https://wiki.hoodedhorse.com/Workers_Resources_Soviet_Republic/Voltage_wires) constrain delivery. The base substation has no explicit range setting. [Plant storage](power-storage.md) also limits the power a plant can supply. | Defer range changes. Keep line ratings and plant buffers outside the general storage bonus. |
| District heating | The local Heating Rework study (docs/code-map.md) identifies 380 m comparisons in the link search and measures losses by pipe length and burial. | Defer range changes. Leave route losses to the network simulation. |
| Service vehicles | Technical services have a dispatch range. The base technical service and fire station files show no explicit range setting. | Check dispatch rules separately. Fire response range remains unverified. |

Test two identical buildings on separate routes with the same demand and supply. Equip only one. Compare actual transfers with and without the module. Repeat with a restricted route. Check the original limits after removal and reload. For coverage, check the displayed area and actual service at the boundary.

For each approved effect, specify its unit, base value, limits and interaction with other effects. Verify each supported building type in the game. Check that removal restores the correct value.

### 4. Custom module state

The [inventory record](../src/inventory.hpp) already contains a serial number, settings, state and a state version. The [save codec](../src/save_codec.cpp) writes the state and accepts version 1 only. The grid uses settings for slot placement. The public API does not expose a behaviour state interface. See [design point 16.3.1.10](design.md#framework-and-plugin-save-data-point-163110).

**Decision C.** Provide key-value storage and optional custom serialization. The framework saves and restores the data with the inventory. A provider can use named values for simple data or supply functions to encode, decode and migrate more complex data.

Keep separate state for each behaviour on each installed module. Two behaviours on one generator can both use a field named level without sharing its value. Two copies of the generator also have independent state. Keep shared definition parameters separate from saved values.

- Decide how to identify two uses of the same behaviour on one module. Specify data limits and version handling for each behaviour.
- Define what happens on repair, replacement, removal or a missing provider. Preserve unknown data as required by design point 16.3.1.10.
- Test two identical generators with different fuel levels and filter saturation. Save and reload with one provider absent. Restore the provider and check all four values.

### 5. Building selectors

**Decision.** Let authors select all factories, only steel factories or all copies of one building design by asset ID. Apply the same rules to vanilla and Workshop buildings. See design point 16.3.1.2.

Proposed matching rules for discussion. These examples are not current JSONC syntax.

| Target | Proposed rule |
| --- | --- |
| All factories | Match the building type FACTORY. |
| Steel factories | Match FACTORY and a production recipe that can produce steel. A factory that only consumes steel does not qualify. |
| One building design | Match the exact asset ID, such as a Workshop item number and folder. This selects all copies of that design. |

Use the recipe definition so a temporary production stop does not change the slots. Verify access to recipe outputs. Decide whether a secondary output counts. Instance IDs are outside the scope of building selectors. The framework already tracks each placed building and its inventory separately.

**Decision.** Use the same selectors for slot categories, modules, effect providers and behaviours. All applicable restrictions must pass. These are design requirements. The syntax remains open.

| Selector group | Criteria |
| --- | --- |
| Identity | Type, subtype, asset ID, Workshop item ID and source (base game, DLC or Workshop) |
| Resources | Production, consumption and storage by resource or resource family |
| Capabilities | Supported properties, connection types, slot categories, storage purposes and use of electricity, heat or water |
| Numerical limits | Minimum and maximum values for workers, highly educated workers, production, storage, residents, power demand and footprint |
| Named selectors | Define a reusable selector once. Let other packages refer to its qualified ID through a dependency. |
| DLL selectors | A plugin can register a custom selector by qualified ID. JSONC packages can use it without their own DLL. |

- Combine different criteria with AND. Accept any value in a list for one criterion. Support explicit alternatives and exclusions. Exclusions take precedence.
- Use original building values. Exclude current staffing, power availability, stock levels and other live conditions. Check these as operating requirements.
- Evaluate and cache matches by building design for existing and new buildings. Recalculate affected matches when relevant definitions change. Apply each contribution once, even if several rules match.
- Support JSONC slot capacity calculations based on building characteristics. For example, give one slot per 50 worker positions with a minimum of one and a maximum of eight.
- Test overlapping rules, reversed package order, missing DLL selectors and circular references between categories or named selectors. Define the response to missing providers, dependency cycles and fractional slot counts before implementation.

## Removal review

The owner accepted all ten recommendations. Keep advanced interfaces during consumer migration. No immediate API deletion is planned.

| Candidate | Agreed action |
| --- | --- |
| Transformer behaviour | The transformer code also manages other connection types. Keep shared port checks, orders and save handling. Rename shared transformer internals where appropriate. Isolate power-specific rules only if needed. |
| Transformer port priorities | No separate electrical priority feature was identified. The native priority code handles maintenance orders. Close this item without removing any code. |
| Network resource flow | The framework manages connection points. The flow tests check game behaviour. No separate general network simulation was identified for removal. |
| Connection placement | Keep placement and removal with module management. Existing saves rely on the link between installed ports and native connections. |
| Production test modules | Already limited to Debug builds of the plugin. Retain the tests. |
| Native diagnostic probes | Construction and waste probes already use Debug builds or standalone tests. Keep runtime checks. The Modules panel and Library use Vanilla UI Extender automatically. |
| Manual inventory synchronization | Make it optional after automatic management works. Test Heating Rework inventory links and Waterworks grid counts before changing the API. |
| Manual effect claims per building | Migrate Heating Rework to automatic registration first. Preserve explicit claims until the replacement handles conflicts and overrides. |
| Duplicate effect descriptions | Generate numerical summaries and before-and-after previews from effect definitions. Allow provider units and formatting. Retain optional author text for custom behaviour and context. |
| Specialist module recipes | Move the five Heating Rework installation defaults from the framework INI to Heating Rework. Retain generic defaults and player overrides. Verify cost precedence and existing settings. |

See [build targets](../cmake/Targets.cmake), [settings](../config/ModularFramework.ini), [connection types](connection-types.md) and [port save checks](transformer-ports.md#save-compatibility).
