#include "builtin_properties.hpp"
#include "definitions.hpp"
#include "effects.hpp"
#include "equipment.hpp"
#include "grid.hpp"
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <stdexcept>

namespace {
using namespace mbf;
using Catch::Approx;
Catalog equipment(std::string_view effects) {
    return read_definitions(
        "parts.jsonc",
        R"({"version":1,"equipment":[{"id":"demo:part","category":"demo:rack","slots":1,"effects":[)" +
            std::string(effects) + "]}]}",
        "demo");
}

TEST_CASE("Factory waste follows active modules independently of recipe rates") {
    const auto parts = equipment(
        R"({"id":"demo:filter","property":"mbf:waste_production","group":"mbf:additive","value":-0.25})");
    const EffectInputs running{{{"demo:part", 1}}, {}};
    CHECK(factory_emissions(parts, running).waste == Approx(.75));
    CHECK(factory_emissions(parts, running).air == 1);
    const auto both = equipment(
        R"({"id":"demo:filter","property":"mbf:waste_production","group":"mbf:additive","value":-0.25},{"id":"demo:air","property":"mbf:pollution_production","group":"mbf:additive","value":0.5})");
    const auto combined = factory_emissions(both, running);
    CHECK(combined.air == Approx(1.5));
    CHECK(combined.waste == Approx(.75));
    CHECK(factory_emissions(parts, {}).waste == 1);
    CHECK_FALSE(production_factors(parts, running));
}

TEST_CASE("Independent recipe power adjusts consumption once without changing production") {
    const auto saving =
        R"({"id":"demo:motor","property":"mbf:electricity_consumption","group":"mbf:additive","value":-0.25,"component":"recipe"})";
    auto parts = equipment(saving);
    REQUIRE_NOTHROW(validate_effects(parts));
    const EffectInputs running{{{"demo:part", 1}}, {}};
    auto values = production_factors(parts, running);
    REQUIRE(values);
    CHECK(values->amount == 1);
    CHECK(values->electricity == Approx(.75));
    for (bool scale : {true, false}) {
        const auto choice = scale ? "scale" : "keep";
        parts = equipment(
            std::string(saving) +
            R"(,{"id":"demo:boost","property":"mbf:production_rate","group":"mbf:additive","value":0.2,"electricity":")" +
            choice + "\"}");
        values = production_factors(parts, running);
        REQUIRE(values);
        CHECK(values->amount == Approx(1.2));
        CHECK(values->electricity == Approx(scale ? .9 : .75));
        values = production_factors(parts, {});
        REQUIRE(values);
        CHECK(values->amount == 1);
        CHECK(values->electricity == 1);
    }
    const auto lighting = equipment(
        R"({"id":"demo:lamp","property":"mbf:electricity_consumption","group":"mbf:additive","value":-0.25,"component":"lighting"})");
    CHECK_FALSE(production_factors(lighting, running));
}

TEST_CASE("Property-specific filters reject invalid or misplaced selectors") {
    for (const auto* fields :
         {R"("property":"mbf:storage_capacity")", R"("property":"mbf:loading_speed","storage":"import")",
          R"("property":"mbf:worker_slots","resource":"coal")", R"("property":"mbf:module_slots")",
          R"("property":"mbf:module_slots","category":"demo:more")",
          R"("property":"demo:custom","component":"recipe")"})
        CHECK_THROWS_AS(
            equipment(std::string(R"({"id":"demo:a","group":"mbf:additive","value":1,)") + fields + "}"),
            DefinitionError);
}

TEST_CASE("Recipe selection leaves unrelated resources unchanged and wear scales each contribution") {
    const auto parts = equipment(
        R"({"id":"demo:iron","property":"mbf:consumption","resource":"iron","group":"mbf:additive","value":-0.2})");
    const auto& e = parts.find("demo:part")->rules.effects.front();
    const Modifier m{"demo", e.id, "demo:part", e.property, e.group, e.value, false, e.filter};
    const std::vector<PropertyTarget> inputs{{100, {"iron"}, "aggregate"}, {100, {"coal"}, "aggregate"}};
    auto results = evaluate_targets(parts, e.property, inputs, std::span(&m, 1), {{"demo:part", 1}},
                                    {{"demo:part", {.5}}});
    CHECK(results[0].value == Approx(90));
    CHECK(results[1].value == 100);
}

