#include "native_section.hpp"
#include "module_icons.hpp"
#include "native_canvas.hpp"
#include "native_effects.hpp"
#include "native_hook.hpp"
#include "native_identity.hpp"
#include "native_production.hpp"
#include "native_status.hpp"
#include "native_transformer.hpp"
#include "native_wear.hpp"
#include "waste_bins.hpp"
#include <tesmio_api.h>
#include <vanilla_ui_extender_api.h>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <intrin.h>
#include <wincrypt.h>

namespace mbf::native {
void start_removal(const TsmHost&);
bool inventory_ready();
void start_inventory(const TsmHost&);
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

void* previousWaste{};
std::uintptr_t wasteWorld{};
using WasteCall = void (*)(std::uintptr_t, const Byte*, float, std::uintptr_t);
double emission_ratio(const Byte* building, bool air) noexcept {
    try {
        Identity id;
        const auto effects = site_effects(building, air ? queries::air : queries::waste, &id);
        const auto property = air ? property_keys::pollution_production : property_keys::waste_production;
        if (effects && !mbf::production::sources().find(id.asset) && effects->has_active(property))
            return effects->resolve_base(property, 1);
    } catch (...) {
        // Keep the original request when the source inventory cannot be resolved.
    }
    return 1;
}
void queue_waste(std::uintptr_t world, const Byte* building, float factor, std::uintptr_t work) {
    if (world == wasteWorld && work && factor > 0 && std::isfinite(factor))
        factor = waste::scale_request(factor, emission_ratio(building, false));
    reinterpret_cast<WasteCall>(previousWaste)(world, building, factor, work);
}

using EmissionCall = void (*)(std::uintptr_t, const Byte*);
void* previousEmission{};
std::uintptr_t airWorld{};
thread_local const Byte* emitting{};
void emit(std::uintptr_t world, const Byte* building) {
    const auto* outer = emitting;
    emitting = world == airWorld ? building : nullptr;
    reinterpret_cast<EmissionCall>(previousEmission)(world, building);
    emitting = outer;
}
// Value for a building without a consumer source.
bool production_fallback(const void* building, const Identity& id, uint32_t type, uint32_t subtype,
                         grid::Production& out) noexcept {
    try {
        // Type 7 with subtype 4 is the woodcutting post. It is not supported.
        if ((type == 7 && subtype == 4) || !mbf::production::supports(type) ||
            !grid::may_have_effects(id.asset, type, id.x, id.z, queries::production))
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
        !host.installInlineHook || !host.readablePtr || host.exeSize != 0xae9000 || !knownFile()) {
        report(Route::production, false);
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

std::vector<grid::ServiceRow> service_rows(const TsmBuildingFrame* f) {
    if (!f->asset || !f->building || !grid::supports_profile(f->asset))
        return {};
    const auto* b = static_cast<const Byte*>(f->building);
    return grid::maintenance({f->asset, f->mapX, f->mapZ}, f->buildingType,
                             building_anchor(b, f->asset, f->buildingType));
}
int service_visible(const TsmBuildingFrame* f, void*) noexcept {
    try {
        return !service_rows(f).empty();
    } catch (...) {
        return 0;
    }
}
float draw_service(const TsmBuildingFrame* f, void* data) noexcept {
    try {
        const auto rows = service_rows(f);
        if (rows.empty())
            return 0;
        const auto* loader = static_cast<const TsmHost*>(data);
        const auto* building = static_cast<const Byte*>(f->building);
        const grid::Site site{f->asset, f->mapX, f->mapZ};
        const auto anchor = building_anchor(building, f->asset, f->buildingType);
        const Controls ui{f->print, f->manager, f->font, loader->exeBase, loader};
        auto* window = static_cast<Byte*>(f->window);
        const float s = f->scale, x = f->x + 12 * s;
        float y = f->y;
        Canvas c{ui, static_cast<Byte*>(f->context), window, s, window[0x20] && ui.base[0xa9ef51] != 0};
        for (const auto& row : rows) {
            const auto percent = static_cast<unsigned>(row.wear * 100);
            c.text(x, y + 5 * s, row.name);
            c.text(x + 310 * s, y + 5 * s, std::to_wstring(percent) + L"%");
            const auto button = [&](const wchar_t* name) {
                const auto left = x + 388 * s;
                const bool hit = c.button(left, y, 120, name, 72);
                return hit &&
                       f->structSize >= offsetof(TsmBuildingFrame, inClickArea) + sizeof(f->inClickArea) &&
                       f->inClickArea && f->inClickArea(f, left, y, 120 * s, 32 * s);
            };
            if (row.cancel) {
                if (button(L"Cancel"))
                    grid::cancel(site, row.cancel);
            } else if (row.ordered)
                c.text(x + 388 * s, y + 5 * s, L"In service");
            else if (row.busy)
                c.text(x + 388 * s, y + 5 * s, L"Waiting");
            else if (row.cost.days > 0) {
                if (button(L"Service") && !grid::order_service(site, f->buildingType, anchor, row)) {
                    c.text(x, y + 33 * s, L"Cannot start service. Check the materials.", 0xff990000);
                    y += 22 * s;
                }
                y += 34 * s;
                for (const auto& line : grid::describe(row.cost)) {
                    c.text(x + 12 * s, y, line);
                    y += 22 * s;
                }
                y += 6 * s;
                continue;
            } else if (row.wear > 0)
                c.text(x + 388 * s, y + 5 * s, L"No bill");
            y += 38 * s;
        }
        return y - f->y;
    } catch (...) {
        return -1;
    }
}
int visible(const TsmBuildingFrame* f, void*) noexcept {
    if (f->asset && supports_connections(f->asset))
        return 1;
    return building_rows(f->asset, f->buildingType, f->mapX, f->mapZ) ? 1 : 0;
}
float body(const TsmBuildingFrame* f, void* data) {
    const auto& host = *static_cast<const TsmHost*>(data);
    retry_inventory(GetTickCount64());
    const auto rows = building_rows(f->asset, f->buildingType, f->mapX, f->mapZ);
    const bool hasConnections = f->asset && supports_connections(f->asset);
    if (!rows && !hasConnections)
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
    const auto connections = hasConnections ? connection_view(site, f->buildingType, building) : nullptr;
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

extern "C" {
void* mbf_air_previous{};
void mbf_air_deposit();
float mbf_air_amount(std::uintptr_t world, std::uintptr_t rbx, float amount, std::uintptr_t caller,
                     std::uintptr_t r14, std::uintptr_t rdi) noexcept {
    if (world != airWorld || !(amount > 0) || !std::isfinite(amount))
        return amount;
    const auto rva = caller - (world - waste::worldRva);
    const Byte* site{};
    if (rva == 0x4fc07c && status(Route::pollution) == Availability::ready)
        site = emitting;
    else if (status(Route::direct_pollution) == Availability::ready)
        site = std::bit_cast<const Byte*>(waste::air_source(rva, rbx, r14, rdi));
    return site ? waste::scale_request(amount, emission_ratio(site, true)) : amount;
}
}
bool direct_air_sites(const TsmHost& host) noexcept {
    if (!host.exeBase || host.exeSize != 0xae9000)
        return false;
    constexpr Byte r14[]{0x49, 0x8d, 0x8e, 0x20, 3, 0, 0};
    constexpr Byte rdi[]{0x48, 0x8d, 0x8f, 0x20, 3,    0,    0,    0x48, 0x89, 0x4c, 0x24, 0x50,
                         0x8b, 0xc8, 0x48, 0x89, 0x4c, 0x24, 0x60, 0x48, 0x8b, 0x7c, 0x24, 0x50};
    constexpr Byte rbx[]{0x48, 0x8d, 0x8b, 0x20, 3, 0, 0};
    for (const auto call : {0x15dd4e, 0x181824, 0x1c9f9c, 0x1e9bc5, 0x1e9d07}) {
        const auto* op = host.exeBase + call;
        std::int32_t displacement{};
        std::memcpy(&displacement, op + 1, 4);
        if (*op != 0xe8 || static_cast<std::int64_t>(call) + 5 + displacement != 0x4fbdf0)
            return false;
    }
    return !std::memcmp(host.exeBase + 0x15dce2, r14, sizeof r14) &&
           !std::memcmp(host.exeBase + 0x18177e, rdi, sizeof rdi) &&
           !std::memcmp(host.exeBase + 0x1c9f6f, rbx, sizeof rbx) &&
           !std::memcmp(host.exeBase + 0x1e9b9a, rbx, sizeof rbx) &&
           !std::memcmp(host.exeBase + 0x1e9ce0, rbx, sizeof rbx);
}
void start_pollution(const TsmHost& host) noexcept {
    if (!started || mbf_air_previous || previousEmission)
        return;
    constexpr Byte source[]{0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xEC,
                            0x60, 0xF3, 0x0F, 0x10, 0x82, 0xAC, 0x11, 0,    0};
    constexpr Byte destination[]{0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83, 0xEC,
                                 0x70, 0x83, 0xB9, 0xFC, 0x05, 0,    0,    0};
    constexpr Byte call[]{0xE8, 0x74, 0xFD, 0xFF, 0xFF};
    constexpr Byte add[]{0xF3, 0x44, 0x0F, 0x58, 0x4C, 0x88, 0x04, 0xF3, 0x44, 0x0F, 0x11, 0x4C, 0x88, 0x04};
    airWorld = reinterpret_cast<std::uintptr_t>(host.exeBase) + waste::worldRva;
    const bool direct = direct_air_sites(host);
    const bool normal = !std::memcmp(host.exeBase + 0x4fc077, call, sizeof call);
    const bool deposit =
        (normal || direct) && !std::memcmp(host.exeBase + 0x4fbf82, add, sizeof add) &&
        install_chain(&host, 0x4fbdf0, destination, reinterpret_cast<void*>(&mbf_air_deposit),
                      &mbf_air_previous, "MBF air deposit");
    const bool sourceReady = deposit && normal &&
                             install_chain(&host, 0x4fbfd0, source, reinterpret_cast<void*>(&emit),
                                           &previousEmission, "MBF air source");
    report(Route::direct_pollution, deposit && direct);
    report(Route::pollution, sourceReady);
    host.log("ModularFramework building pollution %s, direct pollution %s",
             sourceReady ? "ready" : "disabled", deposit && direct ? "ready" : "disabled");
}

extern "C" {
void* mbf_direct_resume{};
void* mbf_direct_release{};
void mbf_direct_generation();
std::uint64_t mbf_direct_factor(std::uintptr_t world, const Byte* building, float factor,
                                std::uintptr_t caller) noexcept {
    if (world != wasteWorld || status(Route::direct_waste) != Availability::ready)
        return std::bit_cast<std::uint32_t>(factor);
#ifdef MBF_DEVELOPER_PROBES
    if (waste::observedCaller)
        caller = waste::observedCaller;
#endif
    const auto rva = caller - (world - waste::worldRva);
    if (!waste::generation_request(rva, factor))
        return std::bit_cast<std::uint32_t>(factor);
    return waste::direct_request(rva, factor, emission_ratio(building, false));
}
}
bool install_direct_waste(const TsmHost& host) noexcept {
    constexpr Byte entry[]{0xF3, 0x0F, 0x7F, 0x45, 0xB0, 0x48, 0xC7, 0x45, 0xC0,
                           0,    0,    0,    0,    0x45, 0x0F, 0x57, 0xC9};
    constexpr Byte loop[]{0x48, 0x03, 0xC9, 0x0F, 0x28, 0xC3, 0xF3, 0x41, 0x0F, 0x59,
                          0x44, 0xC8, 0x08, 0xF3, 0x41, 0x0F, 0x11, 0x44, 0xC8, 0x08};
    constexpr Byte release[]{0x48, 0x8B, 0x0F, 0x48, 0x85, 0xC9, 0x74, 0x2D,
                             0x48, 0x8B, 0x57, 0x10, 0x48, 0x2B, 0xD1};
    if (!host.exeBase || host.exeSize != 0xae9000 || !host.installInlineHook || mbf_direct_resume)
        return false;
    auto* site = host.exeBase + 0x1b1deb;
    if (std::memcmp(site, entry, sizeof entry) != 0 ||
        std::memcmp(host.exeBase + 0x1b1e40, loop, sizeof loop) != 0 ||
        std::memcmp(host.exeBase + 0x1b28ba, release, sizeof release) != 0)
        return false;
    // Do not assume that a replaced call still supplies the same source and mixture.
    for (const auto rva : waste::directReturns) {
        const auto* after = host.exeBase + rva;
        std::int32_t displacement{};
        std::memcpy(&displacement, after - 4, 4);
        if (after[-5] != 0xe8 || static_cast<std::int64_t>(rva) + displacement != 0x1b1d80)
            return false;
    }
    mbf_direct_resume = site + sizeof entry;
    mbf_direct_release = host.exeBase + 0x1b28ba;
    static void* trampoline{};
    return host.installInlineHook(site, reinterpret_cast<void*>(mbf_direct_generation), &trampoline, entry,
                                  sizeof entry, "MBF direct waste") != 0;
}
void start_production_waste(const TsmHost& host) noexcept {
    // start() verifies the executable first. Match the factor use and the queue append independently.
    if (!started || previousWaste || mbf_direct_resume)
        return;
    constexpr Byte entry[]{0x48, 0x8b, 0xc4, 0x4c, 0x89, 0x48, 0x20, 0x55,
                           0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56};
    constexpr Byte scale[]{0x0f, 0x28, 0xc6, 0xf3, 0x41, 0x0f, 0x59, 0x44,
                           0xca, 0x08, 0xf3, 0x0f, 0x11, 0x44, 0x24, 0x38};
    constexpr Byte append[]{0xe8, 0x20, 0xfe, 0x06, 0x00};
    wasteWorld = reinterpret_cast<std::uintptr_t>(host.exeBase) + waste::worldRva;
    const bool direct = install_direct_waste(host);
    report(Route::direct_waste, direct);
    host.log("ModularFramework direct waste %s", direct ? "ready" : "disabled");
    if (std::memcmp(host.exeBase + 0x1a99f2, scale, sizeof(scale)) != 0 ||
        std::memcmp(host.exeBase + 0x1aa3cb, append, sizeof(append)) != 0 ||
        !install_chain(&host, 0x1a9820, entry, reinterpret_cast<void*>(&queue_waste), &previousWaste,
                       "MBF queued waste")) {
        report(Route::waste, false);
        host.log("ModularFramework queued waste disabled: unknown binding or hook failure");
        return;
    }
    report(Route::waste, true);
    host.log("ModularFramework queued waste ready");
}
bool verified_build() noexcept {
    return started;
}
void production::use_grid() noexcept {
    set_fallback(production_fallback, []() noexcept { return grid::may_have_effects(queries::production); });
}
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
static void problem(const TsmHost& host, const wchar_t* reason) noexcept {
    const auto* api = extender(host);
    const TsmProblem issue{sizeof(TsmProblem), L"Module Framework", reason, nullptr, nullptr};
    if (api &&
        api->structSize >= offsetof(TsmVanillaUIExtenderApi, reportProblem) + sizeof(api->reportProblem) &&
        api->reportProblem && api->reportProblem(&issue))
        return;
    if (host.log)
        host.log("ModularFramework extender report unavailable or rejected. %ls", reason);
}

void report_hooks(const TsmHost& host) noexcept {
    // Match Route order. Keep each complete feature name inside the extender's 255 character limit.
    static constexpr std::wstring_view names[]{L"workforce",
                                               L"factory staffing",
                                               L"housing",
                                               L"passenger admission",
                                               L"passenger warning",
                                               L"services",
                                               L"living quality",
                                               L"cargo loading",
                                               L"cargo unloading",
                                               L"water loading",
                                               L"water unloading",
                                               L"waste loading",
                                               L"waste unloading",
                                               L"object transfer",
                                               L"cabin loading",
                                               L"water use",
                                               L"sewage",
                                               L"heating",
                                               L"lighting power",
                                               L"loading power",
                                               L"unloading power",
                                               L"residential power",
                                               L"production rates",
                                               L"mines",
                                               L"treatment",
                                               L"production display",
                                               L"air pollution",
                                               L"direct air pollution",
                                               L"waste generation",
                                               L"direct waste generation",
                                               L"native game support",
                                               L"production hooks",
                                               L"ZIP save warning",
                                               L"module inventory",
                                               L"provider clock",
                                               L"input refresh",
                                               L"installer display",
                                               L"module construction",
                                               L"construction funding",
                                               L"job priority",
                                               L"maintenance assignment",
                                               L"repair costs",
                                               L"order window",
                                               L"connection modules",
                                               L"maintenance panel",
                                               L"Modules panel",
                                               L"construction probe",
                                               L"waste deposit probe",
                                               L"waste production probe",
                                               L"teacher count"};
    static_assert(std::size(names) == routeCount);
    constexpr std::wstring_view prefix = L"These features are unavailable. ";
    constexpr std::wstring_view suffix = L". See tesmioloader.log.";
    wchar_t text[256]{};
    size_t used{};
    const auto append = [&](std::wstring_view part) {
        std::copy(part.begin(), part.end(), text + used);
        used += part.size();
    };
    const auto send = [&] {
        append(suffix);
        text[used] = 0;
        problem(host, text);
        used = 0;
    };
    for (size_t i = 0; i < routeCount; ++i) {
        if (!pendingFailures[i].exchange(false))
            continue;
        if (used && used + 2 + names[i].size() + suffix.size() >= std::size(text))
            send();
        append(used ? std::wstring_view(L", ") : prefix);
        append(names[i]);
    }
    if (used)
        send();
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
        !api->useIcon || !api->registerSidebarAction) {
        problem(host, L"The Module Library is off. Check Vanilla UI Extender 1.21 or later.");
        return false;
    }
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
    problem(host, L"The Module Library is off. The game cannot show its sidebar button.");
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
    if (!api->registerBuildingSectionAt(&section, VUE_TOP, nullptr, VUE_SKIP))
        return false;
    const TsmBuildingSection maintenance{sizeof(TsmBuildingSection),
                                         "mbf.maintenance",
                                         L"Module maintenance",
                                         110,
                                         service_visible,
                                         draw_service,
                                         const_cast<TsmHost*>(&host)};
    if (!api->registerBuildingSectionAt(&maintenance, VUE_AFTER, "maintenance", VUE_SKIP)) {
        report(Route::maintenance, false);
        host.log("MBF cannot register Module maintenance");
    }
    return true;
}

void start(const TsmHost& host, const Options& options) noexcept {
    if (started)
        return;
    auto* base = host.exeBase;
    if (!base || base != reinterpret_cast<Byte*>(GetModuleHandleW(nullptr)) || host.exeSize != 0xae9000 ||
        !host.installInlineHook || !host.readablePtr || !host.faultFilter || !knownFile()) {
        report(Route::game, false);
        host.log("ModularFramework native hooks disabled: unsupported executable or host");
        host.log("ModularFramework building wear disabled");
        return;
    }
    started = true;
    mbf::building_wear::set_reader(read_building_wear);
    host.log("ModularFramework building wear ready");
    start_inventory(host);
    production::use_grid();
    const bool input = attach_input(host);
    report(Route::input, input);
    start_connections(host, input && inventory_ready());
    if (!input)
        host.log(
            "ModularFramework input refresh unavailable. Inventory retries on building display and save.");
    if (options.moduleConstruction) {
        start_installation(host, input);
        start_order_actions(host);
    } else
        start_repair_bill(host);
    start_removal(host);
#ifdef MBF_DEVELOPER_PROBES
    if (options.wasteBuilding >= 0)
        start_waste_probe(host, options.wasteBuilding);
    if (*options.constructionAsset)
        start_construction_probe(host, options.constructionAsset);
#endif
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
        report(Route::modules, false);
        host.log("ModularFramework Modules unavailable. Check UI imports and enable Vanilla UI Extender 1.7 "
                 "or later.");
        return;
    }
    host.log("ModularFramework registered Modules with Vanilla UI Extender");
}
} // namespace mbf::native
