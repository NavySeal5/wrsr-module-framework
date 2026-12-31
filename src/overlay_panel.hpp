#pragma once
#include "native_section.hpp"
#include <atomic>
#include <imgui.h>

namespace mbf::native::ui {
std::string utf8(const std::wstring&);
std::wstring building_name(std::string_view key);
void load_font();
bool pointer_in_window();
void draw_pointer(bool covered, bool systemHidden);
bool draw_inventory_notices(uint64_t now);
bool acknowledge_inventory_notice(float x, float y) noexcept;

// Input refresh and display can run on different threads.
class PanelMouse {
    std::atomic_bool armed{}, leftDown{};
    std::atomic_int wheelSteps{};

  public:
    void reset();
    void read(Byte* input, bool active);
    void submit(ImGuiIO& io);
};

struct Placement {
    ImVec2 screen{}, origin{};
    bool coversPointer{};
};

struct Palette {
    ImU32 shell, rail, panel, field, ink, muted, brick, accent, line, button, selected, light, green;
};

// The two windows use the same style. Restore the original style for the connection tool.
class Panel {
    ImGuiStyle previous;
    ImVec2 origin;
    float s;

  public:
    const Palette& colors;
    bool keep{true};
    Panel(Placement&, const char* id, const char* title, float width, float height, float scale);
    ~Panel();
    Panel(const Panel&) = delete;
    Panel& operator=(const Panel&) = delete;
    void cursor(float x, float y) const;
    void child(const char* id, float x, float y, float w, float h, ImU32 background,
               bool reset = false) const;
    void text(const std::wstring& value, ImU32 color, float size = 15) const;
    void section(const std::wstring& name, bool varies = false) const;
    void identity(const std::wstring& name, const std::wstring& subtitle, const grid::Part*) const;
    void costs(const grid::Part&) const;
    void effect(const std::wstring& line) const;
    void effects(const grid::Part&) const;
    bool row(int index, bool selected, const std::wstring& name, const grid::Part* part,
             const std::wstring& count, bool installer = false) const;
    bool button(const char* name, float x, float y, float w, bool enabled = true, bool primary = false) const;
};
} // namespace mbf::native::ui
