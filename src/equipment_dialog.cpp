#include "equipment_dialog.hpp"
#include <algorithm>
#include <utility>

namespace mbf {
namespace {
bool matches(const EquipmentChange& a, const EquipmentChange& b) {
    return a.key == b.key && a.kind == b.kind && a.category == b.category && a.serial == b.serial &&
           a.equipment == b.equipment;
}
Decision expired() {
    return {Reason::stale_preview, "Open the current equipment list."};
}
} // namespace

void EquipmentDialog::clear_selection() noexcept {
    choices_.clear();
    review_.reset();
    removal_.reset();
}

void EquipmentDialog::open(const EquipmentPanel& panel) {
    close();
    view_ = panel.view();
    page_ = EquipmentPage::overview;
}

void EquipmentDialog::close() noexcept {
    clear_selection();
    view_ = {};
    page_ = EquipmentPage::closed;
}

bool EquipmentDialog::synchronize(const EquipmentPanel& panel) {
    if (page_ == EquipmentPage::closed) {
        return false;
    }
    const auto now = panel.key();
    if (view_.key.session != now.session || view_.key.building != now.building) {
        close();
        return false;
    }
    if (view_.key.revision != now.revision) {
        open(panel);
    }
    return true;
}

bool EquipmentDialog::select(const EquipmentPanel& panel, std::string_view category, InstanceId serial) {
    const auto expected = view_.key;
    if (!synchronize(panel) || expected != view_.key || page_ != EquipmentPage::overview) {
        return false;
    }
    const auto found = std::find_if(view_.groups.begin(), view_.groups.end(),
                                    [&](const SlotGroup& group) { return group.category == category; });
    if (found == view_.groups.end()) {
        return false;
    }
    std::optional<EquipmentChange> remove;
    if (serial) {
        const auto row = std::find_if(found->items.begin(), found->items.end(),
                                      [serial](const EquipmentRow& item) { return item.serial == serial; });
        if (row == found->items.end()) {
            return false;
        }
        remove = row->removal;
    } else if (!found->free) {
        return false;
    }
    choices_ = panel.choices(category, serial);
    removal_ = std::move(remove);
    page_ = EquipmentPage::selection;
    return true;
}

Decision EquipmentDialog::inspect(const EquipmentPanel& panel, EquipmentChange chosen) {
    if (!synchronize(panel) || chosen.key != view_.key) {
        return expired();
    }
    if (page_ != EquipmentPage::selection) {
        return {Reason::invalid_request, "Select equipment first."};
    }
    const bool visible = (removal_ && matches(*removal_, chosen)) ||
                         std::any_of(choices_.begin(), choices_.end(), [&](const EquipmentChoice& item) {
                             return matches(item.change, chosen);
                         });
    if (!visible) {
        return {Reason::invalid_request, "Select an action from this group."};
    }
    auto next = panel.preview(chosen);
    if (!next.result.allowed()) {
        return next.result;
    }
    review_ = std::move(next);
    page_ = EquipmentPage::review;
    return review_->result;
}

Decision EquipmentDialog::submit(EquipmentPanel& panel, Confirmation answer) {
    if (!synchronize(panel) || !review_) {
        return expired();
    }
    if (page_ == EquipmentPage::review && review_->permanent_removal) {
        page_ = EquipmentPage::confirm_loss;
        return {
            Reason::confirmation_required,
            "Removal frees the slots permanently. Automatic restoration will stop. No refund is available."};
    }
    if (page_ == EquipmentPage::confirm_loss && answer != Confirmation::discard_placeholder) {
        return {Reason::confirmation_required, "Confirm permanent removal or cancel."};
    }
    auto result = panel.apply(*review_, answer);
    // A changed callback can invalidate the result without a revision change.
    open(panel);
    return result;
}

bool EquipmentDialog::escape() {
    switch (page_) {
    case EquipmentPage::closed:
        return false;
    case EquipmentPage::overview:
        close();
        break;
    case EquipmentPage::selection:
        clear_selection();
        page_ = EquipmentPage::overview;
        break;
    case EquipmentPage::review:
        review_.reset();
        page_ = EquipmentPage::selection;
        break;
    case EquipmentPage::confirm_loss:
        page_ = EquipmentPage::review;
        break;
    }
    return true;
}
} // namespace mbf
