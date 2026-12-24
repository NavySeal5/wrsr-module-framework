#pragma once
#include "equipment_panel.hpp"

namespace mbf {
// Keep one instance per open native window. Destroy it when the window closes.
class ModuleSection {
  public:
    void update(const EquipmentView& view) {
        if (key_.session != view.key.session || key_.building != view.key.building) {
            expanded_ = false;
        }
        key_ = view.key;
        installed_ = free_ = 0;
        for (const auto& group : view.groups) {
            installed_ += group.items.size();
            if (!group.unavailable) {
                free_ += group.free;
            }
        }
        if (!visible()) {
            expanded_ = false;
        }
    }

    [[nodiscard]] bool toggle(PanelKey drawn) noexcept {
        if (!visible() || drawn != key_) {
            return false;
        }
        expanded_ = !expanded_;
        return true;
    }

    [[nodiscard]] bool visible() const noexcept {
        return installed_ || free_;
    }
    [[nodiscard]] bool expanded() const noexcept {
        return expanded_;
    }
    [[nodiscard]] std::uint64_t installed() const noexcept {
        return installed_;
    }
    [[nodiscard]] std::uint64_t free_slots() const noexcept {
        return free_;
    }

  private:
    PanelKey key_{};
    bool expanded_ = false;
    std::uint64_t installed_ = 0;
    std::uint64_t free_ = 0;
};
} // namespace mbf
