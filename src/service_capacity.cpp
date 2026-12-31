#include "native_identity.hpp"
#include "native_people_hooks.hpp"
#include "native_status.hpp"
#include <atomic>
#include <cstdint>
#include <cstring>
#include <limits>
#include <span>
#include <tesmio_api.h>

namespace mbf::native::service_capacity {
namespace {
using Byte = unsigned char;
std::atomic_bool installed{};
using Kind = people::Kind;
std::uint64_t pack(int high, int low) noexcept {
    return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(high)) << 32) |
           static_cast<std::uint32_t>(low);
}
// Both inputs must come from the same revision of the inventory. Never
// cache this snapshot beyond the current service calculation.
std::uint64_t service_pair(const void* site, int ratio, int workers, bool design,
                           unsigned type = 0) noexcept {
    if (!site || ratio <= 0 || workers <= 0 || status(Route::services) != Availability::ready)
        return pack(workers, ratio);
    Identity id;
    const auto requested = queries::services | queries::workers | (design ? queries::educated : 0u);
    const auto effects = site_effects(site, requested, &id);
    if (!effects)
        return pack(workers, ratio);
    const int maximum = people::staff_design(id, Kind::worker);
    const int jobs = maximum > 0 && (!design || maximum == workers)
                         ? people::limit(*effects, Kind::worker, workers, maximum, 0)
                         : workers;
    // Validate the product here so overflow restores both original inputs.
    const int places = people::limit(*effects, Kind::service, ratio, 0, 1);
    if (places <= 0 || jobs <= 0 || jobs > std::numeric_limits<int>::max() / places)
        return pack(workers, ratio);
    // Only the utilization display needs a projected total. The simulation keeps
    // both original divisors and counts actual contributions up to the new limits.
    if (design && maximum == workers && (type == 4 || type == 0x1b || type == 0x19)) {
        const int base = people::staff_design(id, Kind::educated);
        if (base > 0) {
            const int specialists = people::limit(*effects, Kind::educated, base, base, 0);
            if (jobs == workers && specialists == base && places == ratio)
                return pack(workers, ratio);
            const double total = people::mixed_places(jobs, specialists, workers, base, places);
            if (total >= 1 && total <= std::numeric_limits<int>::max())
                return pack(static_cast<int>(total), 1);
            return pack(workers, ratio);
        }
    }
    return pack(jobs, places);
}
} // namespace
extern "C" {
void* mbf_service_resume[4]{};
void mbf_service_utilization();
void mbf_prison_score();
void mbf_prison_supply();
void mbf_prison_caption();

std::uint64_t mbf_service_design(const void* site, int ratio, int workers, unsigned type) noexcept {
    return installed ? service_pair(site, ratio, workers, true, type) : pack(workers, ratio);
}
std::uint64_t mbf_service_pair(const void* site, int ratio, int selected) noexcept {
    return service_pair(site, ratio, selected, false);
}
}
namespace {
constexpr Byte utilization[]{0x8B, 0x82, 0x1C, 0x0A, 0,    0,    0x0F, 0xAF,
                             0xC1, 0x66, 0x0F, 0x6E, 0xC0, 0x0F, 0x5B, 0xC0};
constexpr Byte score[]{0x41, 0x8B, 0x80, 0x1C, 0x0A, 0, 0, 0xF3, 0x0F, 0x5C, 0xC8, 0x41, 0x0F, 0xAF, 0xC2};
constexpr Byte supply[]{0x4D, 0x63, 0x90, 0x24, 0x0A, 0, 0, 0x48, 0xC1, 0xF9, 3, 0x49, 0x0F, 0xAF, 0xCA};
constexpr Byte caption[]{0x49, 0x8B, 0x7E, 8, 0x49, 0x2B, 0x3E, 0x48, 0xC1, 0xFF, 3, 0x8B,
                         0xB0, 0x24, 0x0A, 0, 0,    0x0F, 0xAF, 0xB0, 0x1C, 0x0A, 0, 0};
struct Read {
    unsigned rva;
    std::span<const Byte> bytes;
    void (*hook)();
    const char* name;
};
// Install the consumer before its producer. On a partial installation it
// receives the original sign-extended ratio and uses the original design.
constexpr Read sites[]{{0x37552E, utilization, mbf_service_utilization, "service utilization"},
                       {0x8712B1, score, mbf_prison_score, "prison score"},
                       {0x871271, supply, mbf_prison_supply, "prison worker capacity"},
                       {0x770E9F, caption, mbf_prison_caption, "prison capacity label"}};
} // namespace
bool install(const TsmHost& host) noexcept {
    if (!host.log || !host.exeBase || host.exeSize != 0xae9000 || !host.installInlineHook ||
        mbf_service_resume[0])
        return false;
    for (const auto& site : sites)
        if (std::memcmp(host.exeBase + site.rva, site.bytes.data(), site.bytes.size()) != 0) {
            host.log("ModularFramework unexpected instructions at %s", site.name);
            return false;
        }
    static void* trampolines[std::size(sites)]{};
    for (size_t i = 0; i < std::size(sites); ++i) {
        const auto& site = sites[i];
        mbf_service_resume[i] = host.exeBase + site.rva + site.bytes.size();
        if (!host.installInlineHook(host.exeBase + site.rva, reinterpret_cast<void*>(site.hook),
                                    &trampolines[i], site.bytes.data(), site.bytes.size(), site.name)) {
            host.log("ModularFramework cannot install %s", site.name);
            return false;
        }
    }
    installed = true;
    return true;
}
} // namespace mbf::native::service_capacity
