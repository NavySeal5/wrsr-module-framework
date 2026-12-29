#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "module_icons.hpp"
#include "native_section.hpp"
#include "native_transformer.hpp"
#include "overlay_panel.hpp"
#include "search_input.hpp"
#include <atomic>
#include <backends/imgui_impl_dx11.h>
#include <cfloat>
#include <d3d11.h>
#include <imgui.h>
#include <stdexcept>
#include <tesmio_api.h>
#include <windows.h>
#include <wrl/client.h>

namespace mbf::native {
namespace {
// 0 is idle. 1 waits for the first focused frame. Other values are expiry times.
std::atomic_uint64_t zipUntil{};
bool display_ready(const TsmHost& host);
} // namespace
void queue_zip_warning() noexcept {
    zipUntil = 1;
}
void clear_zip_warning() noexcept {
    zipUntil = 0;
}
bool ui::draw_zip_warning(uint64_t now) {
    auto until = zipUntil.load();
    if (!until)
        return false;
    if (until == 1) {
        if (!zipUntil.compare_exchange_strong(until, now + 15000))
            return false;
    } else if (now >= until) {
        zipUntil.compare_exchange_strong(until, 0);
        return false;
    }
    // A foreground draw list creates no window and takes no keyboard or mouse input.
    const auto screen = ImGui::GetIO().DisplaySize;
    const auto scale = std::clamp(screen.y / 900.F, 1.F, 2.F);
    auto* font = ImGui::GetFont();
    auto* list = ImGui::GetForegroundDrawList();
    constexpr auto title = "ZIP saves omit module data";
    constexpr auto text = "Use Save As. Turn off ZIP compression and save to a new folder.";
    const auto width = std::max(1.F, std::min(screen.x - 56 * scale, 490 * scale));
    const auto heading = font->CalcTextSizeA(18 * scale, FLT_MAX, width, title);
    const auto body = font->CalcTextSizeA(16 * scale, FLT_MAX, width, text);
    const float x = (screen.x - width) / 2, y = 52 * scale;
    const ImVec2 top{x - 16 * scale, y - 12 * scale};
    const ImVec2 bottom{x + width + 16 * scale, y + heading.y + body.y + 18 * scale};
    list->AddRectFilled(top, bottom, IM_COL32(42, 34, 30, 246), 4 * scale);
    list->AddRectFilled(top, {top.x + 5 * scale, bottom.y}, IM_COL32(251, 166, 69, 255));
    list->AddText(font, 18 * scale, {x, y}, IM_COL32(255, 193, 110, 255), title, nullptr, width);
    list->AddText(font, 16 * scale, {x, y + heading.y + 6 * scale}, IM_COL32(255, 247, 237, 255), text,
                  nullptr, width);
    return true;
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
void refresh(void* input, HWND hwnd, void* timer) {
    reinterpret_cast<Refresh>(previousInput)(input, hwnd, timer);
    if (input != loader->exeBase + 0xa9ec50)
        return;
    if (zipUntil == 1 && !display_ready(*loader)) {
        clear_zip_warning();
        loader->log("ModularFramework cannot display the ZIP warning. Check the overlay bindings.");
    }
    retry_inventory(GetTickCount64());
    service_transformers();
    service_installation(GetTickCount64());
    try {
        if (!grid::continue_installations())
            loader->log("MBF stopped repeated installation. Check the building and module limits.");
    } catch (...) {
        loader->log("MBF could not continue the installation.");
    }
    sample_construction(GetTickCount64());
    auto* bytes = static_cast<Byte*>(input);
    static bool escape{};
    const bool active = installer_open();
    mouse.read(bytes, active);
    if (!active)
        spot_overlay_input(bytes);
    if (active || escape) {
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
        ui::draw_zip_warning(GetTickCount64());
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
    if (installer_open() || spot_overlay_active() || zipUntil != 0) {
        auto* prior = ImGui::GetCurrentContext();
        try {
            static Graphics graphics;
            check(*chain != nullptr);
            graphics.frame(*chain);
        } catch (...) {
            failed = true;
            clear_zip_warning();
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
    static const bool ready = bind(host);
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
