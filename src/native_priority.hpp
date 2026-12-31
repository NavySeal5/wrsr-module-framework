#pragma once
#include <cstddef>

// The vanilla bytes of the native priority. scripts/binding-check.ps1 compares them with the game file.
namespace mbf::native::priority {
// Only order creation compares category wear with the office threshold.
// The native search still compares its score with that threshold for an existing order.
struct OrderSearch {
    unsigned kind;
    float score;
};
constexpr OrderSearch order_search(bool category) {
    return {category ? 7u : 6u, 1.F};
}
// RVA of the machine wear function: float(world, building).
inline constexpr size_t machineWearRva = 0x1c31b0;
// RVA of the function that moves deferred wear to wear: void(world, building, seconds).
inline constexpr size_t wearFlushRva = 0x1c0470;
template <class Match> bool bindings(Match matches) {
    using Byte = unsigned char;
    constexpr Byte machineWear[]{0x0f, 0x57, 0xdb, 0x48, 0x85, 0xd2, 0x74, 0x5f, 0x48, 0x8b,
                                 0x82, 0x18, 0x03, 0x00, 0x00, 0x48, 0x85, 0xc0, 0x74, 0x53};
    constexpr Byte wearFlush[]{0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x20,
                               0x83, 0xb9, 0xe4, 0x05, 0x00, 0x00, 0x00, 0x48, 0x8b, 0xda};
    constexpr Byte machineOption[]{0x41, 0x80, 0xbd, 0xbc, 0x11, 0x00, 0x00, 0x00};
    constexpr Byte machineThreshold[]{0x41, 0x0f, 0x2f, 0xad, 0x54, 0x0e, 0x00, 0x00};
    constexpr Byte wearOption[]{0x41, 0x80, 0xbd, 0xbd, 0x11, 0x00, 0x00, 0x00};
    constexpr Byte wearThreshold[]{0xf3, 0x41, 0x0f, 0x10, 0x85, 0x50, 0x0e, 0x00, 0x00};
    constexpr Byte scanTimer[]{0xf3, 0x0f, 0x58, 0x86, 0xc0, 0x0f, 0x00, 0x00};
    constexpr Byte officeChoice[]{0x48, 0x83, 0xec, 0x28, 0x4c, 0x8b, 0xd2, 0x45, 0x32, 0xdb};
    return matches(0x1c31b0, machineWear) && matches(0x1c0470, wearFlush) &&
           matches(0x15ec34, machineOption) && matches(0x15ec3e, machineThreshold) &&
           matches(0x15ec4d, wearOption) && matches(0x15ec5b, wearThreshold) &&
           matches(0x15f73f, scanTimer) && matches(0x1622f0, officeChoice);
}
} // namespace mbf::native::priority
