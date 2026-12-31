#pragma once
#include "native_effects.hpp"
#include <cstdint>
namespace mbf::native {
std::shared_ptr<const SiteEffects> transfer_effects(const void* station, unsigned route, float step) noexcept;
float apply_transfer(const SiteEffects&, std::uintptr_t row, unsigned route, float step,
                     std::uintptr_t vehicle, std::uintptr_t definition) noexcept;
// The caller checks the game build and the package transfer properties.
void start_storage(const TsmHost&) noexcept;
} // namespace mbf::native
