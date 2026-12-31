// Open the vanilla reconstruction window from the order overlay of the Modules section.
// The RVAs and the call order follow the vanilla code at 7B2A95 to 7B2BF0.
#include "native_canvas.hpp"
#include <cwchar>
#include <tesmio_api.h>

#include "native_status.hpp"

namespace mbf::native {
namespace {
constexpr size_t tooltipSize = 0x800;
const TsmHost* host{};
bool ready{};

// The vanilla call sites.
constexpr Byte activeSite[]{0x48, 0x8b, 0xd6, 0xe8, 0x61, 0x01, 0xa1, 0xff, 0x44, 0x0f, 0xb6, 0xf0};
constexpr Byte openSite[]{0xe8, 0x9d, 0x02, 0xc7, 0xff, 0x4c, 0x89, 0x7c, 0x24, 0x40, 0x4c, 0x89, 0x74,
                          0x24, 0x38, 0x44, 0x89, 0x74, 0x24, 0x30, 0xc7, 0x44, 0x24, 0x28, 0x21, 0x00,
                          0x00, 0x00, 0x44, 0x89, 0x74, 0x24, 0x20, 0x45, 0x33, 0xc9, 0x4c, 0x8b, 0xc6,
                          0x41, 0x8d, 0x51, 0x02, 0x48, 0x8b, 0xcf, 0xe8, 0xff, 0x16, 0xf7, 0xff};
template <size_t N> bool matches(size_t rva, const Byte (&bytes)[N]) {
    return std::memcmp(host->exeBase + rva, bytes, N) == 0;
}
template <class Fn> Fn native(size_t rva) {
    return reinterpret_cast<Fn>(host->exeBase + rva);
}
const wchar_t* label(Byte* base, int id) {
    const auto read = get<const wchar_t* (*)(void*, int)>(base + 0x8b1930);
    const auto* text = read(base + 0x9e15a0, id);
    return text ? text : L"";
}
} // namespace

void start_order_actions(const TsmHost& loader) noexcept {
    host = &loader;
    ready = false;
    if (!loader.exeBase || loader.exeSize != 0xae9000 || !loader.readablePtr) {
        report(Route::orders, false);
        loader.log("ModularFramework order overlay disabled. Unsupported executable or host");
        return;
    }
    // scripts/binding-check.ps1 compares these bytes with the game file.
    const char* failed = !matches(0x7b28d7, activeSite)                                  ? "active job"
                         : !matches(0x7b2bbe, openSite)                                  ? "open window"
                         : !loader.readablePtr(get<void*>(loader.exeBase + 0x8b1930), 1) ? "label import"
                                                                                         : nullptr;
    ready = !failed;
    report(Route::orders, ready);
    if (failed)
        loader.log("ModularFramework order overlay disabled. Native binding unavailable: %s", failed);
    else
        loader.log("ModularFramework order overlay ready");
}

bool can_open_order_window(const Byte* context, const Byte* window, const Byte* building) noexcept {
    if (!ready || !context || !window || !building)
        return false;
    // The vanilla functions do not take read-only pointers.
    return get<int>(context + 0x5e4) >= 1 && get<int>(window + 0x248) == 0 && building[0xeb2] &&
           native<bool (*)(Byte*, Byte*)>(0x1c2a40)(const_cast<Byte*>(context), const_cast<Byte*>(building));
}

void open_order_window(Byte* context, Byte* window, const Byte* building) noexcept {
    if (!can_open_order_window(context, window, building))
        return;
    native<void (*)(Byte*, const char*, bool)>(0x422e60)(context, "gui_click", true);
    using Open = void* (*)(Byte*, int, Byte*, int, int, int, int, const wchar_t*, Byte*);
    native<Open>(0x7242f0)(context, 2, const_cast<Byte*>(building), 0, 0, 0x21, 0, nullptr, window);
}

void order_window_tooltip(Byte* context) noexcept {
    if (ready && context)
        wcsncpy_s(reinterpret_cast<wchar_t*>(context + 0xd640), tooltipSize, label(host->exeBase, 4162),
                  _TRUNCATE);
}
} // namespace mbf::native
