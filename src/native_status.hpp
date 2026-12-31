#pragma once
#include <array>
#include <atomic>
#include <cstddef>
#include <string_view>

namespace mbf::native {
// These flags describe installed adapters, never a promise of actual output.
enum class Route {
    workforce,
    factory_staff,
    housing,
    passengers,
    passenger_warning,
    services,
    quality,
    load,
    unload,
    water_load,
    water_unload,
    waste_load,
    waste_unload,
    objects,
    cabins,
    water,
    sewage,
    heat,
    lighting,
    power_load,
    power_unload,
    living,
    recipe,
    mines,
    treatment,
    production_ui,
    pollution,
    direct_pollution,
    waste,
    direct_waste,
    game,
    production,
    archive,
    inventory,
    clock,
    input,
    display,
    construction,
    funding,
    priority,
    assignment,
    bill,
    orders,
    connections,
    maintenance,
    modules,
    construction_probe,
    deposit_probe,
    production_probe,
    teachers,
    count
};
enum class Availability { off, failed, ready, partial, unsupported, unknown };
inline constexpr auto routeCount = static_cast<std::size_t>(Route::count);
inline std::array<std::atomic<Availability>, routeCount> routeStatus{};
// Providers can request hooks before the extender accepts reports.
inline std::array<std::atomic_bool, routeCount> pendingFailures{};
inline std::atomic<void (*)() noexcept> notifyFailures{};
inline void report(Route route, bool success) noexcept {
    const auto index = static_cast<std::size_t>(route);
    const auto previous = routeStatus[index].exchange(success ? Availability::ready : Availability::failed);
    if (!success && previous != Availability::failed) {
        pendingFailures[index] = true;
        if (auto notify = notifyFailures.load())
            notify();
    }
}
inline Availability status(Route route) noexcept {
    return routeStatus[static_cast<std::size_t>(route)].load();
}
Availability availability(std::string_view property, std::string_view component, std::string_view family,
                          unsigned type) noexcept;
std::wstring_view status_text(Availability value) noexcept;
} // namespace mbf::native
