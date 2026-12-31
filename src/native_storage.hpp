#pragma once
#include "native_effects.hpp"
#include <cstdint>
#include <string_view>

namespace mbf::native::storage {
enum class Direction { load, unload };
enum class Cargo : unsigned { item, water, waste, object };
// A shared budget applies to a whole mixture. It has no single resource ID.
float transfer_step(float budget, Direction direction, std::string_view resource, const SiteEffects& effects,
                    std::uint32_t kind = UINT32_MAX, Cargo cargo = Cargo::item) noexcept;
} // namespace mbf::native::storage
