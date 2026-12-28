#pragma once
#include "definitions.hpp"
#include "install_recipe.hpp"
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace mbf {
// A location is file:line:column. Later checks use it in their messages.
// A separate bill for the replacement of `equipment` with the module of the entry.
struct ProfileReplacement {
    std::string equipment;
    std::optional<grid::Recipe> bill;
    std::string location;
    std::size_t position = 0;
};
struct ProfileModule {
    std::string equipment, details;
    std::vector<std::string> effects;
    std::optional<grid::Recipe> bill;
    std::string location;
    std::vector<ProfileReplacement> replacements{};
};
struct InitialModules {
    std::string equipment;
    std::uint32_t count = 0;
    std::string location;
};
struct ProfileGroup {
    std::string category, label;
    std::uint32_t capacity = 0;
    std::optional<InitialModules> initial;
    std::string location;
};
struct BuildingProfile {
    std::string asset;
    std::optional<std::uint32_t> type;
    // Value of mbf:production_rate before the module effects. It applies to both factors.
    double baseProduction = 1;
    std::string capacityProvider;
    std::vector<ProfileGroup> groups;
    std::vector<ProfileModule> modules;
    std::string location;
};
// Structure and local rules only. An asset can occur one time in a file.
[[nodiscard]] std::vector<BuildingProfile> read_profiles(std::string_view file, std::string_view utf8);
// Reject an asset that occurs in more than one profile. Use it for the profiles of all files.
void check_assets(const std::vector<BuildingProfile>& profiles);
// Check the profiles of one package against its equipment. `required` contains the mandatory dependencies.
// A plugin supplies the equipment of the `external` packages. Return one warning for each unverified item.
[[nodiscard]] std::vector<std::string> check_profiles(const std::vector<BuildingProfile>& profiles,
                                                      const Catalog& catalog, std::string_view owner,
                                                      const Names& required, const Names& external = {});
} // namespace mbf
