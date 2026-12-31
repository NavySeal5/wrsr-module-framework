#include "native_people_hooks.hpp"
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <tesmio_api.h>
#include <vector>

namespace mbf::native::staff_controls {
bool install(const TsmHost&) noexcept;
}
namespace {
using Byte = unsigned char;
constexpr unsigned char sig0[]{
    0x41, 0x29, 0xBC, 0x24, 0xEC, 0x0D, 0x00, 0x00, 0x79, 0x0C, 0x41, 0xC7, 0x84, 0x24, 0xEC, 0x0D, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x49, 0x8B, 0x84, 0x24, 0x18, 0x03, 0x00, 0x00, 0x66, 0x41, 0x0F, 0x6E,
    0x94, 0x24, 0xEC, 0x0D, 0x00, 0x00, 0x0F, 0x5B, 0xD2, 0x66, 0x0F, 0x6E, 0x80, 0x1C, 0x0A, 0x00, 0x00,
    0x0F, 0x5B, 0xC0, 0xF3, 0x0F, 0x5E, 0xD0, 0x66, 0x0F, 0x6E, 0x88, 0x20, 0x0A, 0x00, 0x00, 0x0F, 0x5B,
    0xC9, 0xF3, 0x0F, 0x59, 0xCA, 0xF3, 0x0F, 0x2C, 0xC1, 0x41, 0x89, 0x84, 0x24, 0xF0, 0x0D, 0x00, 0x00};
constexpr unsigned char sig1[]{0x41, 0x01, 0xB4, 0x24, 0xEC, 0x0D, 0x00, 0x00, 0x41, 0x39, 0xBC, 0x24, 0xEC,
                               0x0D, 0x00, 0x00, 0x7E, 0x08, 0x41, 0x89, 0xBC, 0x24, 0xEC, 0x0D, 0x00, 0x00,
                               0x49, 0x8B, 0x84, 0x24, 0x18, 0x03, 0x00, 0x00, 0x66, 0x41, 0x0F, 0x6E, 0x94,
                               0x24, 0xEC, 0x0D, 0x00, 0x00, 0x0F, 0x5B, 0xD2, 0x66, 0x0F, 0x6E, 0x80, 0x1C,
                               0x0A, 0x00, 0x00, 0x0F, 0x5B, 0xC0, 0xF3, 0x0F, 0x5E, 0xD0, 0x66, 0x0F, 0x6E,
                               0x88, 0x20, 0x0A, 0x00, 0x00, 0x0F, 0x5B, 0xC9, 0xF3, 0x0F, 0x59, 0xCA, 0xF3,
                               0x0F, 0x2C, 0xC1, 0x41, 0x89, 0x84, 0x24, 0xF0, 0x0D, 0x00, 0x00};
constexpr unsigned char sig2[]{0x41, 0x29, 0xBC, 0x24, 0xF0, 0x0D, 0x00, 0x00, 0x79, 0x1C, 0x41,
                               0xC7, 0x84, 0x24, 0xF0, 0x0D, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
constexpr unsigned char sig3[]{0x41, 0x01, 0xBC, 0x24, 0xF0, 0x0D, 0x00, 0x00, 0x48, 0x8B, 0x44,
                               0x24, 0x68, 0x8B, 0x80, 0x20, 0x0A, 0x00, 0x00, 0x8B, 0x5C, 0x24,
                               0x54, 0x41, 0x39, 0x84, 0x24, 0xF0, 0x0D, 0x00, 0x00, 0x7E, 0x1E,
                               0x41, 0x89, 0x84, 0x24, 0xF0, 0x0D, 0x00, 0x00};
std::array<void*, 4> hooks{};
std::array<int, 2> maxima{};
size_t calls{};
bool refuse{};
int attach(void* address, void* target, void**, const Byte* bytes, size_t length, const char*) {
    if (length < 14 || length > 50 || std::memcmp(address, bytes, length))
        return 0;
    hooks.at(calls++) = target;
    return !(refuse && calls == hooks.size());
}
} // namespace
namespace mbf::native::people {
StaffLimits staff_limits(const void*, int, int) noexcept {
    return {maxima[0], maxima[1]};
}
} // namespace mbf::native::people
extern "C" int mbf_test_staff(void*, void*, unsigned, int);
struct SiteData {
    std::array<Byte, 0x318> pad{};
    const Byte* definition;
    std::array<Byte, 0xdec - 0x320> rest{};
    int workers, educated;
};
static_assert(offsetof(SiteData, workers) == 0xdec);
TEST_CASE("Staff controls keep design counts, link roles and bypass inactive sites") {
    using namespace mbf::native::staff_controls;
    std::vector<Byte> image(0xae9000);
    TsmHost host{};
    host.exeBase = image.data();
    host.exeSize = 0xae9000;
    host.installInlineHook = attach;
    const auto set = [&](size_t offset, const auto& bytes) {
        std::memcpy(image.data() + offset, bytes, sizeof(bytes));
    };
    set(0x73171b, sig0);
    set(0x731d9b, sig1);
    set(0x732317, sig2);
    set(0x7325c7, sig3);
    std::array<Byte, 0xb00> def{};
    SiteData site{{}, def.data(), {}, 100, 20};
    const auto layout = [&](int workers, int educated) {
        std::memcpy(def.data() + 0xa1c, &workers, 4);
        std::memcpy(def.data() + 0xa20, &educated, 4);
    };
    layout(100, 20);
    const auto click = [&](unsigned i, int step) { return mbf_test_staff(hooks.at(i), &site, i, step); };
    calls = 0;
    image[0x731dec] ^= 1;
    CHECK_FALSE(install(host));
    CHECK(calls == 0);
    image[0x731dec] ^= 1;
    refuse = false;
    REQUIRE(install(host));
    REQUIRE(calls == 4);
    CHECK_FALSE(install(host));
    maxima = {150, 40};
    REQUIRE(click(0, 30) == 1);
    CHECK(site.workers == 80);
    CHECK(site.educated == 16);
    CHECK(mbf::native::people::project_staff(site.workers, 100, 150) == 120);
    CHECK(mbf::native::people::project_staff(site.educated, 20, 40) == 32);
    REQUIRE(click(1, 80) == 1);
    CHECK(site.workers == 100);
    CHECK(site.educated == 20);
    REQUIRE(click(0, 1) == 1);
    CHECK(site.workers == 99);
    REQUIRE(click(1, 1) == 1);
    CHECK(site.workers == 100);
    maxima = {50, 10};
    REQUIRE(click(0, 10) == 1);
    CHECK(site.workers == 40);
    CHECK(site.educated == 8);
    REQUIRE(click(1, 10) == 1);
    CHECK(site.workers == 100);
    CHECK(site.educated == 20);
    REQUIRE(click(0, 500) == 1);
    CHECK(site.workers == 0);
    CHECK(site.educated == 0);
    maxima = {100, 20};
    REQUIRE(click(1, 2) == 0);
    CHECK(site.workers == 2);
    REQUIRE(click(0, 5) == 0);
    CHECK(site.workers == 0);
    layout(0, 20);
    maxima = {0, 40};
    REQUIRE(click(3, 10) == 1);
    CHECK(site.educated == 5);
    REQUIRE(click(2, 1) == 1);
    CHECK(site.educated == 4);
    REQUIRE(click(3, 70) == 1);
    CHECK(site.educated == 20);
    maxima = {0, 20};
    REQUIRE(click(2, 5) == 0);
    CHECK(site.educated == 15);
    REQUIRE(click(3, 2) == 0);
    CHECK(site.educated == 17);
}
