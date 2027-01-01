#include "building_identity.hpp"
#include "instance_identity.hpp"
#include <catch2/catch_test_macros.hpp>
#include <limits>

namespace {
using namespace mbf::save;
const BuildingIdentity plant{"100/200", "addon:plant", 0, "fixed-a", {}};
const BuildingIdentity pump{"90/80", "addon:pump", 120, "", std::numeric_limits<std::uint64_t>::max()};
const Identities saved{{"first", plant}, {"second", pump}};

TEST_CASE("Session handles can change or swap on reload") {
    REQUIRE(match_buildings(saved, {{7, plant}, {12, pump}}) == Matches{{"first", 7}, {"second", 12}});
    REQUIRE(match_buildings(saved, {{12, plant}, {7, pump}}) == Matches{{"first", 12}, {"second", 7}});
    REQUIRE(match_buildings(saved, {{99, plant}, {2, pump}}) == Matches{{"first", 99}, {"second", 2}});
    REQUIRE_THROWS(match_buildings(saved, {{99, plant}}));
    REQUIRE_THROWS(match_buildings(saved, {{99, plant}, {1, plant}, {2, pump}}));
    REQUIRE_THROWS(match_buildings(saved, {{99, plant}, {1, pump}, {2, pump}}));
}

TEST_CASE("A permanent identifier needs independent corroboration and cannot fall back on conflict") {
    auto before = plant;
    before.site_sequence = 71;
    auto after = before;
    SECTION("Rebuilt at the same site on the same day") {
        after.permanent = "fixed-b";
    }
    SECTION("Missing permanent ID") {
        after.permanent.clear();
    }
    SECTION("Changed construction order") {
        after.site_sequence = 72;
    }
    SECTION("Different site") {
        after.location = "101/200";
    }
    SECTION("Different type") {
        after.type = "addon:other";
    }
    SECTION("Later day") {
        after.day = 1;
    }
    SECTION("Missing day") {
        after.day.reset();
    }
    SECTION("Missing sequence") {
        after.site_sequence.reset();
    }
    REQUIRE_THROWS(match_buildings({{"first", before}}, {{7, after}}));
}

TEST_CASE("Fallback requires evidence which distinguishes same-day replacement") {
    auto after = pump;
    after.site_sequence = 1;
    REQUIRE_THROWS(match_buildings({{"second", pump}}, {{8, after}}));
    after.site_sequence.reset();
    REQUIRE_THROWS(match_buildings({{"second", after}}, {{8, after}}));
    REQUIRE_THROWS(validate_saved_identities({{"second", after}}));
    after.site_sequence = 0;
    after.day.reset();
    REQUIRE(match_buildings({{"second", after}}, {{8, after}}) == Matches{{"second", 8}});
    auto upgraded = after;
    upgraded.permanent = "generated";
    REQUIRE_THROWS(match_buildings({{"a", after}, {"b", upgraded}}, {{8, upgraded}}));
}

TEST_CASE("A versioned building payload keeps each inventory with its own identity") {
    BuildingState state{
        saved,
        {{"first", mbf::Inventory({{11, "a:item", "a:slot", 1, "Item", 0.3, "set", "opaque"}}, 12)},
         {"second", mbf::Inventory{}}}};
    const auto encoded = encode_buildings(state);
    const auto restored = decode_buildings(encoded);
    REQUIRE(restored.identities == saved);
    REQUIRE(restored.equipment.at("first").records() == state.equipment.at("first").records());
    REQUIRE(restored.equipment.at("first").last_serial() == 12);
    REQUIRE(restored.equipment.at("second").records().empty());
    REQUIRE(encode_buildings(restored) == encoded);
    REQUIRE_THROWS(decode_buildings(encode_equipment(state.equipment)));
    for (std::size_t n = 0; n < encoded.size(); ++n) {
        REQUIRE_THROWS(decode_buildings(encoded.substr(0, n)));
    }
}

TEST_CASE("Inconsistent records cannot be staged") {
    BuildingState state{saved, {{"first", {}}, {"second", {}}}};
    SECTION("Missing keyed inventory") {
        state.equipment.erase("first");
    }
    SECTION("Mismatched keys") {
        state.equipment.erase("first");
        state.equipment["extra"] = {};
    }
    SECTION("Duplicate permanent ID") {
        state.identities["second"].permanent = plant.permanent;
    }
    SECTION("Duplicate site sequence") {
        state.identities["first"] = pump;
    }
    SECTION("Weak identity") {
        state.identities["second"].site_sequence.reset();
    }
    REQUIRE_THROWS(encode_buildings(state));
}
} // namespace

