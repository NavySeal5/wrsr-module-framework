#include "builtin_properties.hpp"
#include "identifier.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace mbf {
namespace {
bool member(std::string_view id, std::initializer_list<std::string_view> values) noexcept {
    return std::find(values.begin(), values.end(), id) != values.end();
}

bool matches(std::string_view property, const EffectFilter& f, const PropertyTarget& t) {
    if (!f.family.empty() && f.family != t.family)
        return false;
    if (property == electricity_property)
        return t.component == (f.component.empty() ? "recipe" : f.component);
    return f.resource.empty() || t.resources.contains(f.resource);
}
} // namespace

std::span<const BuiltinProperty> builtin_properties() noexcept {
    return builtin_table;
}

const BuiltinProperty* builtin_property(std::string_view id) noexcept {
    if (const auto key = find_property_key(id))
        return &builtin_table[key->slot];
    return nullptr;
}

PropertyDefinition builtin_rule(const BuiltinProperty& property) {
    return {"mbf",
            property.id,
            {{"mbf:flat", Stacking::flat},
             {"mbf:additive", Stacking::additive_percentage},
             {"mbf:multiplicative", Stacking::multiplicative_percentage},
             {"mbf:strongest", Stacking::strongest},
             {"mbf:diminishing", Stacking::diminishing},
             {"mbf:minimum", Stacking::minimum},
             {"mbf:maximum", Stacking::maximum},
             {"mbf:override", Stacking::override_value}},
            0,
            {}};
}
bool recipe_power(std::string_view property, const EffectFilter& filter) noexcept {
    return property == electricity_property && (filter.component.empty() || filter.component == "recipe");
}
bool valid_filter(std::string_view property, const EffectFilter& f) noexcept {
    if (property == "mbf:module_slots")
        return !f.category.empty() && identifier(f.category.c_str()) == f.category && f.component.empty() &&
               f.family.empty() && f.resource.empty();
    if (!f.category.empty())
        return false;
    if (property == electricity_property)
        return f.resource.empty() && f.family.empty() &&
               member(f.component, {"", "recipe", "lighting", "living", "heating", "loading", "unloading"});
    if (!f.component.empty())
        return false;
    if (!member(property, {"mbf:production", "mbf:consumption", "mbf:consumption_per_second",
                           "mbf:loading_speed", "mbf:unloading_speed"}))
        return f.empty();
    if (!member(f.family, {"", "aggregate", "open", "covered", "cooler", "oil", "cement", "concrete", "crops",
                           "livestock", "water", "sewage", "waste", "nuclear1", "nuclear2", "cryo",
                           "hypergolic", "vehicles", "general"}))
        return false;
    return f.resource.size() <= 127 &&
           f.resource.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-.") == std::string::npos;
}

std::vector<PropertyResult> evaluate_targets(const Catalog& catalog, std::string_view property,
                                             std::span<const PropertyTarget> targets,
                                             std::span<const Modifier> effects, const Quantities& active,
                                             const Weights& weights) {
    const auto* meta = builtin_property(property);
    if (!meta || property == "mbf:module_slots")
        throw std::invalid_argument("Expected a numerical building property");
    std::vector<std::vector<Modifier>> per_target(targets.size());
    for (const auto& t : targets)
        if (!std::isfinite(t.base) || t.base < 0 || !std::isfinite(t.occupied) || t.occupied < 0)
            throw std::invalid_argument("Invalid original value or occupancy");
    for (const auto& m : effects) {
        if (m.property != property)
            continue;
        if (!valid_filter(property, m.filter))
            throw std::invalid_argument("Invalid effect filter");
        for (std::size_t i = 0; i < targets.size(); ++i)
            if (matches(property, m.filter, targets[i]))
                per_target[i].push_back(m);
    }
    std::vector<PropertyResult> results;
    const std::vector rules{builtin_rule(*meta)};
    for (std::size_t i = 0; i < targets.size(); ++i) {
        const auto& t = targets[i];
        PropertyCache cache(std::make_shared<ModifierPlan>(catalog, rules, per_target[i]));
        auto result = cache.resolve(property, t.base, active, weights);
        if (meta->integral)
            result.value = std::floor(result.value);
        if (result.value < t.occupied) {
            result.value = t.occupied;
            result.limited = true;
        }
        results.push_back(std::move(result));
    }
    return results;
}

void validate_expansions(const Catalog& catalog) {
    // An expansion in category A cannot rely on its own capacity, even through B.
    std::map<std::string, Names> outgoing;
    std::map<std::string, std::size_t> incoming;
    for (const auto& [id, def] : catalog.definitions()) {
        for (const auto& e : def.rules.effects) {
            if (e.property != "mbf:module_slots")
                continue;
            if (!valid_filter(e.property, e.filter) || e.group != "mbf:flat" ||
                !(e.value >= 1 && e.value <= 4096) || e.value != std::floor(e.value))
                throw std::invalid_argument("Invalid slot expansion on " + id);
            incoming.try_emplace(def.category, 0);
            if (outgoing[def.category].insert(e.filter.category).second)
                ++incoming[e.filter.category];
        }
    }
    std::vector<std::string> ready;
    for (const auto& [name, count] : incoming)
        if (!count)
            ready.push_back(name);
    while (!ready.empty()) {
        auto name = std::move(ready.back());
        ready.pop_back();
        for (const auto& child : outgoing[name])
            if (--incoming.at(child) == 0)
                ready.push_back(child);
        incoming.erase(name);
    }
    if (!incoming.empty())
        throw std::invalid_argument("Circular slot expansion for " + incoming.begin()->first);
}

std::uint32_t expanded_capacity(const Catalog& catalog, std::string_view category, std::uint32_t base,
                                std::uint32_t limit, const Quantities& active, const Weights& weights) {
    if (base > limit)
        throw std::invalid_argument("Base exceeds slot limit");
    validate_expansions(catalog);
    std::vector<Modifier> effects;
    for (const auto& [id, def] : catalog.definitions())
        for (const auto& e : def.rules.effects)
            if (e.property == "mbf:module_slots" && e.filter.category == category)
                effects.push_back({id.substr(0, id.find(':')), e.id, id, e.property, e.group, e.value});
    const std::vector rules{builtin_rule(*builtin_property("mbf:module_slots"))};
    PropertyCache cache(std::make_shared<ModifierPlan>(catalog, rules, effects));
    const auto value = cache.resolve("mbf:module_slots", base, active, weights).value;
    return static_cast<std::uint32_t>(
        std::clamp(value, static_cast<double>(base), static_cast<double>(limit)));
}
} // namespace mbf
