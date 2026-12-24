// Structural wear of one building.
// Verified for the executable build of native_section.cpp.
#include "native_wear.hpp"
#include "native_identity.hpp"
#include <cstring>

namespace mbf::native {
namespace {
constexpr std::size_t wearOffset = 0xEC8;
bool copy_wear(const void* building, double& wear) noexcept {
    __try {
        std::memcpy(&wear, static_cast<const unsigned char*>(building) + wearOffset, sizeof(wear));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
} // namespace

uint32_t read_building_wear(const void* building, const char* asset, float x, float z,
                            double& wear) noexcept {
    Identity id;
    double value{};
    if (!identify(building, id) || std::strcmp(id.asset, asset) != 0 || id.x != x || id.z != z ||
        !copy_wear(building, value) || !(value >= 0 && value <= 1))
        return MBF_NOT_FOUND;
    wear = value;
    return MBF_OK;
}
} // namespace mbf::native
