#include "native_people.hpp"
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <limits>

namespace {
using namespace mbf;
using namespace mbf::native_people;
template <class T> void put(std::span<std::byte> copy, std::size_t offset, T value) {
    std::memcpy(copy.data() + offset, &value, sizeof value);
}
TEST_CASE("Living quality uses the original site value after wear") {
    std::array<std::byte, 0xA28> definition{};
    std::array<std::byte, 0xEB8> building{};
    put(definition, 0x368, 2);
    put(definition, 0x890, 1.f);
    put(building, 0xEB4, .5f);
    CHECK_FALSE(read(std::span(definition).first(0xA27), building));
    CHECK_FALSE(read(definition, std::span(building).first(0xEB7)));
    const auto first = read(definition, building);
    REQUIRE(first);
    put(building, 0xEB4, .75f);
    const auto second = read(definition, building);
    REQUIRE(second);
    Catalog catalog;
    REQUIRE(catalog.add({sizeof(MbfEquipment), "demo:part", "demo:group", 1}));
    const Modifier quality{"demo", "demo:quality", "demo:part", "mbf:living_quality", "mbf:additive", .5};
    const auto effects = std::span(&quality, 1);
    const auto modified = project(*first, catalog, effects, {{"demo:part", 1}});
    REQUIRE(modified);
    CHECK(modified->residential_quality == .75);
    const auto other = project(*second, catalog, effects, {{"demo:part", 1}});
    REQUIRE(other);
    CHECK(other->residential_quality == 1.125);
    const auto inactive = project(*first, catalog, effects, {});
    REQUIRE(inactive);
    CHECK(inactive->residential_quality == .5);
    put(building, 0xEB4, std::numeric_limits<float>::quiet_NaN());
    CHECK_FALSE(read(definition, building));
    put(definition, 0x368, 1);
    const auto factory = read(definition, {});
    REQUIRE(factory);
    CHECK_FALSE(factory->residential_quality);
}
TEST_CASE("Staff and service projections preserve missing categories and reject zero divisors") {
    std::array<std::byte, 0xA28> definition{};
    put(definition, 0xA1C, 7);
    put(definition, 0xA20, 2);
    put(definition, 0xA24, 3);
    const auto original = read(definition, {});
    REQUIRE(original);
    Catalog catalog;
    REQUIRE(catalog.add({sizeof(MbfEquipment), "demo:part", "demo:group", 1}));
    std::vector<Modifier> effects{
        {"demo", "demo:workers", "demo:part", "mbf:worker_slots", "mbf:additive", .5},
        {"demo", "demo:educated", "demo:part", "mbf:educated_worker_slots", "mbf:flat", 2},
        {"demo", "demo:customers", "demo:part", "mbf:service_slots", "mbf:additive", .5}};
    const Quantities active{{"demo:part", 1}};
    const auto values = project(*original, catalog, effects, active);
    REQUIRE(values);
    CHECK(values->workers == 10);
    CHECK(values->educated == 4);
    CHECK(values->customers_per_staff == 4.5);
    const auto missing = project(Original{}, catalog, effects, active);
    REQUIRE(missing);
    CHECK(missing->educated == 0);
    effects.back().value = -1;
    CHECK_FALSE(project(*original, catalog, effects, active));
    put(definition, 0xA24, -1);
    CHECK_FALSE(read(definition, {}));
}
} // namespace
