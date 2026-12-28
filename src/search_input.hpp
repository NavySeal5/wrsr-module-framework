#pragma once
#include "native_section.hpp"
#include <bitset>
#include <imgui.h>
#include <mutex>

namespace mbf::native::ui {
// The game supplies held, pressed and released scan codes in three 256-byte arrays.
// Only the display callback can submit events to the private ImGui context.
class SearchInput {
    std::mutex guard;
    std::bitset<256> held;
    std::array<wchar_t, 128> text{};
    size_t used{};

  public:
    void read(Byte* keys, bool editing);
    void submit(ImGuiIO& io, bool editing);
};
} // namespace mbf::native::ui
