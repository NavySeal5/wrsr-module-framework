#include "native_people_hooks.hpp"
#include <cmath>
#include <cstring>
#include <tesmio_api.h>

namespace mbf::native::station_warning {
extern "C" {
void* mbf_warning_resume{};
void mbf_warning_read();
int mbf_people_limit(const void*, int, people::Kind) noexcept;

float mbf_warning_capacity(const void* building, float original) noexcept {
    // Preserve fractional or invalid values, including the original rounding path.
    constexpr int exact = 1 << 24;
    if (!(original >= 1 && original <= exact) || std::floor(original) != original)
        return original;
    const int result = mbf_people_limit(building, static_cast<int>(original), people::Kind::passenger);
    return result > 0 && result <= exact ? static_cast<float>(result) : original;
}
}

bool install(const TsmHost& host) noexcept {
    if (!host.exeBase || host.exeSize != 0xae9000 || !host.log || !host.installInlineHook ||
        mbf_warning_resume)
        return false;
    constexpr unsigned char signature[]{0x48, 0x8B, 0x80, 0xA8, 0x03, 0x00, 0x00, 0xF3,
                                        0x0F, 0x10, 0x80, 0x8C, 0x00, 0x00, 0x00};
    auto* entry = host.exeBase + 0x80ae1c;
    if (std::memcmp(entry, signature, sizeof signature) != 0) {
        host.log("ModularFramework unexpected bytes at station warning 80ae1c");
        return false;
    }
    static void* trampoline{};
    mbf_warning_resume = entry + sizeof signature;
    return host.installInlineHook(entry, reinterpret_cast<void*>(mbf_warning_read), &trampoline, signature,
                                  sizeof signature, "station warning 80ae1c") != 0;
}
} // namespace mbf::native::station_warning