TEST_CASE("Module slot grants only expand another category and stay within the physical limit") {
    const auto parts = equipment(
        R"({"id":"demo:expansion","property":"mbf:module_slots","group":"mbf:flat","category":"demo:motor","value":3})");
    REQUIRE_NOTHROW(validate_effects(parts));
    CHECK(expanded_capacity(parts, "demo:motor", 2, 6, {{"demo:part", 1}}) == 5);
    CHECK(expanded_capacity(parts, "demo:motor", 2, 6, {{"demo:part", 2}}) == 6);
    CHECK(expanded_capacity(parts, "demo:motor", 2, 6, {}) == 2);
    CHECK(expanded_capacity(parts, "demo:rack", 2, 6, {{"demo:part", 1}}) == 2);
    const auto self = equipment(
        R"({"id":"demo:expansion","property":"mbf:module_slots","group":"mbf:flat","category":"demo:rack","value":1})");
    CHECK_THROWS_AS(validate_effects(self), std::invalid_argument);
    const auto loop = read_definitions(
        "cycle.jsonc",
        R"({"version":1,"equipment":[{"id":"demo:b","category":"demo:motor","slots":1,"effects":[{"id":"demo:loop","property":"mbf:module_slots","group":"mbf:flat","category":"demo:rack","value":1}]}]})",
        "demo", parts);
    CHECK_THROWS_AS(validate_effects(loop), std::invalid_argument);
}
TEST_CASE("Only installed expansion modules grant space, and committed space protects them") {
    const auto& api = equipment_service();
    const auto* effects = mbfEffects(&api);
    REQUIRE(effects);
    constexpr char json[] = R"({"version":1,"equipment":[
    {"id":"extras:rack","category":"extras:support","slots":1,"effects":[
        {"id":"extras:increase","property":"mbf:module_slots","group":"mbf:flat","category":"base:motors","value":2}]},
    {"id":"extras:plain","category":"extras:support","slots":1}
    ]})";
    REQUIRE(effects->loadEquipment("extras", json, sizeof(json) - 1) == MBF_OK);
    const MbfEquipment motor{sizeof(MbfEquipment), "base:motor", "base:motors", 1};
    REQUIRE(api.registerEquipment(&motor) == MBF_OK);
    MbfBuildingGroup groups[] = {{"extras:support", "Supports", 1, 0, nullptr},
                                 {"base:motors", "Motors", 1, 0, nullptr}};
    MbfBuildingProfile profile{sizeof(profile), 6, "expand_factory", 2, groups};
    MbfGridPart parts[] = {{"extras:rack", "Rack", "Extra slots", nullptr, 1},
                           {"extras:plain", "Plain", "No slots", nullptr, 1},
                           {"base:motor", "Motor", "Motor", nullptr, 3}};
    REQUIRE(grid::configure_package(&profile, parts, 3, nullptr, nullptr, 1) != MBF_OK);
    REQUIRE(grid::configure_package(&profile, parts, 3, nullptr, nullptr, 1, nullptr, nullptr, nullptr, {},
                                    {{"base:motors", {"extras"}}}) == MBF_OK);
    const grid::Site a{"expand_factory", 1, 1}, b{"expand_factory", 2, 2};
    const grid::Anchors sites{{a, "first"}, {b, "second"}};
    grid::clear();
    grid::enable_installation(false);
    const auto view = [&] { return grid::view(a, 6, "first"); };
    REQUIRE(view()->groups.at(1).cells.size() == 1);
    CHECK_FALSE(grid::change(*view(), 3, "base:motor"));
    REQUIRE(grid::change(*view(), 0, "extras:rack"));
    REQUIRE(view()->groups.at(1).cells.size() == 3);
    CHECK(grid::view(b, 6, "second")->groups.at(1).cells.size() == 1);
    grid::enable_installation(true);
    REQUIRE(grid::change(*view(), 3, "base:motor"));
    CHECK_FALSE(grid::change(*view(), 0, {}));
    CHECK_FALSE(grid::replace(*view(), 0, "extras:plain"));
    REQUIRE(grid::abandon(*grid::installation(a)));
    grid::enable_installation(false);
    REQUIRE(grid::change(*view(), 3, "base:motor"));
    CHECK_FALSE(grid::change(*view(), 0, {}));
    CHECK_FALSE(grid::replace(*view(), 0, "extras:plain"));
    const auto saved = grid::capture(sites);
    grid::clear();
    grid::restore(saved, sites);
    REQUIRE(view()->groups.at(1).cells.at(2).installed);
    REQUIRE(grid::change(*view(), 3, {}));
    REQUIRE(grid::change(*view(), 0, {}));
    CHECK(view()->groups.at(1).cells.size() == 1);
    grid::clear();
}
} // namespace
