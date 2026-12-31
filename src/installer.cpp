#include "library_window.hpp"
#include "native_section.hpp"
#include "native_transformer.hpp"
#include "overlay_panel.hpp"
#include <map>
#include <mutex>
#include <optional>
#include <utility>

namespace mbf::native {
namespace {
struct Dialog {
    grid::View model;
    size_t group, cell, number;
    size_t choice{};
    unsigned count{1}, limit{1};
    bool resetList{true}, resetDetails{true}, removal{};
    const wchar_t* error{};
    ui::Placement placement{};
};
std::mutex guard;
std::optional<Dialog> dialog;
std::optional<LibraryWindow> library;
std::map<std::string, std::string> lastInstalled;
bool hideEmpty{};
using namespace ui;
bool window(Dialog& d) {
    const auto& group = d.model.groups[d.group];
    const auto& cell = group.cells[d.cell];
    // The window replaces the module of an installed cell.
    const bool swap = cell.installed != nullptr;
    const auto screen = ImGui::GetIO().DisplaySize;
    const auto s = (std::min)({screen.x / 960.F, screen.y / 640.F, (std::max)(1.F, screen.y / 1080.F)});
    if (s <= 0)
        return true;
    Panel p(d.placement, "##mbfInstaller",
            d.removal ? "Remove a module"
            : swap    ? "Replace a module"
                      : "Install a module",
            920, 600, s);
    const auto& c = p.colors;
    p.cursor(12, 58);
    const auto context = utf8(building_name(d.model.site.asset) + L"   /   " + group.name);
    const auto start = ImGui::GetCursorScreenPos();
    ImGui::PushClipRect(start, {start.x + 730 * s, start.y + 24 * s}, true);
    ImGui::TextUnformatted(context.c_str());
    ImGui::PopClipRect();
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", context.c_str());
    p.cursor(775, 58);
    p.text(L"Slot " + std::to_wstring(d.number) + L" of " + std::to_wstring(group.cells.size()), c.accent);
    p.cursor(10, 82);
    ImGui::Separator();
    if (d.removal) {
        const auto& installed = *cell.installed;
        p.child("removal", 10, 90, 900, 442, c.panel, std::exchange(d.resetDetails, false));
        p.identity(installed.name, group.name, &installed);
        p.text(installed.details, c.ink);
        p.section(L"Effects and changes after removal");
        p.effects(installed);
        p.section(L"Removal");
        p.text(removal_label(installed), c.ink);
        ImGui::EndChild();
        p.cursor(10, 540);
        ImGui::Separator();
        p.cursor(14, 558);
        p.text(d.error ? d.error : L"Remove this module?", d.error ? c.accent : c.ink, 16);
        if (!p.keep || p.button("Cancel", 624, 551, 128))
            return false;
        if (p.button("Remove", 766, 551, 138, true, true)) {
            if (module_change(d.model, cell.index, {}))
                return false;
            d.error = L"Removal unavailable. Check the building.";
        }
        return true;
    }
    p.child("choices", 10, 90, 305, 442, c.rail);
    p.text(swap ? L"Replacement modules" : L"Modules for this slot", c.ink, 18);
    const bool opening = std::exchange(d.resetList, false);
    if (opening)
        ImGui::SetNextWindowScroll({0, 0});
    ImGui::BeginChild("options");
    for (size_t i = 0; i < cell.choices.size(); ++i) {
        const auto& option = cell.choices[i];
        if (p.row(static_cast<int>(i), d.choice == i, option.name, &option, {}, true) && d.choice != i) {
            d.choice = i;
            d.resetDetails = true;
            d.error = nullptr;
        }
        if (opening && i == d.choice && i != 0)
            ImGui::SetScrollHereY();
    }
    ImGui::EndChild();
    ImGui::EndChild();
    const auto& part = cell.choices[d.choice];
    if (d.resetDetails) {
        d.count = 1;
        d.limit = swap || !part.available ? 1 : module_limit(d.model, cell.index, part.id);
    }
    p.child("details", 323, 90, 587, 442, c.panel, std::exchange(d.resetDetails, false));
    p.identity(part.name,
               group.name + L"  /  " + std::to_wstring(part.slots) + (part.slots == 1 ? L" slot" : L" slots"),
               &part);
    p.text(part.details, c.ink);
    p.section(swap ? L"Replacement effects" : d.limit > 1 ? L"Effects per module" : L"Effects");
    p.effects(part);
    if (swap) {
        const auto& old = *cell.installed;
        p.section(L"Current module");
        p.text(old.name, c.ink, 17);
        p.text(old.details, c.ink);
        p.effects(old);
        p.text(removal_label(old), c.muted);
    }
    p.section(swap          ? L"Replacement cost"
              : d.limit > 1 ? L"Installation cost per module"
                            : L"Installation cost");
    p.costs(part);
    p.section(L"Requirements");
    p.text(part.dependency, c.ink);
    if (!part.available)
        p.text(part.reason, c.accent);
    for (const auto& note : part.requirementNotes)
        p.text(note, c.ink);
    ImGui::EndChild();
    p.cursor(10, 540);
    ImGui::Separator();
    if (d.limit > 1) {
        p.cursor(14, 560);
        p.text(L"Quantity", c.ink, 16);
        if (p.button("-", 94, 551, 38, d.count > 1))
            --d.count;
        if (p.button("+", 232, 551, 38, d.count < d.limit))
            ++d.count;
        if (p.button("Max", 277, 551, 66, d.count < d.limit))
            d.count = d.limit;
        p.cursor(144, 560);
        p.text(std::to_wstring(d.count) + L" of " + std::to_wstring(d.limit), c.accent, 16);
    }
    const float status = d.limit > 1 ? 354.F : 14.F;
    p.cursor(status, 549);
    ImGui::BeginChild("status", {(604 - status) * s, 43 * s});
    p.text(d.error           ? d.error
           : !part.available ? (part.reason.empty() ? L"Blocked" : part.reason)
           : swap ? L"Ready to replace. The current module stays active until the work is complete."
                  : L"Ready to install",
           !d.error && part.available ? c.green : c.accent, 16);
    ImGui::EndChild();
    bool keep = p.keep;
    if (p.button("Cancel", 624, 551, 128))
        keep = false;
    const std::string action = swap           ? "Replace"
                               : d.count == 1 ? "Install"
                                              : "Install " + std::to_string(d.count);
    if (p.button(action.c_str(), 766, 551, 138, part.available && d.limit, true)) {
        // A connection building selects the spot in the game view. Without it, the order is automatic.
        if (d.model.connection && begin_pick(d.model, cell.index, part.id, part.name, d.count))
            return false;
        const bool ok = swap ? module_replace(d.model, cell.index, part.id)
                             : module_change(d.model, cell.index, part.id, d.count);
        if (ok)
            lastInstalled[group.category] = part.id;
        else
            d.error = L"Change unavailable. Try again.";
        keep = !ok;
    }
    return keep;
}
} // namespace
void remember_connection(const std::string& id) {
    std::lock_guard lock(guard);
    lastInstalled[connectionCategory] = id;
}
bool toggle_library(const TsmHost* host) {
    {
        std::lock_guard lock(guard);
        if (dialog)
            return false;
        if (library) {
            library.reset();
            return true;
        }
    }
    if (host && !attach_overlay(*host))
        return false;
    auto modules = grid::library();
    append_connections(modules);
    std::lock_guard lock(guard);
    if (dialog || library)
        return false;
    library.emplace(std::move(modules), hideEmpty);
    return true;
}
bool open_installer(const TsmHost* host, const grid::View& model, unsigned slot, bool removal) {
    if (model.pending || model.blocked || !module_current(model))
        return false;
    for (size_t g = 0; g < model.groups.size(); ++g) {
        const auto& group = model.groups[g];
        for (size_t i = 0; i < group.cells.size(); ++i) {
            const auto& cell = group.cells[i];
            if (cell.index != slot)
                continue;
            // An installed cell has choices only for a replacement.
            if (removal ? (!cell.installed || !cell.keep.empty() || !model.queue.empty() || model.connection)
                        : cell.choices.empty())
                return false;
            if (host && !attach_overlay(*host))
                return false;
            // A large module shows the number of its first cell.
            auto number = i;
            while (number && cell.serial && group.cells[number - 1].serial == cell.serial)
                --number;
            std::lock_guard lock(guard);
            if (library)
                return false;
            dialog.emplace(Dialog{model, g, i, number + 1});
            dialog->removal = removal;
            if (removal)
                return true;
            if (const auto last = lastInstalled.find(group.category); last != lastInstalled.end()) {
                const auto choice = std::ranges::find(cell.choices, last->second, &grid::Part::id);
                if (choice != cell.choices.end())
                    dialog->choice = static_cast<size_t>(choice - cell.choices.begin());
            }
            return true;
        }
    }
    return false;
}
bool library_editing() {
    std::lock_guard lock(guard);
    return library && library->editing();
}
bool installer_open() {
    std::lock_guard lock(guard);
    return dialog || library;
}
void close_installer() {
    std::lock_guard lock(guard);
    dialog.reset();
    library.reset();
}
bool draw_installer(const TsmHost* host) {
    std::lock_guard lock(guard);
    if (library) {
        const bool keep = library->draw();
        hideEmpty = library->hides_empty();
        // The modal input filter consumes the press before the extender can call the sidebar action.
        const bool covered = library->covers_pointer();
        if (!keep || (!covered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && host &&
                      library_button_hovered(*host)))
            library.reset();
        return covered;
    }
    if (!dialog)
        return false;
    if (!module_current(dialog->model) || !window(*dialog))
        dialog.reset();
    return dialog && dialog->placement.coversPointer;
}
} // namespace mbf::native
