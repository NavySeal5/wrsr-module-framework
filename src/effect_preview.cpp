#include "effect_preview.hpp"
#include "effects.hpp"
#include "native_people_hooks.hpp"
#include "native_utilities.hpp"
#include "recipe_effects.hpp"
#include "resource_families.hpp"
#include "selectors.hpp"
#include <charconv>
#include <cmath>

namespace mbf {
namespace {
using Lines = std::vector<std::wstring>;
using namespace native;

std::wstring wide(std::string_view text) {
    return {text.begin(), text.end()};
}
std::wstring number(double value, bool percent) {
    char buffer[48];
    auto result = std::to_chars(buffer, buffer + sizeof buffer, percent ? 100 * value : value,
                                std::chars_format::general, 6);
    return std::wstring(buffer, result.ptr) + (percent ? L"%" : L"");
}
void change(Lines& lines, const std::string& name, double a, double b, bool percent = false) {
    if (a == b)
        return;
    auto oldValue = number(a, percent), newValue = number(b, percent);
    if (oldValue != newValue)
        lines.push_back(wide(name) + L" " + oldValue + L" -> " + newValue);
}
void unavailable(Lines& lines, const std::string& name) {
    lines.push_back(wide(name) + L" (no design value)");
}
unsigned quantity(const Quantities& q, const std::string& id) {
    auto entry = q.find(id);
    return entry == q.end() ? 0 : entry->second;
}
Quantities installed(const Inventory& inv) {
    Quantities counts;
    for (const auto& item : inv.records())
        ++counts[item.id];
    return counts;
}
void people_values(Lines& lines, const Names& affected, const Properties& numbers, const SiteEffects& a,
                   const SiteEffects& b, bool mixed) {
    using K = people::Kind;
    struct Entry {
        const char* id;
        const char* fact;
        K kind;
    };
    constexpr Entry entries[]{{"mbf:worker_slots", "workers", K::worker},
                              {"mbf:educated_worker_slots", "educatedWorkers", K::educated},
                              {"mbf:resident_capacity", "residentCapacity", K::residence},
                              {"mbf:passenger_capacity", "passengerCapacity", K::passenger},
                              {"mbf:service_slots", "serviceSlots", K::service}};
    for (const auto& e : entries) {
        if (!affected.contains(e.id))
            continue;
        const std::string label =
            e.kind == K::service ? "Customers per staff" : builtin_property(e.id)->label;
        auto found = numbers.find(e.fact);
        if (found == numbers.end() ||
            !(found->second >= 1 && found->second <= (std::numeric_limits<int>::max)())) {
            unavailable(lines, label);
            continue;
        }
        const int base = static_cast<int>(found->second);
        change(lines, label, people::limit(a, e.kind, base, base, 1),
               people::limit(b, e.kind, base, base, 1));
    }
    if (affected.contains("mbf:service_slots") || affected.contains("mbf:worker_slots") ||
        (mixed && affected.contains("mbf:educated_worker_slots"))) {
        const auto staff = numbers.find("workers"), places = numbers.find("serviceSlots");
        const auto valid = [&](auto it) {
            return it != numbers.end() && it->second >= 1 && it->second <= std::numeric_limits<int>::max();
        };
        if (valid(staff) && valid(places)) {
            const auto full = [&](const SiteEffects& site) {
                const int workers = static_cast<int>(staff->second);
                const int count = people::limit(site, K::worker, workers, workers, 0);
                const int ratio = people::limit(site, K::service, static_cast<int>(places->second), 0, count);
                const auto trained = numbers.find("educatedWorkers");
                if (mixed && valid(trained)) {
                    const int base = static_cast<int>(trained->second);
                    const int experts = people::limit(site, K::educated, base, base, 0);
                    return people::mixed_places(count, experts, workers, base, ratio);
                }
                return static_cast<double>(count) * ratio;
            };
            change(lines, "Design places at full staff", full(a), full(b));
        }
    }
    if (affected.contains("mbf:living_quality")) {
        auto found = numbers.find("livingQuality");
        if (found == numbers.end())
            return unavailable(lines, "Living quality");
        auto base = static_cast<float>(found->second);
        change(lines, "Living quality", people::quality(a, base), people::quality(b, base), true);
    }
}
void recipes(Lines& lines, std::string_view asset, const BuildingFacts* design, const Names& affected,
             const SiteEffects& a, const SiteEffects& b) {
    constexpr std::string_view ids[]{"mbf:production", "mbf:consumption", "mbf:consumption_per_second"};
    if (!affected.contains(ids[0]) && !affected.contains(ids[1]) && !affected.contains(ids[2]))
        return;
    const auto oldRows = recipe_effects(a.catalog, a.active), newRows = recipe_effects(b.catalog, b.active);
    for (size_t i = 0; i < 3; ++i) {
        if (!affected.contains(ids[i]))
            continue;
        std::string label = builtin_property(ids[i])->label;
        if (!design || design->coefficients[i].empty()) {
            unavailable(lines, label);
            continue;
        }
        for (const auto& [resource, row] : design->coefficients[i]) {
            auto name = label;
            name.append(" ").append(resource);
            if (!independent_row(*design, resource, i != 0)) {
                lines.push_back(wide(name) + L" (unsupported recipe row)");
                continue;
            }
            if (row.amount <= 0 || (i && !recipe_input_kind(asset, resource))) {
                unavailable(lines, name);
                continue;
            }
            const auto value = [&](const auto& rows) {
                return row.amount * (rows ? rows->factor(asset, resource, i != 0) : 1.);
            };
            change(lines, name, value(oldRows), value(newRows));
        }
    }
}
void cargo(Lines& lines, const std::string& id, const SiteEffects& a, const SiteEffects& b) {
    // Include unchanged filters because an unrestricted change affects those rates too.
    std::set<std::pair<std::string, std::string>> targets;
    for (const auto& m : a.modifiers) {
        if (m.property != id || (!a.active.contains(m.equipment) && !b.active.contains(m.equipment)))
            continue;
        auto family = m.filter.family;
        if (family.empty())
            family = resource_family(m.filter.resource);
        targets.emplace(m.filter.resource, family);
    }
    for (const auto& [resource, family] : targets) {
        PropertyTarget target{1, {}, family};
        if (!resource.empty())
            target.resources.insert(resource);
        std::string label = builtin_property(id)->label;
        if (!resource.empty())
            label += " " + resource;
        else if (!family.empty())
            label += " " + family;
        else if (targets.size() > 1)
            label += " default";
        change(lines, label, a.resolve(id, target), b.resolve(id, target), true);
    }
}
} // namespace
Lines effect_preview(std::string_view asset, const SlotProfile& slots, const Catalog& catalog,
                     const Inventory& before, const Inventory& after, const Properties& conditions,
                     const Quantities& bases) {
    Lines lines;
    try {
        const auto left = installed(before), right = installed(after);
        const SiteEffects a{
            catalog, site_modifiers(catalog), active_equipment(before, slots, catalog, conditions), {}};
        const SiteEffects b{catalog, a.modifiers, active_equipment(after, slots, catalog, conditions), {}};
        Names affected, categories, components;
        for (const auto& m : a.modifiers) {
            if (m.property == "mbf:module_slots" &&
                quantity(left, m.equipment) != quantity(right, m.equipment))
                categories.insert(m.filter.category);
            if (quantity(a.active, m.equipment) == quantity(b.active, m.equipment))
                continue;
            if (m.property == electricity_property && !recipe_power(m.property, m.filter))
                components.insert(m.filter.component);
            affected.insert(m.property);
        }
        for (const auto& category : categories) {
            const unsigned base = quantity(bases, category);
            const auto count = [&](const Quantities& q) {
                return expanded_capacity(catalog, category, base, 128, q);
            };
            change(lines, (bases.contains(category) ? "Slots " : "Extra slots ") + category, count(left),
                   count(right));
        }
        if (affected.empty())
            return lines;
        const auto* design = building_facts(asset);
        const Properties empty;
        const auto mixed = [&] {
            if (!design || !design->values.contains("type"))
                return false;
            const auto& types = design->values.at("type");
            return types.contains("school") || types.contains("university") || types.contains("hospital");
        };
        people_values(lines, affected, design ? design->numbers : empty, a, b, mixed());
        recipes(lines, asset, design, affected, a, b);
        for (const auto& id : {"mbf:loading_speed", "mbf:unloading_speed"})
            if (affected.contains(id))
                cargo(lines, id, a, b);
        for (const auto& component : components)
            change(lines, "Electricity " + component, a.electricity(component, 1),
                   b.electricity(component, 1), true);
        for (auto request : {utility::Request::water, utility::Request::sewage, utility::Request::heating}) {
            const auto id = utility::property(request);
            if (!affected.contains(id))
                continue;
            change(lines, builtin_property(id)->label, utility::scale(1, a.resolve(id, {1})),
                   utility::scale(1, b.resolve(id, {1})), true);
        }
        if (affected.contains("mbf:waste_production") || affected.contains("mbf:pollution_production")) {
            const auto x = factory_emissions(catalog, {a.active, {}}),
                       y = factory_emissions(catalog, {b.active, {}});
            change(lines, "Pollution emissions", x.air, y.air, true);
            change(lines, "Waste generation", x.waste, y.waste, true);
        }
    } catch (const std::exception&) {
        lines.emplace_back(L"Effect preview unavailable");
    }
    return lines;
}
} // namespace mbf
