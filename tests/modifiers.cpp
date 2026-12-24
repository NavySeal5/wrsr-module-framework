#include "modifiers.hpp"
#include <algorithm>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace {
using namespace mbf;
using Catch::Approx;

Catalog make_catalog(bool reverse = false) {
    Catalog catalog;
    Rules controls;
    controls.operation.push_back({"Power required", property_in("power", 1, 1)});
    const MbfEquipment motor{sizeof(MbfEquipment), "other:motor", "core:machine", 2};
    const MbfEquipment panel{sizeof(MbfEquipment), "core:panel", "core:machine", 1};
    if (reverse) {
        REQUIRE(catalog.add(motor));
    }
    REQUIRE(catalog.add(panel, controls));
    if (!reverse) {
        REQUIRE(catalog.add(motor));
    }
    return catalog;
}

Modifier motor(std::string group, double value) {
    return {"other", "other:" + group, "other:motor", "core:work", "core:" + group, value};
}
Modifier panel(std::string group, double value) {
    return {"core", "core:" + group, "core:panel", "core:work", "core:" + group, value};
}

PropertyCache make_cache(const PropertyDefinition& property, const std::vector<Modifier>& modifiers,
                         bool reverse = false) {
    return PropertyCache(std::make_shared<const ModifierPlan>(
        make_catalog(reverse), std::vector<PropertyDefinition>{property}, modifiers));
}

TEST_CASE("The property owner sets group order independent of registration and installation order") {
    const PropertyDefinition property{"core",
                                      "core:work",
                                      {{"core:raw", Stacking::flat},
                                       {"core:add", Stacking::additive_percentage},
                                       {"core:multiply", Stacking::multiplicative_percentage}}};
    std::vector<Modifier> effects{panel("multiply", .2), motor("multiply", -.1), motor("raw", 5),
                                  panel("add", .3), motor("add", .1)};
    const Quantities active{{"core:panel", 1}, {"other:motor", 2}};
    auto expected = make_cache(property, effects).resolve("core:work", 90, active);
    REQUIRE(expected.value == Approx(100 * 1.5 * 1.2 * .9 * .9));
    REQUIRE(expected.groups.size() == 3);
    REQUIRE(expected.groups[0].before == 90);
    REQUIRE(expected.groups[0].after == 100);
    REQUIRE(expected.groups[1].after == 150);
    REQUIRE(expected.groups[2].contributions == 3);
    REQUIRE_FALSE(expected.limited);
    const auto by_id = [](const auto& a, const auto& b) { return a.id < b.id; };
    std::sort(effects.begin(), effects.end(), by_id);
    int order = 0;
    do {
        auto cache = make_cache(property, effects, order++ % 2 == 0);
        REQUIRE(cache.resolve("core:work", 90, active) == expected);
    } while (std::next_permutation(effects.begin(), effects.end(), by_id));
    REQUIRE(order == 120);
    auto reversed = property;
    std::reverse(reversed.groups.begin(), reversed.groups.end());
    auto cache = make_cache(reversed, effects);
    REQUIRE(cache.resolve("core:work", 90, active).value == Approx(90 * 1.2 * .9 * .9 * 1.5 + 10));
}

TEST_CASE("Diminishing effects and strongest absolute values use stable ties") {
    const PropertyDefinition property{
        "core", "core:work", {{"core:best", Stacking::strongest}, {"core:tail", Stacking::diminishing, .5}}};
    auto cache =
        make_cache(property, {motor("best", -10), panel("best", 10), panel("tail", 8), motor("tail", 4)});
    const auto& answer = cache.resolve("core:work", 0, {{"other:motor", 2}, {"core:panel", 1}});
    REQUIRE(answer.groups[0].after == 10);
    REQUIRE(answer.value == Approx(10 + 8 + 4 * .5 + 4 * .25));
    REQUIRE(cache.resolve("core:work", 0, {{"other:motor", 1}}).value == -6);
}

TEST_CASE("Lower and upper bounds belong to the defined property and group") {
    const PropertyDefinition property{
        "core", "core:work", {{"core:floor", Stacking::minimum}, {"core:ceiling", Stacking::maximum}}, 1, 15};
    auto cache = make_cache(
        property, {motor("floor", 5), panel("floor", 7), panel("ceiling", 21), motor("ceiling", 20)});
    const Quantities active{{"core:panel", 1}, {"other:motor", 2}};
    REQUIRE(cache.resolve("core:work", 0, active).value == 7);
    const auto& high = cache.resolve("core:work", 120, active);
    REQUIRE(high.groups.back().after == 20);
    REQUIRE(high.limited);
    REQUIRE(high.value == 15);
    REQUIRE(cache.resolve("core:work", -10, {}).value == 1);
    REQUIRE(cache.resolve("core:work", 12, {}).groups.empty());
}

