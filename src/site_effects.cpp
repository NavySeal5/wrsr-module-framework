#include "native_effects.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <stdexcept>
namespace mbf {
namespace {
using CargoRates = std::map<std::string, Properties, std::less<>>;
} // namespace
struct SiteEffects::Index {
    struct Slot {
        bool active{};
        std::optional<double> ratio;
        std::optional<PreparedProperty> plan;
    };
    std::array<Slot, std::size(builtin_table)> slots{};
    Properties components;
    CargoRates load, unload;
};
namespace {
bool enabled(const Modifier& effect, const Quantities& active) noexcept {
    const auto it = active.find(effect.equipment);
    return it != active.end() && it->second;
}
// The empty family is the default vehicle class. Each row has a default rate
// for a resource without a specific rule or for an unsplit transfer budget.
CargoRates prepare_cargo(const SiteEffects& site, std::string_view property) {
    // Limit preparation work per direction. Larger sets use the full evaluator on demand.
    constexpr std::size_t maxRates = 128, maxRules = 256;
    CargoRates rates;
    auto& common = rates[""];
    std::vector<Modifier> selected;
    for (const auto& m : site.rules()) {
        if (m.property != property)
            continue;
        if (selected.size() == maxRules)
            return {};
        selected.push_back(m);
        if (enabled(m, site.active))
            rates[m.filter.family].try_emplace(m.filter.resource);
    }
    std::size_t remaining = maxRates;
    for (auto& [family, row] : rates) {
        row.try_emplace("");
        if (!family.empty())
            row.insert(common.begin(), common.end());
        if (row.size() > remaining)
            return {};
        remaining -= row.size();
    }
    for (auto& [family, row] : rates) {
        for (auto& [resource, value] : row) {
            PropertyTarget target{1, {}, family};
            if (!resource.empty())
                target.resources.emplace(resource);
            value = evaluate_targets(site.definitions(), property, std::span(&target, 1), selected,
                                     site.active, site.weights)
                        .front()
                        .value;
        }
    }
    return rates;
}
} // namespace
double SiteEffects::cargo_ratio(PropertyKey key, std::string_view resource, std::string_view family) const {
    const bool loading = key.slot == property_keys::loading_speed.slot;
    if (!loading && key.slot != property_keys::unloading_speed.slot)
        throw std::invalid_argument("Unknown transfer property");
    if (index) {
        if (!index->slots[key.slot].active)
            return 1;
        const auto& rates = loading ? index->load : index->unload;
        if (!rates.empty()) {
            // The empty key sorts first in both maps.
            auto row = rates.find(family);
            if (row == rates.end())
                row = rates.begin();
            const auto rate = row->second.find(resource);
            return rate == row->second.end() ? row->second.begin()->second : rate->second;
        }
    }
    PropertyTarget target{1, {}, std::string(family)};
    if (!resource.empty())
        target.resources.emplace(resource);
    return resolve(builtin_table[key.slot].id, target);
}
bool SiteEffects::has_active(PropertyKey property) const noexcept {
    return property.slot < std::size(builtin_table) &&
           (index ? index->slots[property.slot].active : has_active(builtin_table[property.slot].id));
}
bool SiteEffects::has_active(std::string_view property) const noexcept {
    if (index)
        if (const auto key = find_property_key(property))
            return index->slots[key->slot].active;
    return std::any_of(rules().begin(), rules().end(),
                       [&](const auto& m) { return m.property == property && enabled(m, active); });
}
std::shared_ptr<const SiteEffects> SiteEffects::freeze() && {
    index.reset();
    if (active.empty())
        return std::make_shared<const SiteEffects>(std::move(*this));
    auto data = std::make_shared<Index>();
    Names components;
    for (const auto& m : rules()) {
        if (!enabled(m, active))
            continue;
        if (const auto key = find_property_key(m.property))
            data->slots[key->slot].active = true;
        if (m.property == electricity_property && !recipe_power(m.property, m.filter))
            components.insert(m.filter.component);
    }
    // Ratios always use base 1. People limits and quality depend on values at the call site.
    for (const auto& component : components) {
        try {
            data->components.emplace(component, resolve(electricity_property, {1, {}, {}, component}));
        } catch (const std::invalid_argument&) {
            // A failed component leaves all other hooks available.
        }
    }
    for (std::size_t i = 0; i < data->slots.size(); ++i) {
        auto& slot = data->slots[i];
        if (!slot.active)
            continue;
        const auto* meta = &builtin_table[i];
        const std::string_view property = meta->id;
        if (property == electricity_property || property == "mbf:module_slots")
            continue;
        try {
            if (i == property_keys::loading_speed.slot) {
                data->load = prepare_cargo(*this, property);
            } else if (i == property_keys::unloading_speed.slot) {
                data->unload = prepare_cargo(*this, property);
            } else if (property == "mbf:water_consumption" || property == "mbf:heating_consumption" ||
                       property == "mbf:sewage_production" || property == "mbf:waste_production" ||
                       property == "mbf:pollution_production") {
                slot.ratio = resolve(property, {1});
            } else if (meta->integral || property == "mbf:service_slots" ||
                       property == "mbf:living_quality") {
                std::vector<Modifier> selected;
                for (const auto& m : rules())
                    if (m.property == property && m.filter.empty() && enabled(m, active))
                        selected.push_back(m);
                slot.plan.emplace(ModifierPlan(definitions(), {builtin_rule(*meta)}, selected), property,
                                  active, weights);
            }
        } catch (const std::invalid_argument&) {
            // Keep the ordinary checked path for this property.
        }
    }
    index = std::move(data);
    return std::make_shared<const SiteEffects>(std::move(*this));
}
std::optional<double> SiteEffects::cached_value(PropertyKey property, double base,
                                                std::string_view component) const {
    if (!index || !std::isfinite(base) || base < 0 || property.slot == property_keys::module_slots.slot)
        return {};
    const auto& slot = index->slots[property.slot];
    const bool integral = builtin_table[property.slot].integral;
    if (!slot.active)
        return integral ? std::floor(base) : base;
    if (base == 1) {
        if (slot.ratio)
            return slot.ratio;
        if (property.slot == property_keys::electricity_consumption.slot && !component.empty() &&
            component != "recipe") {
            if (auto it = index->components.find(component); it != index->components.end())
                return it->second;
        }
    }
    if (slot.plan) {
        const auto value = slot.plan->resolve(base);
        return integral ? std::floor(value) : value;
    }
    return {};
}
double SiteEffects::resolve_base(PropertyKey property, double base) const {
    if (property.slot >= std::size(builtin_table))
        throw std::invalid_argument("Unknown built-in property");
    if (const auto value = cached_value(property, base, {}))
        return *value;
    return resolve(builtin_table[property.slot].id, {base});
}
double SiteEffects::resolve_base(std::string_view property, double base) const {
    return resolve(property, {base});
}
double SiteEffects::resolve(std::string_view property, const PropertyTarget& target) const {
    if (index && target.occupied == 0) {
        if (const auto key = find_property_key(property)) {
            if (const auto value = cached_value(*key, target.base, target.component))
                return *value;
        }
    }
    return evaluate_targets(definitions(), property, std::span(&target, 1), rules(), active, weights)
        .front()
        .value;
}
float SiteEffects::electricity(std::string_view component, float request) const noexcept {
    if (!(request > 0) || !std::isfinite(request) || component.empty() || component == "recipe")
        return request;
    try {
        double ratio;
        if (index) {
            const auto found = index->components.find(component);
            if (found == index->components.end())
                return request;
            ratio = found->second;
        } else
            ratio = resolve(electricity_property, {1, {}, {}, std::string(component)});
        const double value = request * ratio;
        if (value >= 0 && value <= std::numeric_limits<float>::max())
            return static_cast<float>(value);
    } catch (...) {
    }
    return request;
}
} // namespace mbf
