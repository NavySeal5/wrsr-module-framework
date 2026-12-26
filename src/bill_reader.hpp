#pragma once
#include "install_recipe.hpp"
#include "jsonc_reader.hpp"
#include <stdexcept>

namespace mbf::jsonc {
// Check the range before the conversion to float. The recipe rules check the name.
inline float quantity(Reader& reader) {
    const auto at = reader.position();
    const auto n = reader.number();
    if (!(n > 0 && n <= 1000000 && static_cast<float>(n) > 0))
        reader.error_at(at, "Expected a positive number of at most 1000000");
    return static_cast<float>(n);
}

inline grid::Recipe bill(Reader& reader) {
    const auto start = reader.position();
    grid::Recipe recipe;
    reader.object([&](const std::string& field, std::size_t key) {
        if (field == "workdays")
            recipe.days = quantity(reader);
        else if (field == "materials") {
            reader.object([&](const std::string& name, std::size_t at) {
                const grid::Material material{name, quantity(reader)};
                try {
                    grid::check_recipe({1, {material}});
                } catch (const std::invalid_argument&) {
                    reader.error_at(at, "Invalid material name");
                }
                if (recipe.materials.size() == grid::maxMaterials)
                    reader.error_at(at, "Too many materials");
                recipe.materials.push_back(material);
            });
        } else
            reader.error_at(key, "Unknown bill property");
    });
    if (recipe.days == 0)
        reader.error_at(start, "A bill requires workdays");
    return recipe;
}
} // namespace mbf::jsonc
