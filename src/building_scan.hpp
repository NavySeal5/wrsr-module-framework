#pragma once
#include <filesystem>
#include <span>

namespace mbf {
struct BuildingScan {
    std::size_t files{}, rejected{};
};
// Requests the materials of the connection costs of all building files. The game reads a building file
// at the first use of its building, which is too late for a request. Only <root>/<item>/<building> is
// read. As for the later read, the first root with a building has priority.
BuildingScan scan_building_costs(std::span<const std::filesystem::path> roots) noexcept;
} // namespace mbf
