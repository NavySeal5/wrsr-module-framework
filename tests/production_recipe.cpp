#include "definitions.hpp"
#include "native_production.hpp"
#include "selectors.hpp"
#include <array>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <limits>
#include <vector>

namespace {
using namespace mbf;
using namespace mbf::native::production;
using Catch::Approx;
struct RecipeEntry {
    float amount;
    std::uint32_t padding;
    const char* resource;
    std::array<unsigned char, 24> data{};
};
static_assert(sizeof(RecipeEntry) == 0x28);
struct RecipeResult {
    std::uint64_t pad{};
    RecipeEntry* first;
    RecipeEntry* last;
};

TEST_CASE("Factory resource multipliers preserve input direction and distinguish timed inputs") {
    const auto parts = read_definitions("factory.jsonc", R"({"version":1,"equipment":[
    {"id":"test:part","category":"test:rack","slots":1,"effects":[
        {"id":"test:all","property":"mbf:production","group":"mbf:additive","value":0.1},
        {"id":"test:steel","property":"mbf:production","group":"mbf:additive","resource":"steel","value":0.1},
        {"id":"test:coal","property":"mbf:consumption","group":"mbf:additive","resource":"coal","value":-0.25},
        {"id":"test:timed","property":"mbf:consumption_per_second","group":"mbf:additive","value":-0.5}
    ]}]})",
                                        "test");
    const auto factors = recipe_effects(parts, {{"test:part", 1}});
    REQUIRE(factors);
    CHECK_FALSE(recipe_effects(parts, {}));
    const auto facts =
        design_facts("demo", "vanilla",
                     "$TYPE_FACTORY\n$CONSUMPTION coal 1\n$CONSUMPTION both 1\n$CONSUMPTION_PER_SECOND both "
                     "1\n$CONSUMPTION_PER_SECOND eletric 1\n$PRODUCTION steel 2\n$PRODUCTION iron 3\n");
    publish_selectors({}, {{"demo", facts}});
    RecipeEntry entries[] = {{10, 0, "steel"},   {10, 0, "iron"}, {-4, 0, "coal"},
                             {-4, 0, "eletric"}, {-4, 0, "both"}, {-4, 0, "unknown"}};
    RecipeResult recipe{0, entries, entries + 6};
    scale_resources(&recipe, *factors, "demo");
    CHECK(entries[0].amount == Approx(12));
    CHECK(entries[1].amount == Approx(11));
    CHECK(entries[2].amount == Approx(-3));
    CHECK(entries[3].amount == Approx(-2));
    CHECK(entries[4].amount == Approx(-4));
    CHECK(entries[5].amount == Approx(-4));
    CHECK(factors->factor("absent", "coal", true) == 1);
    CHECK(factors->factor("MIRRORZ_demo", "coal", true) == Approx(.75));
    entries[5].resource = nullptr;
    scale_resources(&recipe, *factors, "demo");
    CHECK(entries[0].amount == Approx(12));
    CHECK(entries[2].amount == Approx(-3));
    recipe.last = entries + 2;
    entries[1].amount = std::numeric_limits<float>::max();
    scale_resources(&recipe, *factors, "demo");
    CHECK(entries[0].amount == Approx(12));
    publish_selectors({}, {});
}
TEST_CASE("Recipe and power adjustments keep output rows and independent failure paths") {
    const auto facts = design_facts(
        "works", "vanilla", "$TYPE_FACTORY\n$PRODUCTION steel 4\n$CONSUMPTION_PER_SECOND eletric 4\n");
    publish_selectors({}, {{"works", facts}});
    RecipeEffects effects;
    effects.ratios[0]["steel"] = 1.5;
    effects.ratios[2]["eletric"] = .75;
    constexpr char power[] = "eletric";
    RecipeEntry entries[] = {{-4, 0, power}, {5, 0, power}, {4, 0, "steel"}};
    RecipeResult recipe{0, entries, entries + 3};
    SECTION("Only power inputs receive both factors") {
        scale_resources(&recipe, effects, "MIRRORZ_works", power, .5F);
        CHECK(entries[0].amount == -1.5F);
        CHECK(entries[1].amount == 5.F);
        CHECK(entries[2].amount == 6.F);
    }
    SECTION("A bad resource cancels recipe scaling but preserves independent power correction") {
        entries[2].resource = nullptr;
        scale_resources(&recipe, effects, "works", power, .5F);
        CHECK(entries[0].amount == -2.F);
        CHECK(entries[1].amount == 5.F);
        CHECK(entries[2].amount == 4.F);
    }
    SECTION("Invalid power correction preserves recipe scaling") {
        scale_resources(&recipe, effects, "works", power, -1.F);
        CHECK(entries[0].amount == -3.F);
        CHECK(entries[2].amount == 6.F);
    }
    publish_selectors({}, {});
}
TEST_CASE("Flat recipe adjustments use original coefficients before percentage groups") {
    const auto parts = read_definitions("goods.jsonc", R"({"version":1,"equipment":[
        {"id":"goods:part","category":"goods:rack","slots":1,"effects":[
            {"id":"goods:add","property":"mbf:production","group":"mbf:flat","family":"open","value":2},
            {"id":"goods:all","property":"mbf:production","group":"mbf:additive","value":0.1},
            {"id":"goods:steel","property":"mbf:production","group":"mbf:additive","resource":"steel","family":"open","value":0.2},
            {"id":"goods:more","property":"mbf:production","group":"mbf:multiplicative","resource":"steel","value":0.5},
            {"id":"goods:save","property":"mbf:consumption","group":"mbf:flat","family":"aggregate","value":-1},
            {"id":"goods:cut","property":"mbf:consumption_per_second","group":"mbf:flat","resource":"eletric","value":-0.25}
        ]}]})",
                                        "goods");
    const auto factors = recipe_effects(parts, {{"goods:part", 1}});
    REQUIRE(factors);
    const auto facts =
        design_facts("mill", "vanilla",
                     "$TYPE_FACTORY\n$PRODUCTION steel 8\n$PRODUCTION wood 2\n$PRODUCTION food 2\n"
                     "$CONSUMPTION coal 4\n$CONSUMPTION iron 0.1\n$CONSUMPTION_PER_SECOND eletric 0.5\n");
    publish_selectors({}, {{"mill", facts}});
    // Steel (8+2) * (1+.1+.2) * (1+.5) = 19.5. The native step already accounts for staffing.
    RecipeEntry entries[] = {{4, 0, "steel"}, {1, 0, "wood"},     {5, 0, "food"},
                             {-2, 0, "coal"}, {-1, 0, "eletric"}, {-3, 0, "iron"}};
    RecipeResult recipe{0, entries, entries + 6};
    scale_resources(&recipe, *factors, "MIRRORZ_mill");
    CHECK(entries[0].amount == Approx(9.75));
    CHECK(entries[1].amount == Approx(2.2));
    CHECK(entries[2].amount == Approx(5.5));
    CHECK(entries[3].amount == Approx(-1.5));
    CHECK(entries[4].amount == Approx(-.5));
    CHECK(entries[5].amount == 0);
    const auto worn = recipe_effects(parts, {{"goods:part", 2}}, {{"goods:part", {.25, .25}}});
    REQUIRE(worn);
    CHECK(worn->factor("mill", "steel", false) == Approx(9. / 8 * 1.15 * 1.125 * 1.125));
    CHECK(worn->factor("mill", "coal", true) == Approx(.875));
    publish_selectors({}, {});
}
TEST_CASE("Recipe defaults leave ambiguous flat grants and ambiguous input kinds unchanged") {
    const auto parts = read_definitions("safe.jsonc", R"({"version":1,"equipment":[
        {"id":"safe:part","category":"safe:rack","slots":1,"effects":[
            {"id":"safe:flat","property":"mbf:production","group":"mbf:flat","value":2},
            {"id":"safe:aggregate","property":"mbf:production","group":"mbf:additive","family":"aggregate","value":0.5},
            {"id":"safe:ordinary","property":"mbf:consumption","group":"mbf:flat","value":-1},
            {"id":"safe:timed","property":"mbf:consumption_per_second","group":"mbf:flat","value":3}
        ]}]})",
                                        "safe");
    const auto factors = recipe_effects(parts, {{"safe:part", 1}});
    REQUIRE(factors);
    auto facts = design_facts(
        "safe", "workshop",
        "$TYPE_FACTORY\n$PRODUCTION wood 4\n$PRODUCTION wood 5\n$PRODUCTION steel 0\n"
        "$PRODUCTION boards 7x\n$CONSUMPTION water 2\n$CONSUMPTION_PER_SECOND water 3\n"
        "$CONSUMPTION oil 5\n$CONSUMPTION_PER_SECOND fuel 3\n"
        "$PRODUCTION waste_steel 4\n$STORAGE_EXPORT_SPECIAL RESOURCE_TRANSPORT_GRAVEL 4 waste_steel\n");
    auto ambiguous = design_facts("ambiguous", "workshop",
                                  "$TYPE_FACTORY\n$PRODUCTION waste_steel 4\n"
                                  "$STORAGE_EXPORT_SPECIAL RESOURCE_TRANSPORT_GRAVEL 4 waste_steel\n"
                                  "$STORAGE_EXPORT_SPECIAL RESOURCE_TRANSPORT_WASTE 4 waste_steel\n");
    publish_selectors({}, {{"safe", facts}, {"ambiguous", ambiguous}});
    CHECK(factors->factor("safe", "wood", false) == 1);
    CHECK(factors->factor("safe", "steel", false) == 1);
    CHECK(factors->factor("safe", "boards", false) == 1);
    CHECK(factors->factor("safe", "unknown", false) == 1);
    CHECK(factors->factor("safe", "water", true) == 1);
    CHECK(factors->factor("safe", "oil", true) == Approx(.8));
    CHECK(factors->factor("safe", "fuel", true) == Approx(2));
    CHECK(factors->factor("safe", "waste_steel", false) == Approx(2.25));
    CHECK(factors->factor("ambiguous", "waste_steel", false) == Approx(1.5));
    CHECK(factors->factor("missing", "waste_steel", false) == 1);
    // Refresh from a new publication. A second design must never inherit the first coefficient.
    publish_selectors({},
                      {{"safe", design_facts("safe", "workshop", "$TYPE_FACTORY\n$PRODUCTION wood 1\n")}});
    CHECK(factors->factor("safe", "wood", false) == Approx(3));
    publish_selectors({}, {});
}
} // namespace
