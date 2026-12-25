#pragma once
#include "connection_spots.hpp"
#include "install_recipe.hpp"
#include <array>
#include <cmath>
#include <optional>
#include <string>
#include <string_view>
namespace mbf::transformer {
struct Point {
    float x, y, z;
    bool operator==(const Point&) const = default;
};
using Matrix = std::array<float, 16>;
inline Point transform(const Matrix& m, Point p) {
    const auto axis = [&](size_t i) { return p.x * m[i] + p.y * m[4 + i] + p.z * m[8 + i] + m[12 + i]; };
    return {axis(0), axis(1), axis(2)};
}
// Compare a live point with a local point of the building file. The tolerance is 5 cm on each axis.
// MV and HV ports move to the terrain. Do not compare their height.
inline bool matches(const Matrix& m, Point local, Point world, bool height) {
    const auto at = transform(m, local);
    const auto close = [](float expected, float live) { return std::abs(expected - live) < 0.05F; };
    return close(at.x, world.x) && close(at.z, world.z) && std::isfinite(world.y) &&
           (!height || close(at.y, world.y));
}
struct Spot {
    std::string id;
    Access accepts{};
    Point position{}, direction{};
    std::array<std::vector<Point>, 2> contacts;
};
struct Building {
    unsigned moduleSlots{};
    std::vector<Spot> spots;
    // Construction costs of the file. A recipe without workdays is free.
    std::array<std::optional<grid::Recipe>, typeCount> typeCosts;
    std::optional<grid::Recipe> defaultCost;
    Slots slots(unsigned permanent) const {
        Profile rules;
        for (auto& spot : spots)
            rules.push_back(spot.accepts);
        return {std::move(rules), permanent, moduleSlots};
    }
};
Building read_building(std::string_view file, std::string_view text);
// The building of the mirrored twin. Local Z of each position, direction point and attachment point is
// negated. The order and the IDs do not change.
Building mirrored(Building building);
bool workshop_asset(std::string_view asset) noexcept;
} // namespace mbf::transformer
