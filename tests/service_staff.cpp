#include "native_people_hooks.hpp"
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <tesmio_api.h>
#include <vector>
namespace mbf::native::service_staff {
bool install(const TsmHost&) noexcept;
}
using Kind = mbf::native::people::Kind;
namespace {
using Byte = unsigned char;
std::array<void*, 16> hooks{};
unsigned installed{};
void quiet(const char*, ...) {}
int bind(void*, void* hook, void**, const Byte*, size_t, const char*) {
    hooks.at(installed++) = hook;
    return 1;
}
template <class T> void put(std::vector<Byte>& data, size_t offset, T value) {
    std::memcpy(data.data() + offset, &value, sizeof value);
}
const void* active{};
void setup(std::vector<Byte>& image) {
    TsmHost host{};
    host.structSize = sizeof(host);
    host.exeBase = image.data();
    host.exeSize = 0xae9000;
    host.log = quiet;
    host.installInlineHook = bind;
    constexpr Byte signature0[]{0x41, 0x3B, 0xBE, 0xEC, 0x0D, 0x00, 0x00, 0x73, 0x31,
                                0x48, 0x8B, 0xD3, 0xE8, 0xDF, 0xAE, 0x6D, 0x00};
    constexpr Byte signature1[]{0x3B, 0xBB, 0xEC, 0x0D, 0x00, 0x00, 0x73, 0x48,
                                0x48, 0x8B, 0xD6, 0xE8, 0x63, 0xA2, 0x6D, 0x00};
    constexpr Byte signature2[]{0x44, 0x3B, 0xB7, 0xEC, 0x0D, 0x00, 0x00, 0x7D, 0x48,
                                0x48, 0x8B, 0xD3, 0xE8, 0x86, 0xF6, 0x6C, 0x00};
    constexpr Byte signature3[]{0x44, 0x3B, 0xBF, 0xF0, 0x0D, 0x00, 0x00, 0x7D, 0x79,
                                0x48, 0x8B, 0xD3, 0xE8, 0x66, 0xF5, 0x6C, 0x00};
    constexpr Byte signature4[]{0x44, 0x3B, 0xB7, 0xEC, 0x0D, 0x00, 0x00, 0x7D, 0x34,
                                0x48, 0x8B, 0xD3, 0xE8, 0x73, 0xEE, 0x6C, 0x00};
    constexpr Byte signature5[]{0x44, 0x3B, 0xBF, 0xF0, 0x0D, 0x00, 0x00, 0x0F,
                                0x8D, 0xD4, 0x00, 0x00, 0x00, 0x4D, 0x85, 0xED};
    constexpr Byte signature6[]{0x3B, 0xAF, 0xEC, 0x0D, 0x00, 0x00, 0x7D, 0x47,
                                0x48, 0x8B, 0xD3, 0xE8, 0xF6, 0xE3, 0x6C, 0x00};
    constexpr Byte signature7[]{0x44, 0x3B, 0xB7, 0xF0, 0x0D, 0x00, 0x00, 0x7D, 0x48,
                                0x48, 0x8B, 0xD3, 0xE8, 0x75, 0xE2, 0x6C, 0x00};
    constexpr Byte signature8[]{0x44, 0x3B, 0xB6, 0xEC, 0x0D, 0x00, 0x00, 0x0F,
                                0x8D, 0x8F, 0x00, 0x00, 0x00, 0x48, 0x8B, 0xD3};
    constexpr Byte signature9[]{0x45, 0x3B, 0xBE, 0xF0, 0x0D, 0x00, 0x00, 0x7D, 0x48,
                                0x48, 0x8B, 0xD3, 0xE8, 0x5D, 0xC9, 0x6C, 0x00};
    constexpr Byte signature10[]{0x3B, 0xB3, 0xEC, 0x0D, 0x00, 0x00, 0x73, 0x31,
                                 0x48, 0x8B, 0xD7, 0xE8, 0xD4, 0x95, 0x6C, 0x00};
    constexpr Byte signature11[]{0x3B, 0xB3, 0xEC, 0x0D, 0x00, 0x00, 0x73, 0x31,
                                 0x48, 0x8B, 0xD7, 0xE8, 0x24, 0x8E, 0x6C, 0x00};
    constexpr Byte signature12[]{0x3B, 0xB3, 0xEC, 0x0D, 0x00, 0x00, 0x73, 0x30,
                                 0x48, 0x8B, 0xD7, 0xE8, 0x23, 0x82, 0x6C, 0x00};
    constexpr Byte signature13[]{0x3B, 0xB3, 0xEC, 0x0D, 0x00, 0x00, 0x73, 0x30,
                                 0x48, 0x8B, 0xD7, 0xE8, 0x73, 0x74, 0x6C, 0x00};
    constexpr Byte signature14[]{0x41, 0x3B, 0xB6, 0xEC, 0x0D, 0x00, 0x00, 0x7D, 0x47,
                                 0x48, 0x8B, 0xD3, 0xE8, 0xE1, 0x80, 0x67, 0x00};
    std::memcpy(image.data() + 0x18aab0, signature0, sizeof signature0);
    std::memcpy(image.data() + 0x18b72d, signature1, sizeof signature1);
    std::memcpy(image.data() + 0x196309, signature2, sizeof signature2);
    std::memcpy(image.data() + 0x196429, signature3, sizeof signature3);
    std::memcpy(image.data() + 0x196b1c, signature4, sizeof signature4);
    std::memcpy(image.data() + 0x196c59, signature5, sizeof signature5);
    std::memcpy(image.data() + 0x19759a, signature6, sizeof signature6);
    std::memcpy(image.data() + 0x19771a, signature7, sizeof signature7);
    std::memcpy(image.data() + 0x198131, signature8, sizeof signature8);
    std::memcpy(image.data() + 0x199032, signature9, sizeof signature9);
    std::memcpy(image.data() + 0x19986c, signature8, sizeof signature8);
    std::memcpy(image.data() + 0x19c3bc, signature10, sizeof signature10);
    std::memcpy(image.data() + 0x19cb6c, signature11, sizeof signature11);
    std::memcpy(image.data() + 0x19d76d, signature12, sizeof signature12);
    std::memcpy(image.data() + 0x19e51d, signature13, sizeof signature13);
    std::memcpy(image.data() + 0x1ed8ae, signature14, sizeof signature14);
    using mbf::native::service_staff::install;
    Byte& last = image[0x1ed8ae];
    last ^= 1;
    CHECK_FALSE(install(host));
    CHECK(installed == 0);
    last ^= 1;
    REQUIRE(install(host));
    REQUIRE(installed == hooks.size());
    CHECK_FALSE(install(host));
}
} // namespace

