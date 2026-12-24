#include "inventory_restore.hpp"
#include "equipment.hpp"
#include "equipment_dialog.hpp"
#include "inventory_service.hpp"
#include <catch2/catch_test_macros.hpp>
#include <limits>
#include <stdexcept>
#include <utility>

namespace {
using namespace mbf;
using namespace mbf::save;
constexpr auto id = "base:device";
constexpr auto category = "base:bay";
const MbfEquipment part{sizeof(MbfEquipment), id, category, 1};
const MbfSlotGroup group{sizeof(MbfSlotGroup), 3, category};
const BuildingIdentity plant{"1/2", "plant", 10, "factory", 8};
const BuildingIdentity pump{"5/6", "pump", 10, "", 12};
const Identities identities{{"east", plant}, {"west", pump}};
const LiveBuildings fresh{{14, pump}, {19, plant}};

BuildingState payload() {
    Installed item{5, id, category, 1, "Device", .75, std::string("s\0x", 3), std::string("\x01\0\xff", 3)};
    return {identities,
            {{"east", Inventory({item}, 17)}, {"west", Inventory({}, 7)}},
            {{"east", {"repair", .25, 5}}, {"west", {"construction", .8, 0}}}};
}
RebuiltPanels layouts(bool available = true) {
    auto layout = std::make_shared<EquipmentLayout>();
    REQUIRE(layout->slots.define("base", category, {3}));
    if (available) {
        Rules rules;
        rules.operation.push_back({"Power", property_in("power", 1, 1)});
        REQUIRE(layout->catalog.add(part, rules));
    }
    return {{19, {layout, {{"power", 0}}}}, {14, {layout, {{"power", 1}}}}};
}
uint64_t open_panel(uint64_t session, uint64_t building) {
    const auto& catalog = equipment_service();
    if (!catalog.findEquipment(id)) {
        REQUIRE(catalog.registerEquipment(&part) == MBF_OK);
    }
    const MbfInventorySpec spec{sizeof(MbfInventorySpec), 1, session, building, &group, 1, &id};
    uint64_t handle = 0;
    REQUIRE(inventory_service().create(&spec, &handle) == MBF_OK);
    return handle;
}
MbfInventoryTicket propose(uint64_t handle) {
    const auto& api = inventory_service();
    MbfInventoryState current{sizeof(MbfInventoryState)};
    REQUIRE(api.state(handle, &current) == MBF_OK);
    const MbfInventoryChange change{sizeof(MbfInventoryChange), handle, current.revision, 0, id};
    MbfInventoryTicket pending{sizeof(MbfInventoryTicket)};
    REQUIRE(api.preview(&change, &pending) == MBF_OK);
    return pending;
}
void release(uint64_t handle) {
    REQUIRE(inventory_service().close(handle) == MBF_OK);
}
void release_all(const InventoryHandles& handles) {
    for (const auto& item : handles) {
        release(item.second);
    }
}

TEST_CASE("A successful session replacement transfers work and keeps other open sessions intact") {
    const auto previous = open_panel(10, 19);
    const auto other = open_panel(99, 19);
    auto* unrelated = bound_panel(other);
    EquipmentDialog dialog;
    dialog.open(*bound_panel(previous));
    const auto& effects = effect_service();
    constexpr auto rate = "mbf:production_rate";
    REQUIRE(effects.claim(previous, rate, "example:sim", 1,
                          [](uint64_t, const char*, const MbfEffectResult*) { return MBF_OK; }) == MBF_OK);
    REQUIRE(effects.dispatch(previous, rate) == MBF_OK);
    const auto ticket = propose(previous);
    const auto separate = propose(other);
    const auto bytes = encode_buildings(payload());
    InventoryRestore stage(10, 11, decode_buildings(bytes), fresh, layouts());
    REQUIRE(dialog.synchronize(*bound_panel(previous)));
    REQUIRE(bound_panel(previous)->inventory().records().empty());
    const auto restored = stage.commit();
    REQUIRE_THROWS_AS(stage.commit(), std::invalid_argument);
    REQUIRE(restored->size() == 2);
    REQUIRE(bound_panel(previous) == nullptr);
    REQUIRE(inventory_service().apply(previous, ticket.token) == MBF_NOT_FOUND);
    const auto handle = restored->at("east");
    REQUIRE(inventory_service().apply(handle, ticket.token) == MBF_STALE);
    CHECK(effects.dispatch(previous, rate) == MBF_NOT_FOUND);
    CHECK(effects.dispatch(handle, rate) == MBF_DENIED);
    auto* east = bound_panel(handle);
    REQUIRE(east);
    REQUIRE_FALSE(dialog.synchronize(*east));
    REQUIRE(dialog.page() == EquipmentPage::closed);
    REQUIRE(east->key().building == 19);
    REQUIRE(east->inventory().last_serial() == 17);
    REQUIRE(east->work() == payload().work.at("east"));
    REQUIRE(east->view().groups.at(0).items.at(0).operation.reason == Reason::unmet_requirement);
    REQUIRE(bound_panel(restored->at("west"))->key().building == 14);
    REQUIRE(encode_buildings(capture_inventories(11, identities, fresh)) == bytes);
    MbfInventoryChange removal{sizeof(MbfInventoryChange), handle, east->key().revision, 5, nullptr};
    MbfInventoryTicket out{sizeof(MbfInventoryTicket)};
    REQUIRE(inventory_service().preview(&removal, &out) == MBF_DENIED);
    east->refresh({{"power", 1}});
    REQUIRE(east->view().groups.at(0).items.at(0).operation.allowed());
    const auto next = propose(handle);
    REQUIRE(next.serial == 18);
    REQUIRE(next.token != ticket.token);
    REQUIRE(inventory_service().apply(handle, next.token) == MBF_OK);
    REQUIRE(bound_panel(other) == unrelated);
    REQUIRE(inventory_service().apply(other, separate.token) == MBF_OK);
    REQUIRE_THROWS_AS(capture_inventories(11, {{"east", plant}}, {{19, plant}}), std::invalid_argument);
    release_all(*restored);
    release(other);
}

TEST_CASE("A failed or discarded load leaves prior panels, dialogs and preview tickets usable") {
    const auto handle = open_panel(20, 1);
    auto* original = bound_panel(handle);
    EquipmentDialog dialog;
    dialog.open(*original);
    const auto ticket = propose(handle);
    auto live = fresh;
    auto panels = layouts();
    auto state = payload();
    SECTION("same day replacement") {
        live.at(14).site_sequence = 13;
        REQUIRE_THROWS_AS(InventoryRestore(20, 21, state, live, panels), std::invalid_argument);
    }
    SECTION("late failure after one valid panel") {
        panels.at(14).layout.reset();
        REQUIRE_THROWS_AS(InventoryRestore(20, 21, state, live, panels), std::invalid_argument);
    }
    SECTION("missing inventory") {
        state.equipment.erase("west");
        REQUIRE_THROWS_AS(InventoryRestore(20, 21, state, live, panels), std::invalid_argument);
    }
    SECTION("other participant rejects after staging") {
        InventoryRestore staged(20, 21, state, live, panels);
    }
    SECTION("destination session already active") {
        const auto other = open_panel(21, 99);
        REQUIRE_THROWS_AS(InventoryRestore(20, 21, state, live, panels), std::invalid_argument);
        release(other);
    }
    REQUIRE(bound_panel(handle) == original);
    REQUIRE(dialog.synchronize(*original));
    REQUIRE(inventory_service().apply(handle, ticket.token) == MBF_OK);
    REQUIRE(original->inventory().records().size() == 1);
    release(handle);
}

TEST_CASE("Intervening edits and preview changes prevent stale loads") {
    const auto handle = open_panel(30, 1);
    const auto first = propose(handle);
    InventoryRestore stage(30, 31, payload(), fresh, layouts());
    SECTION("preview replaced") {
        const auto second = propose(handle);
        REQUIRE_THROWS_AS(stage.commit(), std::invalid_argument);
        REQUIRE(inventory_service().apply(handle, second.token) == MBF_OK);
    }
    SECTION("dialog update") {
        bound_panel(handle)->refresh({{"power", 1}});
        REQUIRE_THROWS_AS(stage.commit(), std::invalid_argument);
        REQUIRE(inventory_service().apply(handle, first.token) == MBF_STALE);
    }
    SECTION("service edit") {
        REQUIRE(inventory_service().apply(handle, first.token) == MBF_OK);
        REQUIRE_THROWS_AS(stage.commit(), std::invalid_argument);
        REQUIRE(bound_panel(handle)->inventory().records().size() == 1);
    }
    SECTION("new panel") {
        const auto later = open_panel(30, 2);
        REQUIRE_THROWS_AS(stage.commit(), std::invalid_argument);
        REQUIRE(inventory_service().apply(handle, first.token) == MBF_OK);
        release(later);
    }
    REQUIRE_THROWS_AS(stage.commit(), std::invalid_argument);
    release(handle);
}

TEST_CASE("An unavailable module reserves its slots and survives another save until definitions return") {
    const auto bytes = encode_buildings(payload());
    const auto handles = InventoryRestore(40, 40, decode_buildings(bytes), fresh, layouts(false)).commit();
    const auto view = bound_panel(handles->at("east"))->view();
    const auto& row = view.groups.at(0).items.at(0);
    REQUIRE(row.placeholder);
    REQUIRE(row.name == "Device");
    REQUIRE(row.condition == .75);
    REQUIRE(row.operation.reason == Reason::missing_definition);
    REQUIRE(view.groups.at(0).used == 1);
    const auto saved = capture_inventories(40, identities, fresh);
    REQUIRE(encode_buildings(saved) == bytes);
    const auto restored = InventoryRestore(40, 40, saved, fresh, layouts()).commit();
    REQUIRE(bound_panel(handles->at("east")) == nullptr);
    auto* panel = bound_panel(restored->at("east"));
    REQUIRE_FALSE(panel->view().groups.at(0).items.at(0).placeholder);
    REQUIRE(panel->view().groups.at(0).items.at(0).operation.reason == Reason::unmet_requirement);
    panel->refresh({{"power", 1}}, panel->work());
    REQUIRE(panel->view().groups.at(0).items.at(0).operation.allowed());
    REQUIRE(encode_buildings(capture_inventories(40, identities, fresh)) == bytes);
    release_all(*restored);
}

TEST_CASE("Invalid work records cannot attach to a different machine or building") {
    auto state = payload();
    SECTION("unknown building") {
        state.work.emplace("other", WorkStatus{"setup", 0, 0});
    }
    SECTION("removed equipment") {
        state.work.at("east").serial = 17;
    }
    SECTION("bad stage") {
        state.work.at("east").stage.clear();
    }
    SECTION("invalid progress") {
        state.work.at("east").fraction = std::numeric_limits<double>::quiet_NaN();
    }
    SECTION("out of range") {
        state.work.at("west").fraction = 1.1;
    }
    REQUIRE_THROWS_AS(encode_buildings(state), std::invalid_argument);
    REQUIRE_THROWS_AS(InventoryRestore(50, 51, state, fresh, layouts()), std::invalid_argument);
}
} // namespace
namespace {
TEST_CASE(
    "Reload preserves the serial counters, machine order, progress and settings across many buildings") {
    constexpr uint64_t count = 128;
    auto layout = std::make_shared<EquipmentLayout>();
    REQUIRE(layout->slots.define("base", category, {64}));
    REQUIRE(layout->catalog.add(part));
    BuildingState saved;
    LiveBuildings before, after;
    RebuiltPanels a, b;
    for (uint64_t i = 1; i <= count; ++i) {
        const auto key = "site-" + std::to_string(i);
        const BuildingIdentity building{key, "plant", 20, "id-" + key, i};
        std::vector<Installed> records;
        for (uint64_t n = 1; n <= 64; ++n) {
            records.push_back({2 * n, id, category, 1, "Unit", double(n) / 64, key, std::to_string(n)});
        }
        saved.identities.emplace(key, building);
        saved.equipment.emplace(key, Inventory(std::move(records), 200 + i));
        saved.work.emplace(key, WorkStatus{"service", .5, 2 * (1 + i % 64)});
        before.emplace(i, building);
        after.emplace(count + 1 - i, building);
        a.emplace(i, RebuiltPanel{layout, {}});
        b.emplace(count + 1 - i, RebuiltPanel{layout, {}});
    }
    const auto bytes = encode_buildings(saved);
    const auto first = InventoryRestore(60, 61, decode_buildings(bytes), before, a).commit();
    const auto again = encode_buildings(capture_inventories(61, saved.identities, before));
    REQUIRE(again == bytes);
    const auto second = InventoryRestore(61, 62, decode_buildings(again), after, b).commit();
    REQUIRE(encode_buildings(capture_inventories(62, saved.identities, after)) == bytes);
    for (uint64_t i = 1; i <= count; ++i) {
        const auto key = "site-" + std::to_string(i);
        REQUIRE(bound_panel(first->at(key)) == nullptr);
        const auto* panel = bound_panel(second->at(key));
        REQUIRE(panel);
        REQUIRE(panel->key().building == count + 1 - i);
        REQUIRE(panel->inventory().last_serial() == 200 + i);
        REQUIRE(panel->inventory().records().at(63).settings == key);
        REQUIRE(panel->inventory().occupied(category) == 64);
    }
    release_all(*second);
}
} // namespace
