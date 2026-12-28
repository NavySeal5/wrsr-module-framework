#include "native_section.hpp"
#include "native_transformer.hpp"
#include <tesmio_api.h>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <array>
#include <atomic>
#include <imgui.h>
#include <mutex>
#include <windows.h>

// Lock order: never call the adapter while 'guard' is held.
namespace mbf::native {
namespace {
using namespace transformer;
// The main view camera of this executable. View matrix at +0, projection at +C8.
constexpr size_t camera = 0xa33d50, projection = 0xc8;
const TsmHost* loader{};
std::atomic_bool available{};
std::mutex guard;
struct State {
    grid::View model;
    unsigned cell{};
    std::string id, name;
    std::vector<Marker> markers;
    unsigned count{};
    std::vector<unsigned> spots;
};
State picking, pointing;
Pick pick;
Hover hover;
bool ownCursor{};
bool current_camera(const TsmHost& host) {
    // The main frame function sets this camera and unprojects the pointer with it.
    struct Site {
        size_t rva, size;
        std::array<Byte, 20> bytes;
    };
    constexpr Site sites[]{
        {0xb6961, 13, {0x48, 0x8d, 0x0d, 0xe8, 0xd3, 0x97, 0, 0xff, 0x15, 0xca, 0xab, 0x7f, 0}},
        {0xb69ec, 13, {0x48, 0x8d, 0x0d, 0x5d, 0xd3, 0x97, 0, 0xff, 0x15, 0x37, 0xab, 0x7f, 0}},
        {0xb6a06, 20, {0x48, 0x8d, 0x15, 0x43, 0xd3, 0x97, 0,    0x48, 0x8d, 0x0d,
                       0x7c, 0xe3, 0x97, 0,    0xff, 0x15, 0x96, 0xb0, 0x7f, 0}},
        {0xb6aec, 13, {0x48, 0x8d, 0x0d, 0x5d, 0xd2, 0x97, 0, 0xff, 0x15, 0x07, 0xac, 0x7f, 0}}};
    for (const auto& site : sites)
        if (!host.readablePtr(host.exeBase + site.rva, site.size) ||
            std::memcmp(host.exeBase + site.rva, site.bytes.data(), site.size) != 0)
            return false;
    // The engine getters give the matrix offsets.
    auto engine = GetModuleHandleW(L"C3DDLL64.dll");
    const auto matches = [&](const char* name, const auto& bytes) {
        const auto* code = engine ? reinterpret_cast<const Byte*>(GetProcAddress(engine, name)) : nullptr;
        return code && host.readablePtr(code, bytes.size()) &&
               std::memcmp(code, bytes.data(), bytes.size()) == 0;
    };
    constexpr std::array<Byte, 10> view{0x0f, 0x10, 0x01, 0x48, 0x8b, 0xc2, 0x0f, 0x10, 0x49, 0x10};
    constexpr std::array<Byte, 7> lens{0x0f, 0x10, 0x81, 0xc8, 0, 0, 0};
    return matches("?ViewGetMatrix@C3D_CAMERA@@QEAA?AVC3DMATRIX@@XZ", view) &&
           matches("?ProjGetMatrix@C3D_CAMERA@@QEAA?AVC3DMATRIX@@XZ", lens) &&
           host.readablePtr(host.exeBase + camera, projection + sizeof(Matrix));
}
std::string narrow(std::wstring_view text) {
    std::string out;
    for (const auto c : text)
        out.push_back(static_cast<char>(c));
    return out;
}
struct Canvas {
    ImDrawList* list{ImGui::GetForegroundDrawList()};
    ImVec2 screen{ImGui::GetIO().DisplaySize};
    float s{screen.y / 1080.F};
    void text(float x, float y, const std::string& value, ImU32 color = IM_COL32_WHITE) const {
        list->AddText(ImGui::GetFont(), 19 * s, {x, y}, color, value.c_str());
    }
    float width(const std::string& value) const {
        return ImGui::GetFont()->CalcTextSizeA(19 * s, 1e6F, 0, value.c_str()).x;
    }
    void label(float x, float y, const std::string& value) const {
        list->AddRectFilled({x - 5 * s, y - 3 * s}, {x + width(value) + 5 * s, y + 22 * s},
                            IM_COL32(40, 28, 18, 230));
        text(x, y, value);
    }
    // Arrow at the screen edge toward a point that is not visible.
    void arrow(const Screen& at, ImU32 color, const std::string& number) const {
        const auto margin = 60 * s;
        const auto reach = (std::min)((screen.x / 2 - margin) / (std::max)(std::abs(at.dx), 1e-3F),
                                      (screen.y / 2 - margin) / (std::max)(std::abs(at.dy), 1e-3F));
        const ImVec2 tip{screen.x / 2 + at.dx * reach, screen.y / 2 + at.dy * reach};
        const ImVec2 back{tip.x - at.dx * 26 * s, tip.y - at.dy * 26 * s};
        list->AddTriangleFilled(tip, {back.x - at.dy * 14 * s, back.y + at.dx * 14 * s},
                                {back.x + at.dy * 14 * s, back.y - at.dx * 14 * s}, color);
        text(back.x - at.dx * 18 * s - width(number) / 2, back.y - at.dy * 18 * s - 10 * s, number);
    }
    void marker(const Marker& m, const Screen& at, bool large, bool dim) const {
        const auto number = std::to_string(m.spot + 1);
        const auto color = m.bright ? IM_COL32(255, 196, 40, 255) : IM_COL32(150, 145, 138, dim ? 150 : 220);
        if (!at.visible) {
            if (m.bright)
                arrow(at, color, number);
            return;
        }
        const auto radius = (large ? 18.F : 13.F) * s;
        list->AddCircleFilled({at.x, at.y}, radius, color);
        list->AddCircle({at.x, at.y}, radius, IM_COL32(40, 28, 18, 255), 0, 2 * s);
        text(at.x - width(number) / 2, at.y - 10 * s, number,
             m.bright ? IM_COL32(40, 28, 18, 255) : IM_COL32_WHITE);
    }
};
std::vector<Screen> project_all(const std::vector<Marker>& markers, ImVec2 screen) {
    Matrix view{}, lens{};
    std::memcpy(view.data(), loader->exeBase + camera, sizeof(view));
    std::memcpy(lens.data(), loader->exeBase + camera + projection, sizeof(lens));
    const auto both = multiply(view, lens);
    std::vector<Screen> out;
    out.reserve(markers.size());
    for (const auto& m : markers)
        out.push_back(project(both, m.world, screen.x, screen.y));
    return out;
}
} // namespace
void start_spot_overlay(const TsmHost& host) noexcept {
    loader = &host;
    try {
        available = current_camera(host);
    } catch (...) {
        available = false;
    }
    host.log("MBF connection overlay %s",
             available ? "ready" : "off: camera check failed. Installation uses the automatic order");
}
bool spot_overlay_available() noexcept {
    return available;
}
bool begin_pick(const grid::View& model, unsigned cell, std::string_view id, const std::wstring& name,
                unsigned count) {
    unsigned type = 0;
    while (type < typeCount && id != types[type].id)
        ++type;
    if (!available || type == typeCount)
        return false;
    auto markers = spot_markers(model, cell, type);
    if (markers.empty())
        return false;
    std::lock_guard lock(guard);
    picking = {model, cell, std::string(id), narrow(name), std::move(markers), count, {}};
    pick.start();
    return true;
}
void hover_spot(const TsmHost* host, const grid::View& model, unsigned cell) {
    if (!available || !host || !model.power)
        return;
    // The display binding is permanent. Do it one time only.
    static const bool bound = attach_overlay(*host);
    if (!bound)
        return;
    auto markers = spot_markers(model, cell, none);
    std::lock_guard lock(guard);
    pointing.markers = std::move(markers);
    hover.renew();
}
bool spot_overlay_active() {
    std::lock_guard lock(guard);
    return pick.active() || hover.left;
}
bool spot_overlay_cursor() {
    std::lock_guard lock(guard);
    return ownCursor && pick.active();
}
// Called after the input refresh. Camera keys, wheel, right and middle button stay with the game.
void spot_overlay_input(Byte* input) {
    static bool escape{};
    std::lock_guard lock(guard);
    if (pick.active() || escape) {
        const bool cancel = input[257] != 0;
        escape = input[1] != 0;
        input[1] = input[257] = input[513] = 0;
        if (cancel)
            pick.stop();
    }
    if (pick.input(input[0x300] != 0))
        input[0x300] = input[0x301] = 0;
}
void draw_spot_overlay() {
    grid::View model;
    bool active = false;
    {
        std::lock_guard lock(guard);
        active = pick.active();
        if (active)
            model = picking.model;
    }
    const bool current = active && module_current(model);
    std::string id;
    unsigned cell = 0;
    std::vector<unsigned> spots;
    {
        std::lock_guard lock(guard);
        const bool highlight = hover.frame();
        const bool clicked = pick.frame(current);
        const bool pickMode = pick.active();
        ownCursor = false;
        if (!pickMode && !highlight)
            return;
        const Canvas c;
        const auto& shown = pickMode ? picking : pointing;
        const auto at = project_all(shown.markers, c.screen);
        const auto mouse = ImGui::GetIO().MousePos;
        const auto over =
            pickMode ? hit(shown.markers, at, mouse.x, mouse.y, 18 * c.s) : shown.markers.size();
        // Bright markers last, so that they stay on top.
        for (const bool bright : {false, true})
            for (size_t i = 0; i < shown.markers.size(); ++i)
                if (shown.markers[i].bright == bright && i != over)
                    c.marker(shown.markers[i], at[i], !pickMode && bright, !pickMode);
        if (over < shown.markers.size())
            c.marker(shown.markers[over], at[over], true, false);
        for (size_t i = 0; i < shown.markers.size(); ++i)
            if ((i == over || (!pickMode && shown.markers[i].bright)) && at[i].visible)
                c.label(at[i].x + 22 * c.s, at[i].y - 10 * c.s, shown.markers[i].label);
        if (!pickMode)
            return;
        const auto title =
            shown.name + (shown.count == 1 ? " - Select a spot"
                                           : " - Select spot " + std::to_string(shown.spots.size() + 1) +
                                                 " of " + std::to_string(shown.count));
        const auto width = c.width(title) + 190 * c.s;
        const ImVec2 min{(c.screen.x - width) / 2, 70 * c.s}, max{min.x + width, min.y + 48 * c.s};
        const ImVec2 buttonMin{max.x - 130 * c.s, min.y + 8 * c.s},
            buttonMax{max.x - 10 * c.s, max.y - 8 * c.s};
        const auto inside = [&](ImVec2 a, ImVec2 b) {
            return mouse.x >= a.x && mouse.x < b.x && mouse.y >= a.y && mouse.y < b.y;
        };
        ownCursor = inside(min, max);
        c.list->AddRectFilled(min, max, IM_COL32(255, 248, 237, 245));
        c.list->AddRect(min, max, IM_COL32(156, 49, 39, 255), 0, 0, 2 * c.s);
        c.text(min.x + 14 * c.s, min.y + 14 * c.s, title, IM_COL32(53, 45, 38, 255));
        c.list->AddRectFilled(buttonMin, buttonMax,
                              inside(buttonMin, buttonMax) ? IM_COL32(189, 65, 48, 255)
                                                           : IM_COL32(156, 49, 39, 255));
        c.text((buttonMin.x + buttonMax.x - c.width("Cancel")) / 2, buttonMin.y + 6 * c.s, "Cancel");
        if (!clicked)
            return;
        if (inside(buttonMin, buttonMax))
            pick.stop();
        else if (!ownCursor && over < shown.markers.size() && shown.markers[over].bright) {
            auto& marker = picking.markers[over];
            picking.spots.push_back(marker.spot);
            marker.bright = false;
            marker.label += " (selected)";
            if (picking.spots.size() < picking.count)
                return;
            spots = std::move(picking.spots);
            id = shown.id;
            cell = shown.cell;
            pick.stop();
        }
    }
    if (!spots.empty()) {
        if (module_change(model, cell, id, static_cast<unsigned>(spots.size()), spots))
            remember_connection(id);
        else
            loader->log("MBF connection overlay: change refused at spot %u", spots.front() + 1);
    }
}
void cancel_spot_overlay(bool disable) noexcept {
    if (disable)
        available = false;
    std::lock_guard lock(guard);
    pick.stop();
    hover.left = 0;
}
} // namespace mbf::native
