#include "native_people_hooks.hpp"
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <span>
#include <tesmio_api.h>

namespace mbf::native::staff_controls {
extern "C" {
void mbf_staff_less();
void mbf_staff_more();
void mbf_staff_special_less();
void mbf_staff_special_more();
void* mbf_staff_resume[4]{};
void* mbf_staff_done[4]{};
}
namespace {
using Byte = unsigned char;
std::atomic_bool installed{};
constexpr auto passthrough = UINT64_MAX;
int read(const Byte* base, size_t offset) noexcept {
    int value{};
    std::memcpy(&value, base + offset, sizeof(value));
    return value;
}
// Store only design counts. The first design count at or above the requested
// effective setting is the inverse of floor(raw * maximum / design).
int encode(int desired, int design, int maximum) noexcept {
    if (desired == 0)
        return 0;
    if (desired >= maximum)
        return design;
    if (maximum <= design)
        return desired;
    return static_cast<int>((static_cast<int64_t>(desired) * design + maximum - 1) / maximum);
}
constexpr unsigned char sig0[]{
    0x41, 0x29, 0xBC, 0x24, 0xEC, 0x0D, 0x00, 0x00, 0x79, 0x0C, 0x41, 0xC7, 0x84, 0x24, 0xEC, 0x0D, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x49, 0x8B, 0x84, 0x24, 0x18, 0x03, 0x00, 0x00, 0x66, 0x41, 0x0F, 0x6E,
    0x94, 0x24, 0xEC, 0x0D, 0x00, 0x00, 0x0F, 0x5B, 0xD2, 0x66, 0x0F, 0x6E, 0x80, 0x1C, 0x0A, 0x00, 0x00,
    0x0F, 0x5B, 0xC0, 0xF3, 0x0F, 0x5E, 0xD0, 0x66, 0x0F, 0x6E, 0x88, 0x20, 0x0A, 0x00, 0x00, 0x0F, 0x5B,
    0xC9, 0xF3, 0x0F, 0x59, 0xCA, 0xF3, 0x0F, 0x2C, 0xC1, 0x41, 0x89, 0x84, 0x24, 0xF0, 0x0D, 0x00, 0x00};
constexpr unsigned char sig1[]{0x41, 0x01, 0xB4, 0x24, 0xEC, 0x0D, 0x00, 0x00, 0x41, 0x39, 0xBC, 0x24, 0xEC,
                               0x0D, 0x00, 0x00, 0x7E, 0x08, 0x41, 0x89, 0xBC, 0x24, 0xEC, 0x0D, 0x00, 0x00,
                               0x49, 0x8B, 0x84, 0x24, 0x18, 0x03, 0x00, 0x00, 0x66, 0x41, 0x0F, 0x6E, 0x94,
                               0x24, 0xEC, 0x0D, 0x00, 0x00, 0x0F, 0x5B, 0xD2, 0x66, 0x0F, 0x6E, 0x80, 0x1C,
                               0x0A, 0x00, 0x00, 0x0F, 0x5B, 0xC0, 0xF3, 0x0F, 0x5E, 0xD0, 0x66, 0x0F, 0x6E,
                               0x88, 0x20, 0x0A, 0x00, 0x00, 0x0F, 0x5B, 0xC9, 0xF3, 0x0F, 0x59, 0xCA, 0xF3,
                               0x0F, 0x2C, 0xC1, 0x41, 0x89, 0x84, 0x24, 0xF0, 0x0D, 0x00, 0x00};
constexpr unsigned char sig2[]{0x41, 0x29, 0xBC, 0x24, 0xF0, 0x0D, 0x00, 0x00, 0x79, 0x1C, 0x41,
                               0xC7, 0x84, 0x24, 0xF0, 0x0D, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
constexpr unsigned char sig3[]{0x41, 0x01, 0xBC, 0x24, 0xF0, 0x0D, 0x00, 0x00, 0x48, 0x8B, 0x44,
                               0x24, 0x68, 0x8B, 0x80, 0x20, 0x0A, 0x00, 0x00, 0x8B, 0x5C, 0x24,
                               0x54, 0x41, 0x39, 0x84, 0x24, 0xF0, 0x0D, 0x00, 0x00, 0x7E, 0x1E,
                               0x41, 0x89, 0x84, 0x24, 0xF0, 0x0D, 0x00, 0x00};
struct Site {
    unsigned offset;
    std::span<const Byte> bytes;
    size_t patch;
    void (*entry)();
    const char* title;
};
constexpr Site sites[]{{0x73171b, sig0, 22, mbf_staff_less, "MBF reduce staff"},
                       {0x731d9b, sig1, 16, mbf_staff_more, "MBF increase staff"},
                       {0x732317, sig2, 22, mbf_staff_special_less, "MBF reduce educated staff"},
                       {0x7325c7, sig3, 19, mbf_staff_special_more, "MBF increase educated staff"}};
} // namespace

// Only a click can write a selection. The assembly bridges handle the native
// paths when these settings do not belong to an adjusted roster.
extern "C" uint64_t mbf_staff_change(const Byte* site, unsigned action, int step, int cap) noexcept {
    if (!installed || !site || action > 3 || step <= 0)
        return passthrough;
    const Byte* def{};
    std::memcpy(&def, site + 0x318, sizeof(def));
    if (!def)
        return passthrough;
    const int workers = read(def, 0xa1c), educated = read(def, 0xa20), type = read(def, 0x368);
    const int oldWorkers = read(site, 0xdec), oldEducated = read(site, 0xdf0);
    const bool special = action >= 2;
    if (type == 0x1a || type == 0x1c || (action == 1 && cap != workers) || workers < 0 || educated < 0 ||
        oldWorkers < 0 || oldWorkers > workers || oldEducated < 0 || oldEducated > educated ||
        (special ? workers != 0 || educated == 0 : workers == 0))
        return passthrough;
    const auto [jobs, experts] = people::staff_limits(site, workers, educated);
    if ((jobs == workers && experts == educated) || (workers && jobs <= 0) || (educated && experts <= 0))
        return passthrough;
    const auto original = special ? oldEducated : oldWorkers;
    const auto design = special ? educated : workers;
    const auto maximum = special ? experts : jobs;
    const int current = people::project_staff(original, design, maximum);
    const int change = (action & 1) ? step : -step;
    const auto requested =
        static_cast<int>(std::clamp<int64_t>(static_cast<int64_t>(current) + change, 0, maximum));
    int raw = encode(requested, design, maximum);
    if (raw == original && change < 0 && current > 0)
        --raw;
    if (special)
        return static_cast<uint64_t>(raw) << 32;
    const int next = people::project_staff(raw, design, maximum);
    // The game truncates a single precision ratio. Saturate at a full
    // selection before conversion to avoid rounding past the signed range.
    const auto fraction = static_cast<float>(next) / static_cast<float>(jobs);
    const float linked = fraction * static_cast<float>(experts);
    const int target = linked >= static_cast<float>(experts) ? experts : static_cast<int>(linked);
    return static_cast<uint32_t>(raw) | (static_cast<uint64_t>(encode(target, educated, experts)) << 32);
}
bool install(const TsmHost& host) noexcept {
    if (!host.exeBase || host.exeSize != 0xae9000 || !host.installInlineHook || mbf_staff_resume[0])
        return false;
    for (const auto& site : sites)
        if (std::memcmp(host.exeBase + site.offset, site.bytes.data(), site.bytes.size()) != 0)
            return false;
    static void* trampolines[std::size(sites)]{};
    for (size_t i = 0; i < std::size(sites); ++i) {
        const auto& site = sites[i];
        auto* entry = host.exeBase + site.offset;
        mbf_staff_resume[i] = entry + site.patch;
        mbf_staff_done[i] = entry + site.bytes.size();
        if (!host.installInlineHook(entry, reinterpret_cast<void*>(site.entry), &trampolines[i],
                                    site.bytes.data(), site.patch, site.title))
            return false;
    }
    installed = true;
    return true;
}
} // namespace mbf::native::staff_controls
