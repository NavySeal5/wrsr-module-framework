#include "recipe_effects.hpp"
#include "builtin_properties.hpp"
#include "resource_families.hpp"
#include "selectors.hpp"
#include <algorithm>
#include <cmath>
namespace mbf {
namespace {
constexpr std::array<std::string_view, 3> ids{"mbf:production", "mbf:consumption",
                                              "mbf:consumption_per_second"};
}
bool recipe_property(std::string_view property) noexcept {
    return std::find(ids.begin(), ids.end(), property) != ids.end();
}
namespace {
double lookup(const Properties& rows, std::string_view resource, double fallback) noexcept {
    auto entry = rows.find(resource);
    if (entry == rows.end())
        entry = rows.find(std::string_view{});
    return entry == rows.end() ? fallback : entry->second;
}

// Compile absolute and proportional groups independently. Native worker, time and
// shortfall factors already apply to the temporary quantity, not the design value.
void compile(RecipeTable& table, std::size_t kind, const std::string& family, const Catalog& catalog,
             const Quantities& active, const Weights& weights, const std::vector<Modifier>& effects) {
    Names resources;
    for (const auto& m : effects)
        if (m.filter.family.empty() || m.filter.family == family)
            resources.insert(m.filter.resource);
    if (resources.empty())
        return;
    auto rule = builtin_rule(*builtin_property(ids[kind]));
    // Apply the minimum once, after the signed flat sum and the percentages.
    rule.minimum.reset();
    const std::vector rules{rule};
    for (const auto& resource : resources) {
        std::vector<Modifier> flat, proportional;
        for (const auto& m : effects) {
            if ((!m.filter.family.empty() && m.filter.family != family) ||
                (!m.filter.resource.empty() && m.filter.resource != resource))
                continue;
            (m.group == "mbf:flat" ? flat : proportional).push_back(m);
        }
        auto resolve = [&](double base, const auto& group) {
            if (group.empty())
                return base;
            PropertyCache cache(std::make_shared<ModifierPlan>(catalog, rules, group));
            return cache.resolve(ids[kind], base, active, weights).value;
        };
        table.flats[kind].emplace(resource, resolve(0., flat));
        table.ratios[kind].emplace(resource, resolve(1., proportional));
    }
}
} // namespace

double RecipeEffects::factor(std::string_view asset, std::string_view resource, bool input) const noexcept {
    return factor(building_facts(asset), resource, input);
}
double RecipeEffects::factor(const BuildingFacts* design, std::string_view resource,
                             bool input) const noexcept {
    const auto kind = input ? recipe_input_kind(design, resource) : 0;
    if (input && !kind)
        return 1;
    const auto* row = recipe_coefficient(design, resource, kind);
    const RecipeTable* table = this;
    if (!families.empty()) {
        const auto family = row ? std::string_view(row->family) : resource_family(resource);
        const auto found = families.find(family);
        if (found != families.end() && !found->second.ratios[kind].empty())
            table = &found->second;
    }
    const double ratio = lookup(table->ratios[kind], resource, 1.);
    const double flat = lookup(table->flats[kind], resource, 0.);
    const double factor =
        flat != 0 && row && row->amount > 0 ? (row->amount + flat) * ratio / row->amount : ratio;
    return std::isfinite(factor) && factor <= (std::numeric_limits<float>::max)() ? (std::max)(factor, 0.)
                                                                                  : 1.;
}
std::shared_ptr<const RecipeEffects> recipe_effects(const Catalog& catalog, const Quantities& active,
                                                    const Weights& weights) {
    std::shared_ptr<RecipeEffects> result;
    for (std::size_t i = 0; i < ids.size(); ++i) {
        std::vector<Modifier> effects;
        Names families;
        for (const auto& [id, qty] : active) {
            const auto* part = catalog.find(id);
            if (!qty || !part)
                continue;
            for (const auto& e : part->rules.effects) {
                if (e.property != ids[i] ||
                    (e.group != "mbf:flat" && e.group != "mbf:additive" && e.group != "mbf:multiplicative"))
                    continue;
                if (!e.filter.family.empty())
                    families.insert(e.filter.family);
                effects.push_back(
                    {id.substr(0, id.find(':')), e.id, id, e.property, e.group, e.value, false, e.filter});
            }
        }
        if (effects.empty())
            continue;
        if (!result)
            result = std::make_shared<RecipeEffects>();
        compile(*result, i, {}, catalog, active, weights, effects);
        for (const auto& family : families)
            compile(result->families[family], i, family, catalog, active, weights, effects);
    }
    return result;
}
} // namespace mbf
