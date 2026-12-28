#include "native_section.hpp"
#include "module_icons.hpp"
#include "native_identity.hpp"
#include "native_production.hpp"
#include "native_transformer.hpp"
#include "native_wear.hpp"
#include <tesmio_api.h>
#include <vanilla_ui_extender_api.h>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <wincrypt.h>

namespace mbf::native {
void start_removal(const TsmHost&);
bool inventory_ready();
void start_inventory(const TsmHost&);
void start_waste_probe(const TsmHost&, int) noexcept;
std::string building_anchor(const Byte*, std::string_view, uint32_t);
namespace {
bool started{};
constexpr wchar_t libraryTitle[] = L"Module Library";
bool knownFile() noexcept {
    wchar_t path[MAX_PATH]{};
    const auto length = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (!length || length >= MAX_PATH)
        return false;
    const auto file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr,
                                  OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    LARGE_INTEGER size{};
    const auto mapping = GetFileSizeEx(file, &size) && size.QuadPart > 0 && size.QuadPart <= MAXDWORD
                             ? CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr)
                             : nullptr;
    CloseHandle(file);
    if (!mapping)
        return false;
    const auto* data = static_cast<const Byte*>(MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0));
    CloseHandle(mapping);
    if (!data)
        return false;
    constexpr Byte expected[]{0x3e, 0xb4, 0x64, 0x9c, 0x01, 0xc6, 0xa4, 0xe0, 0x1f, 0x86, 0xac,
                              0xe3, 0xbd, 0x81, 0x35, 0xd6, 0x35, 0x9e, 0xc3, 0x77, 0x4c, 0xf9,
                              0x3e, 0x17, 0xab, 0x69, 0xc0, 0xf1, 0xb6, 0x5e, 0x6d, 0x28};
    Byte digest[sizeof(expected)]{};
    DWORD count = sizeof(digest);
    const bool match = CryptHashCertificate2(L"SHA256", 0, nullptr, data, static_cast<DWORD>(size.QuadPart),
                                             digest, &count) &&
                       count == sizeof(expected) && std::memcmp(digest, expected, sizeof(expected)) == 0;
    UnmapViewOfFile(data);
    return match;
}

// Value for a building without a consumer source.
bool production_fallback(const void* building, const Identity& id, uint32_t type, uint32_t subtype,
                         grid::Production& out) noexcept {
    try {
        // Type 7 with subtype 4 is the woodcutting post. It is not supported.
        if ((type == 7 && subtype == 4) || !mbf::production::supports(type) ||
            !grid::supports(id.asset, type))
            return false;
        const auto value =
            grid::production({id.asset, id.x, id.z}, type,
                             building_anchor(static_cast<const Byte*>(building), id.asset, type));
        if (!value)
            return false;
        out = *value;
        return true;
    } catch (...) {
        return false;
    }
}

const TsmHost* productionHost{};
uint32_t install_production() noexcept {
    const auto& host = *productionHost;
    if (!host.exeBase || host.exeBase != reinterpret_cast<Byte*>(GetModuleHandleW(nullptr)) ||
        !host.installInlineHook || !knownFile()) {
        host.log("ModularFramework production disabled: unsupported executable or host");
        return 0;
    }
    return production::install(host);
}

template <class T> T read(const Byte* address) {
    T value{};
    std::memcpy(&value, address, sizeof(value));
    return value;
}

bool imports(const TsmHost& host) {
    for (const auto offset : {0x8b1908, 0x8b18f0, 0x8b1900, 0x8b1920, 0x8b1938, 0x8b1940, 0x8b1948}) {
        const auto target = read<void*>(host.exeBase + offset);
        HMODULE module{};
        MEMORY_BASIC_INFORMATION page{};
        char path[MAX_PATH]{};
        if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                    GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                static_cast<const char*>(target), &module) ||
            !VirtualQuery(target, &page, sizeof(page)) || page.Type != MEM_IMAGE ||
            !(page.Protect &
              (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) ||
            !GetModuleFileNameA(module, path, MAX_PATH))
            return false;
        host.log("ModularFramework UI import %X -> %s at %p", static_cast<unsigned>(offset), path, target);
    }
    return true;
}

