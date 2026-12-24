#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "native_section.hpp"
#include "native_transformer.hpp"
#include <atomic>
#include <backends/imgui_impl_dx11.h>
#include <d3d11.h>
#include <imgui.h>
#include <stdexcept>
#include <tesmio_api.h>
#include <windows.h>
#include <wrl/client.h>

namespace mbf::native {
namespace {
using Microsoft::WRL::ComPtr;
using Display = void (*)(void*);
using Refresh = void (*)(void*, HWND, void*);
Display previousDisplay{};
void* previousInput{};
const TsmHost* loader{};
IDXGISwapChain** chain{};
std::atomic_bool armed{}, leftDown{};
std::atomic_bool failed{};
void refresh(void* input, HWND hwnd, void* timer) {
    reinterpret_cast<Refresh>(previousInput)(input, hwnd, timer);
    if (input != loader->exeBase + 0xa9ec50)
        return;
    retry_inventory(GetTickCount64());
    service_transformers();
    service_installation(GetTickCount64());
    sample_construction(GetTickCount64());
    auto* bytes = static_cast<Byte*>(input);
    static bool escape{};
    const bool active = installer_open();
    if (!active)
        spot_overlay_input(bytes);
    if (active || escape) {
        escape = bytes[1] != 0;
        const bool cancel = bytes[257] != 0;
        bytes[1] = bytes[257] = bytes[513] = 0;
        if (active && cancel)
            close_installer();
    }
    if (!active) {
        armed = false;
        leftDown = false;
        return;
    }
    if (!bytes[0x300])
        armed = true;
    leftDown = armed.load() && bytes[0x300] != 0;
    std::memset(bytes + 0x300, 0, 6);
    std::memset(bytes + 0x330, 0, 4);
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
            io.Fonts->AddFontDefaultVector();
            ImGui::GetStyle().WindowPadding = {0, 0};
            ImGui::GetStyle().WindowBorderSize = 0;
            check(ImGui_ImplDX11_Init(device.Get(), context.Get()));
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
        io.AddMousePosEvent(
            static_cast<float>(cursor.x) * io.DisplaySize.x / static_cast<float>(client.right),
            static_cast<float>(cursor.y) * io.DisplaySize.y / static_cast<float>(client.bottom));
        io.AddMouseButtonEvent(0, leftDown.load());
        // The spot overlay draws a pointer only on its bar and only if the system pointer is hidden.
        CURSORINFO system{sizeof(system)};
        const bool hidden = GetCursorInfo(&system) && !(system.flags & CURSOR_SHOWING);
        io.MouseDrawCursor = installer_open() || (hidden && spot_overlay_cursor());
        ImGui_ImplDX11_NewFrame();
        ImGui::NewFrame();
        draw_installer();
        if (!installer_open())
            draw_spot_overlay();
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
    if (installer_open() || spot_overlay_active()) {
        auto* prior = ImGui::GetCurrentContext();
        try {
            static Graphics graphics;
            check(*chain != nullptr);
            graphics.frame(*chain);
        } catch (...) {
            failed = true;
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
} // namespace
bool attach_input(const TsmHost& host) {
    static const bool ready = bind_input(host);
    return ready;
}
bool attach_overlay(const TsmHost& host) {
    armed = false;
    leftDown = false;
    // Wait for the first + click so all startup display callbacks are installed.
    static const bool ready = bind(host);
    if (!ready || failed) {
        host.log("ModularFramework standalone installer unavailable. Check display and input bindings.");
        return false;
    }
    return true;
}
} // namespace mbf::native
