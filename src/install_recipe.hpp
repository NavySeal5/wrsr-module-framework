#pragma once
#include <mbf/grid.h>
#include <string>
#include <string_view>
#include <vector>

namespace mbf::grid {
struct Material {
    std::string name;
    float tonnes;
    bool operator==(const Material&) const = default;
};
struct Recipe {
    float days{};
    std::vector<Material> materials;
    bool operator==(const Recipe&) const = default;
};
inline constexpr size_t maxMaterials = 9;
inline constexpr std::string_view defaultRecipe = "workdays:2,steel:0.2";
// The construction offices deliver these nine materials without another plugin.
[[nodiscard]] bool is_native_material(std::string_view);
// True for a native material and for the other known materials of the game. A mod can supply other names.
[[nodiscard]] bool is_vanilla_material(std::string_view);
// Throws std::invalid_argument. All bill sources use these rules.
void check_recipe(const Recipe&);
Recipe recipe_from_api(const MbfConstructionBill&);
Recipe parse_recipe(std::string_view);
std::string encode_recipe(const Recipe&);
std::vector<std::wstring> describe(const Recipe&);
} // namespace mbf::grid
