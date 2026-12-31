#include "native_effects.hpp"
#include <bit>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <limits>
namespace {
unsigned seen{};
const void* origin{};
float previous(void* context, const void* site, float amount, unsigned char check) {
    return context == &seen && site == origin && check == 1 ? amount : -1;
}
} // namespace
extern "C" {
extern const void* const mbf_power_entries[31];
std::uintptr_t mbf_power_next[31]{};
void* mbf_living_next[2]{};
float mbf_power_request(const void* building, unsigned index, float value) noexcept {
    seen = index;
    return building == origin ? value * .5F : -1;
}
float mbf_test_living(const void*, float, unsigned);
}
TEST_CASE("All 31 power calls forward the original arguments and the scaled amount") {
    int site{};
    origin = &site;
    for (unsigned i = 0; i < 31; ++i) {
        seen = 99;
        mbf_power_next[i] = std::bit_cast<std::uintptr_t>(&previous);
        const auto call = std::bit_cast<decltype(&previous)>(mbf_power_entries[i]);
        CHECK(call(&seen, &site, 4, 1) == 2);
        CHECK(seen == i);
    }
    for (unsigned i = 0; i < 2; ++i) {
        seen = 99;
        CHECK(mbf_test_living(&site, 8, i) == 4);
        CHECK(seen == 31);
    }
}
TEST_CASE("Component demand preserves inactive and unrelated loads") {
    mbf::SiteEffects effects{};
    REQUIRE(effects.catalog.add({sizeof(MbfEquipment), "sample:m", "sample:units", 1}));
    effects.active = {{"sample:m", 1}};
    effects.modifiers = {{"sample", "sample:e", "sample:m", mbf::electricity_property, "mbf:additive", -.25}};
    for (const auto* name : {"lighting", "loading", "unloading", "living"}) {
        effects.modifiers.front().filter.component = name;
        CHECK(effects.electricity(name, 8) == 6);
        CHECK(effects.electricity("recipe", 8) == 8);
        CHECK(effects.electricity("heating", 8) == 8);
        CHECK(effects.electricity(name, -1) == -1);
    }
    effects.active.clear();
    CHECK(effects.electricity("living", 8) == 8);
}
