#include "native_section.hpp"
#include "native_transformer.hpp"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <stdexcept>
#include <windows.h>

namespace mbf::native {
namespace {
struct Vec {
    float x, y, z;
};
template <class T> T get(const Byte* address) {
    T v{};
    std::memcpy(&v, address, sizeof v);
    return v;
}
struct Canvas {
    const Controls& ui;
    Byte* context;
    Byte* window;
    float scale;
    bool pressed;
    void text(float x, float y, const std::wstring& value, unsigned color = 0xff25201c) const {
        ui.print(ui.manager, ui.font, x, y, color, L"%ls", value.c_str());
    }
    void texture(int offset) const {
        auto* textureObject = get<Byte*>(context + offset);
        if (!textureObject)
            throw std::runtime_error("Missing native texture");
        get<void (*)(void*, unsigned, void*)>(get<Byte*>(textureObject) +
                                              0x70)(textureObject, 0, get<void*>(ui.base + 0xa34dc8));
    }
    bool rect(float x, float y, float w, float h, Color color, bool hit = false) const {
        auto* panel = ui.base + 0xa08070;
        const Vec middle{x + w / 2, y + h / 2, 0};
        get<void (*)(void*, const Vec*)>(ui.base + 0x8b1940)(panel, &middle);
        get<void (*)(void*, float, float)>(ui.base + 0x8b1948)(panel, w, h);
        bool over = false;
        if (hit && window[0x20]) {
            Vec mouse{};
            get<Vec* (*)(void*, Vec*)>(ui.base + 0x8b1908)(ui.base + 0xa9ec50, &mouse);
            over = get<bool (*)(void*, const Vec*, float, float)>(ui.base + 0x8b18f0)(panel, &mouse, 0, 0);
            if (over)
                color.a = 1;
        }
        get<void (*)(void*, const Color*)>(ui.base + 0x8b1938)(panel, &color);
        get<void (*)(void*, float, float, float, float, float, bool)>(ui.base + 0x8b1900)(panel, 0, 0, 1, 1,
                                                                                          0, true);
        return over;
    }
    bool click(bool hover) {
        if (!hover || !pressed)
            return false;
        pressed = false;
        return true;
    }
    bool button(float x, float y, float width, const std::wstring& title, float labelWidth) {
        texture(0xb058);
        const auto over = rect(x, y, width * scale, 32 * scale, {1, 1, 1, 0.82F}, true);
        text(x + (width - labelWidth) * scale / 2, y + 5 * scale, title, 0xff990000);
        return click(over);
    }
    void icon(float x, float y, const grid::Part& part, float pixel) const {
        texture(0xb078);
        for (unsigned row = 0; row < 10; ++row) {
            for (unsigned col = 0; col < 12;) {
                const auto c = part.pixels[row * 12 + col];
                unsigned end = col + 1;
                while (end < 12 && part.pixels[row * 12 + end] == c)
                    ++end;
                if (c != '.')
                    rect(x + static_cast<float>(col) * pixel, y + static_cast<float>(row) * pixel,
                         static_cast<float>(end - col) * pixel, pixel, palette[c - '0']);
                col = end;
            }
        }
    }
    void panel(float x, float y, float w, float h) const {
        texture(0xb078);
        rect(x + 3 * scale, y + 4 * scale, w * scale, h * scale, {0.18F, 0.12F, 0.09F, 0.4F});
        rect(x, y, w * scale, h * scale, {0.55F, 0.22F, 0.13F, 1});
        rect(x + 2 * scale, y + 2 * scale, (w - 4) * scale, (h - 4) * scale, {1, 0.95F, 0.85F, 1});
    }
};
void popup(Canvas& c, WindowState& state, const grid::View& model, const grid::Cell& cell, float x,
           float middle) {
    const float s = c.scale;
    const auto act = [&](std::string_view id) {
        state.error = !module_change(model, cell.index, id);
        state.selected = -1;
    };
    const auto y = middle - 63 * s;
    c.panel(x, y, 440, 126);
    c.text(x + 14 * s, y + 10 * s, L"Remove " + cell.installed->name + L"?", 0xff990000);
    const bool test = model.power;
    // A placeholder has no waste recipe.
    c.text(x + 102 * s, y + 40 * s,
           test                          ? cell.installed->reason
           : cell.installed->placeholder ? L"No refund. It cannot return."
                                         : removal_label(*cell.installed));
    c.icon(x + 14 * s, y + 51 * s, *cell.installed, 5 * s);
    // Approximate label widths in unscaled native font units.
    if ((!test || cell.installed->available) && c.button(x + 102 * s, y + 70 * s, 148, L"Remove", 74))
        act({});
    if (c.button(x + 268 * s, y + 70 * s, 156, L"Cancel", 62))
        state.selected = -1;
}
} // namespace

void draw_grid(const Controls& ui, void* context, Byte* window, WindowState& state, float x, float& y,
               float s) {
    const auto& model = *ui.gridView;
    Canvas c{ui, static_cast<Byte*>(context), window, s, window[0x20] && ui.base[0xa9ef51] != 0};
    if (model.reason == grid::Block::waiting) {
        c.text(x, y, L"Waiting for building IDs.", 0xff990000);
        y += 54 * s;
        return;
    }
    if (model.blocked) {
        const auto message =
            model.power ? (model.reason == grid::Block::unavailable ? L"Connections unavailable."
                                                                    : L"Cannot verify the connections.")
            : model.reason == grid::Block::snapshot ? L"Inventory does not match this save."
            : model.reason == grid::Block::building ? L"Building or equipment check failed."
            : model.reason == grid::Block::file     ? L"Cannot verify the inventory files."
                                                    : L"Inventory unavailable.";
        c.text(x, y, message, 0xff990000);
        c.text(x, y + 26 * s,
               model.reason == grid::Block::snapshot ? L"Load a matching save or start a new republic."
                                                     : L"Check the loader log for details.");
        y += 54 * s;
        return;
    }
    if (state.revision != model.revision || (window[0x20] && (GetAsyncKeyState(VK_ESCAPE) & 0x8000))) {
        state.selected = -1;
        state.revision = model.revision;
        state.error = false;
    }
    const grid::Cell* selection = nullptr;
    for (const auto& g : model.groups)
        for (const auto& cell : g.cells)
            if (static_cast<int>(cell.index) == state.selected)
                selection = &cell;
    if (state.error || model.pending) {
        c.text(x, y,
               model.queued       ? L"Installation queued. Run the simulation."
               : model.installing ? (L"Installing " + model.installingName).c_str()
               : model.pending    ? L"Waiting for the simulation"
                                  : L"Change failed. Check bin space and log.",
               0xff990000);
        y += 26 * s;
    }
    const auto top = y;
    const bool modal = selection && !model.pending;
    const bool interactive = !modal && !model.pending && !installer_open();
    const grid::Part* tip = nullptr;
    float tipY{};
    for (const auto& g : model.groups) {
        y += 26 * s;
        unsigned col = 0;
        for (const auto& cell : g.cells) {
            const auto left = x + static_cast<float>(col) * 140 * s;
            c.texture(0xb058);
            const auto over = c.rect(left, y, 132 * s, 66 * s, {1, 1, 1, 0.85F}, interactive);
            bool open = false;
            if (cell.installed) {
                c.icon(left + 34 * s, y + 8 * s, *cell.installed, 5 * s);
                c.texture(0xb508);
                open = c.click(c.rect(left + 104 * s, y, 28 * s, 28 * s, {1, 1, 1, 0.9F}, interactive));
                if (over) {
                    tip = cell.installed.get();
                    tipY = y;
                    hover_spot(ui.host, model, cell.index);
                }
            } else if (!model.power || !cell.choices.empty()) {
                // All connection types of this building can be disabled. Then there is no add button.
                c.texture(0xb500);
                open =
                    c.click(c.rect(left + 49 * s, y + 16 * s, 34 * s, 34 * s, {1, 1, 1, 0.85F}, interactive));
            }
            if (open) {
                if (cell.installed) {
                    state.selected = static_cast<int>(cell.index);
                    state.error = false;
                } else {
                    state.error = !open_installer(ui.host, model, cell.index);
                }
            }
            if (++col == 4) {
                col = 0;
                y += 72 * s;
            }
        }
        if (col)
            y += 72 * s;
    }
    // Reserve the same bounds on all frames so the scrollbar cannot move the click target.
    const float statusTop = model.spotStatus.empty() ? y : y + 8 * s;
    y = (std::max)(statusTop + static_cast<float>(model.spotStatus.size()) * 26 * s, top + 196 * s);
    if (modal) {
        if (selection->installed) {
            hover_spot(ui.host, model, selection->index);
            popup(c, state, model, *selection, x + 54 * s, (top + y) / 2);
        }
        return;
    }
    const bool showTip = tip && state.selected < 0;
    if (!showTip)
        for (size_t row = 0; row < model.spotStatus.size(); ++row)
            c.text(x, statusTop + static_cast<float>(row) * 26 * s, L"Spots    " + model.spotStatus[row]);
    const auto card = tipY - top >= 86 * s ? tipY - 86 * s : tipY + 70 * s;
    // The game can flush text after sprites. Never submit labels under a card.
    float heading = top;
    for (const auto& g : model.groups) {
        if (!showTip || heading + 26 * s <= card || heading >= card + 82 * s) {
            const auto free =
                std::count_if(g.cells.begin(), g.cells.end(), [](const auto& cell) { return !cell.serial; });
            c.text(x, heading,
                   g.name + L"    " + std::to_wstring(free) + L" of " + std::to_wstring(g.cells.size()) +
                       L" slots free",
                   0xff990000);
        }
        heading += (26 + 72 * std::ceil(static_cast<float>(g.cells.size()) / 4.F)) * s;
    }
    if (showTip) {
        c.panel(x, card, 548, 82);
        c.text(x + 10 * s, card + 5 * s, tip->name, 0xff990000);
        auto split = tip->details.size();
        if (split > 42) {
            split = tip->details.rfind(L' ', 42);
            if (split == std::wstring::npos || split < 18)
                split = 42;
            c.text(x + 10 * s, card + 53 * s, tip->details.substr(split));
        }
        c.text(x + 10 * s, card + 29 * s, tip->details.substr(0, split));
    }
}
} // namespace mbf::native
