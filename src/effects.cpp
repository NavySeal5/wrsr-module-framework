#include "effects.hpp"
#include "building_modules.hpp"
#include "builtin_properties.hpp"
#include "definitions.hpp"
#include "equipment.hpp"
#include "equipment_panel.hpp"
#include "grid.hpp"
#include "identifier.hpp"
#include "inventory_events.hpp"
#include "inventory_service.hpp"
#include "native_effects.hpp"
#include "production.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <stdexcept>
namespace mbf {
namespace {
constexpr auto rate_property = "mbf:production_rate";
struct Spec {
    PropertyDefinition rule;
    std::string unit;
    double base;
};
auto& specs() {
    static const auto defaults = [] {
        std::map<std::string, Spec, std::less<>> result;
        for (const auto& property : builtin_properties())
            result.emplace(property.id, Spec{builtin_rule(property), property.unit, property.default_base});
        return result;
    };
    static auto registry = defaults();
    return registry;
}
std::vector<Modifier>& modifiers() {
    static std::vector<Modifier> data;
    return data;
}
Diagnostic diagnostic{};
void report(const char* text) noexcept {
    if (diagnostic)
        diagnostic(text);
}
// A fixed buffer. A report must not allocate.
void report(const char* owner, const char* why) noexcept {
    char text[512]{};
    (void)std::snprintf(text, sizeof(text), "%.127s/equipment.jsonc: %s", owner ? owner : "(none)", why);
    report(text);
}
template <class F> uint32_t guard(F f) noexcept {
    try {
        return f();
    } catch (const std::invalid_argument&) {
        return MBF_INVALID;
    } catch (...) {
        return MBF_ERROR;
    }
}
bool valid_owner(const char* o) {
    if (!o || !*o || strnlen(o, 128) >= 126)
        return false;
    return !identifier((std::string(o) + ":x").c_str()).empty();
}
uint32_t define(const MbfProperty* p) noexcept {
    return guard([&] {
        if (!p || !valid_owner(p->owner) || identifier(p->id).empty() || !p->unit || !*p->unit ||
            strnlen(p->unit, 128) == 128 || !std::isfinite(p->base) || !p->groups || !p->groupCount)
            return MBF_INVALID;
        if (std::string_view(p->owner) == "mbf")
            return MBF_DENIED;
        PropertyDefinition rule{p->owner, p->id, {}, p->minimum, p->maximum};
        for (uint32_t i = 0; i < p->groupCount; ++i) {
            const auto& g = p->groups[i];
            if (identifier(g.id).empty() || g.method > MBF_CUSTOM || (g.allowedCount && !g.allowed) ||
                (g.method == MBF_CUSTOM) != (g.calculate != nullptr))
                return MBF_INVALID;
            ModifierGroup group{g.id, static_cast<Stacking>(g.method), g.retention};
            for (uint32_t j = 0; j < g.allowedCount; ++j)
                if (!valid_owner(g.allowed[j]) || !group.allowed_mods.insert(g.allowed[j]).second)
                    return MBF_INVALID;
            if (g.calculate)
                group.calculate = [fn = g.calculate](double base, std::span<const double> inputs) {
                    double result = 0;
                    if (inputs.size() > UINT32_MAX ||
                        fn(base, inputs.data(), static_cast<uint32_t>(inputs.size()), &result) != MBF_OK)
                        throw std::runtime_error("Calculation failed");
                    return result;
                };
            rule.groups.push_back(std::move(group));
        }
        (void)ModifierPlan({}, {rule}, {});
        return specs().try_emplace(p->id, Spec{std::move(rule), p->unit, p->base}).second ? MBF_OK
                                                                                          : MBF_DUPLICATE;
    });
}
std::vector<Modifier> collect(const Catalog& catalog) {
    std::vector<Modifier> all;
    for (const auto& [id, d] : catalog.definitions())
        for (const auto& e : d.rules.effects)
            all.push_back({id.substr(0, id.find(':')), e.id, id, e.property, e.group, e.value,
                           e.scales_electricity, e.filter});
    for (const auto& m : modifiers())
        if (catalog.find(m.equipment))
            all.push_back(m);
    return all;
}
size_t production_modifiers(const Catalog& catalog) {
    const auto all = collect(catalog);
    return static_cast<size_t>(std::count_if(all.begin(), all.end(), [](const Modifier& m) {
        return m.property == rate_property || recipe_power(m.property, m.filter);
    }));
}
// The electricity choice is present for the production property only.
uint32_t insert(const MbfModifier* m, std::optional<bool> electricity) noexcept {
    return guard([&] {
        if (!m || !valid_owner(m->owner) || identifier(m->id).empty() || identifier(m->equipment).empty() ||
            identifier(m->property).empty() || identifier(m->group).empty())
            return MBF_INVALID;
        if (std::string_view(m->owner) == "mbf" || (!electricity && identifier(m->property) == rate_property))
            return MBF_DENIED;
        auto* record = equipment_service().findEquipment(m->equipment);
        auto catalog = registered_catalog();
        if (identifier(m->property) == "mbf:module_slots")
            return MBF_INVALID;
        if (!record || !specs().contains(m->property))
            return MBF_NOT_FOUND;
        Modifier next{
            m->owner, m->id, m->equipment, m->property, m->group, m->value, electricity.value_or(false)};
        for (const auto& other : modifiers())
            if (other.id == next.id)
                return MBF_DUPLICATE;
        auto all = collect(catalog);
        all.push_back(next);
        std::vector<PropertyDefinition> rules;
        for (const auto& entry : specs())
            rules.push_back(entry.second.rule);
        (void)ModifierPlan(catalog, rules, all);
        modifiers().push_back(std::move(next));
        grid::modifiers_changed();
        if (electricity || identifier(m->property) == electricity_property)
            production::require();
        return MBF_OK;
    });
}
uint32_t add(const MbfModifier* m) noexcept {
    return insert(m, std::nullopt);
}
uint32_t add_production(const MbfModifier* m, uint32_t electricity) noexcept {
    if (!m || identifier(m->property) != rate_property || electricity > MBF_ELECTRICITY_SCALE)
        return MBF_INVALID;
    return insert(m, electricity == MBF_ELECTRICITY_SCALE);
}
uint32_t load(const char* owner, const char* json, uint32_t bytes) noexcept {
    return guard([&] {
        if (!valid_owner(owner) || !json || !bytes) {
            report(owner, "Refused owner or empty input");
            return MBF_INVALID;
        }
        if (std::string_view(owner) == "mbf") {
            report(owner, "Refused owner or empty input");
            return MBF_DENIED;
        }
        try {
            const auto before = production_modifiers(registered_catalog());
            register_definitions(std::string(owner) + "/equipment.jsonc", {json, bytes}, owner);
            if (production_modifiers(registered_catalog()) > before)
                production::require();
            return MBF_OK;
        } catch (const DefinitionError& error) {
            // This text already has the source, line and column.
            report(error.what());
            throw;
        } catch (const std::exception& error) {
            report(owner, error.what());
            throw;
        } catch (...) {
            report(owner, "Unknown error");
            throw;
        }
    });
}
template <class F> uint32_t route(uint64_t handle, const char* id, F f) noexcept {
    return guard([&] {
        auto* panel = bound_panel(handle);
        auto it = specs().find(identifier(id));
        if (!panel || panel->effects_expired || it == specs().end())
            return MBF_NOT_FOUND;
        return f(*panel, panel->routes[it->first], it->second);
    });
}
uint32_t claim(uint64_t h, const char* id, const char* consumer, uint32_t version,
               MbfApplyEffect callback) noexcept {
    return route(h, id, [&](EquipmentPanel& p, EffectRoute& r, const Spec&) {
        // The scalar claim API cannot represent separate targets or own the recipe electricity correction.
        if (builtin_property(id) && identifier(id) != rate_property)
            return MBF_DENIED;
        if (identifier(consumer).empty())
            return MBF_INVALID;
        if (r.delivered && r.claimed)
            return MBF_STALE;
        // A consumer replaces the framework adapter, also after a delivery.
        if (r.delivered) {
            (void)guard([&] { return r.adapter(h, id, nullptr); });
            r.delivered = 0;
        }
        if (!r.claimed)
            r.failed = false;
        p.changed();
        if (r.claimed) {
            r.conflict = true;
            refresh_building(h);
            return MBF_DUPLICATE;
        }
        r.claimed = true;
        if (version != MBF_EFFECTS_VERSION || !callback) {
            r.failed = true;
            refresh_building(h);
            return MBF_DENIED;
        }
        r.consumer = callback;
        refresh_building(h);
        return MBF_OK;
    });
}
uint32_t set_base(uint64_t h, const char* id, const char* owner, double value) noexcept {
    return route(h, id, [&](EquipmentPanel& p, EffectRoute& r, const Spec& s) {
        if (!owner || s.rule.owner != owner)
            return MBF_DENIED;
        if (!std::isfinite(value))
            return MBF_INVALID;
        if (r.base != value) {
            p.changed();
            r.base = value;
            notify_effects(p);
        }
        return MBF_OK;
    });
}
uint32_t condition(uint64_t h, const char* id, double value) noexcept {
    return guard([&] {
        auto* p = bound_panel(h);
        if (!p || p->effects_expired)
            return MBF_NOT_FOUND;
        if (identifier(id).empty() || !std::isfinite(value))
            return MBF_INVALID;
        auto props = p->conditions();
        props[id] = value;
        if (props != p->conditions()) {
            std::vector<signals::Event> updates;
            if (signals::listening())
                try {
                    const auto& layout = p->layout();
                    for (auto& item : p->inventory().records()) {
                        auto allowed = [&](const Properties& values) {
                            return p->inventory()
                                .operation(layout.slots, layout.catalog, values, item.serial)
                                .allowed();
                        };
                        auto old = allowed(p->conditions()), next = allowed(props);
                        if (old == next)
                            continue;
                        auto e = signals::binding(h);
                        e.serial = item.serial;
                        e.oldValue = old;
                        e.newValue = next;
                        signals::copy(e.moduleId, item.id);
                        signals::copy(e.category, item.category);
                        signals::copy(e.propertyId, id);
                        updates.push_back(e);
                    }
                } catch (...) {
                    updates.clear();
                }
            p->refresh(std::move(props), p->order() ? std::nullopt : p->work());
            for (auto& e : updates) {
                e.inventoryRevision = p->key().revision;
                signals::emit(e, MBF_EVENT_OPERATING_REQUIREMENTS_CHANGED);
                signals::emit(e, e.newValue != 0 ? MBF_EVENT_MODULE_ACTIVATED : MBF_EVENT_MODULE_DEACTIVATED);
            }
            if (signals::listening())
                signals::changed(signals::binding(h));
            grid::set_properties(h, p->conditions());
        }
        return MBF_OK;
    });
}
uint32_t operating(uint64_t h, uint64_t serial, uint32_t* active) noexcept {
    return guard([&] {
        if (!active)
            return MBF_INVALID;
        auto* p = bound_panel(h);
        if (!p || p->effects_expired)
            return MBF_NOT_FOUND;
        for (const auto& group : p->view().groups)
            for (const auto& item : group.items)
                if (item.serial == serial) {
                    *active = item.operation.allowed() ? 1u : 0u;
                    return MBF_OK;
                }
        return MBF_NOT_FOUND;
    });
}
uint32_t invalidate(uint64_t h, const char* id) noexcept {
    return route(h, id, [](EquipmentPanel& p, EffectRoute& r, const Spec&) {
        p.changed();
        r.cache.reset();
        notify_effects(p);
        return MBF_OK;
    });
}
uint32_t query(uint64_t h, const char* id, uint64_t ticket, MbfEffectResult* out, uint32_t index,
               MbfBreakdown* breakdown) noexcept {
    return route(h, id, [&](EquipmentPanel& p, EffectRoute& r, const Spec& s) {
        if (!out)
            return MBF_INVALID;
        auto* preview = ticket ? pending_effects(h, ticket) : nullptr;
        if (ticket && !preview)
            return MBF_STALE;
        if (!r.cache) {
            auto all = collect(p.layout().catalog);
            std::erase_if(all, [&](const Modifier& m) {
                if (m.property != id)
                    return true;
                // The scalar API has no resource, storage or component selector.
                return !m.filter.empty() && !recipe_power(m.property, m.filter);
            });
            r.cache = std::make_unique<PropertyCache>(
                std::make_shared<ModifierPlan>(p.layout().catalog, std::vector{s.rule}, all));
        }
        const auto current = preview ? EffectInputs{} : p.inputs(p.inventory());
        const auto& inputs = preview ? preview->inputs : current;
        const double base = r.base.value_or(s.base);
        const auto& result = r.cache->resolve(id, base, inputs.active, inputs.weights);
        MbfEffectResult value{base,
                              result.value,
                              p.key().revision,
                              MBF_UNSUPPORTED,
                              result.limited,
                              static_cast<uint32_t>(result.groups.size())};
        strcpy_s(value.unit, s.unit.c_str());
        if (r.conflict)
            strcpy_s(value.reason, "Conflicting application claims");
        else if (r.failed)
            strcpy_s(value.reason, "Binding failed or incompatible");
        else if (r.consumer)
            value.mode = MBF_CONSUMER;
        else if (s.rule.id == electricity_property) {
            const auto rate = p.routes.find(rate_property);
            if (rate != p.routes.end() && rate->second.adapter && !rate->second.claimed &&
                !rate->second.failed && !rate->second.conflict)
                value.mode = MBF_FRAMEWORK;
            else
                strcpy_s(value.reason, "No native recipe adapter");
        } else if (r.adapter && s.rule.id == rate_property)
            value.mode = MBF_FRAMEWORK;
        else
            strcpy_s(value.reason,
                     s.rule.id == rate_property ? "Native production is unverified" : "Consumer unavailable");
        if (breakdown) {
            if (index >= result.groups.size())
                return MBF_NOT_FOUND;
            const auto& g = result.groups[index];
            *breakdown = {g.before, g.after, g.contributions};
            strcpy_s(breakdown->group, g.id.c_str());
        }
        *out = value;
        return MBF_OK;
    });
}
uint32_t dispatch(uint64_t h, const char* id) noexcept {
    MbfEffectResult result{};
    // The production route owns both factors and releases them together.
    if (identifier(id) == electricity_property) {
        const auto power = query(h, id, 0, &result, 0, nullptr);
        if (power != MBF_OK || result.mode != MBF_FRAMEWORK)
            return power == MBF_OK ? MBF_DENIED : power;
        return dispatch(h, rate_property);
    }
    auto status = query(h, id, 0, &result, 0, nullptr);
    if (status != MBF_OK)
        return status;
    return route(h, id, [&](EquipmentPanel&, EffectRoute& r, const Spec&) {
        if (!result.mode)
            return MBF_DENIED;
        if (r.delivered == result.revision)
            return MBF_OK;
        r.delivered = result.revision;
        auto apply = result.mode == MBF_CONSUMER ? r.consumer : r.adapter;
        r.failed = true;
        if (guard([&] { return apply(h, id, &result); }) != MBF_OK) {
            refresh_building(h);
            (void)guard([&] { return apply(h, id, nullptr); });
            r.delivered = 0;
            return MBF_ERROR;
        }
        r.failed = false;
        if (signals::listening() && r.lastValue.value_or(result.base) != result.value) {
            auto event = signals::binding(h);
            signals::copy(event.propertyId, id);
            event.oldValue = r.lastValue.value_or(result.base);
            event.newValue = result.value;
            signals::emit(event, MBF_EVENT_EFFECTS_CHANGED);
        }
        r.lastValue = result.value;
        return MBF_OK;
    });
}
uint32_t apply_production(uint64_t h, const char*, const MbfEffectResult* result) {
    const auto status = guard([&]() -> uint32_t {
        if (!result) {
            grid::set_production(h, nullptr);
            return MBF_OK;
        }
        const auto* panel = bound_panel(h);
        if (!panel)
            return MBF_NOT_FOUND;
        const auto factors = production_factors(panel->layout().catalog, panel->inputs(panel->inventory()));
        const grid::Production value{result->value, factors ? factors->electricity : 1};
        grid::set_production(h, &value);
        return MBF_OK;
    });
    return status == MBF_OK ? MBF_OK : MBF_ERROR;
}
} // namespace
void set_diagnostic(Diagnostic sink) noexcept {
    diagnostic = sink;
}
std::span<const Modifier> registered_modifiers() noexcept {
    return modifiers();
}
std::vector<Modifier> site_modifiers(const Catalog& catalog) {
    return collect(catalog);
}
Emissions factory_emissions(const Catalog& catalog, const EffectInputs& inputs) {
    auto effects = collect(catalog);
    constexpr auto waste = "mbf:waste_production";
    constexpr auto air = "mbf:pollution_production";
    std::erase_if(effects, [&](const Modifier& m) { return m.property != waste && m.property != air; });
    if (effects.empty())
        return {};
    const std::vector rules{builtin_rule(*builtin_property(waste)), builtin_rule(*builtin_property(air))};
    PropertyCache cache(std::make_shared<ModifierPlan>(catalog, rules, effects));
    return {cache.resolve(waste, 1, inputs.active, inputs.weights).value,
            cache.resolve(air, 1, inputs.active, inputs.weights).value};
}
std::optional<ProductionFactors> production_factors(const Catalog& catalog, const EffectInputs& inputs,
                                                    double base) {
    auto used = collect(catalog);
    std::vector<Modifier> power;
    for (const auto& m : used)
        if (recipe_power(m.property, m.filter))
            power.push_back(m);
    std::erase_if(used, [](const Modifier& m) { return m.property != rate_property; });
    // A base other than 1 changes the building also without a production effect.
    if (used.empty() && power.empty() && base == 1)
        return std::nullopt;
    const auto& rule = specs().find(rate_property)->second.rule;
    const auto resolve = [&] {
        PropertyCache cache(std::make_shared<ModifierPlan>(catalog, std::vector{rule}, used));
        return cache.resolve(rate_property, base, inputs.active, inputs.weights).value;
    };
    ProductionFactors out;
    out.amount = resolve();
    std::erase_if(used, [](const Modifier& m) { return !m.scales_electricity; });
    out.electricity = resolve();
    if (!power.empty()) {
        const auto& rulePower = specs().at(electricity_property).rule;
        PropertyCache independent(std::make_shared<ModifierPlan>(catalog, std::vector{rulePower}, power));
        out.electricity *= independent.resolve(electricity_property, 1, inputs.active, inputs.weights).value;
        if (!std::isfinite(out.electricity))
            throw std::invalid_argument("Non-finite electricity multiplier");
    }
    return out;
}
void bind_production(uint64_t handle, const char* asset, uint32_t type) noexcept {
    try {
        if (!production::supports(type) || production::sources().find(asset))
            return;
        auto* panel = bound_panel(handle);
        if (!panel || panel->effects_expired)
            return;
        if (!panel->routes.contains(rate_property) && !production_modifiers(panel->layout().catalog))
            return;
        auto& r = panel->routes[rate_property];
        if (r.claimed || r.conflict || r.failed)
            return;
        r.adapter = apply_production;
        r.delivered = 0;
        (void)dispatch(handle, rate_property);
        refresh_building(handle);
    } catch (...) {
    }
}
Names effect_properties(const Catalog& catalog, std::string_view equipment) {
    Names names;
    for (const auto& m : collect(catalog))
        if (m.equipment == equipment)
            names.insert(m.property);
    return names;
}
void notify_effects(EquipmentPanel& p) noexcept {
    auto h = p.key().session;
    if (bound_panel(h) != &p)
        return;
    for (auto& [id, r] : p.routes)
        if (r.delivered && !r.failed) {
            if (dispatch(h, id.c_str()) != MBF_OK && !r.failed) {
                r.failed = true;
                auto fn = r.consumer ? r.consumer : r.adapter;
                (void)guard([&] { return fn(h, id.c_str(), nullptr); });
                r.delivered = 0;
            }
        }
    refresh_building(h);
}
void release_effects(EquipmentPanel& p) noexcept {
    for (auto& [id, r] : p.routes)
        if (r.delivered) {
            auto callback = r.consumer ? r.consumer : r.adapter;
            (void)guard([&] { return callback(p.key().session, id.c_str(), nullptr); });
        }
}
bool property_registered(std::string_view owner) {
    return std::any_of(specs().begin(), specs().end(),
                       [&](const auto& entry) { return entry.second.rule.owner == owner; });
}
std::optional<MbfEffectResult> provider_result(const Catalog& catalog, const std::string& id,
                                               const Quantities& active, uint64_t revision,
                                               std::optional<double> base) {
    auto it = specs().find(id);
    if (it == specs().end())
        return std::nullopt;
    auto mods = collect(catalog);
    std::erase_if(mods, [&](const Modifier& m) { return m.property != id || !active.contains(m.equipment); });
    if (mods.empty())
        return std::nullopt;
    const auto& spec = it->second;
    PropertyCache cache(std::make_shared<ModifierPlan>(catalog, std::vector{spec.rule}, mods));
    MbfEffectResult out{};
    out.base = base.value_or(spec.base);
    const auto& value = cache.resolve(id, out.base, active);
    out.value = value.value;
    out.mode = MBF_CONSUMER;
    out.limited = value.limited;
    out.groupCount = static_cast<uint32_t>(value.groups.size());
    out.revision = revision;
    std::snprintf(out.unit, sizeof(out.unit), "%s", spec.unit.c_str());
    return out;
}
void validate_effects(const Catalog& catalog) {
    validate_expansions(catalog);
    std::vector<PropertyDefinition> rules;
    for (const auto& entry : specs())
        rules.push_back(entry.second.rule);
    (void)ModifierPlan(catalog, rules, collect(catalog));
}
namespace {
struct Consumer {
    std::vector<std::string> properties;
    MbfApplyEffect callback;
};
auto& consumers() {
    static std::map<std::string, Consumer, std::less<>> registry;
    return registry;
}
uint32_t register_consumer(const char* name, uint32_t count, const char* const* properties,
                           MbfApplyEffect callback) noexcept {
    return guard([&]() -> uint32_t {
        if (identifier(name).empty() || !count || count > 128 || !properties || !callback)
            return MBF_INVALID;
        Consumer entry{{}, callback};
        Names seen;
        for (uint32_t i = 0; i < count; ++i) {
            const auto* id = properties[i];
            if (identifier(id).empty() || !seen.insert(id).second)
                return MBF_INVALID;
            if (!specs().contains(id))
                return MBF_NOT_FOUND;
            if (builtin_property(id) && identifier(id) != rate_property)
                return MBF_DENIED;
            entry.properties.emplace_back(id);
        }
        return consumers().emplace(name, std::move(entry)).second ? MBF_OK : MBF_DUPLICATE;
    });
}
uint32_t create_bound(const char* name, const MbfInventorySpec* spec, uint64_t* handle) noexcept {
    if (!handle || identifier(name).empty())
        return MBF_INVALID;
    const auto it = consumers().find(identifier(name));
    if (it == consumers().end())
        return MBF_NOT_FOUND;
    const auto& api = inventory_service();
    uint64_t next{};
    auto rc = api.create(spec, &next);
    if (rc != MBF_OK)
        return rc;
    for (const auto& id : it->second.properties) {
        rc = claim(next, id.c_str(), name, MBF_EFFECTS_VERSION, it->second.callback);
        if (rc != MBF_OK)
            break;
    }
    if (rc == MBF_OK)
        for (const auto& id : it->second.properties) {
            rc = dispatch(next, id.c_str());
            if (rc != MBF_OK)
                break;
        }
    if (rc != MBF_OK)
        (void)api.close(next);
    else
        *handle = next;
    return rc;
}
} // namespace
const MbfEffectsApi& effect_service() noexcept {
    static const MbfLinkedEffectsApi api{
        {{sizeof(MbfLinkedEffectsApi), MBF_EFFECTS_VERSION, define, add, load, claim, set_base, condition,
          query, dispatch, operating, invalidate},
         MBF_PRODUCTION_EFFECTS_VERSION,
         add_production},
        MBF_LINKED_EFFECTS_VERSION,
        register_consumer,
        create_bound};
    return api.previous.effects;
}
} // namespace mbf
