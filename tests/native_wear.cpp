#include "native_wear.hpp"
#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <limits>
#include <vector>
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace {
using Byte = unsigned char;
using mbf::native::read_building_wear;
template <class T> void put(std::vector<Byte>& at, std::size_t offset, const T& value) {
    std::memcpy(at.data() + offset, &value, sizeof(value));
}
} // namespace

TEST_CASE("Read the structural wear of a matching synthetic building only") {
    std::vector<Byte> definition(0x100), object(0x1000);
    std::memcpy(definition.data(), "plant", 6);
    put(object, 0x318, definition.data());
    put(object, 0x320 + 48, 12.1F);
    put(object, 0x320 + 56, -30.F);
    const auto read = [&](double& wear, const char* asset = "plant", float x = 12.1F, float z = -30) {
        return read_building_wear(object.data(), asset, x, z, wear);
    };
    double wear = 7;
    for (const double good : {0., .12, 1.}) {
        put(object, 0xEC8, good);
        REQUIRE(read(wear) == MBF_OK);
        CHECK(wear == good);
    }
    wear = 7;
    for (const double bad :
         {std::numeric_limits<double>::quiet_NaN(), -.01, 1.01, std::numeric_limits<double>::infinity()}) {
        put(object, 0xEC8, bad);
        CHECK(read(wear) == MBF_NOT_FOUND);
    }
    put(object, 0xEC8, .5);
    CHECK(read(wear, "factory") == MBF_NOT_FOUND);
    CHECK(read(wear, "plant", 12.2F) == MBF_NOT_FOUND);
    CHECK(read(wear, "plant", 12.1F, 30) == MBF_NOT_FOUND);
    CHECK(read_building_wear(nullptr, "plant", 12.1F, -30, wear) == MBF_NOT_FOUND);
    CHECK(wear == 7);
}

TEST_CASE("Unreadable building memory gives no wear") {
    SYSTEM_INFO system{};
    GetSystemInfo(&system);
    const auto page = static_cast<std::size_t>(system.dwPageSize);
    auto* memory =
        static_cast<Byte*>(VirtualAlloc(nullptr, 2 * page, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    REQUIRE(memory);
    DWORD old{};
    REQUIRE(VirtualProtect(memory + page, page, PAGE_NOACCESS, &old));
    std::vector<Byte> definition(0x100);
    std::memcpy(definition.data(), "plant", 6);
    double wear = 7;
    // The identity is readable. The wear is on the next page.
    auto* building = memory + page - 0xEC8;
    const Byte* address = definition.data();
    const float x = 1, z = 2;
    std::memcpy(building + 0x318, &address, sizeof(address));
    std::memcpy(building + 0x320 + 48, &x, sizeof(x));
    std::memcpy(building + 0x320 + 56, &z, sizeof(z));
    CHECK(read_building_wear(building, "plant", x, z, wear) == MBF_NOT_FOUND);
    CHECK(read_building_wear(memory + page, "plant", x, z, wear) == MBF_NOT_FOUND);
    CHECK(wear == 7);
    VirtualFree(memory, 0, MEM_RELEASE);
}
