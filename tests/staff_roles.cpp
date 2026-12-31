#include "native_people_hooks.hpp"
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <tesmio_api.h>
#include <vector>
namespace mbf::native::staff_roles {
bool install(const TsmHost&) noexcept;
}
using Kind = mbf::native::people::Kind;
namespace {
using Byte = unsigned char;
std::array<void*, 4> hooks{};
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
    constexpr Byte signature0[]{0x4C, 0x8B, 0x9F, 0x80, 0x00, 0x00, 0x00,
                                0x45, 0x39, 0xA3, 0xF0, 0x0D, 0x00, 0x00};
    constexpr Byte signature1[]{0x41, 0x8B, 0x83, 0xF0, 0x0D, 0x00, 0x00,
                                0x41, 0x2B, 0xC0, 0x85, 0xC0, 0x7E, 0x50};
    constexpr Byte signature2[]{0x41, 0x8B, 0x83, 0xEC, 0x0D, 0x00, 0x00, 0x85,
                                0xC0, 0x7E, 0x43, 0x66, 0x41, 0x0F, 0x6E, 0xD1};
    constexpr Byte signature3[]{0x66, 0x41, 0x0F, 0x6E, 0x83, 0xF0, 0x0D, 0x00, 0x00,
                                0xF3, 0x0F, 0x58, 0x15, 0xFA, 0x1C, 0x0E, 0x00};
    std::memcpy(image.data() + 0x86f481, signature0, sizeof signature0);
    std::memcpy(image.data() + 0x86f500, signature1, sizeof signature1);
    std::memcpy(image.data() + 0x86f55e, signature2, sizeof signature2);
    std::memcpy(image.data() + 0x86f581, signature3, sizeof signature3);
    using mbf::native::staff_roles::install;
    Byte& last = image[0x86f581];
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
    if (site != active || !value)
        return value;
    return value + (kind == Kind::educated ? 4 : -2);
}
extern "C" int mbf_test_roles(void*, void*, unsigned, int);
TEST_CASE("Worker role gates, vacancies and ratios keep actual counts and player settings") {
    std::vector<Byte> image(0xae9000), site(0xe00);
    put(image, 0x95128c, .25f);
    setup(image);
    put(site, 0x80, site.data());
    put(site, 0xdec, 10);
    put(site, 0xdf0, 4);
    const auto before = site;
    const auto read = [&](unsigned i, int count = 2) {
        return mbf_test_roles(hooks[i], site.data(), i, count);
    };
    CHECK(read(0) == 1);
    CHECK(read(1) == 2);
    CHECK(read(2) == 10);
    CHECK(read(3) == 4);
    active = site.data();
    CHECK(read(0) == 1);
    CHECK(read(1) == 6);
    CHECK(read(1, 8) == 8);
    CHECK(read(2) == 8);
    CHECK(read(3) == 8);
    CHECK(site == before);
    put(site, 0xdf0, 0);
    CHECK(read(0) == 0);
    put(site, 0xdec, 0);
    CHECK(read(2) == -1);
    CHECK(read(1) == -1);
}