TEST_CASE("Only authorized overrides apply and conflicting overrides cannot depend on load order") {
    PropertyDefinition property{"core", "core:work", {{"core:fixed", Stacking::override_value}}};
    REQUIRE_THROWS_AS(make_cache(property, {motor("fixed", 80)}), std::invalid_argument);
    property.groups.front().allowed_mods.insert("other");
    auto cache = make_cache(property, {motor("fixed", 80)});
    REQUIRE(cache.resolve("core:work", 5, {{"other:motor", 2}}).value == 80);
    REQUIRE(cache.resolve("core:work", 5, {}).value == 5);
    REQUIRE_THROWS_AS(make_cache(property, {motor("fixed", 80), panel("fixed", 12)}), std::invalid_argument);
    REQUIRE_THROWS_AS(make_cache(property, {panel("fixed", 12), motor("fixed", 80)}), std::invalid_argument);
}

TEST_CASE("A custom calculation runs only when its base or equipment dependencies change") {
    int calls = 0;
    ModifierGroup group{"core:custom", Stacking::custom};
    group.calculate = [&](double value, std::span<const double> inputs) {
        ++calls;
        if (value == 2) {
            return std::numeric_limits<double>::quiet_NaN();
        }
        if (value == 4) {
            throw std::runtime_error("Unavailable function");
        }
        for (const double input : inputs) {
            value = value * 10 + input;
        }
        return value;
    };
    auto cache = make_cache({"core", "core:work", {group}}, {motor("custom", 3), panel("custom", 8)});
    Quantities active{{"core:panel", 1}, {"other:motor", 1}};
    REQUIRE(cache.resolve("core:work", 1, active).value == 183);
    active["unused:equipment"] = 4;
    REQUIRE(cache.resolve("core:work", 1, active).value == 183);
    REQUIRE(calls == 1);
    active["other:motor"] = 2;
    REQUIRE(cache.resolve("core:work", 1, active).value == 1833);
    REQUIRE(calls == 2);
    REQUIRE_THROWS_AS(cache.resolve("core:work", 2, active), std::invalid_argument);
    REQUIRE_THROWS_AS(cache.resolve("core:work", 4, active), std::runtime_error);
    REQUIRE(cache.resolve("core:work", 1, active).value == 1833);
    REQUIRE(calls == 4);
    cache.clear();
    REQUIRE(cache.resolve("core:work", 1, active).value == 1833);
    REQUIRE(calls == 5);
}

TEST_CASE("An inactive or unavailable item has no effects and retains its capacity") {
    const auto catalog = make_catalog();
    SlotProfile profile;
    REQUIRE(profile.define("core", "core:machine", {5, true}));
    Inventory inventory({{1, "missing:item", "core:machine", 1}}, 1);
    REQUIRE(inventory.install(profile, catalog, {}, "core:panel").allowed());
    REQUIRE(inventory.install(profile, catalog, {}, "other:motor").allowed());
    auto cache = make_cache({"core", "core:work", {{"core:add", Stacking::flat}}},
                            {motor("add", 10), panel("add", 5)});
    for (double power : {0., 1., 0., 1.}) {
        const auto active = active_equipment(inventory, profile, catalog, {{"power", power}});
        REQUIRE_FALSE(active.contains("missing:item"));
        REQUIRE(cache.resolve("core:work", 20, active).value == 30 + power * 5);
        REQUIRE(inventory.occupied("core:machine") == 4);
    }
}

TEST_CASE("Malformed declarations fail before publication and invalid values do not enter the cache") {
    const double inf = std::numeric_limits<double>::infinity();
    const PropertyDefinition property{"core", "core:work", {{"core:raw", Stacking::flat}}};
    const auto effect = motor("raw", 1);
    auto invalid = effect;
    invalid.owner = "other_mod";
    REQUIRE_THROWS_AS(make_cache(property, {invalid}), std::invalid_argument);
    REQUIRE_THROWS_AS(make_cache(property, {effect, effect}), std::invalid_argument);
    REQUIRE_THROWS_AS(make_cache(property, {motor("unknown", 1)}), std::invalid_argument);
    REQUIRE_THROWS_AS(make_cache(property, {motor("raw", inf)}), std::invalid_argument);
    REQUIRE_THROWS_AS(make_cache({"core", "other:work", {}}, {}), std::invalid_argument);
    REQUIRE_THROWS_AS(make_cache({"core", "core:work", {}, 2, 1}, {}), std::invalid_argument);
    REQUIRE_THROWS_AS(make_cache({"core", "core:work", {{"core:item", Stacking::custom}}}, {}),
                      std::invalid_argument);
    REQUIRE_THROWS_AS(make_cache({"core", "core:work", {{"core:item", Stacking::diminishing, 1.1}}}, {}),
                      std::invalid_argument);
    auto cache = make_cache(property, {motor("raw", std::numeric_limits<double>::max())});
    REQUIRE_THROWS_AS(cache.resolve("core:work", inf, {}), std::invalid_argument);
    REQUIRE_THROWS_AS(cache.resolve("core:work", 2, {{"other:motor", 2}}), std::invalid_argument);
    REQUIRE_THROWS_AS(cache.resolve("bad:key", 0, {}), std::invalid_argument);
    REQUIRE(cache.resolve("core:work", 50, {}).value == 50);
}
} // namespace
