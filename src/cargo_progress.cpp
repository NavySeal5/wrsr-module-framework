#include "cargo_progress.hpp"
#include "native_status.hpp"
#include "native_storage_hooks.hpp"
#include "waste_bins.hpp"
#include <cstring>
#include <tesmio_api.h>

namespace mbf::native::cargo_progress {
namespace {
constexpr unsigned count = static_cast<unsigned>(std::size(paths));
constexpr unsigned objects = 6;
constexpr Route routes[]{Route::load,       Route::unload,       Route::water_load, Route::water_unload,
                         Route::waste_load, Route::waste_unload, Route::objects,    Route::cabins};
constexpr unsigned group_for(unsigned path) noexcept {
    return path == count ? 7 : path >= objects ? objects : path;
}
constexpr unsigned route_for(unsigned path) noexcept {
    return path == count ? 0 : path >= 10 ? 7 : path >= objects ? 6 : path;
}
bool valid(const TsmHost& host) noexcept {
    return host.exeBase && host.exeSize == 0xae9000 && host.installInlineHook;
}
bool matches(const TsmHost& host, const Read& read) noexcept {
    if (read.rva <= host.exeSize && read.bytes.size() <= host.exeSize - read.rva) {
        const auto* at = host.exeBase + read.rva;
        if ((!host.readablePtr || host.readablePtr(at, read.bytes.size())) &&
            std::memcmp(at, read.bytes.data(), read.bytes.size()) == 0)
            return true;
    }
    if (host.log)
        host.log("ModularFramework cargo instruction check failed at %X", read.rva);
    return false;
}
} // namespace

extern "C" {
extern void* const mbf_initial_entries[count];
extern void* const mbf_powered_entries[count];
void* mbf_initial_resume[count]{};
void* mbf_powered_resume[count]{};
void* mbf_direct[count]{};
void* mbf_cabin_resume{};
void mbf_cabin_load();

// Use the same slot that the game later reads at 31AB0. Mixed loads have no single resource.
float mbf_factor_step(const void* station, uintptr_t vehicle, unsigned path, float base, uintptr_t table,
                      uintptr_t index) noexcept {
    if (path > count || status(routes[group_for(path)]) != Availability::ready)
        return base;
    const unsigned route = route_for(path);
    const auto effects = transfer_effects(station, route, base);
    if (!effects)
        return base;
    uintptr_t def{};
    // A cabin replaces the station amount. Avoid a power request for a discarded bonus.
    if (path == 0 || path == 1 || path == 5) {
        std::uint32_t type{};
        if (!waste::copy_at(vehicle, 0x1748, def) || !waste::copy_at(def, 0x2b8, type) || type == 7)
            return base;
    }
    uintptr_t row{};
    if (route < 2) {
        waste::Range slots{};
        if (!waste::copy_at(table, 0, slots) || !slots.valid(16, 256) ||
            index >= (slots.last - slots.first) / 16)
            return base;
        row = slots.first + index * 16;
    }
    return apply_transfer(*effects, row, route, base, vehicle, def);
}
}

bool install_factors(const TsmHost& host, unsigned group) noexcept {
    if (!valid(host) || group > objects || mbf_initial_resume[group])
        return false;
    const unsigned end = group == objects ? count : group + 1;
    for (unsigned i = group; i < end; ++i)
        if (!matches(host, paths[i].initial) || !matches(host, paths[i].powered))
            return false;

    // Partial installations replay only the game instructions. Activate a group
    // after all reads in that group have passed the loader checks.
    static void* original[count][2]{};
    for (unsigned i = group; i < end; ++i) {
        const auto& path = paths[i];
        if (path.branch)
            mbf_direct[i] = host.exeBase + path.branch;
        const auto bind = [&](const Read& read, void* entry, void*& resume, unsigned phase) {
            auto* at = host.exeBase + read.rva;
            resume = at + read.bytes.size();
            return host.installInlineHook(
                at, entry, &original[i][phase], reinterpret_cast<const unsigned char*>(read.bytes.data()),
                read.bytes.size(), phase ? "MBF powered station speed" : "MBF station speed");
        };
        if (!bind(path.initial, mbf_initial_entries[i], mbf_initial_resume[i], 0) ||
            !bind(path.powered, mbf_powered_entries[i], mbf_powered_resume[i], 1))
            return false;
    }
    return true;
}

bool install_cabins(const TsmHost& host) noexcept {
    constexpr Read cabin{0x6c7f32, "\x44\x0f\x28\xc0\xf3\x45\x0f\x59\xc6\x48\x8b\x8d\xd0\x03\x00\x00"sv};
    if (!valid(host) || mbf_cabin_resume || !matches(host, cabin))
        return false;
    static void* original{};
    auto* at = host.exeBase + cabin.rva;
    mbf_cabin_resume = at + cabin.bytes.size();
    return host.installInlineHook(at, reinterpret_cast<void*>(mbf_cabin_load), &original,
                                  reinterpret_cast<const unsigned char*>(cabin.bytes.data()),
                                  cabin.bytes.size(), "MBF cabin loading") != 0;
}
} // namespace mbf::native::cargo_progress
