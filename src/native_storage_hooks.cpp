#include "native_storage_hooks.hpp"
#include "cargo_progress.hpp"
#include "native_effects.hpp"
#include "native_hook.hpp"
#include "native_status.hpp"
#include "native_storage.hpp"
#include "waste_bins.hpp"

namespace mbf::native {
extern "C" {
void mbf_unload_hook();
void* mbf_unload_resume{};
void mbf_waste_unload_hook();
void* mbf_waste_unload_resume{};
}

std::shared_ptr<const SiteEffects> transfer_effects(const void* station, unsigned route,
                                                    float step) noexcept {
    if (!(step > 0) || !std::isfinite(step) || route > 7)
        return {};
    auto effects = site_effects(station, (route & 1) ? queries::unload : queries::load);
    if (!effects ||
        !effects->has_active((route & 1) ? property_keys::unloading_speed : property_keys::loading_speed))
        return {};
    return effects;
}
// The current slot supplies the resource for the native class rate.
// A row is a pointer to a resource followed by the stored quantity.
float apply_transfer(const SiteEffects& effects, std::uintptr_t row, unsigned route, float step,
                     std::uintptr_t vehicle, std::uintptr_t definition) noexcept {
    using namespace storage;
    const auto cargo = static_cast<Cargo>(route / 2);
    std::uintptr_t resource{};
    char name[32]{};
    if (cargo == Cargo::item && (!waste::copy_at(row, 0, resource) || !waste::copy_at(resource, 0, name) ||
                                 !std::memchr(name, 0, sizeof(name))))
        return step;
    // The vehicle determines the class. Several resources fit more than one class.
    std::uint32_t kind{UINT32_MAX};
    if (cargo != Cargo::object && ((!definition && !waste::copy_at(vehicle, 0x1748, definition)) ||
                                   !waste::copy_at(definition, 0x8650, kind)))
        return step;
    return transfer_step(step, (route & 1) ? Direction::unload : Direction::load, name, effects, kind, cargo);
}

// Type 7 replaces the station calculation with an independent amount.
// All other vehicles keep the game result at these two sites.
extern "C" float mbf_cabin_unload(const void* station, std::uintptr_t row, unsigned route, float step,
                                  std::uintptr_t vehicle) noexcept {
    if (status(route == 1 ? Route::unload : Route::waste_unload) != Availability::ready)
        return step;
    const auto effects = transfer_effects(station, route, step);
    if (!effects)
        return step;
    std::uintptr_t def{};
    std::uint32_t type{};
    if (!waste::copy_at(vehicle, 0x1748, def) || !waste::copy_at(def, 0x2b8, type) || type != 7)
        return step;
    return apply_transfer(*effects, row, route, step, vehicle, def);
}

void start_storage(const TsmHost& host) noexcept {
    static bool started{};
    if (started)
        return;
    started = true;
    constexpr unsigned char unload[]{0xf3, 0x0f, 0x10, 0x78, 8,    0xf3, 0x0f,
                                     0x5d, 0xfe, 0x4c, 0x8b, 0x54, 0x24, 0x60};
    const auto status = [&](Route route, bool success, const char* label) {
        report(route, success);
        if (!success && host.log)
            host.log("ModularFramework %s disabled, instruction or hook check failed", label);
    };
    const bool valid = host.exeBase && host.exeSize == 0xae9000 && host.log && host.installInlineHook;
    constexpr unsigned char wasteUnload[]{0xF3, 0x41, 0x0F, 0x5D, 0xF0, 0x45, 0x32, 0xFF, 0x4C, 0x8B,
                                          0x6C, 0x24, 0x70, 0x49, 0x8D, 0x9D, 0xD0, 0,    0,    0};
    const auto cabinUnload = [&](unsigned rva, const auto& bytes, void (*entry)(), void** previous,
                                 const char* label) {
        return valid && install_chain(&host, rva, bytes, reinterpret_cast<void*>(entry), previous, label);
    };
    using cargo_progress::install_factors;
    status(Route::load, install_factors(host, 0), "cargo loading");
    status(Route::unload,
           install_factors(host, 1) &&
               cabinUnload(0x6C1FA8, unload, mbf_unload_hook, &mbf_unload_resume, "MBF cabin unloading"),
           "cargo unloading");
    status(Route::water_load, install_factors(host, 2), "water loading");
    status(Route::water_unload, install_factors(host, 3), "water unloading");
    status(Route::waste_load, install_factors(host, 4), "waste loading");
    status(Route::waste_unload,
           install_factors(host, 5) && cabinUnload(0x6C181D, wasteUnload, mbf_waste_unload_hook,
                                                   &mbf_waste_unload_resume, "MBF cabin waste unloading"),
           "waste unloading");
    status(Route::objects, install_factors(host, 6), "object transfer");
    status(Route::cabins, cargo_progress::install_cabins(host), "cabin loading");
}
} // namespace mbf::native
