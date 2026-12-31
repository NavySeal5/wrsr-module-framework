#include "native_storage.hpp"
#include "definitions.hpp"
#include "selectors.hpp"
#include <catch2/catch_test_macros.hpp>
#include <limits>

namespace {
using namespace mbf;
using namespace mbf::native::storage;
struct Fixture : SiteEffects {
    Fixture() {
        catalog = read_definitions(
            "parts.jsonc",
            R"({"version":1,"equipment":[{"id":"test:motor","category":"test:rack","slots":1}]})", "test");
        active = {{"test:motor", 1}};
    }
};
TEST_CASE("A frozen cargo snapshot keeps load and unload filters independent") {
    Fixture f;
    f.modifiers.push_back({"test",
                           "test:load",
                           "test:motor",
                           "mbf:loading_speed",
                           "mbf:additive",
                           .5,
                           false,
                           {"coal", {}, {}, {}}});
    f.modifiers.push_back(
        {"test", "test:unload", "test:motor", "mbf:unloading_speed", "mbf:additive", -.25, false, {}});
    const auto frozen = SiteEffects(f).freeze();
    CHECK(transfer_step(2, Direction::load, "coal", *frozen, 2) == 3);
    CHECK(transfer_step(2, Direction::load, "gravel", *frozen, 2) == 2);
    CHECK(transfer_step(4, Direction::unload, "coal", *frozen, 2) == 3);
    CHECK(transfer_step(2, static_cast<Direction>(2), "coal", *frozen, 2) == 2);
    f.active.clear();
    const auto inactive = SiteEffects(f).freeze();
    CHECK(transfer_step(2, Direction::load, "coal", *inactive, 2) == 2);
    CHECK(transfer_step(4, Direction::unload, "coal", *inactive, 2) == 4);
}
TEST_CASE("Prepared cargo rates match the active filters for each vehicle and resource") {
    Fixture f;
    const auto add = [&](const char* id, const char* group, double value, const char* resource,
                         const char* family) {
        f.modifiers.push_back(
            {"test", id, "test:motor", "mbf:loading_speed", group, value, false, {resource, family, {}, {}}});
    };
    add("test:any", "mbf:additive", .25, "", "");
    add("test:stone", "mbf:multiplicative", .5, "", "aggregate");
    add("test:fuel", "mbf:flat", .5, "coal", "");
    add("test:limit", "mbf:maximum", 4, "coal", "aggregate");
    add("test:steel", "mbf:flat", .75, "steel", "open");
    add("test:liquid", "mbf:flat", .75, "water", "");
    add("test:tank", "mbf:additive", .25, "", "water");
    add("test:trash", "mbf:additive", .5, "", "waste");
    add("test:cars", "mbf:additive", .75, "", "vehicles");
    f.active["test:motor"] = 2;
    f.weights["test:motor"] = {.5, 1};
    const auto snapshot = SiteEffects(f).freeze();
    // Compare with the full evaluator. A resource can have several vehicle classes.
    const auto compare = [&](std::string_view resource, unsigned kind, Cargo cargo) {
        const auto expected = transfer_step(4, Direction::load, resource, f, kind, cargo);
        CHECK(transfer_step(4, Direction::load, resource, *snapshot, kind, cargo) == expected);
    };
    for (auto resource : {"coal", "gravel", "steel", "food", "water", "workers", "bad name"})
        for (auto kind : {1u, 2u, 11u, 15u, 99u})
            compare(resource, kind, Cargo::item);
    compare("", 15, Cargo::water);
    compare("", 16, Cargo::water);
    compare("", 17, Cargo::waste);
    compare("", 10, Cargo::object);
    auto edited = *snapshot;
    edited.modifiers.clear();
    CHECK(transfer_step(4, Direction::load, "coal", edited, 2) == 4);
    CHECK(transfer_step(4, Direction::load, "coal", *snapshot, 2) == 8);
}
TEST_CASE("Large cargo filter sets keep all resource rules") {
    Fixture f;
    for (unsigned i = 0; i < 150; ++i) {
        const auto name = "item" + std::to_string(i);
        f.modifiers.push_back({"test",
                               "test:" + name,
                               "test:motor",
                               "mbf:loading_speed",
                               "mbf:additive",
                               .5,
                               false,
                               {name, {}, {}, {}}});
    }
    const auto snapshot = SiteEffects(f).freeze();
    CHECK(transfer_step(4, Direction::load, "item0", *snapshot, 2) == 6);
    CHECK(transfer_step(4, Direction::load, "item149", *snapshot, 2) == 6);
    CHECK(transfer_step(4, Direction::load, "item150", *snapshot, 2) == 4);
}
TEST_CASE("Cargo transfer scales only a verified resource and direction before the native limit") {
    Fixture f;
    f.modifiers.push_back({"test",
                           "test:load",
                           "test:motor",
                           "mbf:loading_speed",
                           "mbf:additive",
                           .5,
                           false,
                           {"coal", {}, {}, {}}});
    f.modifiers.push_back(
        {"test", "test:all", "test:motor", "mbf:unloading_speed", "mbf:additive", -.25, false, {}});
    f.modifiers.push_back({"test",
                           "test:family",
                           "test:motor",
                           "mbf:loading_speed",
                           "mbf:additive",
                           .5,
                           false,
                           {{}, "aggregate", {}, {}}});
    CHECK(transfer_step(4, Direction::load, "coal", f) == 6);
    CHECK(transfer_step(4, Direction::load, "gravel", f) == 4);
    CHECK(transfer_step(4, Direction::load, "coal", f, 2) == 8);
    CHECK(transfer_step(4, Direction::load, "gravel", f, 2) == 6);
    CHECK(transfer_step(4, Direction::load, "waste_gravel", f, 2) == 6);
    CHECK(transfer_step(4, Direction::load, "waste_gravel", f, 17) == 4);
    CHECK(transfer_step(4, Direction::load, "waste_gravel", f, 99) == 4);
    CHECK(transfer_step(4, Direction::unload, "coal", f) == 3);
    CHECK(transfer_step(4, Direction::unload, "", f) == 4);
    CHECK(transfer_step(4, Direction::unload, "workers", f) == 4);
    CHECK(transfer_step(4, Direction::unload, "invalid name", f) == 4);
    CHECK(transfer_step(0, Direction::load, "coal", f) == 0);
    const auto largest = (std::numeric_limits<float>::max)();
    CHECK(transfer_step(largest, Direction::load, "coal", f) == largest);
    f.active.clear();
    CHECK(transfer_step(4, Direction::load, "coal", f) == 4);
}
TEST_CASE("Family filters follow the actual class and do not split mixed cargo budgets") {
    Fixture f;
    auto change = [&](const std::string& id, const std::string& resource, const std::string& family) {
        f.modifiers.push_back({"test",
                               id,
                               "test:motor",
                               "mbf:unloading_speed",
                               "mbf:additive",
                               .25,
                               false,
                               {resource, family, {}, {}}});
    };
    change("test:open", "", "open");
    change("test:water", "", "water");
    change("test:liquid", "water", "");
    change("test:trash", "", "waste");
    change("test:residue", "waste_steel", "");
    CHECK(transfer_step(4, Direction::unload, "steel", f, 1) == 5);
    CHECK(transfer_step(4, Direction::unload, "steel", f, 11) == 4);
    CHECK(transfer_step(4, Direction::unload, "steel", f) == 4);
    CHECK(transfer_step(4, Direction::unload, "", f, 15, Cargo::water) == 5);
    CHECK(transfer_step(4, Direction::unload, "", f, 16, Cargo::water) == 4);
    CHECK(transfer_step(4, Direction::unload, "", f, 17, Cargo::waste) == 5);
    CHECK(transfer_step(4, Direction::unload, "", f, 17, Cargo::water) == 4);
    CHECK(transfer_step(4, Direction::unload, "", f, 15, Cargo::waste) == 4);
    CHECK(transfer_step(4, Direction::unload, "water", f, 15, Cargo::water) == 4);
    CHECK(transfer_step(4, Direction::unload, "", f, 99, Cargo::water) == 4);
    CHECK(transfer_step(4, Direction::unload, "", f, 1, Cargo::object) == 4);
    change("test:object", "", "vehicles");
    CHECK(transfer_step(4, Direction::unload, "", f, 1, Cargo::object) == 5);
    change("test:carried", "vehicles", "");
    CHECK(transfer_step(4, Direction::unload, "", f, 1, Cargo::object) == 5);
    CHECK(transfer_step(4, Direction::unload, "steel", f, 1, Cargo::object) == 4);
    CHECK(transfer_step(4, Direction::load, "", f, 1, Cargo::object) == 4);
    change("test:any", "", "");
    CHECK(transfer_step(4, Direction::unload, "", f, 15, Cargo::water) == 6);
    CHECK(transfer_step(4, Direction::unload, "", f, 16, Cargo::water) == 5);
    CHECK(transfer_step(4, Direction::load, "", f, 17, Cargo::waste) == 4);
}
TEST_CASE("Recipe input selection distinguishes consumption from per-second usage") {
    auto facts = design_facts("plant", "vanilla",
                              "$TYPE_FACTORY\n$CONSUMPTION coal 1\n$CONSUMPTION_PER_SECOND oil "
                              "1\n$CONSUMPTION water 2\n$CONSUMPTION_PER_SECOND water 0.1\n");
    publish_selectors({}, {{"plant", facts}});
    CHECK(recipe_input_kind("plant", "coal") == 1);
    CHECK(recipe_input_kind("MIRRORZ_plant", "oil") == 2);
    CHECK(recipe_input_kind("plant", "water") == 0);
    CHECK(recipe_input_kind("plant", "gas") == 0);
    CHECK(recipe_input_kind("other", "oil") == 0);
    publish_selectors({}, {});
}
} // namespace
