#include "effect_preview.hpp"
#include "selectors.hpp"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
namespace {
using namespace mbf;
TEST_CASE("The preview shows complete stacks and preserves recipe direction") {
    const auto parts = read_definitions("parts.jsonc", R"({"version":1,"equipment":[
    {"id":"test:part","category":"test:rack","slots":1,"effects":[
      {"id":"test:output","property":"mbf:production","group":"mbf:flat","resource":"steel","value":2},
      {"id":"test:timed","property":"mbf:consumption_per_second","group":"mbf:additive","value":-0.1},
      {"id":"test:staff","property":"mbf:worker_slots","group":"mbf:flat","value":2},
      {"id":"test:service","property":"mbf:service_slots","group":"mbf:flat","value":1},
      {"id":"test:water","property":"mbf:water_consumption","group":"mbf:additive","value":-0.2},
      {"id":"test:load","property":"mbf:loading_speed","group":"mbf:additive","family":"aggregate","value":0.1},
      {"id":"test:light","property":"mbf:electricity_consumption","group":"mbf:additive","component":"lighting","value":0.2},
      {"id":"test:space","property":"mbf:module_slots","group":"mbf:flat","category":"test:bin","value":2}
    ]}]})",
                                        "test");
    SlotProfile slots;
    REQUIRE(slots.define("test", "test:rack", {3}));
    REQUIRE(slots.define("test", "test:bin", {128}));
    Inventory before;
    REQUIRE(before.install(slots, parts, {}, "test:part").allowed());
    auto after = before;
    REQUIRE(after.install(slots, parts, {}, "test:part").allowed());
    auto design =
        design_facts("plant", "vanilla",
                     "$TYPE_FACTORY\n$WORKERS_NEEDED 10\n$CITIZEN_ABLE_SERVE 2\n$PRODUCTION steel 8\n"
                     "$CONSUMPTION coal 1\n$CONSUMPTION_PER_SECOND eletric 2\n"
                     "$STORAGE_IMPORT_SPECIAL RESOURCE_TRANSPORT_GRAVEL 25 coal\n"
                     "$STORAGE_IMPORT_SPECIAL RESOURCE_TRANSPORT_GRAVEL 75 iron\n");
    publish_selectors({}, {{"plant", design}});
    const auto lines = effect_preview("plant", slots, parts, before, after, {}, {{"test:bin", 125}});
    const auto same = effect_preview("plant", slots, parts, before, before, {});
    publish_selectors({}, {});
    CHECK(same.empty());
    const auto has = [&](const wchar_t* expected) {
        return std::find(lines.begin(), lines.end(), expected) != lines.end();
    };
    CHECK(has(L"Slots test:bin 127 -> 128"));
    CHECK(has(L"Worker slots 12 -> 14"));
    CHECK(has(L"Customers per staff 3 -> 4"));
    CHECK(has(L"Design places at full staff 36 -> 56"));
    CHECK(has(L"Resource output steel 10 -> 12"));
    CHECK(has(L"Consumption per second eletric 1.8 -> 1.6"));
    CHECK(has(L"Loading speed aggregate 110% -> 120%"));
    CHECK(has(L"Water use 80% -> 60%"));
    CHECK(has(L"Electricity lighting 120% -> 140%"));
    CHECK(lines.size() == 9);
    const auto missing = effect_preview("unknown", slots, parts, after, before, {});
    CHECK(std::find(missing.begin(), missing.end(), L"Worker slots (no design value)") != missing.end());
}
TEST_CASE("A school preview needs both staff groups for more pupil places") {
    const auto parts = read_definitions("parts.jsonc", R"({"version":1,"equipment":[
    {"id":"test:jobs","category":"test:rack","slots":1,"effects":[
      {"id":"test:a","property":"mbf:worker_slots","group":"mbf:additive","value":0.25}]},
    {"id":"test:teachers","category":"test:rack","slots":1,"effects":[
      {"id":"test:b","property":"mbf:educated_worker_slots","group":"mbf:additive","value":0.25}]}]})",
                                        "test");
    SlotProfile slots;
    REQUIRE(slots.define("test", "test:rack", {2}));
    Inventory empty, jobs, teachers;
    REQUIRE(jobs.install(slots, parts, {}, "test:jobs").allowed());
    REQUIRE(teachers.install(slots, parts, {}, "test:teachers").allowed());
    auto both = teachers;
    REQUIRE(both.install(slots, parts, {}, "test:jobs").allowed());
    const auto facts =
        design_facts("school", "vanilla",
                     "$TYPE_SCHOOL\n$WORKERS_NEEDED 13\n$PROFESORS_NEEDED 13\n$CITIZEN_ABLE_SERVE 12\n");
    publish_selectors({}, {{"school", facts}});
    for (const auto& single : {jobs, teachers}) {
        const auto first = effect_preview("school", slots, parts, empty, single, {});
        CHECK(first.size() == 1);
        const auto second = effect_preview("school", slots, parts, single, both, {});
        CHECK(std::find(second.begin(), second.end(), L"Design places at full staff 156 -> 192") !=
              second.end());
    }
    publish_selectors({}, {});
}
TEST_CASE("A support module affects the preview of an existing conditional part") {
    const auto parts = read_definitions("parts.jsonc", R"({"version":1,"equipment":[
    {"id":"test:support","category":"test:rack","slots":1},
    {"id":"test:part","category":"test:rack","slots":1,"operation":[
      {"message":"Install support","equipment":"test:support","min":1},
      {"message":"Supply power","property":"test:power","min":1}
    ],"effects":[
      {"id":"test:waste","property":"mbf:waste_production","group":"mbf:additive","value":-0.25}
    ]}]})",
                                        "test");
    SlotProfile slots;
    REQUIRE(slots.define("test", "test:rack", {2}));
    Inventory before;
    REQUIRE(before.install(slots, parts, {}, "test:part").allowed());
    auto after = before;
    REQUIRE(after.install(slots, parts, {}, "test:support").allowed());
    CHECK(effect_preview("unknown", slots, parts, before, after, {}).empty());
    const Properties power{{"test:power", 1}};
    const auto add = effect_preview("unknown", slots, parts, before, after, power);
    REQUIRE(add.size() == 1);
    CHECK(add.front() == L"Waste generation 100% -> 75%");
    const auto remove = effect_preview("unknown", slots, parts, after, before, power);
    REQUIRE(remove.size() == 1);
    CHECK(remove.front() == L"Waste generation 75% -> 100%");
}
} // namespace
