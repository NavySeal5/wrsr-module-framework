#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "inventory_events.hpp"
#include "module_icons.hpp"
#include "native_section.hpp"
#include "native_transformer.hpp"
#include "overlay_panel.hpp"
#include "search_input.hpp"
#include <atomic>
#include <backends/imgui_impl_dx11.h>
#include <cfloat>
#include <cstdio>
#include <d3d11.h>
#include <imgui.h>
#include <mutex>
#include <stdexcept>
#include <tesmio_api.h>
#include <vector>
#include <windows.h>
#include <wrl/client.h>

#include "native_status.hpp"

namespace mbf::native {
namespace {
bool display_ready(const TsmHost& host);
using Notice = InventoryNotice;
struct Message {
    const char* title;
    const char* detail;
};
constexpr Message message(Notice id) {
    switch (id) {
    case Notice::disabled:
        return {"Module inventory disabled",
                "The game bindings failed. Do not overwrite any saves. Check the game and DLL versions."};
    case Notice::interrupted:
        return {"Module save interrupted",
                "The last write did not finish. Restore a complete save folder. Keep the original files."};
    case Notice::format:
        return {"Incompatible module save format",
                "Use the matching framework DLL. Do not overwrite this save."};
    case Notice::snapshot:
        return {"Module data does not match this save",
                "Restore the complete matching save folder. Do not overwrite this save."};
    case Notice::file:
        return {"Inventory files damaged or unavailable",
                "Keep the original save. Restore the complete folder and check the loader log."};
    case Notice::reload:
        return {"Module data unavailable after reload", "Load the last complete save and check the modules."};
    case Notice::building:
        return {"Building or equipment check failed",
                "Module operations have stopped. Keep this save and check the loader log."};
    case Notice::recovery:
        return {"Module recovery is read-only", "Only verified modules are visible. Do not overwrite this "
                                                "save. Restore the complete folder and its mods."};
    case Notice::timeout:
        return {"Building IDs are still unavailable",
                "Open Modules and select Retry load. Keep the original save."};
    case Notice::firstUse:
        return {"No module inventory found",
                "ModularFramework.inventory and ModularFramework.snapshot are missing. If you used modules "
                "before, restore the complete save folder."};
    case Notice::saveFailed:
        return {"Module data was not saved", "Keep the last complete save. Check the folder permissions and "
                                             "free space. Try Save As without ZIP."};
    case Notice::zipLoad:
        return {"ZIP module data missing or invalid",
                "Modules are inactive. Load a complete save. Keep the original ZIP."};
    case Notice::zip:
        return {"Cannot verify ZIP module data",
                "Use Save As with ZIP off. Check the modules in the new folder."};
    case Notice::zipSubscriber:
        return {
            "Other mods may need a folder save",
            "The framework saved its modules. Mods that use folder notifications did not get this ZIP save."};

    case Notice::subscriber:
        return {
            "A mod missed the save notification",
            "Check the loader log. Use Save As with a new folder name that contains only ASCII characters."};
    case Notice::inactive:
        return {"Some modules are inactive",
                "Restore missing mods or check slot limits. The framework kept the module data."};
    case Notice::orders:
        return {"Some module orders are on hold",
                "Check the installed mods, building profiles and construction settings."};
    case Notice::dropped:
        return {"Module orders removed from the queue",
                "Check the free slots and module requirements. The removed orders had not started."};
    case Notice::connection:
        return {"Connection order could not continue",
                "Check the ports and the loader log before you place another order."};
    case Notice::installation:
        return {"Module work stopped", "Check the building, the module requirements and the loader log."};
    case Notice::bill:
        return {"Module work could not be verified",
                "Check the construction bill and the loader log before you continue."};
    case Notice::history:
        return {"Module status history unavailable",
                "The previous activity check failed. Check the current module status in Modules."};
    case Notice::unmatched:
        return {"Some building IDs did not match",
                "Check the buildings and the loader log. Keep the original save."};
    case Notice::zipCheck:
        return {"ZIP save support unavailable",
                "Turn off ZIP compression. Use folder saves to keep module data."};
    case Notice::retryOK:
        return {"Module inventory restored",
                "The building check passed on retry. Module operations can continue."};
    case Notice::incompatibleReplaced:
        return {"Incompatible save replaced", "The new inventory uses the current format."};
    case Notice::interruptedReplaced:
        return {"Interrupted save replaced", "The game and the framework completed the new save."};
    case Notice::damagedReplaced:
        return {"Damaged save replaced", "The framework saved the active republic's inventory."};
    case Notice::saveOK:
        return {"Module save succeeded after a failure",
                "The latest save contains module data. Keep the last good save."};
    case Notice::firstOK:
        return {"Module inventory initialized", "The next save will write the new module data."};
    case Notice::restored:
        return {"Previously inactive modules restored",
                "The saved modules are available again. Check their slots in Modules."};
    default:
        return {"", ""};
    }
}
enum class Level { critical, warning, info };
constexpr Level level(Notice id) {
    return id < Notice::zip ? Level::critical : id < Notice::retryOK ? Level::warning : Level::info;
}
struct Entry {
    Notice id{};
    size_t count{}, buildings{};
    uint64_t since{};
    bool reported{};
    uint64_t session{};
    bool confirming{};
    char slot[256]{}, cause[384]{};
};
// One entry per condition. A repeated error cannot exhaust the queue.
std::mutex noticeLock;
std::array<Entry, static_cast<size_t>(Notice::count)> entries{};
std::atomic_size_t pending{};
char currentSlot[256]{};
enum class Choice { dismiss, ask, cancel, confirm };
struct Action {
    Notice id;
    Choice choice;
    float x0, y0, x1, y1;
};
std::vector<Action> actions;
auto hit(float x, float y) {
    return std::find_if(actions.begin(), actions.end(),
                        [=](const Action& a) { return x >= a.x0 && x <= a.x1 && y >= a.y0 && y <= a.y1; });
}
auto entry_at(size_t index) {
    return entries.begin() + static_cast<std::ptrdiff_t>(index);
}
auto find_notice(Notice id) {
    return std::find_if(entries.begin(), entry_at(pending.load()),
                        [id](const Entry& entry) { return entry.id == id; });
}
void remove_entry(size_t index) {
    std::erase_if(actions, [&](const Action& a) { return a.id == entries[index].id; });
    const auto end = entry_at(pending.load());
    std::move(entry_at(index) + 1, end, entry_at(index));
    --pending;
}
} // namespace
void inventory_slot(const char* name) noexcept {
    std::lock_guard lock(noticeLock);
    std::snprintf(currentSlot, sizeof(currentSlot), "%s", name);
}
void inventory_notice(Notice id, size_t count, size_t buildings, const char* cause, uint64_t session,
                      const char* source) noexcept {
    std::lock_guard lock(noticeLock);
    if (id == Notice::none) {
        pending = 0;
        currentSlot[0] = 0;
        actions.clear();
        return;
    }
    if (id >= Notice::count)
        return;
    if (id == Notice::saveFailed) {
        const auto ok = find_notice(Notice::saveOK);
        if (ok != entry_at(pending.load()))
            remove_entry(static_cast<size_t>(ok - entries.begin()));
    }
    const auto pos = find_notice(id);
    if (pos == entry_at(pending.load())) {
        *pos = {id, count, buildings};
        ++pending;
    } else {
        pos->count = count;
        pos->buildings = buildings;
    }
    pos->session = session;
    std::snprintf(pos->slot, sizeof(pos->slot), "%s", source ? source : currentSlot);
    std::snprintf(pos->cause, sizeof(pos->cause), "%s", cause ? cause : "");
}
bool inventory_notice_pending(Notice id) noexcept {
    std::lock_guard lock(noticeLock);
    return find_notice(id) != entry_at(pending.load());
}
bool clear_inventory_notice(Notice id) noexcept {
    std::lock_guard lock(noticeLock);
    const auto pos = find_notice(id);
    if (pos == entry_at(pending.load()))
        return false;
    remove_entry(static_cast<size_t>(pos - entries.begin()));
    return true;
}
bool ui::acknowledge_inventory_notice(float x, float y) noexcept {
    std::unique_lock lock(noticeLock);
    const auto button = hit(x, y);
    if (button == actions.end())
        return false;
    const auto [id, choice, x0, y0, x1, y1] = *button;
    const auto pos = find_notice(id);
    actions.clear();
    if (choice == Choice::dismiss) {
        remove_entry(static_cast<size_t>(pos - entries.begin()));
    } else if (choice == Choice::confirm) {
        const auto session = pos->session;
        lock.unlock();
        if (id == Notice::firstUse)
            initialize_unmarked(session);
        else
            reset_rejected(session);
    } else
        pos->confirming = choice == Choice::ask;
    return true;
}
static bool cancel_confirmation() {
    std::lock_guard lock(noticeLock);
    for (size_t i = 0; i < pending; ++i) {
        if (entries[i].confirming) {
            entries[i].confirming = false;
            actions.clear();
            return true;
        }
    }
    return false;
}
bool ui::draw_inventory_notices(uint64_t now) {
    std::lock_guard lock(noticeLock);
    actions.clear();
    if (!pending || !ImGui::GetCurrentContext())
        return false;
    const auto screen = ImGui::GetIO().DisplaySize;
    const auto scale = std::clamp(screen.y / 900.F, 1.F, 2.F);
    const auto width = std::max(1.F, std::min(screen.x - 56 * scale, 500 * scale));
    auto* font = ImGui::GetFont();
    auto* list = ImGui::GetForegroundDrawList();
    const float x = (screen.x - width) / 2;
    float y = 52 * scale;
    for (const auto severity : {Level::critical, Level::warning, Level::info}) {
        for (size_t i = 0; i < pending;) {
            auto& e = entries[i];
            if (level(e.id) != severity) {
                ++i;
                continue;
            }
            if (!e.since)
                e.since = now;
            if (severity == Level::info && now >= e.since + 10000) {
                remove_entry(i);
                continue;
            }
            const auto m = message(e.id);
            char title[160]{};
            if (e.id == Notice::inactive)
                std::snprintf(title, sizeof(title),
                              "Module Framework - Inactive modules: %zu   Buildings: %zu", e.count,
                              e.buildings);
            else if (e.count)
                std::snprintf(title, sizeof(title), "Module Framework - %s (%zu)", m.title, e.count);
            else
                std::snprintf(title, sizeof(title), "Module Framework - %s", m.title);
            char detail[1200]{};
            const char* instruction = m.detail;
            if (e.confirming)
                instruction =
                    "Use default modules for all buildings? This discards previous module choices, wear and "
                    "orders. The next folder save, including an autosave, will write the new data.";
            else if (e.session && e.id != Notice::firstUse)
                instruction = "Modules are inactive. Restore the complete matching folder or reset module "
                              "data. Dismiss keeps modules inactive.";
            std::snprintf(detail, sizeof(detail), "%s%s%s%s%s%s%s", e.slot[0] ? "Save: " : "", e.slot,
                          e.slot[0] ? "\n" : "", e.confirming ? "" : e.cause,
                          !e.confirming && e.cause[0] ? "\n" : "", instruction,
                          e.session && e.id == Notice::firstUse && !e.confirming
                              ? " Initialize to enable modules. Dismiss keeps them inactive."
                              : "");
            const auto color = severity == Level::critical  ? IM_COL32(255, 136, 116, 255)
                               : severity == Level::warning ? IM_COL32(255, 193, 110, 255)
                                                            : IM_COL32(132, 209, 255, 255);
            const auto heading = font->CalcTextSizeA(18 * scale, FLT_MAX, width, title);
            const auto body = font->CalcTextSizeA(16 * scale, FLT_MAX, width, detail);
            const float bottom = y + heading.y + body.y + 8 * scale;
            const bool button = severity == Level::warning || e.session;
            const ImVec2 top{x - 16 * scale, y - 12 * scale},
                end{x + width + 16 * scale, bottom + (button ? 44.F : 10.F) * scale};
            list->AddRectFilled(top, end, IM_COL32(42, 34, 30, 248), 4 * scale);
            list->AddRectFilled(top, {top.x + 5 * scale, end.y}, color);
            list->AddText(font, 18 * scale, {x, y}, color, title, nullptr, width);
            list->AddText(font, 16 * scale, {x, y + heading.y + 5 * scale}, IM_COL32(255, 247, 237, 255),
                          detail, nullptr, width);
            if (button) {
                auto draw = [&](bool left, Choice choice, const char* label) {
                    const float w = std::min((width - 8 * scale) / 2, (left ? 212.F : 144.F) * scale);
                    const float start = left ? x : x + width - w;
                    const ImVec2 a{start, bottom + 3 * scale}, b{start + w, bottom + 34 * scale};
                    actions.push_back(
                        {e.id, choice, a.x / screen.x, a.y / screen.y, b.x / screen.x, b.y / screen.y});
                    list->AddRectFilled(a, b, color, 3 * scale);
                    list->AddText(font, 16 * scale, {a.x + 12 * scale, a.y + 7 * scale},
                                  IM_COL32(42, 34, 30, 255), label);
                };
                if (e.confirming) {
                    draw(true, Choice::cancel, "Cancel");
                    draw(false, Choice::confirm, "Confirm");
                } else {
                    if (e.session)
                        draw(true, Choice::ask,
                             e.id == Notice::firstUse ? "Initialize inventory" : "Reset module data");
                    draw(false, Choice::dismiss, e.session ? "Dismiss" : "Acknowledge");
                }
            }
            y = end.y + 20 * scale;
            if (severity != Level::critical)
                break;
            ++i;
        }
    }
    return pending != 0;
}

void ui::SearchInput::read(Byte* keys, bool editing) {
    std::lock_guard lock(guard);
    if (!editing) {
        used = 0;
        if (held.none())
            return;
    }
    const auto layout = GetKeyboardLayout(0);
    BYTE state[256]{};
    if (editing)
        GetKeyboardState(state);
    for (unsigned i = 2; i < 256; ++i) {
        if (!held[i] && (!editing || (!keys[i] && !keys[256 + i])))
            continue;
        if (editing && keys[256 + i] && i < 128 && !(state[VK_CONTROL] & 128)) {
            const auto vk = MapVirtualKeyExW(i, MAPVK_VSC_TO_VK_EX, layout);
            wchar_t chars[4]{};
            // Flag 4 leaves the system dead-key state unchanged.
            const int n = vk ? ToUnicodeEx(vk, i, state, chars, 4, 4, layout) : 0;
            for (int j = 0; j < n && used < text.size(); ++j)
                if (chars[j] >= 32)
                    text[used++] = chars[j];
        }
        held[i] = keys[i] != 0;
        keys[i] = keys[i + 256] = keys[i + 512] = 0;
    }
}
void ui::SearchInput::submit(ImGuiIO& io, bool editing) {
    std::lock_guard lock(guard);
    const auto key = [&](ImGuiKey code, unsigned scan) { io.AddKeyEvent(code, editing && held[scan]); };
    key(ImGuiKey_Backspace, 0x0e);
    key(ImGuiKey_Enter, 0x1c);
    key(ImGuiKey_Delete, 0xd3);
    key(ImGuiKey_LeftArrow, 0xcb);
    key(ImGuiKey_RightArrow, 0xcd);
    key(ImGuiKey_Home, 0xc7);
    key(ImGuiKey_End, 0xcf);
    io.AddKeyEvent(ImGuiMod_Ctrl, editing && (held[0x1d] || held[0x9d]));
    io.AddKeyEvent(ImGuiMod_Shift, editing && (held[0x2a] || held[0x36]));
    key(ImGuiKey_A, 0x1e);
    if (editing)
        for (size_t i = 0; i < used; ++i)
            io.AddInputCharacterUTF16(text[i]);
    used = 0;
}

void ui::PanelMouse::reset() {
    armed = false;
    leftDown = false;
    wheelSteps = 0;
}
void ui::PanelMouse::read(Byte* input, bool active) {
    auto* buttons = input + 0x300;
    if (!active) {
        // A sidebar press closes the Library before release. Keep a held press out of the game.
        if (leftDown && buttons[0])
            buttons[0] = buttons[1] = 0;
        else
            leftDown = false;
        armed = false;
        return;
    }
    // Wait for the release of the opening click.
    if (!buttons[0])
        armed = true;
    leftDown = armed.load() && (buttons[0] || buttons[1]);
    float delta{};
    std::memcpy(&delta, input + 0x330, sizeof(delta));
    if (delta > 0 || delta < 0)
        wheelSteps += delta > 0 ? 1 : -1;
    std::memset(buttons, 0, 6);
    std::memset(input + 0x330, 0, sizeof(delta));
}
void ui::PanelMouse::submit(ImGuiIO& io) {
    io.AddMouseButtonEvent(0, leftDown.load());
    if (const int steps = wheelSteps.exchange(0))
        io.AddMouseWheelEvent(0, static_cast<float>(steps));
}

namespace {
using Microsoft::WRL::ComPtr;
using Display = void (*)(void*);
using Refresh = void (*)(void*, HWND, void*);
Display previousDisplay{};
void* previousInput{};
const TsmHost* loader{};
IDXGISwapChain** chain{};
ui::PanelMouse mouse;
std::atomic_bool failed{};
ui::SearchInput search;
void report_overlay_failure() {
    // Release the queue lock before Windows processes messages.
    char text[1024]{};
    {
        std::lock_guard lock(noticeLock);
        if (!pending)
            return;
        const auto end = entry_at(pending.load());
        const auto next = std::find_if(entries.begin(), end, [](const Entry& e) { return !e.reported; });
        if (next == end)
            return;
        next->reported = true;
        const auto m = message(next->id);
        std::snprintf(text, sizeof(text),
                      "%s\n%s\n%s\n%s\nThe overlay is unavailable. Check tesmioloader.log.", m.title,
                      next->slot, next->cause, m.detail);
        actions.clear();
    }
    loader->log("ModularFramework %s", text);
    MessageBoxA(nullptr, text, "Module Framework", MB_OK | MB_ICONWARNING | MB_TASKMODAL);
}
void refresh(void* input, HWND hwnd, void* timer) {
    reinterpret_cast<Refresh>(previousInput)(input, hwnd, timer);
    if (input != loader->exeBase + 0xa9ec50)
        return;
    if (pending && !display_ready(*loader)) {
        report_overlay_failure();
    }
    signals::dispatch();
    retry_inventory(GetTickCount64());
    service_connections();
    service_installation(GetTickCount64());
    try {
        if (!grid::continue_installations()) {
            inventory_notice(InventoryNotice::installation);
            loader->log("MBF stopped repeated installation. Check the building and module limits.");
        }
    } catch (...) {
        inventory_notice(InventoryNotice::installation);
        loader->log("MBF could not continue the installation.");
    }
#ifdef MBF_DEVELOPER_PROBES
    sample_construction(GetTickCount64());
#endif
    auto* bytes = static_cast<Byte*>(input);
    static bool escape{};
    const bool active = installer_open();
    auto* buttons = bytes + 0x300;
    static bool consumed{};
    if (!consumed && pending && buttons[1] && GetForegroundWindow() == hwnd) {
        POINT cursor{};
        RECT rect{};
        if (GetCursorPos(&cursor) && ScreenToClient(hwnd, &cursor) && GetClientRect(hwnd, &rect) &&
            rect.right > 0 && rect.bottom > 0)
            consumed = ui::acknowledge_inventory_notice(
                static_cast<float>(cursor.x) / static_cast<float>(rect.right),
                static_cast<float>(cursor.y) / static_cast<float>(rect.bottom));
    }
    if (consumed) {
        consumed = buttons[0] != 0;
        buttons[0] = buttons[1] = buttons[2] = 0;
    }
    mouse.read(bytes, active);
    if (!active)
        spot_overlay_input(bytes);
    if (active || escape || (pending && bytes[257] && cancel_confirmation())) {
        escape = bytes[1] != 0;
        const bool cancel = bytes[257] != 0;
        bytes[1] = bytes[257] = bytes[513] = 0;
        if (active && cancel)
            close_installer();
    }
    search.read(bytes, active && library_editing() && GetForegroundWindow() == hwnd);
}
void check(bool valid) {
    if (!valid)
        throw std::runtime_error("Installer renderer unavailable");
}
struct Graphics {
    ImGuiContext* gui{};
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    void frame(IDXGISwapChain* swap) {
        DXGI_SWAP_CHAIN_DESC desc{};
        check(SUCCEEDED(swap->GetDesc(&desc)));
        ComPtr<ID3D11Device> current;
        check(SUCCEEDED(swap->GetDevice(IID_PPV_ARGS(current.GetAddressOf()))));
        if (gui && device.Get() != current.Get()) {
            icons::upload(nullptr);
            ImGui::SetCurrentContext(gui);
            ImGui_ImplDX11_Shutdown();
            ImGui::DestroyContext(gui);
            gui = nullptr;
        }
        if (!gui) {
            device = current;
            device->GetImmediateContext(context.ReleaseAndGetAddressOf());
            gui = ImGui::CreateContext();
            ImGui::SetCurrentContext(gui);
            auto& io = ImGui::GetIO();
            io.IniFilename = nullptr;
            io.LogFilename = nullptr;
            io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
            ui::load_font();
            ImGui::GetStyle().WindowPadding = {0, 0};
            ImGui::GetStyle().WindowBorderSize = 0;
            check(ImGui_ImplDX11_Init(device.Get(), context.Get()));
            icons::upload(device.Get());
        }
        ImGui::SetCurrentContext(gui);
        RECT client{};
        POINT cursor{};
        const HWND hwnd = desc.OutputWindow;
        if (!GetClientRect(hwnd, &client) || client.right <= 0 || client.bottom <= 0)
            return;
        ComPtr<ID3D11Texture2D> texture;
        ComPtr<ID3D11RenderTargetView> target;
        check(SUCCEEDED(swap->GetBuffer(0, IID_PPV_ARGS(texture.GetAddressOf()))) &&
              SUCCEEDED(device->CreateRenderTargetView(texture.Get(), nullptr, target.GetAddressOf())));
        D3D11_TEXTURE2D_DESC buffer{};
        texture->GetDesc(&buffer);
        auto& io = ImGui::GetIO();
        io.DisplaySize = {static_cast<float>(buffer.Width), static_cast<float>(buffer.Height)};
        const bool focus =
            GetForegroundWindow() == hwnd && GetCursorPos(&cursor) && ScreenToClient(hwnd, &cursor);
        if (!focus) {
            close_installer();
            cancel_spot_overlay();
            return;
        }
        search.submit(io, library_editing());
        io.AddMousePosEvent(
            static_cast<float>(cursor.x) * io.DisplaySize.x / static_cast<float>(client.right),
            static_cast<float>(cursor.y) * io.DisplaySize.y / static_cast<float>(client.bottom));
        mouse.submit(io);
        ImGui_ImplDX11_NewFrame();
        ImGui::NewFrame();
        bool covered = draw_installer(loader);
        if (!installer_open()) {
            draw_spot_overlay();
            covered = covered || spot_overlay_cursor();
        }
        ui::draw_inventory_notices(GetTickCount64());
        {
            std::lock_guard lock(noticeLock);
            const auto pos = io.MousePos;
            covered = covered || hit(pos.x / io.DisplaySize.x, pos.y / io.DisplaySize.y) != actions.end();
        }
        CURSORINFO system{sizeof(system)};
        ui::draw_pointer(covered, GetCursorInfo(&system) && !(system.flags & CURSOR_SHOWING));
        ImGui::Render();
        ComPtr<ID3D11RenderTargetView> prior;
        ComPtr<ID3D11DepthStencilView> depth;
        context->OMGetRenderTargets(1, prior.GetAddressOf(), depth.GetAddressOf());
        context->OMSetRenderTargets(1, target.GetAddressOf(), nullptr);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        context->OMSetRenderTargets(1, prior.GetAddressOf(), depth.Get());
    }
};
void display(void* device) {
    if (installer_open() || spot_overlay_active() || (pending && !failed)) {
        auto* prior = ImGui::GetCurrentContext();
        try {
            static Graphics graphics;
            check(*chain != nullptr);
            graphics.frame(*chain);
        } catch (...) {
            failed = true;
            // Input refresh reports pending notices if drawing fails.
            close_installer();
            cancel_spot_overlay(true);
            loader->log("ModularFramework installer rendering failed");
        }
        ImGui::SetCurrentContext(prior);
    }
    previousDisplay(device);
}
bool executable(void* fn) {
    MEMORY_BASIC_INFORMATION info{};
    return fn && VirtualQuery(fn, &info, sizeof(info)) && info.Type == MEM_IMAGE &&
           info.State == MEM_COMMIT &&
           (info.Protect &
            (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY));
}
bool bind_input(const TsmHost& host) {
    const auto engine = static_cast<HMODULE>(host.engineModule);
    auto* base = reinterpret_cast<Byte*>(engine);
    if (!base || !host.findIatSlot || !host.patchIat)
        return false;
    const auto symbol = "?RefreshData@C3D_INPUT@@QEAAXPEAUHWND__@@PEAVC3D_TIMER@@@Z";
    auto** input = host.findIatSlot(host.exeModule, "C3DDLL64.dll", symbol);
    if (!input || input != reinterpret_cast<void**>(host.exeBase + 0x8b1df8) || !executable(*input) ||
        reinterpret_cast<Byte*>(GetProcAddress(engine, symbol)) != base + 0x7b5f0)
        return false;
    loader = &host;
    return host.patchIat(host.exeModule, "C3DDLL64.dll", symbol, reinterpret_cast<void*>(refresh),
                         &previousInput, "MBF input refresh") != 0;
}
bool bind(const TsmHost& host) {
    if (!attach_input(host))
        return false;
    const auto engine = static_cast<HMODULE>(host.engineModule);
    auto* base = reinterpret_cast<Byte*>(engine);
    auto** table = reinterpret_cast<void**>(GetProcAddress(engine, "??_7C3DAPI_D3D11_DEVICE@@6B@"));
    constexpr Byte load[]{0x48, 0x8b, 0x0d, 0x3a, 0x33, 0x1c, 0};
    chain = reinterpret_cast<IDXGISwapChain**>(base + 0x1d8730);
    if (!table || !host.readablePtr(table + 7, sizeof(void*)) || !executable(table[7]) ||
        reinterpret_cast<Byte*>(GetProcAddress(engine, "?Display@C3DAPI_D3D11_DEVICE@@UEAAXXZ")) !=
            base + 0x153d0 ||
        !host.readablePtr(base + 0x153ef, sizeof(load)) ||
        std::memcmp(base + 0x153ef, load, sizeof(load)) != 0 || !host.readablePtr(chain, sizeof(void*)) ||
        !*chain)
        return false;
    for (Byte i = 0; i < 6; ++i) {
        const Byte getter[]{0xf, 0xb6, 0x81, i, 3, 0, 0, 0xc3};
        const auto* address = base + 0x4d400 + static_cast<std::ptrdiff_t>(i) * 16;
        if (!host.readablePtr(address, sizeof(getter)) || std::memcmp(address, getter, sizeof(getter)) != 0)
            return false;
    }
    constexpr Byte wheel[]{0x8b, 0x81, 0x30, 3, 0, 0, 0x89, 0x42, 8};
    if (!host.readablePtr(base + 0x4d511, sizeof(wheel)) ||
        std::memcmp(base + 0x4d511, wheel, sizeof(wheel)) != 0)
        return false;
    constexpr Byte key[]{0x48, 0x63, 0xc2, 0xf, 0xb6, 4, 8, 0xc3};
    constexpr Byte pressed[]{0x48, 0x63, 0xc2, 0xf, 0xb6, 0x84, 8, 0, 1, 0, 0, 0xc3};
    constexpr Byte released[]{0x48, 0x63, 0xc2, 0xf, 0xb6, 0x84, 8, 0, 2, 0, 0, 0xc3};
    if (!host.readablePtr(base + 0x4d1f0, 44) || std::memcmp(base + 0x4d1f0, key, sizeof(key)) != 0 ||
        std::memcmp(base + 0x4d200, pressed, sizeof(pressed)) != 0 ||
        std::memcmp(base + 0x4d210, released, sizeof(released)) != 0)
        return false;
    auto** slot = table + 7;
    void* previous = *slot;
    DWORD protection{};
    if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &protection))
        return false;
    previousDisplay = reinterpret_cast<Display>(previous);
    auto* original = InterlockedCompareExchangePointer(slot, reinterpret_cast<void*>(display), previous);
    DWORD ignored{};
    VirtualProtect(slot, sizeof(void*), protection, &ignored);
    if (original == previous)
        host.log("ModularFramework standalone installer ready. Display %p, input %p", previous,
                 previousInput);
    return original == previous;
}
bool display_ready(const TsmHost& host) {
    // Bind after startup. A warning must not reset an open window's input.
    static const bool ready = [&host] {
        const bool bound = bind(host);
        report(Route::display, bound);
        return bound;
    }();
    return ready && !failed;
}
} // namespace
bool attach_input(const TsmHost& host) {
    static const bool ready = bind_input(host);
    return ready;
}
bool attach_overlay(const TsmHost& host) {
    mouse.reset();
    if (!display_ready(host)) {
        host.log("ModularFramework standalone installer unavailable. Check display and input bindings.");
        return false;
    }
    return true;
}
} // namespace mbf::native