extern "C" int mbf_service_staff_limit(const void* site, int value, Kind kind) noexcept {
    if (site != active)
        return value;
    return value + (kind == Kind::educated ? -2 : 3);
}
extern "C" int mbf_test_service_staff(void*, void*, unsigned, int);
TEST_CASE("Service staff limits gate contributions and keep attendance intact") {
    std::vector<Byte> image(0xae9000), site(0xe00);
    setup(image);
    put(site, 0xdec, 6);
    put(site, 0xdf0, 12);
    put(site, 0xc38, 17);
    put(site, 0xc3c, 21);
    const auto before = site;
    for (unsigned i = 0; i < hooks.size(); ++i) {
        CAPTURE(i);
        bool educated = i == 3 || i == 5 || i == 7 || i == 9;
        bool unsignedIndex = i < 2 || (i >= 11 && i <= 14);
        const auto read = [&](int count) { return mbf_test_service_staff(hooks[i], site.data(), i, count); };
        active = nullptr;
        int selected = educated ? 12 : 6;
        CHECK(read(selected - 1) == 1);
        CHECK(read(selected) == 0);
        active = site.data();
        int limit = educated ? 10 : 9;
        CHECK(read(limit - 1) == 1);
        CHECK(read(limit) == 0);
        CHECK(read(limit + 1) == 0);
        CHECK(read(-1) == (unsignedIndex ? 0 : 1));
        CHECK(site == before);
    }
}
