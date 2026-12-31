#include "native_people_hooks.hpp"
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <tesmio_api.h>
#include <vector>
namespace mbf::native::housing {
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
    constexpr Byte signature0[]{0x48, 0x8B, 0x80, 0xA8, 0x03, 0x00, 0x00, 0xF3,
                                0x0F, 0x2C, 0x88, 0x8C, 0x00, 0x00, 0x00};
    constexpr Byte signature1[]{0x48, 0x8B, 0x86, 0xA8, 0x03, 0x00, 0x00, 0xF3,
                                0x0F, 0x2C, 0x88, 0x8C, 0x00, 0x00, 0x00};
    constexpr Byte signature2[]{0x48, 0x8B, 0x87, 0xA8, 0x03, 0x00, 0x00, 0xF3,
                                0x0F, 0x2C, 0x88, 0x8C, 0x00, 0x00, 0x00};
    constexpr Byte signature3[]{0x48, 0x8B, 0x80, 0x70, 0x09, 0x00, 0x00, 0xF3,
                                0x0F, 0x2C, 0x88, 0x8C, 0x00, 0x00, 0x00};
    constexpr Byte signature4[]{0x48, 0x8B, 0x82, 0x70, 0x09, 0x00, 0x00, 0x66, 0x0F, 0x6E, 0xC3,
                                0x0F, 0x5B, 0xC0, 0x0F, 0x2F, 0x80, 0x8C, 0x00, 0x00, 0x00};
    constexpr Byte signature5[]{0x48, 0x8B, 0xCF, 0xC6, 0x44, 0x24, 0x20, 0x01,
                                0xF3, 0x0F, 0x10, 0x88, 0x8C, 0x00, 0x00, 0x00};
    constexpr Byte signature6[]{0x49, 0x8B, 0x80, 0x70, 0x09, 0x00, 0x00, 0x66, 0x0F, 0x6E, 0xC2,
                                0x0F, 0x5B, 0xC0, 0xF3, 0x0F, 0x10, 0x88, 0x8C, 0x00, 0x00, 0x00};
    constexpr Byte signature7[]{0x49, 0x8B, 0x82, 0x70, 0x09, 0x00, 0x00, 0x66, 0x41, 0x0F, 0x6E, 0xC0,
                                0x0F, 0x5B, 0xC0, 0xF3, 0x0F, 0x10, 0x88, 0x8C, 0x00, 0x00, 0x00};
    constexpr Byte signature8[]{0x48, 0x8B, 0x87, 0x70, 0x09, 0x00, 0x00, 0xF3,
                                0x0F, 0x59, 0x80, 0x8C, 0x00, 0x00, 0x00};
    std::memcpy(image.data() + 0x734e82, signature0, sizeof signature0);
    std::memcpy(image.data() + 0x735018, signature1, sizeof signature1);
    std::memcpy(image.data() + 0x735376, signature2, sizeof signature2);
    std::memcpy(image.data() + 0x735503, signature2, sizeof signature2);
    std::memcpy(image.data() + 0x73571f, signature2, sizeof signature2);
    std::memcpy(image.data() + 0x735ab5, signature2, sizeof signature2);
    std::memcpy(image.data() + 0x735c4d, signature2, sizeof signature2);
    std::memcpy(image.data() + 0x181ddd, signature3, sizeof signature3);
    std::memcpy(image.data() + 0x181fa8, signature3, sizeof signature3);
    std::memcpy(image.data() + 0x1821e5, signature3, sizeof signature3);
    std::memcpy(image.data() + 0x1823c3, signature3, sizeof signature3);
    std::memcpy(image.data() + 0x2d5ab4, signature4, sizeof signature4);
    std::memcpy(image.data() + 0x2d5b2b, signature5, sizeof signature5);
    std::memcpy(image.data() + 0x178e21, signature6, sizeof signature6);
    std::memcpy(image.data() + 0x4cb53f, signature7, sizeof signature7);
    std::memcpy(image.data() + 0x17539c, signature8, sizeof signature8);
    using mbf::native::housing::install;
    Byte& last = image[0x17539c];
    last ^= 1;
    CHECK_FALSE(install(host));
    CHECK(installed == 0);
    last ^= 1;
    REQUIRE(install(host));
    REQUIRE(installed == hooks.size());
    CHECK_FALSE(install(host));
}
} // namespace

extern "C" int mbf_people_limit(const void* site, int value, Kind kind) noexcept {
    return site == active && kind == Kind::residence ? value + 8 : value;
}
extern "C" float mbf_people_residence(const void* site, float value) noexcept {
    return site == active ? value + 8.f : value;
}
extern "C" int mbf_test_housing(void*, void*, unsigned, int);
TEST_CASE("Housing limits follow the destination and preserve occupancy and design values") {
    std::vector<Byte> image(0xae9000), site(0x980), definition(0x400), live(0x90), design(0x90);
    setup(image);
    put(site, 0x318, definition.data());
    put(site, 0x970, live.data());
    put(definition, 0x3a8, design.data());
    put(live, 0x8c, 20.f);
    put(design, 0x8c, 24.f);
    const auto before = site, oldLive = live, oldDesign = design, oldDefinition = definition;
    const auto read = [&](unsigned i, int count = 17) {
        return mbf_test_housing(hooks[i], site.data(), i, count);
    };
    for (int bonus : {0, 8}) {
        active = bonus ? site.data() : nullptr;
        for (unsigned i = 0; i < 11; ++i) {
            CAPTURE(i, bonus);
            CHECK(read(i) == (i < 7 ? 24 : 20) + bonus);
        }
        CHECK(read(11, 19 + bonus) == 1);
        CHECK(read(11, 20 + bonus) == 0);
        CHECK(read(11, 21 + bonus) == 0);
        for (unsigned i = 12; i <= 14; ++i) {
            CAPTURE(i, bonus);
            CHECK(read(i) == 3 + bonus);
            CHECK(read(i, 21 + bonus) == -1);
        }
        CHECK(read(15) == (20 + bonus) / 2);
    }
    CHECK(site == before);
    CHECK(definition == oldDefinition);
    CHECK(live == oldLive);
    CHECK(design == oldDesign);
}
