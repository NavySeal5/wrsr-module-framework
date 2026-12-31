#include "native_utilities_hooks.hpp"
#include "native_effects.hpp"
#include "native_identity.hpp"
#include "native_status.hpp"
#include "native_utilities.hpp"
#include <bit>
#include <cstdint>
#include <cstring>
#include <span>
#include <tesmio_api.h>
namespace mbf::native {
namespace {
// Plants, pumps and exchangers hold heat for other buildings. Leave their
// network tanks alone even if a package also selects these assets.
bool consumer(unsigned type) noexcept {
    return type != 0x14 && (type < 0x46 || type > 0x48);
}
double heat_ratio(const void* building) noexcept {
    if (!building || status(Route::heat) != Availability::ready)
        return 1;
    try {
        Identity id;
        if (const auto site = site_effects(building, queries::heat, &id); site && consumer(id.type))
            return site->resolve_base(property_keys::heating_consumption, 1);
    } catch (...) {
    }
    return 1;
}
} // namespace
extern "C" {
void mbf_water_request();
void mbf_sewage_request();
void mbf_heating_request();
void* mbf_water_resume{};
void* mbf_sewage_resume{};
void* mbf_heating_resume{};
void mbf_heat_total();
void mbf_heat_share();
void* mbf_total_resume{};
void* mbf_share_resume{};
// Return the target in the low 32 bits of RAX and free space in the high 32 bits.
std::uint64_t mbf_heat_target(const void* building, float target, float capacity, float stock) noexcept {
    return std::bit_cast<std::uint64_t>(utility::heat_request(target, capacity, stock, heat_ratio(building)));
}
float mbf_indoor_heat(const void* building, float demand) noexcept {
    return demand > 0 ? utility::scale(demand, heat_ratio(building)) : demand;
}

float mbf_utility_amount(const void* building, utility::Request request, float amount) noexcept {
    try {
        if (request != utility::Request::water && request != utility::Request::sewage)
            return amount;
        const auto bit = request == utility::Request::water ? queries::water : queries::sewage;
        if (amount > 0)
            if (const auto site = site_effects(building, bit))
                return utility::scale(amount, site->resolve_base(request == utility::Request::water
                                                                     ? property_keys::water_consumption
                                                                     : property_keys::sewage_production,
                                                                 1));
    } catch (...) {
        // The game can continue with its original amount.
    }
    return amount;
}
}
namespace {
bool matches(const TsmHost& host, unsigned rva, std::span<const unsigned char> bytes) noexcept {
    if (rva > host.exeSize || bytes.size() > host.exeSize - rva)
        return false;
    const auto* at = host.exeBase + rva;
    return (!host.readablePtr || host.readablePtr(at, bytes.size())) &&
           std::memcmp(at, bytes.data(), bytes.size()) == 0;
}
template <size_t N>
bool bind_request(const TsmHost& host, unsigned rva, const unsigned char (&bytes)[N], void (*entry)(),
                  void** previous, const char* label) noexcept {
    static_assert(N >= 14);
    if (*previous || !matches(host, rva, bytes) ||
        !host.installInlineHook(host.exeBase + rva, reinterpret_cast<void*>(entry), previous, bytes, N,
                                label)) {
        host.log("ModularFramework %s unavailable at %X", label, rva);
        return false;
    }
    return true;
}
} // namespace
void start_utilities(const TsmHost& host) noexcept {
    static bool started{};
    if (started)
        return;
    started = true;
    if (!host.exeBase || host.exeSize != 0xae9000 || !host.installInlineHook || !host.log) {
        report(Route::water, false);
        report(Route::sewage, false);
        report(Route::heat, false);
        if (host.log)
            host.log("ModularFramework utility hooks unavailable for this host");
        return;
    }
    // These points are inside functions. A chain to a different replacement is unsafe.
    constexpr unsigned char water[]{0x49, 0x63, 0x82, 0x48, 0x0A, 0x00, 0x00, 0x44,
                                    0x0F, 0x29, 0x7C, 0x24, 0x60, 0x85, 0xC0};
    constexpr unsigned char sewage[]{0x4C, 0x8B, 0x93, 0x70, 0x09, 0x00, 0x00,
                                     0x49, 0x69, 0xC8, 0xE0, 0x00, 0x00, 0x00};
    report(Route::water,
           bind_request(host, 0x1C97CA, water, mbf_water_request, &mbf_water_resume, "Water demand"));
    report(Route::sewage,
           bind_request(host, 0x1C9E45, sewage, mbf_sewage_request, &mbf_sewage_resume, "Sewage production"));
    // Check the whole group before installation. If the loader rejects one site,
    // the other bridges keep the original inputs until the group is ready.
    constexpr unsigned char total[]{0x48, 0x8B, 0x88, 0x50, 0x10, 0,    0,    0x48, 0x8B, 0x02,
                                    0xF3, 0x0F, 0x59, 0x09, 0xF3, 0x0F, 0x5C, 0x48, 0x08};
    constexpr unsigned char share[]{0xF3, 0x0F, 0x59, 0x08, 0x48, 0x8B, 0x02, 0xF3, 0x44, 0x0F, 0x59,
                                    0xC6, 0xF3, 0x0F, 0x5C, 0x48, 0x08, 0xF3, 0x41, 0x0F, 0x5E, 0xCB,
                                    0xF3, 0x0F, 0x5F, 0xC1, 0xF3, 0x44, 0x0F, 0x59, 0xC0};
    constexpr unsigned char indoor[]{0xF3, 0x0F, 0x5D, 0xD9, 0xF3, 0x0F, 0x59, 0xD4,
                                     0xF3, 0x0F, 0x59, 0xDA, 0xF3, 0x0F, 0x10, 0x10};
    struct Site {
        unsigned rva;
        std::span<const unsigned char> bytes;
        void (*entry)();
        void** resume;
        const char* label;
    };
    const Site sites[]{{0x4AE1BA, total, mbf_heat_total, &mbf_total_resume, "heat network total"},
                       {0x4AE301, share, mbf_heat_share, &mbf_share_resume, "heat receiver share"},
                       {0x4AE741, indoor, mbf_heating_request, &mbf_heating_resume, "indoor heat demand"}};
    static void* original[std::size(sites)]{};
    for (const auto& site : sites) {
        if (*site.resume || !matches(host, site.rva, site.bytes)) {
            host.log("ModularFramework %s unavailable at %X", site.label, site.rva);
            report(Route::heat, false);
            return;
        }
    }
    for (std::size_t i = 0; i < std::size(sites); ++i) {
        const auto& site = sites[i];
        auto* at = host.exeBase + site.rva;
        *site.resume = at + site.bytes.size();
        if (!host.installInlineHook(at, reinterpret_cast<void*>(site.entry), &original[i], site.bytes.data(),
                                    site.bytes.size(), site.label)) {
            host.log("ModularFramework %s hook failed at %X", site.label, site.rva);
            report(Route::heat, false);
            return;
        }
    }
    report(Route::heat, true);
}
} // namespace mbf::native
