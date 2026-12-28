#pragma once
// Draw helper for the native window. The grid uses it.
#include "module_icons.hpp"
#include "native_section.hpp"
#include <stdexcept>

namespace mbf::native {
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
        if (!part.placeholder && icons::draw(ui.canvas, part.id, {x, y, 12 * pixel, 10 * pixel}))
            return;
        if (part.pixels.size() != 120)
            return;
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
} // namespace mbf::native
