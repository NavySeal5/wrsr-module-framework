#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "overlay_panel.hpp"
#include "mirrored_asset.hpp"
#include "module_icons.hpp"
#include <algorithm>
#include <filesystem>
#include <windows.h>

namespace mbf::native::ui {
namespace {
constexpr ImU32 rgb(int r, int g, int b) {
    return IM_COL32(r, g, b, 255);
}
constexpr Palette day{rgb(240, 230, 217), rgb(237, 222, 204), rgb(247, 240, 230), rgb(255, 242, 222),
                      rgb(48, 41, 36),    rgb(97, 87, 77),    rgb(153, 64, 59),   rgb(135, 56, 46),
                      rgb(199, 171, 148), rgb(247, 224, 196), rgb(240, 209, 186), rgb(255, 247, 237),
                      rgb(70, 98, 53)};
constexpr Palette night{rgb(36, 41, 46),    rgb(46, 51, 56),    rgb(41, 46, 51),  rgb(31, 36, 41),
                        rgb(232, 227, 219), rgb(190, 185, 179), rgb(122, 56, 51), rgb(240, 156, 139),
                        rgb(89, 97, 102),   rgb(59, 66, 71),    rgb(79, 87, 92),  rgb(245, 240, 232),
                        rgb(172, 207, 136)};
bool dark{};
void apply(const Palette& c, float s) {
    auto& style = ImGui::GetStyle();
    style.WindowRounding = 4 * s;
    style.ChildRounding = style.FrameRounding = 2 * s;
    style.FrameBorderSize = style.WindowBorderSize = 1;
    style.WindowPadding = {10 * s, 8 * s};
    style.ItemSpacing = {7 * s, 6 * s};
    style.FramePadding = {8 * s, 5 * s};
    style.ScrollbarSize = 14 * s;
    const auto set = [&](ImGuiCol i, ImU32 value) {
        style.Colors[i] = ImGui::ColorConvertU32ToFloat4(value);
    };
    set(ImGuiCol_WindowBg, c.shell);
    set(ImGuiCol_Text, c.ink);
    set(ImGuiCol_TextDisabled, c.muted);
    set(ImGuiCol_FrameBg, c.field);
    set(ImGuiCol_FrameBgHovered, c.button);
    set(ImGuiCol_FrameBgActive, c.field);
    set(ImGuiCol_PopupBg, c.field);
    set(ImGuiCol_CheckboxSelectedBg, c.field);
    set(ImGuiCol_CheckMark, c.accent);
    set(ImGuiCol_Border, c.line);
    set(ImGuiCol_Separator, c.line);
    set(ImGuiCol_Button, c.button);
    set(ImGuiCol_ButtonHovered, c.selected);
    set(ImGuiCol_ButtonActive, c.selected);
    set(ImGuiCol_ScrollbarBg, c.rail);
    set(ImGuiCol_ScrollbarGrab, c.line);
    set(ImGuiCol_ScrollbarGrabHovered, c.accent);
    set(ImGuiCol_ScrollbarGrabActive, c.accent);
    set(ImGuiCol_TextSelectedBg, c.selected);
    set(ImGuiCol_Header, c.selected);
    set(ImGuiCol_HeaderHovered, c.button);
    set(ImGuiCol_HeaderActive, c.selected);
}
void icon(ImVec2 center, const grid::Part& part, float pitch, const Palette& c, bool large) {
    auto* list = ImGui::GetWindowDrawList();
    const float w = 8 * pitch, h = 7 * pitch;
    const ImVec2 a{center.x - w, center.y - h}, b{center.x + w, center.y + h};
    auto background = large ? c.field : c.button;
    icons::Bounds box{center.x - 6 * pitch, center.y - 6 * pitch, 12 * pitch, 12 * pitch};
    auto* png = part.placeholder ? nullptr : icons::view(part.id, box);
    // A single-colour connection icon has no outline. Keep it visible in both themes.
    const auto pixel = part.pixels.find_first_not_of('.');
    if (!png && pixel != std::string::npos) {
        const char code = part.pixels[pixel];
        if (code >= '0' && code <= '9' &&
            std::ranges::all_of(part.pixels, [code](char ch) { return ch == '.' || ch == code; })) {
            const auto col = palette[code - '0'];
            background = col.r + 2 * col.g + col.b > 2 ? night.shell : day.field;
        }
    }
    list->AddRectFilled(a, b, background, 2);
    if (large) {
        const auto line = (c.line & ~IM_COL32_A_MASK) | IM_COL32(0, 0, 0, 75);
        for (float x = a.x + pitch * 2; x < b.x - 1; x += pitch * 2)
            list->AddLine({x, a.y}, {x, b.y}, line);
        for (float y = a.y + pitch * 2; y < b.y - 1; y += pitch * 2)
            list->AddLine({a.x, y}, {b.x, y}, line);
    }
    list->AddRect(a, b, c.line, 2);
    if (png) {
        list->AddImage(reinterpret_cast<ImTextureID>(png), {box.x, box.y},
                       {box.x + box.width, box.y + box.height});
        return;
    }
    for (size_t i = 0; i < part.pixels.size(); ++i) {
        const char code = part.pixels[i];
        if (code < '0' || code > '9')
            continue;
        const auto col = palette[code - '0'];
        const float x = center.x + (static_cast<float>(i % 12) - 6) * pitch;
        const auto row = i / 12;
        const float y = center.y + (static_cast<float>(row) - 5) * pitch;
        list->AddRectFilled({x, y}, {x + pitch, y + pitch},
                            ImGui::ColorConvertFloat4ToU32({col.r, col.g, col.b, 1}));
    }
}
} // namespace
void load_font() {
    auto& io = ImGui::GetIO();
    char path[MAX_PATH]{};
    const auto n = GetWindowsDirectoryA(path, MAX_PATH);
    if (n && n < MAX_PATH) {
        const std::string file = std::string(path) + "\\Fonts\\arial.ttf";
        if (GetFileAttributesA(file.c_str()) != INVALID_FILE_ATTRIBUTES)
            io.FontDefault = io.Fonts->AddFontFromFileTTF(file.c_str(), 15);
    }
    if (!io.FontDefault)
        io.Fonts->AddFontDefaultVector();
}
std::string utf8(const std::wstring& label) {
    const auto value = std::filesystem::path(label).u8string();
    return {value.begin(), value.end()};
}
std::wstring building_name(std::string_view key) {
    const auto asset = base_asset(key);
    const auto slash = asset.find('/');
    std::wstring name(asset.begin(), asset.end());
    if (slash != asset.npos)
        name = name.substr(slash + 1) + L"  (" + name.substr(0, slash) + L")";
    std::replace(name.begin(), name.end(), L'_', L' ');
    if (!name.empty() && name.front() >= L'a' && name.front() <= L'z')
        name.front() = static_cast<wchar_t>(name.front() - L'a' + L'A');
    return name;
}
bool pointer_in_window() {
    const auto pos = ImGui::GetWindowPos();
    const auto size = ImGui::GetWindowSize();
    return ImGui::IsMouseHoveringRect(pos, {pos.x + size.x, pos.y + size.y}, false);
}
void draw_pointer(bool covered, bool systemHidden) {
    auto& io = ImGui::GetIO();
    io.MouseDrawCursor = false;
    if (!covered || !systemHidden)
        return;
    // Match the native pointer size and tip. Use ImGui only if the picture is unavailable.
    icons::Bounds box{io.MousePos.x - 2, io.MousePos.y - 2, 32, 32};
    if (auto* pointer = icons::view(icons::pointerId, box))
        ImGui::GetForegroundDrawList()->AddImage(reinterpret_cast<ImTextureID>(pointer), {box.x, box.y},
                                                 {box.x + box.width, box.y + box.height});
    else
        io.MouseDrawCursor = true;
}
Panel::Panel(Placement& placement, const char* id, const char* title, float width, float height, float scale)
    : previous(ImGui::GetStyle()), s(scale), colors(dark ? night : day) {
    apply(colors, s);
    const auto screen = ImGui::GetIO().DisplaySize;
    const ImVec2 size{width * s, height * s};
    if (placement.screen.x != screen.x || placement.screen.y != screen.y) {
        placement.screen = screen;
        placement.origin = {(screen.x - size.x) / 2, (screen.y - size.y) / 2};
    }
    ImGui::SetNextWindowPos(placement.origin);
    ImGui::SetNextWindowSize(size);
    ImGui::GetBackgroundDrawList()->AddRectFilled({0, 0}, screen, IM_COL32(20, 14, 9, 65));
    ImGui::Begin(id, nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PushFont(nullptr, 15 * s);
    origin = ImGui::GetWindowPos();
    placement.coversPointer = pointer_in_window();
    auto* list = ImGui::GetWindowDrawList();
    const auto at = [&](float x, float y) { return ImVec2{origin.x + x * s, origin.y + y * s}; };
    list->AddRectFilled(at(1, 5), at(width - 1, 47), colors.brick);
    list->AddRectFilled(at(12, 14), at(36, 38), rgb(186, 95, 81), 2);
    for (float x : {17.F, 25.F})
        for (float y : {19.F, 27.F})
            list->AddRectFilled(at(x, y), at(x + 6, y + 6), colors.light);
    list->AddText(ImGui::GetFont(), 21 * s, at(44, 14), colors.light, title);
    cursor(1, 5);
    ImGui::InvisibleButton("drag", {(width - 140) * s, 42 * s});
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0, 0)) {
        const auto delta = ImGui::GetIO().MouseDelta;
        placement.origin.x = std::clamp(placement.origin.x + delta.x, 0.F, std::max(0.F, screen.x - size.x));
        placement.origin.y = std::clamp(placement.origin.y + delta.y, 0.F, std::max(0.F, screen.y - size.y));
    }
    cursor(width - 133, 11);
    if (ImGui::Button(dark ? "Dark: On###theme" : "Dark: Off###theme", {86 * s, 30 * s}))
        dark = !dark;
    cursor(width - 40, 11);
    ImGui::PushStyleColor(ImGuiCol_Text, colors.light);
    ImGui::PushStyleColor(ImGuiCol_Button, colors.brick);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, rgb(177, 79, 67));
    keep = !ImGui::Button("x##close", {30 * s, 30 * s});
    ImGui::PopStyleColor(3);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Close");
}
Panel::~Panel() {
    ImGui::PopFont();
    ImGui::End();
    ImGui::GetStyle() = previous;
}
void Panel::cursor(float x, float y) const {
    ImGui::SetCursorScreenPos({origin.x + x * s, origin.y + y * s});
}
void Panel::child(const char* id, float x, float y, float w, float h, ImU32 background, bool reset) const {
    cursor(x, y);
    if (reset)
        ImGui::SetNextWindowScroll({0, 0});
    ImGui::PushStyleColor(ImGuiCol_ChildBg, background);
    ImGui::BeginChild(id, {w * s, h * s}, ImGuiChildFlags_Borders);
    ImGui::PopStyleColor();
}
void Panel::text(const std::wstring& value, ImU32 color, float size) const {
    if (value.empty())
        return;
    ImGui::PushFont(nullptr, size * s);
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::PushTextWrapPos(0);
    ImGui::TextUnformatted(utf8(value).c_str());
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
    ImGui::PopFont();
}
void Panel::section(const std::wstring& name, bool varies) const {
    ImGui::Separator();
    text(varies ? name + L" (varies by building)" : name, colors.accent, 16);
}
void Panel::identity(const std::wstring& name, const std::wstring& subtitle, const grid::Part* part) const {
    if (part && !part->pixels.empty()) {
        const auto a = ImGui::GetCursorScreenPos();
        icon({a.x + 40 * s, a.y + 35 * s}, *part, 5 * s, colors, true);
        ImGui::Dummy({80 * s, 70 * s});
        ImGui::SameLine();
    }
    ImGui::BeginGroup();
    text(name, colors.ink, 20);
    text(subtitle, colors.muted);
    ImGui::EndGroup();
}
void Panel::effect(const std::wstring& line) const {
    // Providers can separate a label and its value with two spaces. Leave other lines intact.
    const auto split = line.find(L"  ");
    if (split != line.npos) {
        const auto label = line.substr(0, split), value = line.substr(split + 2);
        const auto w = ImGui::CalcTextSize(utf8(value).c_str()).x;
        const auto available = ImGui::GetContentRegionAvail().x;
        if (!label.empty() && !value.empty() &&
            ImGui::CalcTextSize(utf8(label).c_str()).x + w + 16 * s < available) {
            const auto x = ImGui::GetCursorPosX() + available - w;
            text(label, colors.ink);
            ImGui::SameLine(x);
            text(value, colors.ink);
            return;
        }
    }
    text(line, colors.ink);
}
void Panel::effects(const grid::Part& part) const {
    for (const auto& line : part.effectSummary)
        effect(line);
    for (const auto& line : part.effects) {
        if (line.empty() || line == part.details)
            continue;
        if (!part.effectSummary.empty() &&
            (line == L"No effects supplied" || line == L"See module details" ||
             std::ranges::find(part.effectSummary, line) != part.effectSummary.end()))
            continue;
        effect(line);
    }
}
void Panel::costs(const grid::Part& part) const {
    const bool recipe = !part.requirements.empty();
    const auto count = recipe ? part.requirements.size() : part.cost[1].empty() ? size_t{1} : size_t{2};
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, {8 * s, 6 * s});
    ImGui::PushStyleColor(ImGuiCol_TableBorderStrong, colors.line);
    ImGui::PushStyleColor(ImGuiCol_TableBorderLight, colors.line);
    if (ImGui::BeginTable("costs", count == 1 ? 1 : 2,
                          ImGuiTableFlags_Borders | ImGuiTableFlags_SizingStretchSame)) {
        for (size_t i = 0; i < count; ++i) {
            ImGui::TableNextColumn();
            ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, colors.field);
            const auto& line = recipe ? part.requirements[i] : part.cost[i];
            if (recipe && i == 0) {
                text(L"Labour", colors.muted, 14);
                text(line, colors.ink, 17);
                continue;
            }
            // Keep the original amount, unit and any supply warning together.
            const auto unit = line.rfind(L" t");
            const auto split =
                recipe && unit != line.npos && unit ? line.rfind(L' ', unit - 1) : line.find(L"  ");
            if (split != line.npos) {
                text(line.substr(0, split), colors.muted, 14);
                text(line.substr(split + 1), colors.ink, 17);
            } else
                text(line, colors.ink);
        }
        ImGui::EndTable();
    }
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar();
}
bool Panel::row(int index, bool selected, const std::wstring& name, const grid::Part* part,
                const std::wstring& count, bool installer) const {
    const float w = ImGui::GetContentRegionAvail().x;
    const auto a = ImGui::GetCursorScreenPos();
    const bool showIcon = part && !part->pixels.empty();
    const float left = (showIcon ? 56.F : 10.F) * s;
    const auto label = utf8(name), suffix = utf8(count);
    const float right = ImGui::CalcTextSize(suffix.c_str()).x;
    const auto wrap = std::max(1.F, w - left - right - 18 * s);
    const auto lines = ImGui::CalcTextSize(label.c_str(), nullptr, false, wrap).y;
    const auto body = lines + (installer ? 21 * s : 0);
    const float h = std::max(body + 12 * s, (installer ? 62.F : part ? 44.F : 34.F) * s);
    ImGui::PushID(index);
    const bool clicked = ImGui::InvisibleButton("row", {w, h});
    ImGui::PopID();
    if (!ImGui::IsItemVisible())
        return clicked;
    auto* list = ImGui::GetWindowDrawList();
    const ImVec2 b{a.x + w, a.y + h};
    const auto normal = part ? (index % 2 ? colors.shell : colors.panel) : colors.button;
    list->AddRectFilled(a, b,
                        selected                 ? colors.selected
                        : ImGui::IsItemHovered() ? (part ? colors.button : colors.selected)
                                                 : normal,
                        2);
    list->AddRect(a, b, colors.line, 2);
    if (selected)
        list->AddRectFilled(a, {a.x + 4 * s, b.y}, colors.accent);
    if (showIcon)
        icon({a.x + 28 * s, a.y + h / 2}, *part, 2.4F * s, colors, false);
    const float y = a.y + (h - body) / 2;
    list->AddText(ImGui::GetFont(), 15 * s, {a.x + left, y}, colors.ink, label.c_str(), nullptr, wrap);
    if (installer && part)
        list->AddText({a.x + left, y + lines + 4 * s}, part->available ? colors.green : colors.accent,
                      part->available ? "Available" : "Blocked");
    else
        list->AddText({b.x - right - 9 * s, a.y + (h - 15 * s) / 2}, colors.muted, suffix.c_str());
    return clicked;
}
bool Panel::button(const char* label, float x, float y, float w, bool enabled, bool primary) const {
    cursor(x, y);
    ImGui::BeginDisabled(!enabled);
    if (primary && enabled) {
        ImGui::PushStyleColor(ImGuiCol_Button, colors.brick);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, rgb(177, 79, 67));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, colors.brick);
        ImGui::PushStyleColor(ImGuiCol_Text, colors.light);
    }
    const bool clicked = ImGui::Button(label, {w * s, 38 * s});
    if (primary && enabled)
        ImGui::PopStyleColor(4);
    ImGui::EndDisabled();
    return clicked;
}
} // namespace mbf::native::ui