int visible(const TsmBuildingFrame* f, void*) noexcept {
    if (f->asset && supports_transformers(f->asset))
        return 1;
    return building_rows(f->asset, f->buildingType, f->mapX, f->mapZ) ? 1 : 0;
}
float body(const TsmBuildingFrame* f, void* data) {
    const auto& host = *static_cast<const TsmHost*>(data);
    retry_inventory(GetTickCount64());
    const auto rows = building_rows(f->asset, f->buildingType, f->mapX, f->mapZ);
    const bool power = f->asset && supports_transformers(f->asset);
    if (!rows && !power)
        return 0;
    float y = f->y;
    const auto* building = static_cast<const Byte*>(f->building);
    const auto* orderBuilding = module_order_active(building) ? building : nullptr;
    const grid::Site site{f->asset, f->mapX, f->mapZ};
    const auto modules =
        rows ? grid::view(site, f->buildingType, building_anchor(building, f->asset, f->buildingType))
             : nullptr;
    if (rows && !modules) {
        for (const auto& line : rows->lines) {
            f->print(f->manager, f->font, f->x + 12 * f->scale, y, 0xff222222U, L"%ls", line.c_str());
            y += 25 * f->scale;
        }
    }
    const auto connections = power ? transformer_view(site, f->buildingType, building) : nullptr;
    if (!modules && !connections)
        return y - f->y;
    const Controls controls{f->print,
                            f->manager,
                            f->font,
                            host.exeBase,
                            &host,
                            orderBuilding,
                            queue_status(site, building),
                            f->structSize >= offsetof(TsmBuildingFrame, canvas) + sizeof(void*) ? f->canvas
                                                                                                : nullptr};
    auto state_for = [&](bool powerGrid) -> WindowState& {
        static std::array<std::array<WindowState, 32>, 2> windows{};
        auto& states = windows[powerGrid ? 1 : 0];
        auto* state = &states.front();
        for (auto& entry : states) {
            if (entry.expansion == f->expansionId) {
                state = &entry;
                break;
            }
            if (entry.last < state->last)
                state = &entry;
        }
        if (state->expansion != f->expansionId)
            *state = {f->expansionId, 0};
        state->last = GetTickCount64();
        return *state;
    };
    draw_grid(controls, f->context, static_cast<Byte*>(f->window),
              {{modules.get(), state_for(false)}, {connections.get(), state_for(true)}}, f->x, y, f->scale);
    return y - f->y;
}
float draw(const TsmBuildingFrame* f, void* data) noexcept {
    try {
        return body(f, data);
    } catch (...) {
        return -1;
    }
}
} // namespace

void prepare_production(const TsmHost& host) noexcept {
    productionHost = &host;
    mbf::production::set_installer(install_production);
}

static const TsmVanillaUIExtenderApi* extender(const TsmHost& host) {
    if (host.structSize < offsetof(TsmHost, consume) + sizeof(host.consume) || !host.consume)
        return nullptr;
    return static_cast<const TsmVanillaUIExtenderApi*>(
        host.consume(TSM_SERVICE_VANILLA_UI_EXTENDER, TSM_VANILLA_UI_EXTENDER_VERSION));
}
bool library_button_hovered(const TsmHost& host) {
    // The game writes the hovered title before it checks the left press (33E393, 33E3DB).
    // Include the terminator so another button with a longer title cannot match.
    constexpr size_t tooltip = 0xa1ef20 + 0xd640;
    if (!host.exeBase || host.exeSize < tooltip + sizeof(libraryTitle) || !host.readablePtr ||
        !host.readablePtr(host.exeBase + tooltip, sizeof(libraryTitle))) {
        if (host.log)
            host.log("ModularFramework cannot read the sidebar tooltip. Use Escape to close the Library.");
        return false;
    }
    return std::memcmp(host.exeBase + tooltip, libraryTitle, sizeof(libraryTitle)) == 0;
}

