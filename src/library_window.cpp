#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "library_window.hpp"
#include <set>
#include <tuple>
#include <utility>
#include <windows.h>

namespace mbf::native {
namespace {
using namespace ui;
void add_line(std::vector<std::wstring>& lines, const std::wstring& value) {
    if (!value.empty() && std::find(lines.begin(), lines.end(), value) == lines.end())
        lines.push_back(value);
}
std::wstring join(const auto& lines) {
    std::wstring result;
    for (const auto& value : lines) {
        if (value.empty())
            continue;
        if (!result.empty())
            result += L", ";
        result += value;
    }
    return result;
}
void details(const Panel& panel, const grid::LibraryModule& module, const LibrarySummary& summary,
             const grid::Part* picture) {
    const auto& c = panel.colors;
    const auto* part = module.buildings.empty() ? nullptr : &module.buildings.begin()->second.part;
    const auto& group = module.subgroup.empty() ? module.categoryName : module.subgroup;
    panel.identity(module.name,
                   group + L"  /  " + std::to_wstring(module.slots) +
                       (module.slots == 1 ? L" slot" : L" slots"),
                   picture);
    const bool description = part && !part->details.empty() && !summary.effectsVary;
    if (description)
        panel.text(part->details, c.ink);
    if (!description || summary.effects.size() > 1) {
        panel.section(L"Effects", summary.effectsVary);
        for (const auto& effect : summary.effects)
            if (!description || effect != part->details)
                panel.effect(effect);
    }
    panel.section(L"Installation cost", summary.costs.size() > 1);
    if (part && summary.costs.size() == 1)
        panel.costs(*part);
    else
        for (const auto& cost : summary.costs)
            panel.text(cost, c.ink);
    panel.section(L"Requirements", summary.requirementsVary);
    for (const auto& requirement : summary.requirements)
        panel.text(requirement, c.ink);
    panel.section(L"Compatible buildings");
    panel.text(summary.buildings.empty() ? L"No compatible building" : summary.buildings, c.ink);
}
} // namespace

LibrarySummary summarize(const grid::LibraryModule& module) {
    LibrarySummary summary;
    std::set<std::wstring> names;
    const bool slotDescribed =
        !module.buildings.empty() && std::ranges::all_of(module.buildings, [](const auto& entry) {
            const auto& dependency = entry.second.part.dependency;
            return dependency != L"Free slot" && dependency.find(L"slot") != std::wstring::npos;
        });
    if (module.slots != 1 || !slotDescribed)
        add_line(summary.requirements, std::to_wstring(module.slots) +
                                           (module.slots == 1 ? L" free slot" : L" adjacent free slots"));
    for (const auto& condition : module.conditions)
        add_line(summary.requirements, condition);
    for (const auto& [asset, use] : module.buildings) {
        names.insert(building_name(asset));
        const auto& p = use.part;
        const auto& first = module.buildings.begin()->second.part;
        if (p.details != first.details || p.effects != first.effects ||
            p.effectSummary != first.effectSummary)
            summary.effectsVary = true;
        if (p.dependency != first.dependency || p.reason != first.reason ||
            p.requirementNotes != first.requirementNotes)
            summary.requirementsVary = true;
        add_line(summary.effects, p.details);
        for (const auto& line : p.effectSummary)
            add_line(summary.effects, line);
        for (const auto& effect : p.effects)
            if (effect != L"No effects supplied" && effect != L"See module details")
                add_line(summary.effects, effect);
        add_line(summary.costs, p.requirements.empty() ? join(p.cost) : join(p.requirements));
        if (p.dependency != L"Free slot" && p.dependency != L"Has requirements")
            add_line(summary.requirements, p.dependency);
        add_line(summary.requirements, p.reason);
        for (const auto& note : p.requirementNotes)
            add_line(summary.requirements, note);
    }
    summary.buildingCount = names.size();
    summary.buildings = join(names);
    if (summary.effects.empty())
        summary.effects.push_back(L"No description supplied");
    if (summary.costs.empty())
        summary.costs.push_back(L"No cost supplied");
    return summary;
}

LibraryWindow::LibraryWindow(grid::Library data, bool hide) : modules(std::move(data)), hideEmpty(hide) {
    for (const auto& [id, module] : modules) {
        if (module.buildings.empty())
            unassigned.emplace(id, grid::unassigned_part(id));
        summaries.emplace(id, summarize(module));
    }
    rebuild();
}
const grid::Part* LibraryWindow::picture(const std::string& id) const {
    const auto& buildings = modules.at(id).buildings;
    return buildings.empty() ? &unassigned.at(id) : &buildings.begin()->second.part;
}
void LibraryWindow::rebuild() {
    const auto previous = category ? modules.at(categories[category].ids.front()).category : std::string{};
    categories.clear();
    groupIndex.clear();
    // Two plugins can use the same label for different categories.
    std::map<std::string, Category> byId;
    std::map<std::wstring, size_t> labels;
    for (const auto& [id, module] : modules) {
        if (hideEmpty && module.buildings.empty())
            continue;
        auto& group = byId[module.category];
        if (group.ids.empty()) {
            group.name = module.categoryName;
            ++labels[group.name];
        }
        group.ids.push_back(id);
    }
    categories.push_back({L"All categories", {}});
    for (auto& [id, group] : byId) {
        if (labels.at(group.name) > 1)
            group.name += L" (" + std::wstring(id.begin(), id.end()) + L")";
        std::sort(group.ids.begin(), group.ids.end(), [&](const auto& a, const auto& b) {
            const auto& left = modules.at(a);
            const auto& right = modules.at(b);
            return std::tie(left.subgroup, left.name, a) < std::tie(right.subgroup, right.name, b);
        });
        categories.push_back(std::move(group));
    }
    std::sort(categories.begin() + 1, categories.end(),
              [](const auto& a, const auto& b) { return a.name < b.name; });
    size_t next = 0;
    for (size_t i = 1; i < categories.size(); ++i) {
        const auto& ids = categories[i].ids;
        groupIndex.emplace(modules.at(ids.front()).category, i);
        if (category && modules.at(ids.front()).category == previous)
            next = i;
        categories.front().ids.insert(categories.front().ids.end(), ids.begin(), ids.end());
    }
    filter(next);
    resetCategories = true;
}
void LibraryWindow::filter(size_t index) {
    category = index;
    search();
}
void LibraryWindow::search() {
    const auto selected = visible.empty() ? std::string{} : visible[selection];
    wchar_t needle[128]{};
    MultiByteToWideChar(CP_UTF8, 0, query.data(), -1, needle, 128);
    const auto matchesText = [&](const std::wstring& value) {
        return !value.empty() &&
               FindNLSStringEx(LOCALE_NAME_INVARIANT, FIND_FROMSTART | NORM_IGNORECASE, value.c_str(), -1,
                               needle, -1, nullptr, nullptr, nullptr, 0) >= 0;
    };
    visible.clear();
    for (const auto& id : categories.at(category).ids) {
        const auto& module = modules.at(id);
        if (!needle[0] || matchesText(module.name) || matchesText(module.subgroup))
            visible.push_back(id);
    }
    const auto it = std::find(visible.begin(), visible.end(), selected);
    selection = it == visible.end() ? 0 : static_cast<size_t>(it - visible.begin());
    resetModules = resetDetails = true;
}
bool LibraryWindow::draw() {
    const auto screen = ImGui::GetIO().DisplaySize;
    const bool narrow = screen.x < 1010;
    const float width = narrow ? 900.F : 1120.F;
    const float s = std::min({screen.x / (width + 40), screen.y / 680.F, std::max(1.F, screen.y / 1080.F)});
    if (s <= 0)
        return true;
    Panel p(placement, "##mbfLibrary", "Module Library", width, 640, s);
    const auto& c = p.colors;
    const float top = narrow ? 96.F : 56.F;
    if (narrow) {
        p.cursor(10, 55);
        ImGui::SetNextItemWidth(310 * s);
        if (ImGui::BeginCombo("##category", utf8(categories[category].name).c_str())) {
            placement.coversPointer = placement.coversPointer || pointer_in_window();
            for (size_t i = 0; i < categories.size(); ++i) {
                const auto& group = categories[i];
                if (ImGui::Selectable(
                        utf8(group.name + L" (" + std::to_wstring(group.ids.size()) + L")").c_str(),
                        category == i))
                    filter(i);
            }
            ImGui::EndCombo();
        }
        p.cursor(340, 57);
    } else {
        p.child("rail", 10, top, 218, 538, c.rail);
        p.text(L"Categories", c.accent, 16);
        if (std::exchange(resetCategories, false))
            ImGui::SetNextWindowScroll({0, 0});
        ImGui::BeginChild("categories", {0, -38 * s});
        for (size_t i = 0; i < categories.size(); ++i) {
            const auto& group = categories[i];
            if (p.row(static_cast<int>(i), category == i, group.name, nullptr,
                      std::to_wstring(group.ids.size())))
                filter(i);
        }
        ImGui::EndChild();
        ImGui::Separator();
    }
    if (ImGui::Checkbox("Hide empty", &hideEmpty))
        rebuild();
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Hide modules with no compatible building.");
    if (!narrow)
        ImGui::EndChild();

    const float left = narrow ? 10.F : 236.F;
    const float divider = width - 448;
    p.child("catalogue", left, top, divider - left - 8, 594 - top, c.panel);
    ImGui::AlignTextToFramePadding();
    p.text(L"Modules (" + std::to_wstring(visible.size()) + L")", c.ink, 18);
    ImGui::SameLine(167 * s);
    ImGui::SetNextItemWidth(-1);
    // Escape closes the window between frames. Do not reuse the active editor on the next visit.
    if (!openedFrame)
        openedFrame = ImGui::GetFrameCount();
    ImGui::PushID(openedFrame);
    if (ImGui::InputTextWithHint("##find", "Find a module", query.data(), query.size()))
        search();
    focused = ImGui::IsItemActive();
    ImGui::PopID();
    if (std::exchange(resetModules, false))
        ImGui::SetNextWindowScroll({0, 0});
    ImGui::BeginChild("modules");
    if (visible.empty()) {
        if (modules.empty())
            p.text(L"No modules are loaded. Enable a mod that supplies modules and restart the game.", c.ink);
        else if (categories.front().ids.empty())
            p.text(L"No modules have a compatible building. Clear Hide empty to see all modules.", c.ink);
        else
            p.text(L"No modules match. Change the name or category.", c.ink);
    }
    const grid::LibraryModule* previous = nullptr;
    for (size_t i = 0; i < visible.size(); ++i) {
        const auto& id = visible[i];
        const auto& module = modules.at(id);
        if (!previous || previous->category != module.category || previous->subgroup != module.subgroup) {
            previous = &module;
            const auto& group = categories.at(groupIndex.at(module.category));
            const auto& heading = module.subgroup.empty() ? group.name : module.subgroup;
            if (i)
                ImGui::Spacing();
            const auto widthLeft = ImGui::GetContentRegionAvail().x - 84 * s;
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + widthLeft);
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(c.accent), "%s", utf8(heading).c_str());
            ImGui::PopTextWrapPos();
            ImGui::SameLine(widthLeft + 8 * s);
            p.text(L"Buildings", c.muted, 14);
        }
        const auto count = summaries.at(id).buildingCount;
        if (p.row(static_cast<int>(i), i == selection, module.name, picture(id),
                  count ? std::to_wstring(count) : L"None")) {
            selection = i;
            resetDetails = true;
        }
    }
    ImGui::EndChild();
    ImGui::EndChild();
    p.child("details", divider, top, width - divider - 10, 594 - top, c.rail,
            std::exchange(resetDetails, false));
    if (visible.empty())
        p.text(L"No module selected", c.muted, 18);
    else
        details(p, modules.at(visible[selection]), summaries.at(visible[selection]),
                picture(visible[selection]));
    ImGui::EndChild();
    p.cursor(10, 602);
    ImGui::Separator();
    p.cursor(12, 612);
    p.text(L"Preview only. To install a module, open Modules in a completed building.", c.muted);
    return p.keep;
}
} // namespace mbf::native