namespace {
using mbf::save::InstanceTable;
const std::string firstNative = "unit|70|9|1065353216|0|1120403456|0|1128792064";
const std::string secondNative = "unit|70|10|1065353216|0|0|0|1128792064";
const std::string newIndex = "unit|70|15|1065353216|0|1120403456|0|1128792064";

// This fixture is part of the save contract. Keep its bytes when adding later formats.
const std::string instanceFixture = "MBFA1 a 2\n"
                                    "unit|70|10|1065353216|0|0|0|1128792064#a\n"
                                    "unit|70|9|1065353216|0|1120403456|0|1128792064#1\n";

TEST_CASE("Recovery separates missing and ambiguous identities without reusing serials") {
    InstanceTable instances;
    InstanceTable::Unmatched missing;
    InstanceTable::Live live{{secondNative, 42}};
    SECTION("Ambiguous new indices") {
        live.emplace(newIndex, 123);
        live.emplace("unit|70|16|1065353216|0|1120403456|0|1128792064", 124);
    }
    SECTION("Missing building") {}
    CHECK_THROWS(instances.restore(instanceFixture, live));
    const auto remap = instances.restore(instanceFixture, live, &missing);
    REQUIRE(missing == InstanceTable::Unmatched{firstNative + "#1"});
    CHECK(remap.at(secondNative + "#a") == secondNative + "#a");
    CHECK(instances.lifetime(firstNative, 456) == firstNative + "#b");
    CHECK_THROWS(instances.restore(instanceFixture + "extra", live, &missing));
    CHECK(instances.current(secondNative + "#a"));
}

TEST_CASE("Two previous owners cannot claim the same renumbered building") {
    InstanceTable instances;
    InstanceTable::Unmatched missing;
    const auto owners = "MBFA1 a 3\n" + firstNative + "#1\n" + newIndex + "#2\n" + secondNative + "#a\n";
    const auto remap = instances.restore(
        owners, {{secondNative, 42}, {"unit|70|16|1065353216|0|1120403456|0|1128792064", 123}}, &missing);
    CHECK(missing.size() == 2);
    CHECK(remap.size() == 1);
    CHECK(remap.at(secondNative + "#a") == secondNative + "#a");
}

TEST_CASE("A quick lifetime lookup requires an exact live building") {
    InstanceTable instances;
    InstanceTable::Placement pose{1065353216, 0, 1120403456, 0, 1128792064};
    const auto key = instances.lifetime(firstNative, 42);
    CHECK(instances.known_anchor(9, 42, "unit", 70, pose) == key);
    CHECK(instances.matches_anchor(9, 42, "unit", 70, pose, key));
    CHECK_FALSE(instances.matches_anchor(9, 42, "unit", 70, pose, "obsolete"));
    CHECK_FALSE(instances.matches_anchor(9, 43, "unit", 70, pose, key));
    CHECK(instances.known_anchor(9, 43, "unit", 70, pose).empty());
    CHECK(instances.known_anchor(9, 42, "unit", 71, pose).empty());
    CHECK(instances.known_anchor(9, 42, "uni", 70, pose).empty());
    CHECK(instances.known_anchor(15, 42, "unit", 70, pose).empty());
    for (auto& bits : pose) {
        bits ^= 1;
        CHECK(instances.known_anchor(9, 42, "unit", 70, pose).empty());
        bits ^= 1;
    }
    REQUIRE(instances.forget(42));
    CHECK(instances.known_anchor(9, 42, "unit", 70, pose).empty());
    CHECK(instances.lifetime(firstNative, 42) != key);
    instances.clear();
    CHECK(instances.known_anchor(9, 42, "unit", 70, pose).empty());
    instances.restore(instanceFixture, {{firstNative, 81}, {secondNative, 42}});
    CHECK(instances.known_anchor(9, 81, "unit", 70, pose) == firstNative + "#1");
    CHECK(instances.known_anchor(9, 42, "unit", 70, pose).empty());
}

TEST_CASE("A building keeps its instance serial through a restart and an index change") {
    InstanceTable instances;
    const InstanceTable::Live after{{firstNative, 42}, {secondNative, 47}};
    const auto exact = instances.restore(instanceFixture, after);
    CHECK(exact.at(firstNative + "#1") == firstNative + "#1");
    CHECK(exact.at(secondNative + "#a") == secondNative + "#a");
    CHECK(instances.capture(after) == instanceFixture);
    const InstanceTable::Live moved{{newIndex, 123}, {secondNative, 456}};
    const auto remap = instances.restore(instanceFixture, moved);
    CHECK(remap.at(firstNative + "#1") == newIndex + "#1");
    CHECK(remap.at(secondNative + "#a") == secondNative + "#a");
    CHECK(instances.anchor(newIndex, 123) == newIndex + "#1");
    CHECK(instances.anchor(secondNative, 456) == secondNative + "#a");
    const auto upgraded = instances.capture(moved);
    instances.clear();
    const auto stable = instances.restore(upgraded, moved);
    CHECK(stable.at(newIndex + "#1") == newIndex + "#1");
    CHECK(instances.capture(moved) == upgraded);
}

TEST_CASE("A missing identity table cannot create new serials") {
    InstanceTable instances;
    CHECK_THROWS(instances.restore({}, {{newIndex, 7}}));
    CHECK_THROWS(InstanceTable::empty_manifest({}));
}

TEST_CASE("An observed replacement retires its instance serial even on the same day") {
    InstanceTable instances;
    const InstanceTable::Live live{{firstNative, 20}, {secondNative, 21}};
    CHECK(instances.anchor(firstNative, 20) == firstNative + "#1");
    instances.observe(live);
    CHECK(instances.anchor(firstNative, 20) == firstNative + "#1");
    CHECK(instances.anchor(firstNative, 22) == firstNative + "#2");
    instances.observe(live);
    CHECK(instances.anchor(firstNative, 20) == firstNative + "#3");
    instances.observe({});
    CHECK(instances.anchor(firstNative, 20) == firstNative + "#4");
    CHECK(instances.take_retirements());
    CHECK_FALSE(instances.take_retirements());
    instances.forget(20);
    CHECK(instances.take_retirements());
    CHECK(instances.anchor(firstNative, 20) == firstNative + "#5");
    // Reuse of the same address for a different native index retires its previous key.
    CHECK(instances.anchor(secondNative, 20) == secondNative + "#6");
    CHECK(instances.anchor(firstNative, 20) == firstNative + "#7");
    instances.observe({});
    const auto vacant = instances.capture({});
    CHECK(vacant == "MBFA1 7 0\n");
    CHECK(InstanceTable::empty_manifest(vacant));
    instances.clear();
    CHECK(instances.restore(vacant, live).empty());
    CHECK(instances.anchor(firstNative, 20) == firstNative + "#8");
}

TEST_CASE("A bad manifest cannot change the active instance table") {
    InstanceTable instances;
    const InstanceTable::Live live{{firstNative, 1}, {secondNative, 2}};
    instances.restore(instanceFixture, live);
    for (std::size_t n = 1; n < instanceFixture.size(); ++n)
        REQUIRE_THROWS(instances.restore(instanceFixture.substr(0, n), live));
    REQUIRE_THROWS(instances.restore(instanceFixture + "extra", live));
    REQUIRE_THROWS(instances.restore("MBFA2 0 0\n", live));
    REQUIRE_THROWS(instances.restore("MBFA1 1 1\n" + firstNative + "#0\n", live));
    REQUIRE_THROWS(instances.restore("MBFA1 1 1\n" + firstNative + "#2\n", live));
    REQUIRE_THROWS(instances.restore("MBFA1 2 2\n" + firstNative + "#1\n" + secondNative + "#1\n", live));
    REQUIRE_THROWS(instances.restore("MBFA1 2 2\n" + firstNative + "#1\n" + firstNative + "#2\n", live));
    REQUIRE_THROWS(instances.restore("MBFA1 1 1\nunit|70|9#1\n", live));
    REQUIRE_THROWS(instances.restore(instanceFixture, {{firstNative, 10}, {secondNative, 10}}));
    REQUIRE_THROWS(instances.restore(instanceFixture, {{firstNative, 10}, {secondNative, 0}}));
    REQUIRE_THROWS(instances.restore(instanceFixture, {{firstNative, 10}}));
    REQUIRE_THROWS(instances.restore(
        instanceFixture,
        {{newIndex, 11}, {secondNative, 12}, {"unit|70|13|1065353216|0|1120403456|0|1128792064", 13}}));
    REQUIRE_THROWS(instances.restore(instanceFixture,
                                     {{"unit|70|9|0|0|1120403456|0|1128792064", 12}, {secondNative, 10}}));
    REQUIRE_THROWS(instances.restore(
        instanceFixture, {{"other|70|9|1065353216|0|1120403456|0|1128792064", 12}, {secondNative, 10}}));
    REQUIRE_THROWS(instances.capture({{firstNative, 10}, {secondNative, 10}}));
    REQUIRE_THROWS(instances.capture({{firstNative, 0}, {secondNative, 10}}));
    CHECK(instances.capture(live) == instanceFixture);
}

TEST_CASE("The instance counter cannot wrap around and reuse a retired number") {
    InstanceTable instances;
    const auto full = "MBFA1 ffffffffffffffff 1\n" + firstNative + "#ffffffffffffffff\n";
    instances.restore(full, {{firstNative, 1}});
    REQUIRE_THROWS(instances.anchor(firstNative, 2));
    REQUIRE_THROWS(instances.anchor(secondNative, 3));
    CHECK(instances.capture({{firstNative, 1}}) == full);
}

TEST_CASE("Two live buildings can share a temporary index before the next save") {
    InstanceTable instances;
    const auto first = instances.lifetime(firstNative, 1);
    const auto other = instances.lifetime("unit|70|9|1065353216|0|0|0|1128792064", 2);
    CHECK(instances.lifetime(newIndex, 1) == first);
    CHECK(instances.lifetime(secondNative, 2) == other);
    CHECK(instances.pointer_for(first) == 1);
    CHECK(instances.pointer_for(other) == 2);
    InstanceTable::Remap keys;
    const InstanceTable::Live live{{newIndex, 1}, {secondNative, 2}};
    const auto stored = instances.capture(live, &keys);
    CHECK(keys.at(first) == newIndex + "#1");
    CHECK(keys.at(other) == secondNative + "#2");
    CHECK(instances.current(first));
    CHECK(instances.current(other));
    InstanceTable restored;
    const auto mapping = restored.restore(stored, live);
    CHECK(mapping.at(keys.at(first)) == newIndex + "#1");
    CHECK(mapping.at(keys.at(other)) == secondNative + "#2");
    instances.forget(1);
    CHECK_FALSE(instances.current(first));
    CHECK(instances.lifetime(firstNative, 1) != first);
    CHECK(instances.current(other));
    CHECK(instances.lifetime("unit|70|10|0|0|0|0|1128792064", 2) != other);
    CHECK_FALSE(instances.current(other));
}

TEST_CASE("A serial query and a scan cannot assign a new instance") {
    InstanceTable instances;
    CHECK(instances.serial(firstNative, 15) == 0);
    instances.restore(instanceFixture, {{firstNative, 15}, {secondNative, 21}});
    CHECK(instances.serial(firstNative, 15) == 1);
    CHECK(instances.serial(secondNative, 21) == 10);
    CHECK(instances.serial(firstNative, 21) == 0);
    CHECK(instances.serial(firstNative, 42) == 0);
    unsigned calls{};
    instances.prune([&](std::uint32_t index, std::uintptr_t pointer) {
        ++calls;
        return index == 10 && pointer == 21;
    });
    CHECK(calls == 2);
    CHECK(instances.serial(firstNative, 15) == 0);
    CHECK(instances.serial(secondNative, 21) == 10);
    CHECK(instances.anchor(firstNative, 15) == firstNative + "#b");
}

TEST_CASE("A bounded lifetime check resumes after removal and remembers a moved object") {
    InstanceTable instances;
    const InstanceTable::Live live{{firstNative, 15}, {secondNative, 21}};
    instances.restore(instanceFixture, live);
    unsigned calls{};
    CHECK(instances.prune(
        [&](std::uint32_t& hint, std::uintptr_t pointer) {
            ++calls;
            CHECK(pointer == 15);
            hint = 27;
            return true;
        },
        1));
    CHECK(calls == 1);
    std::uint32_t hint{};
    CHECK(instances.pointer_for(firstNative + "#1", &hint) == 15);
    CHECK(hint == 27);
    CHECK(instances.forget(15));
    CHECK(instances.prune([](std::uint32_t, std::uintptr_t) { return std::nullopt; }, 1));
    CHECK_FALSE(instances.prune(
        [&](std::uint32_t index, std::uintptr_t pointer) {
            ++calls;
            CHECK(index == 10);
            CHECK(pointer == 21);
            return false;
        },
        1));
    CHECK(calls == 2);
    const auto retired = instances.take_retirements();
    CHECK_FALSE(retired.all);
    REQUIRE(retired.sites.size() == 2);
    CHECK(retired.sites[0].asset == "unit");
    CHECK(retired.sites[0].placement[2] == 1120403456);
    CHECK(retired.sites[1].placement[2] == 0);
    CHECK_FALSE(instances.take_retirements());
    instances.restore(instanceFixture, live);
    CHECK(instances.prune([](std::uint32_t, std::uintptr_t) { return false; }, 1));
    instances.restore(instanceFixture, live);
    CHECK(instances.prune([](std::uint32_t, std::uintptr_t) { return true; }, 1));
    CHECK_FALSE(instances.take_retirements());
    CHECK(instances.capture(live) == instanceFixture);
}

TEST_CASE("A stale scan cannot retire a replacement or a restored instance") {
    InstanceTable instances;
    const InstanceTable::Live live{{firstNative, 15}, {secondNative, 21}};
    instances.restore(instanceFixture, live);
    SECTION("Scan stops before it can verify all entries") {
        REQUIRE_THROWS(instances.prune([](std::uint32_t index, std::uintptr_t) {
            if (index == 10)
                throw std::runtime_error("Scan failed");
            return false;
        }));
        CHECK(instances.capture(live) == instanceFixture);
    }
    SECTION("World changed during the scan") {
        instances.prune([&](std::uint32_t index, std::uintptr_t) {
            if (index == 10)
                instances.restore(instanceFixture, live);
            return false;
        });
        CHECK(instances.capture(live) == instanceFixture);
    }
    SECTION("An index and address were reused during the scan") {
        instances.prune([&](std::uint32_t index, std::uintptr_t pointer) {
            if (index == 9) {
                instances.forget(pointer);
                instances.anchor(firstNative, pointer);
            }
            return false;
        });
        CHECK(instances.serial(firstNative, 15) == 11);
        CHECK(instances.serial(secondNative, 21) == 0);
    }
}
} // namespace
