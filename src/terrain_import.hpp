#pragma once
#include <array>
#include <cstdint>

namespace mbf::native::terrain {
// Advanced Map Generator forest height wrapper on build 26953348.
// The indirect call at 41AEA reads the saved engine function at 1A6D20.
inline constexpr unsigned slot = 0x8b1060;
inline constexpr unsigned entry = 0x41940;
inline constexpr unsigned forward = 0x41ae4;
inline constexpr unsigned original = 0x1a6d20;
inline constexpr std::array<unsigned char, 16> prologue{0x40, 0x53, 0x55, 0x56, 0x57, 0x41, 0x56, 0x48,
                                                        0x83, 0xec, 0x40, 0x48, 0x8b, 0x05, 0x2e, 0x1d};
inline constexpr std::array<unsigned char, 12> delegate{0x48, 0x8b, 0xd3, 0x48, 0x8b, 0xce,
                                                        0xff, 0x15, 0x30, 0x52, 0x16, 0x00};
template <class Reader>
bool verified(unsigned offset, uintptr_t target, uintptr_t module, uintptr_t engine, Reader read) {
    if (!engine || !target)
        return false;
    if (target == engine)
        return true;
    return offset == slot && module && target == module + entry && read(entry, prologue) &&
           read(forward, delegate) && read(original, engine);
}
} // namespace mbf::native::terrain
