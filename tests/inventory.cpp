#include "inventory.hpp"
#include "equipment.hpp"
#include "profile_cache.hpp"

#include <catch2/catch_test_macros.hpp>
#include <limits>
#include <stdexcept>
#include <utility>

namespace {
using namespace mbf;

MbfEquipment module(const char* id, const char* category = "base:drive", std::uint32_t slots = 1) {
    return {sizeof(MbfEquipment), id, category, slots};
}

TEST_CASE("A shared profile separates installation permission from capacity extension") {
    SlotProfile profile;
    REQUIRE_FALSE(profile.define("extra", "base:drive", {5}));
    REQUIRE(profile.define("base", "base:drive", {2, true, {}, {"addon"}}));
    REQUIRE_FALSE(profile.define("base", "base:drive", {99}));
    REQUIRE_FALSE(profile.extend("extra", "base:drive", 1));
    REQUIRE_FALSE(profile.extend("addon", "base:drive", 0));
    REQUIRE_FALSE(profile.extend("addon", "base:drive", std::numeric_limits<std::uint32_t>::max()));
    REQUIRE(profile.find("base:drive")->capacity == 2);
    REQUIRE(profile.extend("addon", "base:drive", 2));
    REQUIRE(profile.extend("base", "base:drive", 1));
    REQUIRE(profile.find("base:drive")->capacity == 5);
    REQUIRE(profile.define("base", "base:control", {2, false, {"addon"}}));
    Catalog catalog;
    REQUIRE(catalog.add(module("extra:engine", "base:drive", 3)));
    REQUIRE(catalog.add(module("extra:meter", "base:control")));
    REQUIRE(catalog.add(module("addon:meter", "base:control")));
    Inventory inventory;
    REQUIRE(inventory.install(profile, catalog, {}, "extra:engine").allowed());
    REQUIRE(inventory.preview(profile, catalog, {}, "extra:engine").reason == Reason::insufficient_space);
    REQUIRE(inventory.install(profile, catalog, {}, "extra:meter").reason == Reason::incompatible);
    REQUIRE(inventory.install(profile, catalog, {}, "addon:meter").allowed());
    REQUIRE(inventory.occupied("base:drive") == 3);
    REQUIRE(inventory.occupied("base:control") == 1);
}

TEST_CASE("The catalog copies v1 records and rejects invalid definitions") {
    Catalog catalog;
    const auto& api = equipment_service();
    const auto input = module("base:drive_a", "base:drive", 2);
    REQUIRE(api.registerEquipment(&input) == MBF_OK);
    REQUIRE(catalog.add(*api.findEquipment("base:drive_a")));
    REQUIRE_FALSE(catalog.add(module("base:drive_a")));
    REQUIRE(catalog.find("base:drive_a")->slots == 2);
    REQUIRE_FALSE(catalog.add(module("broken")));
    REQUIRE_FALSE(catalog.add(module("base:drive_b", nullptr)));
    REQUIRE_FALSE(catalog.add(module("base:drive_c", "base:drive", 0)));
    Rules rules;
    rules.operation.push_back({"Missing condition", {}});
    REQUIRE_FALSE(catalog.add(module("base:drive_d"), rules));
    REQUIRE_THROWS_AS(quantity_in("invalid", 1, 2), std::invalid_argument);
    REQUIRE_THROWS_AS(property_in("weight", 5, 1), std::invalid_argument);
}

TEST_CASE("Installation rechecks the current building and leaves a rejected replacement unchanged") {
    SlotProfile profile;
    REQUIRE(profile.define("base", "base:drive", {2}));
    Catalog catalog;
    REQUIRE(catalog.add(module("base:old", "base:drive", 2)));
    Rules rules;
    rules.installation.push_back({"Research or trial required",
                                  all_of({property_in("size", 2, 4),
                                          any_of({property_in("research", 1, 1), property_in("trial", 1, 1)}),
                                          negate(property_in("blocked", 1, 1))})});
    REQUIRE(catalog.add(module("base:new", "base:drive", 2), rules));
    Inventory inventory;
    const auto old = inventory.install(profile, catalog, {}, "base:old");
    REQUIRE(old.allowed());
    const auto original = inventory.records();
    Properties facts{{"size", 3}, {"trial", 1}};
    REQUIRE(inventory.preview(profile, catalog, facts, "base:new", old.serial).allowed());
    facts["blocked"] = 1;
    const auto failed = inventory.install(profile, catalog, facts, "base:new", old.serial);
    REQUIRE(failed.reason == Reason::unmet_requirement);
    REQUIRE(failed.detail == "Research or trial required");
    REQUIRE(inventory.records() == original);
    REQUIRE(inventory.last_serial() == old.serial);
    facts.erase("blocked");
    const auto installed = inventory.install(profile, catalog, facts, "base:new", old.serial);
    REQUIRE(installed.allowed());
    REQUIRE(installed.serial > old.serial);
    REQUIRE_FALSE(inventory.remove(old.serial));
    REQUIRE(inventory.records().size() == 1);
    REQUIRE(inventory.operation(profile, catalog, {}, installed.serial).allowed());
    REQUIRE(inventory.install(profile, catalog, facts, "base:new", old.serial).reason ==
            Reason::unknown_instance);
}

TEST_CASE("Cross-category exclusions work in both directions and ignore registration order") {
    SlotProfile profile;
    REQUIRE(profile.define("base", "base:drive", {4, true}));
    REQUIRE(profile.define("base", "base:power", {2, true}));
    for (bool reverse : {true, false}) {
        Catalog catalog;
        Rules first;
        first.excludes.insert("extra:power");
        first.exclusive_group = "base:exclusive";
        Rules second;
        second.exclusive_group = "base:exclusive";
        if (reverse) {
            REQUIRE(catalog.add(module("extra:power", "base:power")));
        }
        REQUIRE(catalog.add(module("base:drive"), first));
        REQUIRE(catalog.add(module("extra:alternative", "base:power"), second));
        if (!reverse) {
            REQUIRE(catalog.add(module("extra:power", "base:power")));
        }
        Inventory inventory;
        const auto drive = inventory.install(profile, catalog, {}, "base:drive");
        REQUIRE(drive.allowed());
        REQUIRE(inventory.install(profile, catalog, {}, "extra:alternative").reason == Reason::conflict);
        REQUIRE(inventory.install(profile, catalog, {}, "extra:power").reason == Reason::conflict);
        REQUIRE(inventory.remove(drive.serial));
        REQUIRE(inventory.install(profile, catalog, {}, "extra:power").allowed());
        REQUIRE(inventory.install(profile, catalog, {}, "base:drive").reason == Reason::conflict);
        REQUIRE(inventory.records().size() == 1);
    }
}

TEST_CASE("The operating check preserves slots and condition when a dependency is absent") {
    SlotProfile profile;
    REQUIRE(profile.define("base", "base:drive", {4}));
    Catalog catalog;
    Rules controls;
    controls.limit = 1;
    controls.operation.push_back({"No primary drive", quantity_in("base:drive", 1, 2)});
    controls.operation.push_back({"No power", property_in("power", .5, 1)});
    REQUIRE(catalog.add(module("base:control"), controls));
    REQUIRE(catalog.add(module("base:drive")));
    Properties facts{{"power", 1}};
    Inventory inventory;
    const auto control = inventory.install(profile, catalog, {}, "base:control");
    REQUIRE(control.allowed());
    REQUIRE(inventory.install(profile, catalog, {}, "base:control").reason == Reason::quantity_limit);
    REQUIRE(inventory.operation(profile, catalog, facts, control.serial).detail == "No primary drive");
    const auto drive = inventory.install(profile, catalog, {}, "base:drive");
    REQUIRE(drive.allowed());
    const auto saved = inventory.records();
    REQUIRE(inventory.operation(profile, catalog, facts, control.serial).allowed());
    REQUIRE(inventory.operation(profile, catalog, {}, control.serial).detail == "No power");
    REQUIRE(inventory.records() == saved);
    REQUIRE(inventory.operation(profile, catalog, facts, control.serial).allowed());
    REQUIRE(inventory.remove(drive.serial));
    REQUIRE_FALSE(inventory.operation(profile, catalog, facts, control.serial).allowed());
    REQUIRE(inventory.occupied("base:drive") == 1);
}

TEST_CASE("A missing definition preserves its record until compatible recovery or manual removal") {
    const Installed item{7, "extra:drive", "base:drive", 2, "Old motor", .65, "mode=3", "payload"};
    Inventory inventory({item}, 11);
    SlotProfile profile;
    REQUIRE(profile.define("base", "base:drive", {2, true}));
    Catalog catalog;
    REQUIRE(catalog.add(module("base:small")));
    REQUIRE(inventory.operation(profile, catalog, {}, 7).reason == Reason::missing_definition);
    REQUIRE(inventory.install(profile, catalog, {}, "base:small").reason == Reason::insufficient_space);
    Catalog wrong;
    REQUIRE(wrong.add(module("extra:drive")));
    REQUIRE(inventory.operation(profile, wrong, {}, 7).reason == Reason::incompatible);
    Rules rules;
    rules.operation.push_back({"No permission", property_in("enabled", 1, 1)});
    REQUIRE(catalog.add(module("extra:drive", "base:drive", 2), rules));
    REQUIRE(inventory.operation(profile, catalog, {}, 7).reason == Reason::unmet_requirement);
    REQUIRE(inventory.operation(profile, catalog, {{"enabled", 1}}, 7).allowed());
    REQUIRE(inventory.records().front() == item);
    REQUIRE(inventory.remove(7));
    REQUIRE(inventory.occupied("base:drive") == 0);
    REQUIRE(inventory.install(profile, catalog, {}, "base:small").serial == 12);
    REQUIRE(inventory.operation(profile, catalog, {}, 7).reason == Reason::unknown_instance);
}

TEST_CASE("Invalid saved records and custom checks cannot create equipment") {
    Installed item{1, "base:engine", "base:drive", 1};
    REQUIRE_THROWS_AS(Inventory({item}, 0), std::invalid_argument);
    REQUIRE_THROWS_AS(Inventory({item, item}, 1), std::invalid_argument);
    item.condition = std::numeric_limits<double>::quiet_NaN();
    REQUIRE_THROWS_AS(Inventory({item}, 1), std::invalid_argument);
    item.condition = .75;
    item.slots = std::numeric_limits<std::uint32_t>::max();
    auto other = item;
    other.serial = 2;
    REQUIRE_THROWS_AS(Inventory({item, other}, 2), std::invalid_argument);
    SlotProfile profile;
    REQUIRE(profile.define("base", "base:drive", {2}));
    Catalog catalog;
    Rules rules;
    rules.installation.push_back(
        {"Check failed", [](const Conditions&) -> bool { throw std::runtime_error("Unavailable"); }});
    REQUIRE(catalog.add(module("base:bad"), rules));
    Inventory inventory;
    REQUIRE(inventory.install(profile, catalog, {}, "base:bad").reason == Reason::invalid_check);
    REQUIRE(inventory.records().empty());
    Inventory exhausted({}, std::numeric_limits<InstanceId>::max());
    REQUIRE(exhausted.install(profile, catalog, {}, "base:bad").reason == Reason::id_exhausted);
}
TEST_CASE("Slot profiles depend only on declared properties and the building definition") {
    int builds = 0;
    ProfileCache profiles({"size", "upgrade", "material"}, [&](const BuildingProfile& building) {
        ++builds;
        REQUIRE(building.type == "factory");
        REQUIRE_FALSE(building.properties.contains("power"));
        const auto capacity = building.properties.at("size") == 3 ? 5u : 2u;
        SlotProfile profile;
        REQUIRE(profile.define("base", "base:drive", {capacity}));
        if (building.properties.contains("upgrade") && building.properties.at("upgrade") == 1) {
            REQUIRE(profile.extend("base", "base:drive", 2));
        }
        return profile;
    });
    BuildingProfile building{"factory", "local_a", {{"size", 3}, {"material", 1}}};
    const auto original = profiles.resolve(building);
    REQUIRE(original->find("base:drive")->capacity == 5);
    building.properties["power"] = 0;
    REQUIRE(profiles.resolve(building) == original);
    building.properties["upgrade"] = 1;
    const auto improved = profiles.resolve(building);
    REQUIRE(improved->find("base:drive")->capacity == 7);
    REQUIRE(builds == 2);
    building.definition = "local_b";
    const auto different = profiles.resolve(building);
    REQUIRE(different != improved);
    profiles.invalidate("local_a");
    REQUIRE(profiles.resolve(building) == different);
    building.definition = "local_a";
    REQUIRE(profiles.resolve(building) != improved);
    REQUIRE(builds == 4);
    profiles.clear();
    REQUIRE(profiles.resolve(building)->find("base:drive")->capacity == 7);
    REQUIRE(builds == 5);
    building.properties["size"] = std::numeric_limits<double>::quiet_NaN();
    REQUIRE_THROWS_AS(profiles.resolve(building), std::invalid_argument);
    REQUIRE(builds == 5);
    REQUIRE(original->find("base:drive")->capacity == 5);
}
} // namespace
