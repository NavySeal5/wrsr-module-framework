#include "modifiers.hpp"
#include "identifier.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace mbf {
namespace {
bool owned(const std::string& id, const std::string& owner) {
    return !id.empty() && identifier(id.c_str()) == id && id.substr(0, id.find(':')) == owner;
}

double finite_value(double value) {
    if (!std::isfinite(value)) {
        throw std::invalid_argument("Non-finite modifier input or result");
    }
    return value;
}

void validate(const ModifierGroup& group) {
    if (group.id.empty() || identifier(group.id.c_str()) != group.id) {
        throw std::invalid_argument("Invalid modifier group ID");
    }
    switch (group.method) {
    case Stacking::diminishing:
        if (!std::isfinite(group.retention) || group.retention < 0 || group.retention > 1) {
            throw std::invalid_argument("Invalid diminishing return factor");
        }
        break;
    case Stacking::custom:
        if (!group.calculate) {
            throw std::invalid_argument("Missing custom modifier function");
        }
        break;
    case Stacking::flat:
    case Stacking::additive_percentage:
    case Stacking::multiplicative_percentage:
    case Stacking::strongest:
    case Stacking::minimum:
    case Stacking::maximum:
    case Stacking::override_value:
        break;
    default:
        throw std::invalid_argument("Unknown modifier method");
    }
}

bool strongest(double a, double b) {
    return std::abs(a) > std::abs(b);
}

void collect(const ModifierGroup& rule, std::span<const Modifier> effects, const Quantities& inputs,
             const Weights& weights, std::vector<double>& contributions) {
    contributions.clear();
    for (const auto& effect : effects) {
        const auto quantity = inputs.find(effect.equipment);
        if (quantity == inputs.end() || !quantity->second)
            continue;
        if (auto it = weights.find(effect.equipment); it != weights.end()) {
            if (it->second.size() != quantity->second)
                throw std::invalid_argument("Invalid wear samples");
            for (double factor : it->second)
                contributions.push_back(finite_value(factor * effect.value));
        } else
            contributions.insert(contributions.end(), quantity->second, effect.value);
    }
    // Preserve modifier ID order for equal magnitudes.
    if (rule.method == Stacking::diminishing)
        std::stable_sort(contributions.begin(), contributions.end(), strongest);
}

double combine(const ModifierGroup& group, double base, std::span<const double> inputs) {
    if (inputs.empty()) {
        return base;
    }
    switch (group.method) {
    case Stacking::flat:
    case Stacking::additive_percentage: {
        double total = 0;
        for (const double value : inputs) {
            total = finite_value(total + value);
        }
        return group.method == Stacking::flat ? base + total : base * (1 + total);
    }
    case Stacking::multiplicative_percentage:
        for (const double value : inputs) {
            base = finite_value(base * (1 + value));
        }
        return base;
    case Stacking::strongest:
        return base + *std::min_element(inputs.begin(), inputs.end(), strongest);
    case Stacking::diminishing: {
        double weight = 1;
        for (const double value : inputs) {
            base = finite_value(base + value * weight);
            weight *= group.retention;
        }
        return base;
    }
    case Stacking::minimum:
        return std::max(base, *std::max_element(inputs.begin(), inputs.end()));
    case Stacking::maximum:
        return std::min(base, *std::min_element(inputs.begin(), inputs.end()));
    case Stacking::override_value:
        return inputs.front();
    case Stacking::custom:
        return group.calculate(base, inputs);
    }
    throw std::invalid_argument("Unknown stacking method");
}
} // namespace

ModifierPlan::ModifierPlan(const Catalog& catalog, const std::vector<PropertyDefinition>& properties,
                           const std::vector<Modifier>& modifiers) {
    for (const auto& property : properties) {
        if (!owned(property.id, property.owner) || properties_.contains(property.id) ||
            (property.minimum && !std::isfinite(*property.minimum)) ||
            (property.maximum && !std::isfinite(*property.maximum)) ||
            (property.minimum && property.maximum && *property.minimum > *property.maximum)) {
            throw std::invalid_argument("Invalid or duplicate property " + property.id);
        }
        auto& compiled = properties_[property.id];
        compiled.minimum = property.minimum;
        compiled.maximum = property.maximum;
        Names names;
        for (const auto& group : property.groups) {
            validate(group);
            if (!names.insert(group.id).second) {
                throw std::invalid_argument("Duplicate modifier group " + group.id);
            }
            compiled.groups.push_back({group, {}});
        }
    }

    Names ids;
    for (const auto& effect : modifiers) {
        const auto property = properties_.find(effect.property);
        if (!owned(effect.id, effect.owner) || !ids.insert(effect.id).second ||
            !catalog.find(effect.equipment) || property == properties_.end() ||
            !std::isfinite(effect.value)) {
            throw std::invalid_argument("Invalid or duplicate modifier " + effect.id);
        }
        auto& compiled = property->second;
        auto found = std::find_if(compiled.groups.begin(), compiled.groups.end(),
                                  [&](const auto& group) { return group.rule.id == effect.group; });
        if (found == compiled.groups.end()) {
            throw std::invalid_argument("Unknown modifier group " + effect.group);
        }
        const bool replacement = found->rule.method == Stacking::override_value;
        const bool property_owner = owned(effect.property, effect.owner);
        if (!property_owner && (replacement || !found->rule.allowed_mods.empty()) &&
            !found->rule.allowed_mods.contains(effect.owner)) {
            throw std::invalid_argument("Modifier permission denied for " + effect.id);
        }
        if (replacement && !found->effects.empty()) {
            throw std::invalid_argument("Conflicting overrides in " + effect.group);
        }
        found->effects.push_back(effect);
        compiled.dependencies.insert(effect.equipment);
    }
    for (auto& pair : properties_) {
        for (auto& group : pair.second.groups) {
            std::sort(group.effects.begin(), group.effects.end(),
                      [](const auto& a, const auto& b) { return a.id < b.id; });
        }
    }
}

