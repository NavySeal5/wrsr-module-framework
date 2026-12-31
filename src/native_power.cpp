#include "native_effects.hpp"
#include "native_production.hpp"
#include "native_status.hpp"
#include <array>
#include <atomic>
namespace mbf::native {
namespace {
constexpr unsigned calls[]{0x1D5E9C, 0x6C0AA8, 0x6C0D64, 0x6C0E4F, 0x6C1143, 0x6C12C5, 0x6C13BF, 0x6C18FC,
                           0x6C197B, 0x6C1F1E, 0x6C208C, 0x6C2165, 0x6C2290, 0x6C2D46, 0x6C3E62, 0x6C587E,
                           0x6C594E, 0x6C5A19, 0x6C612A, 0x6C6322, 0x6C63D0, 0x6C74B1, 0x6C76C0, 0x6C7CC1,
                           0x6C7DA6, 0x6C7E79, 0x6C852A, 0x6C8C97, 0x6C95DF, 0x6CA32B, 0x6CAB26};
static_assert(std::size(calls) == 31);
std::atomic<bool> livingReady{};
} // namespace
extern "C" {
extern const void* const mbf_power_entries[31];
std::uintptr_t mbf_power_next[31]{};
void* mbf_living_next[2]{};
void mbf_living_worker();
void mbf_living_customer();
float mbf_power_request(const void* building, unsigned index, float request) noexcept {
    if (!(request > 0) || index > 31 || (index == 31 && !livingReady.load()))
        return request;
    const auto property = index == 31  ? queries::living
                          : index == 0 ? queries::lighting
                          : index < 15 ? queries::powerUnload
                                       : queries::powerLoad;
    const auto effects = site_effects(building, property);
    if (!effects)
        return request;
    const auto component =
        index == 31 ? "living" : (index == 0 ? "lighting" : (index < 15 ? "unloading" : "loading"));
    return effects->electricity(component, request);
}
}
void start_electricity(const TsmHost& host, const Names& components) noexcept {
    const auto install = [&](Route route, const char* name, size_t offset, size_t count) {
        if (!components.contains(name))
            return;
        const bool ok = production::electricity_calls(host, std::span(calls).subspan(offset, count),
                                                      mbf_power_entries + offset, mbf_power_next + offset);
        report(route, ok);
        host.log("ModularFramework electricity %s %s", name, ok ? "ready" : "disabled");
    };
    install(Route::lighting, "lighting", 0, 1);
    install(Route::power_unload, "unloading", 1, 14);
    install(Route::power_load, "loading", 15, 16);
    if (components.contains("living")) {
        constexpr unsigned char worker[]{0xf3, 0x0f, 0x10, 0x83, 0x9c, 9,    0,    0,   0xf3,
                                         0x41, 0x0f, 0x59, 0xc3, 0xf3, 0x0f, 0x59, 0xf8};
        constexpr unsigned char customer[]{0x66, 0x0f, 0x6e, 0x83, 0x24, 0xa,  0, 0, 0x0f, 0x5b,
                                           0xc0, 0xf3, 0x0f, 0x59, 0x83, 0xa0, 9, 0, 0};
        const auto bind = [&](unsigned site, const auto& pattern, void (*hook)(), size_t n) {
            return host.installInlineHook && site + sizeof(pattern) <= host.exeSize &&
                   std::memcmp(host.exeBase + site, pattern, sizeof(pattern)) == 0 &&
                   host.installInlineHook(host.exeBase + site, reinterpret_cast<void*>(hook),
                                          mbf_living_next + n, pattern, sizeof(pattern),
                                          "MBF living electricity");
        };
        livingReady =
            bind(0x1d5cfc, worker, mbf_living_worker, 0) && bind(0x1d5d35, customer, mbf_living_customer, 1);
        report(Route::living, livingReady.load());
        host.log("ModularFramework electricity living %s", livingReady.load() ? "ready" : "disabled");
    }
    if (components.contains("heating"))
        host.log("ModularFramework electricity heating disabled: no verified demand path");
}
} // namespace mbf::native
