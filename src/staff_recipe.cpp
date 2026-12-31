#include "native_identity.hpp"
#include "native_people_hooks.hpp"
#include <algorithm>
#include <atomic>
#include <span>
#include <tesmio_api.h>

namespace mbf::native::staff_recipe {
namespace {
using Byte = unsigned char;
using Kind = people::Kind;
std::atomic_bool installed{};
struct Roster {
    int workers, educated;
};
bool production_site(bool ceilingOnly, const void* building, const Identity& id, Roster& maximum,
                     Roster& selected) noexcept {
    __try {
        const auto* site = static_cast<const Byte*>(building);
        const auto* definition = id.definition;
        const auto type = id.type;
        // Power, heat and water treatment deliberately saturate at half staff.
        // Adjust their contribution checks, retaining the native curve.
        if (type == 7) {
            int subtype{};
            std::memcpy(&subtype, definition + 0x370, 4);
            if (subtype == 4)
                return false; // Wood has its own output calculation.
        } else if (type == 0x5C) {
            int subtype{};
            std::memcpy(&subtype, definition + 0x370, 4);
            if (ceilingOnly || (subtype != 8 && subtype != 9))
                return false;
        } else if (type != 6 && type != 0x62 &&
                   (ceilingOnly || (type != 0x11 && type != 0x46 && type != 0x61))) {
            return false;
        }
        maximum.workers = people::staff_design(id, Kind::worker);
        std::memcpy(&maximum.educated, definition + 0xA20, sizeof maximum.educated);
        std::memcpy(&selected, site + 0xDEC, sizeof selected);
        return maximum.workers > 0 && maximum.educated >= 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
} // namespace
extern "C" {
void* mbf_recipe_resume[11]{};
void* mbf_recipe_skip[9]{};
void* mbf_recipe_contribution{};
void mbf_recipe_regular();
void mbf_recipe_educated();
void mbf_recipe_regular_alt();
void mbf_recipe_educated_alt();
void mbf_treatment_regular();
void mbf_treatment_educated();
void mbf_well_regular();
void mbf_treatment_ratio();
void mbf_plant_ratio();
void mbf_recipe_ceiling();
void mbf_recipe_ceiling_alt();
int mbf_recipe_selected(const void* site, int original, Kind kind) noexcept {
    if (!installed || original <= 0)
        return original;
    Identity id;
    const auto effects = site_effects(site, people::request(kind), &id);
    Roster maximum{}, selected{};
    if (!effects || !production_site(false, site, id, maximum, selected))
        return original;
    return people::limit(*effects, kind, original, kind == Kind::worker ? maximum.workers : maximum.educated,
                         0);
}
// Raise only the upper bound. The original loop still supplies actual work,
// both design denominators, and the lower of the two ratios.
float mbf_recipe_cap(const void* site, float cap) noexcept {
    if (cap != 1.F || !installed)
        return cap;
    Identity id;
    const auto effects = site_effects(site, queries::workers | queries::educated, &id);
    Roster maximum{}, selected{};
    if (!effects || !production_site(true, site, id, maximum, selected))
        return cap;
    const auto ratio = [&](Kind kind, int count, int base) {
        const int effective = people::limit(*effects, kind, count, base, 0);
        if (count <= 0 || count > base || effective <= base)
            return 1.F;
        return static_cast<float>(effective) / static_cast<float>(base);
    };
    float bound = ratio(Kind::worker, selected.workers, maximum.workers);
    if (maximum.educated > 0)
        bound = std::min(bound, ratio(Kind::educated, selected.educated, maximum.educated));
    return bound;
}
}
namespace {
constexpr Byte regular[]{0x44, 0x3B, 0xBB, 0xEC, 0x0D, 0,    0,    0x7D, 0x51,
                         0x48, 0x8B, 0xD7, 0xE8, 0x15, 0x71, 0x6D, 0};
constexpr Byte educated[]{0x44, 0x3B, 0xA3, 0xF0, 0x0D, 0, 0, 0x0F, 0x8D, 0xD6, 0, 0, 0, 0x48, 0x8B, 0xD7};
constexpr Byte altRegular[]{0x41, 0x3B, 0xB5, 0xEC, 0x0D, 0,    0,    0x7D, 0x4C,
                            0x48, 0x8B, 0xD3, 0xE8, 0x54, 0xB5, 0x67, 0};
constexpr Byte altEducated[]{0x45, 0x3B, 0xB5, 0xF0, 0x0D, 0,    0,    0x7D, 0x4D,
                             0x48, 0x8B, 0xD3, 0xE8, 0xD5, 0xB3, 0x67, 0};
constexpr Byte ceiling[]{0x41, 0x0F, 0x2F, 0xF6, 0x76, 0x06, 0x41, 0x0F, 0x28,
                         0xC6, 0xEB, 0x1B, 0x0F, 0x28, 0xC6, 0xEB, 0x16};
constexpr Byte altCeiling[]{0x45, 0x0F, 0x2F, 0xFE, 0x76, 0x04, 0x45, 0x0F, 0x28,
                            0xFE, 0xF3, 0x0F, 0x10, 0x98, 0xC0, 0x09, 0,    0};
constexpr Byte treatWorker[]{0x41, 0x3B, 0xB5, 0xEC, 0x0D, 0,    0,   0x7D,
                             0x33, 0x49, 0x8B, 0xD5, 0x49, 0x8B, 0xCC};
constexpr Byte treatEducated[]{0x45, 0x3B, 0xB5, 0xF0, 0x0D, 0,    0,   0x7D,
                               0x34, 0x49, 0x8B, 0xD5, 0x49, 0x8B, 0xCC};
constexpr Byte well[]{0x3B, 0xBE, 0xEC, 0x0D, 0, 0, 0x73, 0x31, 0x48, 0x8B, 0xD3, 0xE8, 0xE2, 0xB7, 0x69, 0};
constexpr Byte treatRatio[]{0x66, 0x45, 0x0F, 0x6E, 0x9D, 0xEC, 0x0D, 0,   0,
                            0x45, 0x0F, 0x5B, 0xDB, 0x66, 0x0F, 0x6E, 0xC6};
constexpr Byte plantRatio[]{0x66, 0x41, 0x0F, 0x6E, 0x95, 0xEC, 0x0D, 0,
                            0,    0x0F, 0x5B, 0xD2, 0x66, 0x0F, 0x6E, 0xC6};
struct Read {
    unsigned rva, resume, skip;
    std::span<const Byte> bytes;
    void (*hook)();
    const char* name;
};
constexpr Read sites[]{
    {0x18E87A, 0x18E88B, 0x18E8D4, regular, mbf_recipe_regular, "factory worker"},
    {0x18E7F1, 0x18E801, 0x18E8D4, educated, mbf_recipe_educated, "factory educated"},
    {0x1EA43B, 0x1EA44C, 0x1EA490, altRegular, mbf_recipe_regular_alt, "factory worker alternate"},
    {0x1EA5BA, 0x1EA5CB, 0x1EA610, altEducated, mbf_recipe_educated_alt, "factory educated alternate"},
    {0x18ED16, 0x18ED3D, 0, ceiling, mbf_recipe_ceiling, "factory staffing ceiling"},
    {0x1EA796, 0x1EA7A8, 0, altCeiling, mbf_recipe_ceiling_alt, "factory staffing ceiling alternate"},
    {0x1e645a, 0x1e6469, 0x1e6496, treatWorker, mbf_treatment_regular, "treatment worker"},
    {0x1e655a, 0x1e6569, 0x1e6597, treatEducated, mbf_treatment_educated, "treatment educated"},
    {0x1ca1ae, 0x1ca1be, 0x1ca1e7, well, mbf_well_regular, "well worker"},
    {0x1e66ec, 0x1e66fd, 0, treatRatio, mbf_treatment_ratio, "treatment worker ratio"},
    {0x1ea4ff, 0x1ea50f, 0, plantRatio, mbf_plant_ratio, "plant worker ratio"}};
} // namespace
bool install(const TsmHost& host) noexcept {
    if (!host.log || !host.exeBase || host.exeSize != 0xae9000 || !host.installInlineHook ||
        mbf_recipe_resume[0])
        return false;
    for (const auto& site : sites)
        if (std::memcmp(host.exeBase + site.rva, site.bytes.data(), site.bytes.size()) != 0) {
            host.log("ModularFramework unexpected instructions at %s", site.name);
            return false;
        }
    // The displaced relative calls must have their exact original target.
    mbf_recipe_contribution = host.exeBase + 0x8659A0;
    static void* trampolines[std::size(sites)]{};
    for (size_t i = 0; i < std::size(sites); ++i) {
        const auto& site = sites[i];
        mbf_recipe_resume[i] = host.exeBase + site.resume;
        if (site.skip)
            mbf_recipe_skip[i] = host.exeBase + site.skip;
        if (!host.installInlineHook(host.exeBase + site.rva, reinterpret_cast<void*>(site.hook),
                                    &trampolines[i], site.bytes.data(), site.bytes.size(), site.name)) {
            host.log("ModularFramework cannot install %s", site.name);
            return false;
        }
    }
    installed = true;
    return true;
}
} // namespace mbf::native::staff_recipe
