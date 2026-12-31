#include "native_identity.hpp"
#include "native_people_hooks.hpp"
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <tesmio_api.h>
#include <vector>
namespace mbf::native::staff_recipe {
bool install(const TsmHost&) noexcept;
}
namespace {
using Byte = unsigned char;
using Kind = mbf::native::people::Kind;
constexpr Byte regular[]{0x44, 0x3B, 0xBB, 0xEC, 0x0D, 0,    0,    0x7D, 0x51,
                         0x48, 0x8B, 0xD7, 0xE8, 0x15, 0x71, 0x6D, 0};
constexpr Byte educated[]{0x44, 0x3B, 0xA3, 0xF0, 0x0D, 0, 0, 0x0F, 0x8D, 0xD6, 0, 0, 0, 0x48, 0x8B, 0xD7};
constexpr Byte altRegular[]{0x41, 0x3B, 0xB5, 0xEC, 0x0D, 0,    0,    0x7D, 0x4C,
                            0x48, 0x8B, 0xD3, 0xE8, 0x54, 0xB5, 0x67, 0};
constexpr Byte altEducated[]{0x45, 0x3B, 0xB5, 0xF0, 0x0D, 0,    0,    0x7D, 0x4D,
                             0x48, 0x8B, 0xD3, 0xE8, 0xD5, 0xB3, 0x67, 0};
constexpr Byte ceiling[]{0x41, 0x0F, 0x2F, 0xF6, 0x76, 0x06, 0x41, 0x0F, 0x28,
                         0xC6, 0xEB, 0x1B, 0x0F, 0x28, 0xC6, 0xEB, 0x16};
constexpr Byte altCeiling[]{0x45, 0x0F, 0x2F, 0xFE, 0x76, 0x04, 0x45, 0x0F, 0x28,
                            0xFE, 0xF3, 0x0F, 0x10, 0x98, 0xC0, 0x09, 0,    0};

constexpr Byte treatWorker[]{0x41, 0x3B, 0xB5, 0xEC, 0x0D, 0,    0,   0x7D,
                             0x33, 0x49, 0x8B, 0xD5, 0x49, 0x8B, 0xCC};
constexpr Byte treatEducated[]{0x45, 0x3B, 0xB5, 0xF0, 0x0D, 0,    0,   0x7D,
                               0x34, 0x49, 0x8B, 0xD5, 0x49, 0x8B, 0xCC};
constexpr Byte well[]{0x3B, 0xBE, 0xEC, 0x0D, 0, 0, 0x73, 0x31, 0x48, 0x8B, 0xD3, 0xE8, 0xE2, 0xB7, 0x69, 0};
constexpr Byte treatRatio[]{0x66, 0x45, 0x0F, 0x6E, 0x9D, 0xEC, 0x0D, 0,   0,
                            0x45, 0x0F, 0x5B, 0xDB, 0x66, 0x0F, 0x6E, 0xC6};
constexpr Byte plantRatio[]{0x66, 0x41, 0x0F, 0x6E, 0x95, 0xEC, 0x0D, 0,
                            0,    0x0F, 0x5B, 0xD2, 0x66, 0x0F, 0x6E, 0xC6};
std::array<void*, 11> hooks{};
unsigned count{};
std::array<int, 2> adjusted{};
int bind(void*, void* hook, void**, const Byte*, size_t, const char*) {
    hooks.at(count++) = hook;
    return 1;
}
void quiet(const char*, ...) {}
template <class T> void put(std::vector<Byte>& destination, size_t offset, T value) {
    std::memcpy(destination.data() + offset, &value, sizeof value);
}
} // namespace
namespace mbf::native {
std::shared_ptr<const SiteEffects> site_effects(const void* building, queries::Mask, Identity* id) noexcept {
    static const auto snapshot = std::make_shared<SiteEffects>();
    return identify(building, *id, true) ? snapshot : nullptr;
}
int people::staff_design(const Identity& id, Kind) noexcept {
    int jobs{};
    std::memcpy(&jobs, id.definition + 0xa1c, sizeof(jobs));
    return jobs;
}
int people::limit(const SiteEffects&, Kind kind, int original, int, int) noexcept {
    return original > 0 ? adjusted[static_cast<unsigned>(kind)] : original;
}
} // namespace mbf::native
extern "C" float mbf_test_recipe(void*, void*, unsigned, int, float);
TEST_CASE("A factory counts extra productive staff in both recipe paths without changing the design") {
    using mbf::native::staff_recipe::install;
    TsmHost host{};
    host.log = quiet;
    host.installInlineHook = bind;
    std::vector<Byte> image(0xae9000), building(0x1000), definition(0xb00);
    host.exeBase = image.data();
    host.exeSize = 0xae9000;
    const auto set = [&](size_t address, std::span<const Byte> expected) {
        std::memcpy(image.data() + address, expected.data(), expected.size());
    };
    set(0x18e87a, regular);
    set(0x18e7f1, educated);
    set(0x1ea43b, altRegular);
    set(0x1ea5ba, altEducated);
    set(0x18ed16, ceiling);
    set(0x1ea796, altCeiling);
    set(0x1e645a, treatWorker);
    set(0x1e655a, treatEducated);
    set(0x1ca1ae, well);
    set(0x1e66ec, treatRatio);
    set(0x1ea4ff, plantRatio);
    image[0x1ea796] ^= 1;
    CHECK_FALSE(install(host));
    CHECK(count == 0);
    image[0x1ea796] ^= 1;
    REQUIRE(install(host));
    REQUIRE(count == 11);
    put(building, 0x318, definition.data());
    put(building, 0xdec, 100);
    put(building, 0xdf0, 20);
    put(definition, 0x368, 6);
    put(definition, 0x9c0, .5F);
    put(definition, 0xa1c, 100);
    put(definition, 0xa20, 20);
    const auto saved = building;
    const auto step = [&](unsigned index, int used, float factor = 1.F) {
        return mbf_test_recipe(hooks.at(index), building.data(), index, used, factor);
    };
    for (unsigned path = 0; path < 2; ++path) {
        const unsigned ordinary = 2 * path, educatedIndex = ordinary + 1, cap = 4 + path;
        put(definition, 0x368, 6);
        put(definition, 0xa20, 20);
        adjusted = {150, 30};
        CHECK(step(ordinary, 149) == 1.F);
        CHECK(step(ordinary, 150) == 0.F);
        CHECK(step(educatedIndex, 29) == 1.F);
        CHECK(step(educatedIndex, 30) == 0.F);
        CHECK(step(cap, 0, .5F) == .5F);
        CHECK(step(cap, 0, 1.F) == 1.F);
        CHECK(step(cap, 0, 1.25F) == 1.25F);
        CHECK(step(cap, 0, 2.F) == 1.5F);
        adjusted = {150, 20};
        CHECK(step(cap, 0, 1.5F) == 1.F);
        put(definition, 0xa20, 0);
        CHECK(step(cap, 0, 1.5F) == 1.5F);
        adjusted = {80, 20};
        CHECK(step(ordinary, 80) == 0.F);
        CHECK(step(ordinary, 79) == 1.F);
        adjusted = {150, 30};
        for (int type : {0x11, 0x46, 0x61}) {
            put(definition, 0x368, type);
            CHECK(step(ordinary, 100) == 1.F);
            CHECK(step(educatedIndex, 20) == 1.F);
            CHECK(step(cap, 0, 1.5F) == 1.F);
        }
    }
    put(definition, 0xa20, 20);
    for (int type : {7, 0x62}) {
        put(definition, 0x368, type);
        CHECK(step(0, 149) == 1.F);
        CHECK(step(1, 29) == 1.F);
        CHECK(step(4, 0, 2.F) == 1.5F);
    }
    for (int type : {0x61, 0x62}) {
        put(definition, 0x368, type);
        CHECK(step(6, 149) == 1.F);
        CHECK(step(7, 29) == 1.F);
        CHECK(step(6, 150) == 0.F);
        CHECK(step(7, 30) == 0.F);
        CHECK(step(9, 21) == 150.F);
    }
    for (int type : {0x11, 0x46}) {
        put(definition, 0x368, type);
        CHECK(step(10, 21) == 150.F);
    }
    put(definition, 0x368, 0x5C);
    for (int subtype : {8, 9}) {
        put(definition, 0x370, subtype);
        CHECK(step(8, 149) == 1.F);
        CHECK(step(8, 150) == 0.F);
        CHECK(step(8, -1) == 0.F);
    }
    put(definition, 0x370, 4);
    CHECK(step(8, 100) == 0.F);
    for (int type : {7, 1, 2}) {
        put(definition, 0x368, type);
        CHECK(step(0, 100) == 0.F);
        CHECK(step(4, 0, 2.F) == 1.F);
    }
    CHECK(building == saved);
}
