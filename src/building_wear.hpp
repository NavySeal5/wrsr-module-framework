#pragma once
#include <mbf/wear.h>

namespace mbf::building_wear {
// Read one building. Returns an MBF_* result and writes wear only on MBF_OK.
using Reader = uint32_t (*)(const void* building, const char* asset, float x, float z, double& wear) noexcept;
// Set at startup, after the executable check.
void set_reader(Reader) noexcept;
[[nodiscard]] const MbfWearApi& service() noexcept;
} // namespace mbf::building_wear
