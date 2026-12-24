#include "building_identity.hpp"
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
