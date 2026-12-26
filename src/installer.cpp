#include "mirrored_asset.hpp"
#include "native_section.hpp"
#include "native_transformer.hpp"
#include <filesystem>
#include <imgui.h>
#include <mutex>
#include <optional>

namespace mbf::native {
namespace {
struct Dialog {
    grid::View model;
    unsigned slot;
    std::wstring group;
    size_t number, capacity;
    size_t choice{};
    bool center{true}, error{};
    ImVec2 screen{};
};
std::mutex guard;
std::optional<Dialog> dialog;
constexpr auto ink = IM_COL32(53, 45, 38, 255);
constexpr auto red = IM_COL32(156, 49, 39, 255);
constexpr auto green = IM_COL32(36, 101, 63, 255);
constexpr auto cream = IM_COL32(255, 248, 237, 255);
constexpr auto line = IM_COL32(219, 180, 146, 255);
// Dear ImGui reads UTF-8. A refusal reason from equipment data can contain non-ASCII text.
std::string utf8(std::wstring_view label) {
    const auto text = std::filesystem::path(label).u8string();
    return {text.begin(), text.end()};
}
struct Panel {
    ImDrawList* list;
    ImVec2 origin;
    float s;
    ImVec2 pos(float x, float y) const {
        return {origin.x + x * s, origin.y + y * s};
    }
    void box(float x, float y, float w, float h, ImU32 color) const {
        list->AddRectFilled(pos(x, y), pos(x + w, y + h), color);
    }
    // A long line gets a smaller font, so that it stays in its column.
    void fitted(float x, float y, const std::wstring& value, float size, float width) const {
        const auto text = utf8(value);
        const auto used = ImGui::GetFont()->CalcTextSizeA(size * s, FLT_MAX, 0, text.c_str()).x;
        label(x, y, value, ink, used > width * s ? size * width * s / used : size);
    }
    void label(float x, float y, const std::wstring& value, ImU32 color = ink, float size = 19,
               float wrap = 0) const {
        if (value.empty())
            return;
        const auto text = utf8(value);
        list->AddText(ImGui::GetFont(), size * s, pos(x, y), color, text.c_str(), nullptr, wrap * s);
    }
    // A long message stays in its area.
    void bounded(float x, float y, const std::wstring& value, ImU32 color, float size, float width,
                 float height) const {
        list->PushClipRect(pos(x, y), pos(x + width, y + height), true);
        label(x, y, value, color, size, width);
        list->PopClipRect();
    }
    bool button(const char* id, float x, float y, float w, float h, const std::wstring& name,
                bool enabled = true, bool primary = false) const {
        ImGui::SetCursorScreenPos(pos(x, y));
        ImGui::BeginDisabled(!enabled);
        const bool clicked = ImGui::InvisibleButton(id, {w * s, h * s});
        const auto color = !enabled  ? IM_COL32(149, 139, 130, 255)
                           : primary ? (ImGui::IsItemHovered() ? IM_COL32(189, 65, 48, 255) : red)
                                     : (ImGui::IsItemHovered() ? IM_COL32(255, 215, 173, 255)
                                                               : IM_COL32(255, 231, 201, 255));
        ImGui::EndDisabled();
        box(x, y, w, h, color);
        list->AddRect(pos(x, y), pos(x + w, y + h), line);
        const auto title = utf8(name);
        label(x + (w - ImGui::CalcTextSize(title.c_str()).x / s) / 2, y + (h - 19) / 2, name,
              primary || !enabled ? IM_COL32_WHITE : red);
        return clicked;
    }
    void icon(float x, float y, const grid::Part& part, float pitch) const {
        for (size_t i = 0; i < part.pixels.size(); ++i) {
            const auto code = part.pixels[i];
            if (code == '.')
                continue;
            const auto col = palette[code - '0'];
            const size_t row = i / 12;
            box(x + static_cast<float>(i % 12) * pitch, y + static_cast<float>(row) * pitch, pitch, pitch,
                ImGui::ColorConvertFloat4ToU32({col.r, col.g, col.b, 1}));
        }
    }
};
const grid::Cell* find(const grid::View& model, unsigned slot) {
    for (const auto& group : model.groups)
        for (const auto& cell : group.cells)
            if (cell.index == slot)
                return &cell;
    return nullptr;
}
bool window(Dialog& d, const grid::Cell& cell) {
    // The window replaces the module of an installed cell.
    const bool swap = cell.installed != nullptr;
    const auto screen = ImGui::GetIO().DisplaySize;
    const auto s = (std::min)({screen.x / 960.F, screen.y / 640.F, (std::max)(1.F, screen.y / 1080.F)});
    if (s <= 0)
        return true;
    const ImVec2 size{920 * s, 600 * s};
    if (d.center || d.screen.x != screen.x || d.screen.y != screen.y) {
        ImGui::SetNextWindowPos({screen.x / 2, screen.y / 2}, ImGuiCond_Always, {.5F, .5F});
        d.center = false;
        d.screen = screen;
    }
    ImGui::SetNextWindowSize(size);
    ImGui::GetBackgroundDrawList()->AddRectFilled({0, 0}, screen, IM_COL32(20, 14, 9, 65));
    ImGui::Begin("##mbfInstaller", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PushFont(nullptr, 19 * s);
    Panel p{ImGui::GetWindowDrawList(), ImGui::GetWindowPos(), s};
    p.box(0, 0, 920, 600, cream);
    p.box(0, 0, 920, 48, red);
    p.label(18, 10, swap ? L"Replace " + cell.installed->name : L"Install a module", IM_COL32_WHITE, 25);
    bool keep = !p.button("close", 871, 5, 40, 38, L"X", true, true);
    p.box(0, 48, 920, 46, IM_COL32(251, 228, 199, 255));
    p.label(18, 60,
            d.group + L"    /    Slot " + std::to_wstring(d.number) + L" of " + std::to_wstring(d.capacity));
    const auto asset = base_asset(d.model.site.asset);
    std::wstring title(asset.begin(), asset.end());
    std::replace(title.begin(), title.end(), L'_', L' ');
    if (!title.empty() && title.front() >= L'a' && title.front() <= L'z')
        title.front() = static_cast<wchar_t>(title.front() - L'a' + L'A');
    p.label(550, 60, title.substr(0, 32), ink, 17);
    p.box(0, 94, 289, 440, IM_COL32(237, 221, 204, 255));
    p.label(16, 111, L"Available modules", red, 21);
    constexpr size_t rows = 4;
    const auto start = d.choice / rows * rows;
    for (size_t i = start; i < (std::min)(start + rows, cell.choices.size()); ++i) {
        const auto& option = cell.choices[i];
        const float y = 147 + static_cast<float>(i - start) * 82;
        ImGui::SetCursorScreenPos(p.pos(12, y));
        if (ImGui::InvisibleButton(option.id.c_str(), {265 * s, 76 * s}))
            d.choice = i;
        p.box(12, y, 265, 76, d.choice == i || ImGui::IsItemHovered() ? cream : IM_COL32(255, 232, 203, 255));
        if (d.choice == i)
            p.box(12, y, 5, 76, red);
        p.icon(23, y + 18, option, 4);
        p.label(80, y + 7, option.name, ink, 17, 192);
        p.label(80, y + 50, option.available ? L"Available" : L"Blocked", option.available ? green : red, 16);
    }
    if (cell.choices.size() > rows) {
        if (p.button("prev", 12, 484, 126, 37, L"Previous", start > 0))
            d.choice = start - rows;
        if (p.button("next", 151, 484, 126, 37, L"Next", start + rows < cell.choices.size()))
            d.choice = start + rows;
    }
    const auto& part = cell.choices[d.choice];
    p.icon(313, 116, part, 7);
    p.label(416, 113, part.name, red, 23, 476);
    p.label(416, 165, part.details, ink, 18, 475);
    const auto section = [&](float y, const wchar_t* name) {
        p.label(316, y, name, red, 20);
        p.box(316, y + 26, 576, 1, line);
    };
    section(224, part.requirements.empty() ? L"Estimated installation cost" : L"Installation requirements");
    // Four lines in each column. Fewer columns give more room for long names.
    const auto column = 576 / static_cast<float>((std::max)(size_t{1}, (part.requirements.size() + 3) / 4));
    for (size_t i = 0; i < part.requirements.size(); ++i)
        p.fitted(316 + column * static_cast<float>(i >> 2), 253 + 17 * static_cast<float>(i % 4),
                 part.requirements[i], 15, column - 2);
    section(325, L"Dependencies");
    section(421, L"Module effects");
    p.label(316, 362, part.dependency);
    p.bounded(680, 362, part.available ? L"Ready" : part.reason, part.available ? green : red, 17, 224, 56);
    for (size_t i = 0; i < 2; ++i) {
        auto delta = static_cast<float>(i) * 29;
        if (part.requirements.empty())
            p.label(316, 259 + delta, part.cost[i]);
        p.label(316, 456 + delta, part.effects[i]);
    }
    if (swap)
        p.label(316, 510, L"Old module: " + removal_label(*cell.installed), ink, 17);
    p.box(0, 534, 920, 1, line);
    p.bounded(18, 556,
              d.error          ? L"Change unavailable. Try again."
              : part.available ? (swap ? L"Ready to replace" : L"Ready to install")
                               : part.reason,
              !d.error && part.available ? green : red, 19, 590, 40);
    if (p.button("cancel", 624, 546, 128, 42, L"Cancel"))
        keep = false;
    if (p.button("install", 766, 546, 138, 42, swap ? L"Replace" : L"Install", part.available, true)) {
        // A connection building selects the spot in the game view. Without it, the order is automatic.
        d.error = swap ? !module_replace(d.model, d.slot, part.id)
                       : !(d.model.power && begin_pick(d.model, d.slot, part.id, part.name)) &&
                             !module_change(d.model, d.slot, part.id);
        keep = d.error;
    }
    ImGui::PopFont();
    ImGui::End();
    return keep;
}
} // namespace
bool open_installer(const TsmHost* host, const grid::View& model, unsigned slot) {
    if (model.pending || model.blocked || !module_current(model))
        return false;
    for (const auto& group : model.groups) {
        for (size_t i = 0; i < group.cells.size(); ++i) {
            const auto& cell = group.cells[i];
            if (cell.index != slot)
                continue;
            // An installed cell has choices only for a replacement.
            if (cell.choices.empty() || (host && !attach_overlay(*host)))
                return false;
            // A large module shows the number of its first cell.
            auto number = i;
            while (number && cell.serial && group.cells[number - 1].serial == cell.serial)
                --number;
            std::lock_guard lock(guard);
            dialog.emplace(Dialog{model, slot, group.name, number + 1, group.cells.size()});
            return true;
        }
    }
    return false;
}
bool installer_open() {
    std::lock_guard lock(guard);
    return dialog.has_value();
}
void close_installer() {
    std::lock_guard lock(guard);
    dialog.reset();
}
void draw_installer() {
    std::lock_guard lock(guard);
    if (!dialog)
        return;
    const auto* cell = find(dialog->model, dialog->slot);
    if (!cell || !module_current(dialog->model) || !window(*dialog, *cell))
        dialog.reset();
}
} // namespace mbf::native
