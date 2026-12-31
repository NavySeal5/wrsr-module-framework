#pragma once
#include "grid.hpp"
#include "native_identity.hpp"
#include "production.hpp"
#include "recipe_effects.hpp"
#include <tesmio_api.h>

namespace mbf::native::production {
bool electricity_calls(const TsmHost&, std::span<const unsigned>, const void* const*,
                       std::uintptr_t*) noexcept;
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
// Treatment windows split the definition inputs into two temporary lists.
enum class PanelList { definition, liquid, materials };
inline constexpr unsigned firstTreatmentRow = 4, firstMaterialsRow = 6;
inline constexpr unsigned rowCalls[]{0x7DAAAF, 0x7DAB27, 0x7DAC79, 0x7DACF7,
                                     0x7DAF19, 0x7DAF9A, 0x7DB1A3, 0x7DB224};
inline constexpr unsigned mineWorkday = 0x1CC8B0, mineCall = 0x1CC7FC, treatmentCall = 0x1E93DF,
                          treatmentRva = 0x192450, mineTickCall = 0x156738, mineTickRva = 0x1CC4F0;
// Rewrites the electricity entry of a mine directly after its recipe call.
inline constexpr unsigned mineElectricityCall = 0x1CC80D, mineElectricityRva = 0x18FB60;
// The electricity resource pointer is stored in the world object.
inline constexpr std::size_t worldRva = 0xA1EF20, electricityOffset = 0xC370;

// Value for a building without a consumer source. False keeps the native behaviour.
using Fallback = bool (*)(const void* building, const Identity&, uint32_t type, uint32_t subtype,
                          mbf::grid::Production&) noexcept;
using Needed = bool (*)() noexcept;
void set_fallback(Fallback, Needed = nullptr) noexcept;
void use_grid() noexcept;

// The caller verifies the executable first. Returns the installed MBF_PRODUCTION_* bits.
[[nodiscard]] uint32_t install(const TsmHost&) noexcept;
// Factor for one recipe call. caller is the return address RVA. electricity receives the
// correction for the electricity input of this call.
[[nodiscard]] float tick_amount(mbf::production::Sources&, const void* building, float amount,
                                unsigned caller, float* electricity = nullptr) noexcept;
// Adjust one temporary factory result. The resource name identifies inputs and outputs.
void scale_resources(void* result, const RecipeEffects& effects, const char* asset,
                     const void* electricity = nullptr, float ratio = 1.F) noexcept;
// Scale the electricity inputs of a recipe result. A malformed result stays unchanged.
void scale_electricity(void* result, const void* electricity, float ratio) noexcept;
// Return a scaled copy of an input or output list of this building, or the original.
[[nodiscard]] const List* shown_list(mbf::production::Sources&, const void* building, const List* list,
                                     const void* electricity = nullptr,
                                     PanelList source = PanelList::definition) noexcept;
} // namespace mbf::native::production