bool register_library(const TsmHost& host) {
    const auto* api = extender(host);
    if (!api || api->structSize < offsetof(TsmVanillaUIExtenderApi, useIcon) + sizeof(api->useIcon) ||
        !api->useIcon || !api->registerSidebarAction)
        return false;
    const TsmSidebarAction action{sizeof(TsmSidebarAction),
                                  "mbf_library",
                                  libraryTitle,
                                  100,
                                  [](void* data) noexcept {
                                      const auto* loader = static_cast<const TsmHost*>(data);
                                      try {
                                          if (toggle_library(loader))
                                              return;
                                      } catch (...) {
                                          loader->log("ModularFramework cannot read the module list");
                                      }
                                      loader->log("ModularFramework cannot open the Module Library");
                                  },
                                  const_cast<TsmHost*>(&host)};
    if (api->useIcon(action.id, "editor/maintab_list.png") && api->registerSidebarAction(&action))
        return true;
    if (api->reportProblem) {
        const TsmProblem problem{sizeof(TsmProblem), L"Modular Building Framework",
                                 L"The Module Library is off. The game cannot show its sidebar button."};
        api->reportProblem(&problem);
    }
    return false;
}

bool register_modules(const TsmHost& host) {
    const auto* api = extender(host);
    if (!api ||
        api->structSize < offsetof(TsmVanillaUIExtenderApi, registerBuildingSectionAt) +
                              sizeof(api->registerBuildingSectionAt) ||
        !api->registerBuildingSectionAt)
        return false;
    const TsmBuildingSection section{
        sizeof(TsmBuildingSection), "mbf.modules", L"Modules", 100, visible, draw,
        const_cast<TsmHost*>(&host)};
    return api->registerBuildingSectionAt(&section, VUE_TOP, nullptr, VUE_SKIP) != 0;
}

void start(const TsmHost& host, bool ui, int wasteBuilding, const char* asset, bool moduleConstruction,
           uint32_t connectionFamilies) noexcept {
    if (started)
        return;
    auto* base = host.exeBase;
    if (!base || base != reinterpret_cast<Byte*>(GetModuleHandleW(nullptr)) || host.exeSize != 0xae9000 ||
        !host.installInlineHook || !host.readablePtr || !host.faultFilter || !knownFile()) {
        host.log("ModularFramework native hooks disabled: unsupported executable or host");
        host.log("ModularFramework building wear disabled");
        return;
    }
    started = true;
    mbf::building_wear::set_reader(read_building_wear);
    host.log("ModularFramework building wear ready");
    start_inventory(host);
    production::set_fallback(production_fallback);
    const bool input = attach_input(host);
    if (ui)
        start_transformers(host, input && inventory_ready(), connectionFamilies);
    if (!input)
        host.log(
            "ModularFramework input refresh unavailable. Inventory retries on building display and save.");
    if (moduleConstruction) {
        start_installation(host, input);
        start_order_actions(host);
    } else
        start_repair_bill(host);
    start_removal(host);
    if (wasteBuilding >= 0)
        start_waste_probe(host, wasteBuilding);
    if (asset && *asset)
        start_construction_probe(host, asset);
    if (!ui)
        return;
    const auto* api = extender(host);
    if (api) {
        // Workshop texture lookup needs Vanilla UI Extender 1.21.
        const bool workshop =
            api->structSize >= offsetof(TsmVanillaUIExtenderApi, useIcon) + sizeof(api->useIcon);
        icons::start(host, workshop ? api->registerTexture : nullptr);
    }
    if (input && register_library(host))
        host.log("ModularFramework registered Module Library with Vanilla UI Extender");
    else
        host.log("ModularFramework Module Library unavailable. Check input and enable Vanilla UI Extender "
                 "1.21 or later.");
    if (!imports(host) || !register_modules(host)) {
        host.log("ModularFramework Modules unavailable. Check UI imports and enable Vanilla UI Extender 1.7 "
                 "or later.");
        return;
    }
    host.log("ModularFramework registered Modules with Vanilla UI Extender");
}
} // namespace mbf::native
