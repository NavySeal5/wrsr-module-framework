#pragma once
#include "modifiers.hpp"
#include <iterator>

namespace mbf {
struct BuiltinProperty {
    const char* id;
    const char* label;
    const char* unit;
    double default_base;
    bool integral = false;
};
inline constexpr auto electricity_property = "mbf:electricity_consumption";
inline constexpr BuiltinProperty builtin_table[] = {
    {"mbf:production_rate", "Production rate", "ratio", 1},
    {electricity_property, "Electricity use", "ratio", 1},
    {"mbf:production", "Resource output", "resource", 0},
    {"mbf:consumption", "Resource input", "resource", 0},
    {"mbf:consumption_per_second", "Consumption per second", "resource/s", 0},
    {"mbf:heating_consumption", "Heating demand", "ratio", 1},
    {"mbf:water_consumption", "Water use", "ratio", 1},
    {"mbf:sewage_production", "Sewage generation", "ratio", 1},
    {"mbf:worker_slots", "Worker slots", "people", 0, true},
    {"mbf:educated_worker_slots", "Educated worker slots", "people", 0, true},
    {"mbf:service_slots", "Service capacity", "people/staff", 0},
    {"mbf:living_quality", "Living quality", "ratio", 1},
    {"mbf:resident_capacity", "Resident capacity", "people", 0, true},
    {"mbf:passenger_capacity", "Passenger capacity", "people", 0, true},
    {"mbf:loading_speed", "Loading speed", "ratio", 1},
    {"mbf:unloading_speed", "Unloading speed", "ratio", 1},
    {"mbf:pollution_production", "Pollution emissions", "ratio", 1},
    {"mbf:waste_production", "Waste generation", "ratio", 1},
    {"mbf:module_slots", "Additional slots", "slots", 0, true},
};
// A key is local to this build. Save files and packages use the property name.
struct PropertyKey {
    std::size_t slot;
};
constexpr std::optional<PropertyKey> find_property_key(std::string_view name) noexcept {
    for (std::size_t i = 0; i < std::size(builtin_table); ++i)
        if (name == builtin_table[i].id)
            return PropertyKey{i};
    return {};
}
consteval PropertyKey property_key(std::string_view name) {
    return find_property_key(name).value();
}
namespace property_keys {
inline constexpr auto loading_speed = property_key("mbf:loading_speed");
inline constexpr auto unloading_speed = property_key("mbf:unloading_speed");
inline constexpr auto worker_slots = property_key("mbf:worker_slots");
inline constexpr auto educated_worker_slots = property_key("mbf:educated_worker_slots");
inline constexpr auto resident_capacity = property_key("mbf:resident_capacity");
inline constexpr auto passenger_capacity = property_key("mbf:passenger_capacity");
inline constexpr auto service_slots = property_key("mbf:service_slots");
inline constexpr auto living_quality = property_key("mbf:living_quality");
inline constexpr auto heating_consumption = property_key("mbf:heating_consumption");
inline constexpr auto water_consumption = property_key("mbf:water_consumption");
inline constexpr auto sewage_production = property_key("mbf:sewage_production");
inline constexpr auto pollution_production = property_key("mbf:pollution_production");
inline constexpr auto waste_production = property_key("mbf:waste_production");
inline constexpr auto module_slots = property_key("mbf:module_slots");
inline constexpr auto electricity_consumption = property_key("mbf:electricity_consumption");
} // namespace property_keys
std::span<const BuiltinProperty> builtin_properties() noexcept;
const BuiltinProperty* builtin_property(std::string_view id) noexcept;
PropertyDefinition builtin_rule(const BuiltinProperty&);

bool recipe_power(std::string_view property, const EffectFilter& filter) noexcept;
bool valid_filter(std::string_view property, const EffectFilter& filter) noexcept;

struct PropertyTarget {
    double base;
    Names resources;
    std::string family, component;
    double occupied = 0;
};
std::vector<PropertyResult> evaluate_targets(const Catalog&, std::string_view property,
                                             std::span<const PropertyTarget>, std::span<const Modifier>,
                                             const Quantities& active, const Weights& weights = {});
void validate_expansions(const Catalog&);
std::uint32_t expanded_capacity(const Catalog&, std::string_view category, std::uint32_t base,
                                std::uint32_t limit, const Quantities& active, const Weights& weights = {});
} // namespace mbf
