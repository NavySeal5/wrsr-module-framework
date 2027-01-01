#pragma once
#include "building_modules.hpp"
#include "grid.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <map>
#include <string_view>

struct TsmHost;
struct TsmCanvas;
namespace mbf::native {
struct Options {
    bool moduleConstruction{};
#ifdef MBF_DEVELOPER_PROBES
    int wasteBuilding{-1};
    char constructionAsset[66]{};
    bool productionTest{};
#endif
};
void report_hooks(const TsmHost& host) noexcept;
void start(const TsmHost& host, const Options& options) noexcept;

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
bool verified_build() noexcept;
void prepare_production(const TsmHost&) noexcept;
void start_production_waste(const TsmHost&) noexcept;
void start_pollution(const TsmHost&) noexcept;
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

// The window keeps no inventory or game object between frames.
struct WindowState {
    uint64_t expansion{}, last{};
    int selected = -1;
    uint64_t revision{};
    const wchar_t* error{};
    // The queued order of the cancel popup. 0 if the popup is closed.
    uint64_t cancel{};
    bool cancelConnection{};
    uint64_t confirmSession{};
};

void configure_removal(const TsmHost&) noexcept;
std::wstring removal_label(const grid::Part&);
bool open_installer(const TsmHost*, const grid::View&, unsigned, bool removal = false);
bool toggle_library(const TsmHost*);
bool library_button_hovered(const TsmHost&);
// The library and the installer share one modal window and input handler.
bool installer_open();
bool library_editing();
// True if the window covers the game pointer in this frame.
bool draw_installer(const TsmHost* host = nullptr);
void close_installer();
#ifdef MBF_DEVELOPER_PROBES
void start_waste_probe(const TsmHost&, int) noexcept;
void sample_construction(uint64_t) noexcept;
bool tracing_construction(std::string_view asset) noexcept;
void start_construction_probe(const TsmHost&, const char*) noexcept;
#endif
void start_installation(const TsmHost&, bool) noexcept;
// True from 'delivers' if the offices deliver a non-native material. Null without Construction Resources.
void set_delivery(int (*delivers)(const char*)) noexcept;
// Without module construction: only the repair cost in the reconstruction bill.
void start_repair_bill(const TsmHost&) noexcept;
// Addresses are identity tokens only. Read buildings through the live list.
using OfficeIndex = std::map<unsigned, uintptr_t>;
void publish_offices(OfficeIndex index) noexcept;
void discover_offices() noexcept;
void office_building_changed(const Byte* building, bool created) noexcept;
void reset_installation() noexcept;
void service_installation(uint64_t) noexcept;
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
uint64_t retry_session() noexcept;
void request_inventory_retry(uint64_t session) noexcept;
uint64_t unmarked_session() noexcept;
void initialize_unmarked(uint64_t session) noexcept;
uint64_t rejected_session() noexcept;
void reset_rejected(uint64_t session) noexcept;
void show_recovery(uint64_t session) noexcept;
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
enum class InventoryNotice {
    none,
    disabled,
    format,
    interrupted,
    snapshot,
    file,
    reload,
    building,
    recovery,
    timeout,
    firstUse,
    saveFailed,
    zipLoad,
    zip,
    zipSubscriber,
    subscriber,
    inactive,
    orders,
    dropped,
    connection,
    installation,
    bill,
    history,
    unmatched,
    zipCheck,
    retryOK,
    saveOK,
    damagedReplaced,
    incompatibleReplaced,
    interruptedReplaced,
    firstOK,
    restored,
    count
};
void inventory_notice(InventoryNotice notice, size_t count = 0, size_t buildings = 0,
                      const char* cause = nullptr, uint64_t session = 0,
                      const char* source = nullptr) noexcept;
void inventory_slot(const char* name) noexcept;
bool clear_inventory_notice(InventoryNotice notice) noexcept;
bool inventory_notice_pending(InventoryNotice notice) noexcept;
struct GridPane {
    const grid::View* model;
    WindowState& state;
};
void draw_grid(const Controls&, void*, Byte*, std::initializer_list<GridPane>, float, float&, float);
} // namespace mbf::native
