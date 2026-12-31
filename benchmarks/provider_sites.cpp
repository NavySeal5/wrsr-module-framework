#include "equipment.hpp"
#include "grid.hpp"
#include "native_people_hooks.hpp"
#include "package_loader.hpp"
#include "providers.hpp"
#include "selectors.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tesmio_api.h>
#include <vector>
#include <windows.h>
// PSAPI needs the Windows process declarations.
#include <psapi.h>

extern "C" int TsmPluginInit(const TsmHost*, TsmPluginInfo*) noexcept;
extern "C" int TsmPluginStart() noexcept;
namespace {
// Private commit includes the process heap and allocator overhead. Measure
// before registration and after capture, outside the primary timed blocks.
std::int64_t private_bytes() {
    PROCESS_MEMORY_COUNTERS_EX usage{};
    usage.cb = sizeof(usage);
    if (!K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&usage),
                                 usage.cb))
        throw std::runtime_error("Cannot measure process memory");
    return static_cast<std::int64_t>(usage.PrivateUsage);
}
void receive(const char*, ...) {}
// The example provider reports each restored counter. Check the values as well
// as the number of callbacks, so that a skipped update cannot improve the timing.
std::size_t elapsedLoads{}, doubleLoads{};
void check_load(const char* format, ...) {
    char text[256]{};
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    const std::string_view message(text);
    elapsedLoads += message == "Provider example elapsed restored 1.000 days";
    doubleLoads += message == "Provider example double restored 2.000 days";
}
int cycle_inventories(const mbf::grid::Anchors& sites, int cycles) {
    using namespace mbf;
    using Clock = std::chrono::steady_clock;
    const auto start = Clock::now();
    for (int i = 0; i < cycles; ++i) {
        const double date = 1.0 + i;
        grid::update_providers(date);
        for (int step = 1; step <= 16; ++step)
            grid::update_providers(date + step / 16.0);
        const auto data = grid::capture(sites);
        grid::clear();
        if (grid::restore(data, sites) != 0)
            throw std::runtime_error("Inventory restore failed");
        elapsedLoads = doubleLoads = 0;
        grid::update_providers(date + 1);
        if (elapsedLoads != sites.size() || doubleLoads != sites.size() || grid::capture(sites) != data)
            throw std::runtime_error("Counter or inventory changed during reload");
        for (const auto& [site, anchor] : sites) {
            const auto occupied = grid::view(site, 6, anchor);
            if (!occupied || !grid::change(*occupied, 0, {}))
                throw std::runtime_error("Removal failed");
            const auto empty = grid::view(site, 6, anchor);
            if (!empty || !grid::change(*empty, 0, "meterkit:gauge"))
                throw std::runtime_error("Reinstallation failed");
        }
        if (i == 0 || (i + 1) % 10 == 0 || i + 1 == cycles) {
            const auto seconds = std::chrono::duration<double>(Clock::now() - start).count();
            std::cout << "sites=" << sites.size() << " cycles=" << i + 1 << " seconds=" << seconds
                      << " private_bytes=" << private_bytes() << " save_bytes=" << data.size() << std::endl;
        }
    }
    grid::clear();
    return 0;
}
const void* service(const char* id, unsigned version) {
    const std::string_view name(id);
    if (name == MBF_SERVICE_NAME && version == MBF_API_VERSION)
        return &mbf::equipment_service();
    if (name == MBF_SELECTOR_SERVICE && version == MBF_SELECTOR_VERSION)
        return &mbf::selector_service();
    if (name == MBF_PROVIDERS_SERVICE_NAME && version == MBF_PROVIDERS_VERSION)
        return &mbf::providers::service();
    return nullptr;
}
} // namespace
int main(int argc, char** argv) {
    using namespace mbf;
    using Clock = std::chrono::steady_clock;
    const auto ms = [](auto a, auto b) { return std::chrono::duration<double, std::milli>(b - a).count(); };
    if (argc != 2 && argc != 3)
        return 2;
    const int count = std::stoi(argv[1]);

    const auto cycles = argc == 3 ? std::stoi(argv[2]) : 0;
    if (count < 1 || count > 10000 || cycles < 0 || cycles > 10000)
        return 2;
    static TsmHost host{};
    host.apiVersion = TSM_API_VERSION;
    host.structSize = sizeof(host);
    host.log = cycles ? check_load : receive;
    host.consume = service;
    TsmPluginInfo info{};
    const auto initialBytes = private_bytes();
    const auto start = Clock::now();
    if (TsmPluginInit(&host, &info) || TsmPluginStart())
        return 1;
    const auto registered = Clock::now();
    PackageLoader loader;
    const std::array roots{std::filesystem::absolute("provider-fixtures")};
    if (loader.prepare(roots, {}).accepted != 2 || loader.commit()->accepted.size() != 2)
        return 1;
    grid::enable_installation(false);
    const auto packages = Clock::now();
    grid::Anchors sites;
    for (int i = 0; i < count; ++i) {
        const grid::Site site{"900/plant", static_cast<float>(i), 12};
        const auto anchor = "plant:" + std::to_string(i + 1);
        sites.emplace(site, anchor);
        const auto view = grid::view(site, 6, anchor);
        if (!view || !grid::change(*view, 0, "meterkit:gauge"))
            return 1;
    }
    if (cycles)
        return cycle_inventories(sites, cycles);
    const auto setup = Clock::now();
    grid::update_providers(1);
    const auto bound = Clock::now();
    for (unsigned i = 0; i < 50; ++i)
        grid::update_providers(1);
    const auto paused = Clock::now();
    for (unsigned i = 1; i <= 50; ++i)
        grid::update_providers(1 + i * 0.01);
    const auto updated = Clock::now();
    const auto data = grid::capture(sites);
    const auto saved = Clock::now();
    const auto saveBytes = private_bytes();

    // Exercise the same lookup as the native adapter, without a game process.
    // The meter has no worker modifier. Keep the fixture and save unchanged.
    const auto lookup = [&] {
        for (const auto& [site, anchor] : sites) {
            const auto snapshot = grid::site_effects(site, 6, anchor);
            if (!snapshot || !snapshot->active.contains("meterkit:gauge"))
                throw std::runtime_error("No active meter");
        }
    };
    const auto cold = Clock::now();
    lookup();
    const auto warm = Clock::now();
    for (unsigned i = 0; i < 50; ++i)
        lookup();
    const auto lookedUp = Clock::now();
    const auto cachedBytes = private_bytes();
    const auto& [first, anchor] = *sites.begin();
    const auto baseline = grid::site_effects(first, 6, anchor);
    if (!baseline)
        return 1;
    auto adjusted = *baseline;
    adjusted.modifiers.push_back(
        {"meterkit", "meterkit:jobs", "meterkit:gauge", "mbf:worker_slots", "mbf:additive", .25});
    // Time only the calculation here. Both cases use the same snapshot data
    // and call count. Check totals so a pass-through fallback fails the run.
    const auto effect_ns = [&](const SiteEffects& snapshot, int expected) {
        const auto calls = 50 * count;
        const auto begin = Clock::now();
        int total = 0;
        for (int i = 0; i < calls; ++i)
            total += native::people::limit(snapshot, native::people::Kind::worker, 100, 100, 0);
        const auto end = Clock::now();
        if (total != expected * calls)
            throw std::runtime_error("Unexpected worker limit");
        return ms(begin, end) * 1e6 / calls;
    };
    const auto originalNs = effect_ns(*baseline, 100);
    const auto adjustedNs = effect_ns(*std::move(adjusted).freeze(), 125);
    grid::clear();
    std::cout << "sites=" << count << " setup_ms=" << ms(start, setup) << " initial_ms=" << ms(setup, bound)
              << " paused_ms=" << ms(bound, paused) / 50 << " tick_ms=" << ms(paused, updated) / 50
              << " capture_ms=" << ms(updated, saved) << " bytes=" << data.size()
              << " register_ms=" << ms(start, registered) << " packages_ms=" << ms(registered, packages)
              << " populate_ms=" << ms(packages, setup) << " private_delta_bytes=" << saveBytes - initialBytes
              << " cache_delta_bytes=" << cachedBytes - saveBytes
              << " save_bytes_per_site=" << static_cast<double>(data.size()) / count
              << " cold_lookup_ns=" << ms(cold, warm) * 1e6 / count
              << " warm_lookup_ns=" << ms(warm, lookedUp) * 1e6 / (50 * count)
              << " worker_base_ns=" << originalNs << " worker_modified_ns=" << adjustedNs << "\n";
}
