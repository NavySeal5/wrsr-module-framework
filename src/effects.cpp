#include "effects.hpp"
#include "building_modules.hpp"
#include "definitions.hpp"
#include "equipment.hpp"
#include "equipment_panel.hpp"
#include "grid.hpp"
#include "identifier.hpp"
#include "inventory_service.hpp"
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
    static std::map<std::string, Spec, std::less<>> registry{
        {rate_property,
         {{"mbf",
           rate_property,
           {{"mbf:flat", Stacking::flat},
            {"mbf:additive", Stacking::additive_percentage},
            {"mbf:multiplicative", Stacking::multiplicative_percentage},
            {"mbf:strongest", Stacking::strongest},
            {"mbf:diminishing", Stacking::diminishing},
            {"mbf:minimum", Stacking::minimum},
            {"mbf:maximum", Stacking::maximum},
            {"mbf:override", Stacking::override_value}},
           0,
           {}},
          "ratio",
          1}}};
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
            all.push_back(
                {id.substr(0, id.find(':')), e.id, id, e.property, e.group, e.value, e.scales_electricity});
    for (const auto& m : modifiers())
        if (catalog.find(m.equipment))
            all.push_back(m);
    return all;
}
size_t production_modifiers(const Catalog& catalog) {
    const auto all = collect(catalog);
    return static_cast<size_t>(
        std::count_if(all.begin(), all.end(), [](const Modifier& m) { return m.property == rate_property; }));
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
        if (electricity)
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
            p->refresh(std::move(props), p->order() ? std::nullopt : p->work());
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
            std::erase_if(all, [&](const Modifier& m) { return m.property != id; });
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
        else if (r.adapter && s.rule.id == rate_property)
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
std::optional<ProductionFactors> production_factors(const Catalog& catalog, const EffectInputs& inputs,
                                                    double base) {
    auto used = collect(catalog);
    std::erase_if(used, [](const Modifier& m) { return m.property != rate_property; });
    // A base other than 1 changes the building also without a production effect.
    if (used.empty() && base == 1)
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
void validate_effects(const Catalog& catalog) {
    std::vector<PropertyDefinition> rules;
    for (const auto& entry : specs())
        rules.push_back(entry.second.rule);
    (void)ModifierPlan(catalog, rules, collect(catalog));
}
const MbfEffectsApi& effect_service() noexcept {
    static const MbfProductionEffectsApi api{{sizeof(MbfProductionEffectsApi), MBF_EFFECTS_VERSION, define,
                                              add, load, claim, set_base, condition, query, dispatch,
                                              operating, invalidate},
                                             MBF_PRODUCTION_EFFECTS_VERSION,
                                             add_production};
    return api.effects;
}
} // namespace mbf
