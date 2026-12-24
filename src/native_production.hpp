#pragma once
#include "grid.hpp"
#include "native_identity.hpp"
#include "production.hpp"
#include <tesmio_api.h>

namespace mbf::native::production {
// One row of a native input or output list.
struct Row {
    const void* resource;
    float amount;
    float extra;
};
struct List {
    const Row* first;
    const Row* last;
    const Row* limit;
};
static_assert(sizeof(Row) == 16 && sizeof(List) == 24);
inline constexpr unsigned tickCall = 0x1ECAA6, shortfallCall = 0x1ECBE5;
inline constexpr unsigned recipeRva = 0x18FCA0, windowCall = 0x720FE8, windowRva = 0x7D74D0,
                          rowRva = 0x803460;
inline constexpr unsigned rowCalls[]{0x7DAAAF, 0x7DAB27, 0x7DAC79, 0x7DACF7};
inline constexpr unsigned mineCall = 0x1CC7FC, treatmentCall = 0x1E93DF, treatmentRva = 0x192450,
                          mineTickCall = 0x156738, mineTickRva = 0x1CC4F0;
// Rewrites the electricity entry of a mine directly after its recipe call.
inline constexpr unsigned mineElectricityCall = 0x1CC80D, mineElectricityRva = 0x18FB60;
// The electricity resource pointer is stored in the world object.
inline constexpr std::size_t worldRva = 0xA1EF20, electricityOffset = 0xC370;

// Value for a building without a consumer source. False keeps the native behaviour.
using Fallback = bool (*)(const void* building, const Identity&, uint32_t type, uint32_t subtype,
                          mbf::grid::Production&) noexcept;
void set_fallback(Fallback) noexcept;

// The caller verifies the executable first. Returns the installed MBF_PRODUCTION_* bits.
[[nodiscard]] uint32_t install(const TsmHost&) noexcept;
// Factor for one recipe call. caller is the return address RVA. electricity receives the
// correction for the electricity input of this call.
[[nodiscard]] float tick_amount(mbf::production::Sources&, const void* building, float amount,
                                unsigned caller, float* electricity = nullptr) noexcept;
// Scale the electricity inputs of a recipe result. A malformed result stays unchanged.
void scale_electricity(void* result, const void* electricity, float ratio) noexcept;
// Apply the factor to the measured output of a mine. An unknown state changes nothing.
void correct_output(void* building, float factor) noexcept;
// Return a scaled copy of an input or output list of this building, or the original.
[[nodiscard]] const List* shown_list(mbf::production::Sources&, const void* building, const List* list,
                                     const void* electricity = nullptr) noexcept;
} // namespace mbf::native::production
