#include "native_utilities.hpp"
#include "native_effects.hpp"
#include <array>
#include <bit>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstring>
#include <limits>
using mbf::utility::Request;

TEST_CASE("Utility requests use distinct property identifiers") {
    using mbf::utility::property;
    CHECK(property(Request::water) == "mbf:water_consumption");
    CHECK(property(Request::sewage) == "mbf:sewage_production");
    CHECK(property(Request::heating) == "mbf:heating_consumption");
    CHECK(property(static_cast<Request>(99)).empty());
}
TEST_CASE("Water use sets the initial amount for sewage production") {
    using mbf::utility::scale;
    const auto demand = scale(8, 0.5);
    CHECK(demand == 4);
    CHECK(scale(demand, 1.5) == 6);
    CHECK(scale(demand, 0) == 0);
    CHECK(scale(demand, 1) == 4);
    CHECK(scale(-1, 2) == -1);
    CHECK(scale(0, 2) == 0);
    CHECK(scale(2, -1) == 2);
    CHECK(scale(2, std::numeric_limits<double>::quiet_NaN()) == 2);
    CHECK(scale(2, std::numeric_limits<double>::infinity()) == 2);
    CHECK(scale(2, std::numeric_limits<float>::max()) == 2);
}
TEST_CASE("Heat requests respect physical capacity without changing a vanilla allocation") {
    using mbf::utility::heat_request;
    CHECK(heat_request(80, 100, 10, .75).target == 60);
    CHECK(heat_request(80, 100, 10, 1.5).target == 100);
    CHECK(heat_request(40, 100, 10, 1.5).target == 60);
    CHECK(heat_request(80, 100, 101, 2).room == 0);
    CHECK(heat_request(80, 100, 99.5, 2).room == .5F);
    CHECK(heat_request(80, 100, 99, 0).target == 0);
    for (double ratio : {1., -1., std::numeric_limits<double>::quiet_NaN()}) {
        auto result = heat_request(80, 100, 99, ratio);
        CHECK(result.target == 80);
        CHECK(std::isinf(result.room));
    }
    CHECK(heat_request(80, 0, 10, 2).target == 80);
}
TEST_CASE("A frozen effect snapshot keeps independent component ratios and variable people limits") {
    using namespace mbf;
    SiteEffects effects{};
    REQUIRE(effects.catalog.add({sizeof(MbfEquipment), "demo:part", "demo:rack", 1}));
    REQUIRE(effects.catalog.add({sizeof(MbfEquipment), "demo:off", "demo:rack", 1}));
    effects.active = {{"demo:part", 2}, {"demo:off", 0}};
    effects.weights = {{"demo:part", {.5, 1}}};
    effects.modifiers = {
        {"demo",
         "demo:light",
         "demo:part",
         electricity_property,
         "mbf:additive",
         .5,
         false,
         {{}, {}, "lighting"}},
        {"demo",
         "demo:home",
         "demo:part",
         electricity_property,
         "mbf:additive",
         -.5,
         false,
         {{}, {}, "living"}},
        {"demo", "demo:water", "demo:part", "mbf:water_consumption", "mbf:additive", .25},
        {"demo", "demo:worker", "demo:part", "mbf:worker_slots", "mbf:additive", .5},
        {"demo", "demo:store", "demo:off", "mbf:unloading_speed", "mbf:additive", .2},
        {"demo", "demo:load", "demo:part", "mbf:loading_speed", "mbf:additive", .5, false, {"iron"}}};
    auto copy = effects;
    const auto frozen = std::move(copy).freeze();
    for (const auto& meta : builtin_properties()) {
        const auto key = find_property_key(meta.id).value();
        CHECK(frozen->has_active(key) == effects.has_active(meta.id));
        if (std::string_view(meta.id) != "mbf:module_slots")
            CHECK(frozen->resolve_base(key, 1) == effects.resolve_base(meta.id, 1));
    }
    CHECK(frozen->resolve_base(property_keys::worker_slots, 11.5) == 20);
    CHECK(frozen->resolve_base(property_keys::water_consumption, 1) == 1.375);
    CHECK(frozen->has_active("mbf:loading_speed"));
    CHECK_FALSE(frozen->has_active("mbf:unloading_speed"));
    for (auto component : {"lighting", "living", "loading", "recipe"})
        CHECK(frozen->electricity(component, 8) == effects.electricity(component, 8));
    CHECK(frozen->electricity("lighting", 8) == 14);
    CHECK(frozen->electricity("living", 8) == 2);
    for (double base : {1., 6., 11.5}) {
        for (auto property : {"mbf:water_consumption", "mbf:worker_slots", "mbf:educated_worker_slots",
                              "mbf:sewage_production"})
            CHECK(frozen->resolve(property, {base}) == effects.resolve(property, {base}));
    }
    CHECK(frozen->resolve("mbf:loading_speed", {1, {"iron"}}) == 1.75);
    CHECK(frozen->resolve("mbf:loading_speed", {1, {"coal"}}) == 1);
    auto editable = *frozen;
    editable.active.clear();
    CHECK_FALSE(editable.has_active("mbf:loading_speed"));
    CHECK(editable.electricity("lighting", 8) == 8);
    effects.active.clear();
    const auto next = std::move(effects).freeze();
    CHECK(next->electricity("lighting", 8) == 8);
    CHECK(frozen->electricity("lighting", 8) == 14);
}

