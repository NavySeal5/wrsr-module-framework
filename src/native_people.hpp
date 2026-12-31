#pragma once
#include "builtin_properties.hpp"
#include <cstddef>
#include <cstdint>

namespace mbf::native_people {
// Input buffers must be copies from the same site and the supported game build.
struct Original {
    std::int32_t workers, educated, customers_per_staff;
    std::optional<float> residential_quality;
};
struct Projection {
    std::int32_t workers, educated;
    double customers_per_staff;
    std::optional<double> residential_quality;
};
[[nodiscard]] std::optional<Original> read(std::span<const std::byte> definition,
                                           std::span<const std::byte> building) noexcept;
[[nodiscard]] std::optional<Projection> project(const Original&, const Catalog&, std::span<const Modifier>,
                                                const Quantities&, const Weights& = {});
} // namespace mbf::native_people
