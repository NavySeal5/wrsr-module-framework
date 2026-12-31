#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace mbf::native {
inline constexpr std::size_t definitionOffset = 0x318, positionOffset = 0x320;
struct Identity {
    char asset[128];
    float x, z;
    const unsigned char* definition;
    std::uint32_t type;
};
// Plain data only. A bad game pointer gives false.
inline bool identify(const void* building, Identity& out, bool readType = false) noexcept {
    __try {
        if (!building)
            return false;
        const auto* bytes = static_cast<const unsigned char*>(building);
        std::memcpy(&out.definition, bytes + definitionOffset, sizeof(out.definition));
        if (!out.definition)
            return false;
        std::memcpy(out.asset, out.definition, sizeof(out.asset));
        if (readType)
            std::memcpy(&out.type, out.definition + 0x368, sizeof(out.type));
        // The translation of the placement matrix.
        std::memcpy(&out.x, bytes + positionOffset + 48, sizeof(float));
        std::memcpy(&out.z, bytes + positionOffset + 56, sizeof(float));
        return std::memchr(out.asset, 0, sizeof(out.asset)) && std::isfinite(out.x) && std::isfinite(out.z);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
} // namespace mbf::native