TEST_CASE("Prepared modifiers keep the group order and use the current base and inventory") {
    using namespace mbf;
    SiteEffects effects{};
    REQUIRE(effects.catalog.add({sizeof(MbfEquipment), "trial:part", "trial:rack", 1}));
    effects.active = {{"trial:part", 2}};
    effects.weights = {{"trial:part", {.5, 1}}};
    effects.modifiers = {
        {"trial", "trial:add", "trial:part", "mbf:worker_slots", "mbf:additive", .2},
        {"trial", "trial:flat", "trial:part", "mbf:worker_slots", "mbf:flat", 2},
        {"trial", "trial:cap", "trial:part", "mbf:worker_slots", "mbf:maximum", 100},
        {"trial", "trial:ratio", "trial:part", "mbf:living_quality", "mbf:multiplicative", .25},
        {"trial", "trial:tail", "trial:part", "mbf:living_quality", "mbf:diminishing", -.5},
        {"trial", "trial:service", "trial:part", "mbf:service_slots", "mbf:strongest", 2}};
    auto copy = effects;
    const auto frozen = std::move(copy).freeze();
    for (double base : {0., 1., 123., .75, 12., 1., 0.}) {
        for (auto property : {"mbf:worker_slots", "mbf:living_quality", "mbf:service_slots"}) {
            const auto expected = effects.resolve(property, {base});
            CHECK(frozen->resolve_base(property, base) == expected);
            CHECK(frozen->resolve(property, {base}) == expected);
        }
    }
    CHECK(frozen->resolve_base("mbf:worker_slots", 12) == 19);
    CHECK(frozen->resolve_base("mbf:worker_slots", 123) == 50);
    CHECK(frozen->resolve_base("mbf:living_quality", 0) == 0);
    CHECK(frozen->resolve_base("mbf:living_quality", 1) == .78125);
    CHECK(frozen->resolve("mbf:worker_slots", {1, {}, {}, {}, 15}) == 15);
    CHECK_THROWS(frozen->resolve_base("mbf:worker_slots", -1));
    effects.active.clear();
    const auto empty = std::move(effects).freeze();
    CHECK(empty->resolve_base("mbf:worker_slots", 12) == 12);
    CHECK(frozen->resolve_base("mbf:worker_slots", 12) == 19);
}

