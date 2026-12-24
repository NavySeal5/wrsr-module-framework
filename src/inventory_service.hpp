#pragma once
#include <mbf/api.h>

namespace mbf {
class EquipmentPanel;
void reset_effect_bindings() noexcept;
[[nodiscard]] const MbfInventoryApi& inventory_service() noexcept;
// On the simulation thread only. The pointer expires on close or successful session replacement.
[[nodiscard]] EquipmentPanel* bound_panel(uint64_t handle) noexcept;
} // namespace mbf
