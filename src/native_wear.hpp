#pragma once
#include "building_wear.hpp"

namespace mbf::native {
// The caller verifies the executable first. Read only. No hook and no write.
[[nodiscard]] uint32_t read_building_wear(const void* building, const char* asset, float x, float z,
                                          double& wear) noexcept;
} // namespace mbf::native