#ifdef MBF_UTILITY_PROBE
#include <xmmintrin.h>
namespace {
int site{};
}
extern "C" {
void mbf_water_request();
void mbf_sewage_request();
void mbf_heating_request();
void mbf_probe_return();
int mbf_probe(void (*entry)(), const void* building);
void (*mbf_water_resume)() = mbf_probe_return;
void (*mbf_sewage_resume)() = mbf_probe_return;
void mbf_indoor_return();
void mbf_total_return();
void mbf_share_return();
float mbf_heat_probe(const void*, const float*, float, float);
float mbf_network_probe(const void*, const void*, float, float);
void (*mbf_heating_resume)() = mbf_indoor_return;
void (*mbf_total_resume)() = mbf_total_return;
void (*mbf_share_resume)() = mbf_share_return;
const void* selected{};
double heatRatio{};
std::uint64_t mbf_heat_target(const void* building, float target, float capacity, float stock) noexcept {
    return std::bit_cast<std::uint64_t>(
        mbf::utility::heat_request(target, capacity, stock, building == selected ? heatRatio : 1));
}
float mbf_indoor_heat(const void* building, float demand) noexcept {
    return mbf::utility::scale(demand, building == selected ? heatRatio : 1);
}
float mbf_utility_amount(const void* building, Request request, float amount) noexcept {
    _mm_setcsr(_mm_getcsr() ^ 1u);
    return mbf::utility::scale(amount, building == &site ? 2. + static_cast<unsigned>(request) : 1.);
}
}
TEST_CASE("Each bridge changes one quantity and preserves the other live registers") {
    // The continuation returns 100 times XMM14 plus XMM2. Zero signals a damaged register.
    CHECK(mbf_probe(mbf_water_request, &site) == 2207);
    CHECK(mbf_probe(mbf_sewage_request, &site) == 3307);
    CHECK(mbf_probe(mbf_water_request, nullptr) == 1107);
    CHECK(mbf_probe(mbf_sewage_request, nullptr) == 1107);
}
TEST_CASE("Heat total, allocation and room requirement use the selected receiver") {
    std::array<unsigned char, 0x1060> receiver{}, other{};
    std::array<unsigned char, 0x90> record{};
    float route = .5F;
    const auto* routePtr = &route;
    std::memcpy(receiver.data() + 0x1050, &routePtr, sizeof(routePtr));
    other = receiver;
    selected = receiver.data();
    const float capacity = 100;
    std::array<float, 3> tank{0, 0, 10};
    const auto* resource = tank.data();
    std::memcpy(record.data(), &resource, sizeof(resource));
    std::memcpy(record.data() + 0x8c, &capacity, 4);
    const auto original = record;
    const auto read = [&](float total) { return mbf_network_probe(selected, record.data(), 80, total); };
    heatRatio = .75;
    CHECK(read(0) == 20);
    CHECK(read(40) == 5);
    CHECK(mbf_heat_probe(selected, &tank[2], 100, .5F) == 37.5F);
    CHECK(mbf_network_probe(other.data(), record.data(), 80, 0) == 30);
    CHECK(mbf_heat_probe(other.data(), &tank[2], 100, .5F) == 50);
    heatRatio = 1.5;
    CHECK(read(0) == 50);
    CHECK(read(100) == 5);
    CHECK(mbf_heat_probe(selected, &tank[2], 100, .5F) == 75);
    route = 1;
    tank[2] = 99;
    CHECK(read(0) == 1);
    CHECK(read(1) == 1);
    tank[2] = 100;
    CHECK(read(0) == 0);
    CHECK(read(1) == 0);
    tank[2] = 5;
    heatRatio = 0;
    CHECK(read(0) == 0);
    CHECK(read(1) == 0);
    CHECK(mbf_heat_probe(selected, &tank[2], 100, .5F) == 0);
    heatRatio = 1;
    CHECK(read(0) == 75);
    CHECK(tank[2] == 5);
    CHECK(record == original);
    CHECK(receiver == other);
    selected = nullptr;
}
#endif
