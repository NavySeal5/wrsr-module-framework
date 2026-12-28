#pragma once
#include "transformer.hpp"
#include <filesystem>
#include <map>
#include <span>

namespace mbf {
struct BuildingScan {
    std::size_t files{}, rejected{};
    std::map<std::string, transformer::Building> buildings;
};
// Request materials and keep the validated definitions for the library and the installer.
// Only read <root>/<item>/<building>. The first root with a building has priority.
BuildingScan scan_building_costs(std::span<const std::filesystem::path> roots) noexcept;
} // namespace mbf
