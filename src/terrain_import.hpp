#pragma once
#include <array>
#include <cstdint>
#include <cstring>
#include <limits>

namespace mbf::native::terrain {
inline constexpr unsigned slot = 0x8b1060;

// Advanced Map Generator 0.30.6. Linker changes move the function and its data.
// Verify the two known layouts relative to the live entry. Only the RIP operands vary.
template <class Reader>
bool verified(unsigned offset, uintptr_t target, uintptr_t module, uintptr_t engine, Reader read) {
    if (!engine || !target)
        return false;
    if (target == engine)
        return true;
    if (offset != slot || !module || target < module || target - module > UINT32_MAX)
        return false;

    constexpr std::array<unsigned char, 14> entry{0x40, 0x53, 0x55, 0x56, 0x57, 0x41, 0x56,
                                                  0x48, 0x83, 0xec, 0x40, 0x48, 0x8b, 0x05};
    constexpr std::array<unsigned char, 8> forward{0x48, 0x8b, 0xd3, 0x48, 0x8b, 0xce, 0xff, 0x15};
    std::array<unsigned char, 0x1a7 + 12> code{};
    if (!read(target, code) || std::memcmp(code.data(), entry.data(), entry.size()) != 0)
        return false;

    for (const auto start : {0x1a4u, 0x1a7u}) {
        if (std::memcmp(code.data() + start, forward.data(), forward.size()) != 0)
            continue;
        // FF 15 disp32 reads the original function pointer relative to the next instruction.
        int32_t displacement{};
        std::memcpy(&displacement, code.data() + start + forward.size(), sizeof(displacement));
        const int64_t saved = static_cast<int64_t>(target - module) + start + 12 + displacement;
        if (saved < 0 || saved > UINT32_MAX || saved % alignof(uintptr_t) ||
            static_cast<uintptr_t>(saved) > (std::numeric_limits<uintptr_t>::max)() - module)
            return false;
        uintptr_t original{};
        return read(module + static_cast<uintptr_t>(saved), original) && original == engine;
    }
    return false;
}
} // namespace mbf::native::terrain
