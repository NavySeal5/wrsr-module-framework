#pragma once
#include "equipment_panel.hpp"

namespace mbf {
enum class EquipmentPage { closed, overview, selection, review, confirm_loss };

// One dialog per visible equipment window. It holds no pointer to an inventory or game object.
class EquipmentDialog {
  public:
    void open(const EquipmentPanel& panel);
    void close() noexcept;
    // Call before drawing and on a binding change. A different building or session closes the dialog.
    [[nodiscard]] bool synchronize(const EquipmentPanel& panel);
    [[nodiscard]] bool select(const EquipmentPanel& panel, std::string_view category, InstanceId serial = 0);
    [[nodiscard]] Decision inspect(const EquipmentPanel& panel, EquipmentChange chosen);
    [[nodiscard]] Decision submit(EquipmentPanel& panel, Confirmation answer = Confirmation::normal);
    // Return false when the game should handle the key.
    [[nodiscard]] bool escape();
    [[nodiscard]] EquipmentPage page() const noexcept {
        return page_;
    }
    [[nodiscard]] const EquipmentView& overview() const noexcept {
        return view_;
    }
    [[nodiscard]] const std::vector<EquipmentChoice>& options() const noexcept {
        return choices_;
    }
    [[nodiscard]] const std::optional<EquipmentPreview>& review() const noexcept {
        return review_;
    }
    [[nodiscard]] const std::optional<EquipmentChange>& removal() const noexcept {
        return removal_;
    }

  private:
    EquipmentPage page_ = EquipmentPage::closed;
    EquipmentView view_{};
    std::vector<EquipmentChoice> choices_;
    std::optional<EquipmentPreview> review_;
    std::optional<EquipmentChange> removal_;
    void clear_selection() noexcept;
};
} // namespace mbf
