#pragma once
#include "modifiers.hpp"
#include <array>
namespace mbf {
struct BuildingFacts;
struct RecipeTable {
    // Outputs, ordinary inputs, timed inputs. The empty key is the default for unlisted resources.
    std::array<Properties, 3> ratios, flats;
};
struct RecipeEffects : RecipeTable {
    // Entries include both the family modifiers and every applicable unrestricted modifier.
    std::map<std::string, RecipeTable, std::less<>> families;
    double factor(std::string_view asset, std::string_view resource, bool input) const noexcept;
    double factor(const BuildingFacts* design, std::string_view resource, bool input) const noexcept;
};
bool recipe_property(std::string_view property) noexcept;
std::shared_ptr<const RecipeEffects> recipe_effects(const Catalog&, const Quantities&,
                                                    const Weights& weights = {});
} // namespace mbf
