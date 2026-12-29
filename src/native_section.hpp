#pragma once
#include "building_modules.hpp"
#include "grid.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <string_view>

struct TsmHost;
struct TsmCanvas;
namespace mbf::native {
void start(const TsmHost& host, bool ui, int wasteBuilding, const char* asset, bool moduleConstruction,
           uint32_t connectionFamilies) noexcept;

using Byte = unsigned char;
struct Color {
    float r, g, b, a;
};

inline constexpr Color palette[]{{0.15F, 0.17F, 0.19F, 1}, {0.28F, 0.34F, 0.37F, 1}, {0.5F, 0.58F, 0.60F, 1},
                                 {0.82F, 0.85F, 0.81F, 1}, {0.7F, 0.13F, 0.05F, 1},  {1, 0.51F, 0.09F, 1},
                                 {1, 0.86F, 0.39F, 1},     {0.13F, 0.44F, 0.61F, 1}, {0.4F, 0.77F, 0.84F, 1},
                                 {0.33F, 0.58F, 0.29F, 1}};

bool register_modules(const TsmHost& host);
bool register_library(const TsmHost& host);
// The native production bindings install at the first source registration.
void prepare_production(const TsmHost&) noexcept;
using Print = void (*)(void*, void*, float, float, unsigned, const wchar_t*, ...);

struct Controls {

    Print print;

    void* manager;
    void* font;
    Byte* base{};
    const TsmHost* host{};
    // Set only while the building has an active module order.
    const Byte* building{};
    // Why the queue waits. Null if there is no reason to show.
    const wchar_t* status{};
    const TsmCanvas* canvas{};
};

// This probe stores no inventory or native object to dereference on a later frame.
struct WindowState {
    uint64_t expansion{}, last{};
    int selected = -1;
    uint64_t revision{};
    bool error{};
    // The queued order of the cancel popup. 0 if the popup is closed.
    uint64_t cancel{};
    bool cancelConnection{};
    uint64_t confirmSession{};
};

void configure_removal(const TsmHost&) noexcept;
std::wstring removal_label(const grid::Part&);
bool open_installer(const TsmHost*, const grid::View&, unsigned);
bool toggle_library(const TsmHost*);
bool library_button_hovered(const TsmHost&);
// The library and the installer share one modal window and input handler.
bool installer_open();
bool library_editing();
// True if the window covers the game pointer in this frame.
bool draw_installer(const TsmHost* host = nullptr);
void close_installer();
bool tracing_construction(std::string_view asset) noexcept;
void start_construction_probe(const TsmHost&, const char*) noexcept;
void start_installation(const TsmHost&, bool) noexcept;
// True from 'delivers' if the offices deliver a non-native material. Null without Construction Resources.
void set_delivery(int (*delivers)(const char*)) noexcept;
// Without module construction: only the repair cost in the reconstruction bill.
void start_repair_bill(const TsmHost&) noexcept;
void service_installation(uint64_t) noexcept;
void sample_construction(uint64_t) noexcept;
// True while the building has an active module installation order.
bool module_order_active(const Byte* building) noexcept;
// Why the queued orders of a building wait, or null.
const wchar_t* queue_status(const grid::Site&, const Byte* building) noexcept;
// The vanilla reconstruction window of an order. It has the funding and cancel buttons.
void start_order_actions(const TsmHost&) noexcept;
bool can_open_order_window(const Byte* context, const Byte* window, const Byte* building) noexcept;
void open_order_window(Byte* context, Byte* window, const Byte* building) noexcept;
void order_window_tooltip(Byte* context) noexcept;
void retry_inventory(uint64_t now) noexcept;
uint64_t unmarked_session() noexcept;
void initialize_unmarked(uint64_t session) noexcept;
// True if the world initialization, load, save and release hooks are installed.
bool inventory_ready();
// Runs before each native world initialization. No lock of the framework is held.
void set_world_start(void (*)() noexcept) noexcept;
// Game view markers for connection spots.
void start_spot_overlay(const TsmHost&) noexcept;
bool spot_overlay_available() noexcept;
bool begin_pick(const grid::View&, unsigned cell, std::string_view id, const std::wstring& name,
                unsigned count);
void remember_connection(const std::string& id);
void hover_spot(const TsmHost*, const grid::View&, unsigned cell);
bool spot_overlay_active();
bool spot_overlay_cursor();
void spot_overlay_input(Byte* input);
void draw_spot_overlay();
// 'disable' stops the overlay for the session after a render failure.
void cancel_spot_overlay(bool disable = false) noexcept;
bool attach_input(const TsmHost&);
bool attach_overlay(const TsmHost&);
void queue_zip_warning() noexcept;
void clear_zip_warning() noexcept;
struct GridPane {
    const grid::View* model;
    WindowState& state;
};
void draw_grid(const Controls&, void*, Byte*, std::initializer_list<GridPane>, float, float&, float);
} // namespace mbf::native