Quantities active_equipment(const Inventory& inventory, const SlotProfile& profile, const Catalog& catalog,
                            const Properties& conditions) {
    Quantities counts;
    for (const auto& installed : inventory.records()) {
        if (inventory.operation(profile, catalog, conditions, installed.serial).allowed()) {
            ++counts[installed.id];
        }
    }
    return counts;
}

PreparedProperty::PreparedProperty(ModifierPlan plan, std::string_view property, const Quantities& active,
                                   const Weights& weights) {
    auto found = plan.properties_.find(property);
    if (found == plan.properties_.end())
        throw std::invalid_argument("Unknown building property");
    auto& compiled = found->second;
    minimum_ = compiled.minimum;
    maximum_ = compiled.maximum;
    for (auto& group : compiled.groups) {
        if (group.effects.empty())
            continue;
        std::vector<double> values;
        collect(group.rule, group.effects, active, weights, values);
        if (!values.empty())
            steps_.push_back({std::move(group.rule), std::move(values)});
    }
}

double PreparedProperty::resolve(double base) const {
    double value = finite_value(base);
    for (const auto& step : steps_)
        value = finite_value(combine(step.rule, value, step.contributions));
    if (minimum_)
        value = std::max(value, *minimum_);
    if (maximum_)
        value = std::min(value, *maximum_);
    return value;
}

PropertyCache::PropertyCache(std::shared_ptr<const ModifierPlan> plan) : plan_(std::move(plan)) {
    if (!plan_) {
        throw std::invalid_argument("Missing modifier plan");
    }
}

const PropertyResult& PropertyCache::resolve(std::string_view property, double base, const Quantities& active,
                                             const Weights& weights) {
    const auto found = plan_->properties_.find(property);
    if (found == plan_->properties_.end()) {
        throw std::invalid_argument("Unknown building property");
    }
    finite_value(base);
    const auto& compiled = found->second;
    // Avoid allocating a new input map on a cache hit.
    const auto existing = values_.find(property);
    if (existing != values_.end() && existing->second.base == base && existing->second.weights == weights) {
        const auto count = [](const Quantities& quantities, const std::string& id) {
            const auto it = quantities.find(id);
            return it == quantities.end() ? 0u : it->second;
        };
        const auto matched = [&](const std::string& id) {
            return count(active, id) == count(existing->second.inputs, id);
        };
        if (std::all_of(compiled.dependencies.begin(), compiled.dependencies.end(), matched)) {
            return existing->second.result;
        }
    }
    Quantities inputs;
    for (const auto& id : compiled.dependencies) {
        const auto qty = active.find(id);
        if (qty != active.end() && qty->second) {
            inputs.insert(*qty);
        }
    }

    PropertyResult output{base, {}, false};
    std::vector<double> contributions;
    for (const auto& group : compiled.groups) {
        collect(group.rule, group.effects, inputs, weights, contributions);
        if (!contributions.empty()) {
            const double before = output.value;
            output.value = finite_value(combine(group.rule, before, contributions));
            output.groups.push_back({group.rule.id, contributions.size(), before, output.value});
        }
    }
    const double original = output.value;
    if (compiled.minimum) {
        output.value = std::max(output.value, *compiled.minimum);
    }
    if (compiled.maximum) {
        output.value = std::min(output.value, *compiled.maximum);
    }
    output.limited = output.value != original;
    Entry entry{base, std::move(inputs), weights, std::move(output)};
    return values_.insert_or_assign(found->first, std::move(entry)).first->second.result;
}

void PropertyCache::clear() noexcept {
    values_.clear();
}
} // namespace mbf
