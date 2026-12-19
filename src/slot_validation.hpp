#pragma once

#include <cstdint>

namespace mbf {
enum class SlotResult { fits, invalid_occupancy, invalid_request, insufficient_space };

// Use the same check for an installation preview and its final validation.
[[nodiscard]] SlotResult check_slots(std::uint32_t capacity, std::uint32_t occupied,
                                     std::uint32_t requested = 1) noexcept;
} // namespace mbf
