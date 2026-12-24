#include "construction.hpp"
#include "inventory_restore.hpp"
#include "inventory_service.hpp"
#include <catch2/catch_test_macros.hpp>
#include <limits>
#include <stdexcept>
#include <utility>

namespace {
using namespace mbf;
using namespace mbf::save;
constexpr auto slot = "base:bay";
constexpr auto older = "base:standard";
constexpr auto newer = "base:advanced";
const Installed worn{2, older, slot, 1, "Standard", .43, "position", "state"};
const Installed other{1, older, slot, 1, "Standard", .91};
const Properties ready{{"research", 1}, {"power", 1}};
const Properties bill{{"steel", 5}, {"plastic", 2}};
std::shared_ptr<EquipmentLayout> layout() {
    auto rules = std::make_shared<EquipmentLayout>();
    REQUIRE(rules->slots.define("base", slot, {4}));
    Rules basic;
    basic.operation.push_back({"Power", property_in("power", 1, 1)});
    REQUIRE(rules->catalog.add({sizeof(MbfEquipment), older, slot, 1}, basic));
    Rules advanced = basic;
    advanced.installation.push_back({"Research", property_in("research", 1, 1)});
    REQUIRE(rules->catalog.add({sizeof(MbfEquipment), newer, slot, 2}, advanced));
    auto& old = rules->details[older];
    old.installation = {{{"steel", 3}}, 1, 4};
    old.removal = {{}, .5, 1};
    old.recoverable = {{"steel", 2.5}};
    auto& update = rules->details[newer];
    update.upgrades_from.insert(older);
    update.installation = {bill, 2, 10};
    return rules;
}
Inventory starting() {
    return Inventory({other, worn}, 8);
}
EquipmentPreview upgrade(const EquipmentPanel& panel) {
    return panel.preview({panel.key(), ChangeKind::upgrade, slot, 2, newer});
}
WorkPolicy custom() {
    return {true,
            false,
            true,
            {{"Prepare", {{{"steel", 1}}, .5, 1}, 2, {"crane"}, Shutdown::target},
             {"Connect", {{{"steel", 4}, {"plastic", 2}}, 2, 10}, 3, {"truck", "crane"}, Shutdown::building},
             {"Inspect", {}, 1}}};
}
void supply(EquipmentPanel& panel) {
    REQUIRE(Construction::deliver(panel, panel.key(), bill, 11).allowed());
}
void finish(EquipmentPanel& panel) {
    REQUIRE(Construction::advance(panel, panel.key(), .5).allowed());
    REQUIRE(Construction::advance(panel, panel.key(), 2).allowed());
}

TEST_CASE("A worn machine remains in service until a complete upgrade activates") {
    EquipmentPanel panel(1, 2, layout(), starting(), ready);
    const auto ticket = upgrade(panel);
    REQUIRE(Construction::plan(panel, ticket, {true, false, true}).allowed());
    CHECK(panel.order()->phase == WorkPhase::delivery);
    CHECK_FALSE(panel.apply(ticket).allowed());
    CHECK_FALSE(panel.preview({panel.key(), ChangeKind::remove, slot, 1, {}}).result.allowed());
    CHECK_FALSE(Construction::deliver(panel, panel.key(), bill, 11, true).allowed());
    const auto original = panel.key();
    REQUIRE(Construction::deliver(panel, original, {{"steel", 2}}, 3).allowed());
    CHECK_FALSE(Construction::deliver(panel, original, {{"steel", 2}}, 3).allowed());
    CHECK_FALSE(Construction::approve(panel, panel.key()).allowed());
    REQUIRE(Construction::deliver(panel, panel.key(), {{"steel", 3}, {"plastic", 2}}, 8).allowed());
    CHECK(panel.order()->phase == WorkPhase::approval);
    CHECK_FALSE(Construction::advance(panel, panel.key(), .5).allowed());
    REQUIRE(Construction::approve(panel, panel.key()).allowed());
    CHECK(panel.work()->stage == "Dismantling");
    REQUIRE(Construction::advance(panel, panel.key(), .5).allowed());
    REQUIRE(Construction::advance(panel, panel.key(), 1).allowed());
    CHECK(panel.work()->fraction == .5);
    CHECK(panel.inventory().records() == starting().records());
    CHECK(panel.view().groups.front().items.back().operation.allowed());
    panel.refresh({{"research", 1}, {"power", 0}});
    CHECK(panel.view().groups.front().items.back().operation.reason == Reason::unmet_requirement);
    CHECK_FALSE(Construction::activate(panel, panel.key()).result.allowed());
    REQUIRE(Construction::advance(panel, panel.key(), 1).allowed());
    panel.refresh({{"power", 1}});
    CHECK_FALSE(Construction::activate(panel, panel.key()).result.allowed());
    CHECK(panel.inventory().records() == starting().records());
    panel.refresh(ready);
    const auto key = panel.key();
    const auto result = Construction::activate(panel, key);
    REQUIRE(result.result.allowed());
    CHECK(result.result.serial == 9);
    CHECK(result.unused.empty());
    CHECK(result.waste == Properties{{"steel", 2.5}});
    CHECK(panel.inventory().records().back().condition == 1);
    CHECK(panel.inventory().records().back().id == newer);
    CHECK(panel.inventory().occupied(slot) == 3);
    CHECK_FALSE(panel.work());
    CHECK_FALSE(Construction::activate(panel, key).result.allowed());
    CHECK_FALSE(Construction::cancel(panel, panel.key()).result.allowed());
}

TEST_CASE("Each stage enforces its own workforce, machines and shutdown scope") {
    EquipmentPanel panel(1, 2, layout(), starting(), ready);
    REQUIRE(Construction::plan(panel, upgrade(panel), custom()).allowed());
    supply(panel);
    REQUIRE(Construction::approve(panel, panel.key()).allowed());
    const auto view = panel.view();
    CHECK(view.groups.front().items.front().operation.allowed());
    CHECK(view.groups.front().items.back().operation.reason == Reason::busy);
    const auto key = panel.key();
    CHECK_FALSE(Construction::advance(panel, key, .5, 1, {"crane"}).allowed());
    CHECK_FALSE(Construction::advance(panel, key, .5, 2, {"truck"}).allowed());
    CHECK_FALSE(Construction::advance(panel, key, .7, 2, {"crane"}).allowed());
    CHECK_FALSE(Construction::advance(panel, key, 0, 2, {"crane"}).allowed());
    REQUIRE(Construction::advance(panel, key, .5, 2, {"crane"}).allowed());
    CHECK(panel.view().groups.front().items.front().operation.reason == Reason::busy);
    REQUIRE(Construction::advance(panel, panel.key(), 2, 3, {"crane", "truck"}).allowed());
    CHECK(panel.work()->stage == "Inspect");
    CHECK_FALSE(Construction::advance(panel, panel.key(), 0).allowed());
    REQUIRE(Construction::advance(panel, panel.key(), 0, 1).allowed());
    CHECK(panel.order()->phase == WorkPhase::activation);
    REQUIRE(Construction::activate(panel, panel.key()).result.allowed());
}

TEST_CASE("Cancellation releases unused supplies once and never returns the old machine as waste") {
    for (const bool waste : {true, false}) {
        for (int stop = 0; stop < 8; ++stop) {
            CAPTURE(waste, stop);
            EquipmentPanel panel(3, 4, layout(), starting(), ready);
            auto policy = custom();
            policy.waste_enabled = waste;
            REQUIRE(Construction::plan(panel, upgrade(panel), policy).allowed());
            if (stop >= 1) {
                REQUIRE(Construction::deliver(panel, panel.key(), {{"plastic", 2}}, 1).allowed());
            }
            if (stop >= 2) {
                REQUIRE(Construction::deliver(panel, panel.key(), {{"steel", 5}}, 10).allowed());
            }
            if (stop >= 3) {
                REQUIRE(Construction::approve(panel, panel.key()).allowed());
            }
            if (stop >= 4) {
                REQUIRE(Construction::advance(panel, panel.key(), .5, 2, {"crane"}).allowed());
            }
            if (stop >= 5) {
                REQUIRE(Construction::advance(panel, panel.key(), 1, 3, {"truck", "crane"}).allowed());
            }
            if (stop >= 6) {
                REQUIRE(Construction::advance(panel, panel.key(), 1, 3, {"truck", "crane"}).allowed());
            }
            if (stop >= 7) {
                REQUIRE(Construction::advance(panel, panel.key(), 0, 1).allowed());
            }
            const auto key = panel.key();
            auto result = Construction::cancel(panel, key);
            REQUIRE(result.result.allowed());
            CHECK(result.unused["plastic"] == ((stop >= 1 && stop < 6) ? 2 : 0));
            CHECK(result.unused["steel"] == ((stop >= 2 && stop < 4) ? 5 : (stop >= 4 && stop < 6) ? 4 : 0));
            CHECK(result.unspent == (stop == 1                 ? 1
                                     : (stop >= 2 && stop < 4) ? 11
                                     : (stop >= 4 && stop < 6) ? 10
                                                               : 0));
            CHECK(result.waste["steel"] == (waste && stop >= 4 ? (stop >= 6 ? 5 : 1) : 0));
            CHECK(result.waste["plastic"] == (waste && stop >= 6 ? 2 : 0));
            CHECK(panel.inventory().records() == starting().records());
            CHECK(panel.inventory().last_serial() == 8);
            CHECK_FALSE(Construction::cancel(panel, key).result.allowed());
            CHECK_FALSE(panel.work());
        }
    }
}

TEST_CASE("Removal, same type replacement, paid installation and placeholder confirmation") {
    EquipmentPanel panel(1, 2, layout(), starting(), ready);
    const auto remove = panel.preview({panel.key(), ChangeKind::remove, slot, 2, {}});
    REQUIRE(Construction::plan(panel, remove).allowed());
    REQUIRE(Construction::deliver(panel, panel.key(), {}, 1).allowed());
    REQUIRE(Construction::advance(panel, panel.key(), .5).allowed());
    const auto removed = Construction::activate(panel, panel.key());
    REQUIRE(removed.result.allowed());
    CHECK(removed.waste.empty());
    REQUIRE(Construction::plan(panel, panel.preview({panel.key(), ChangeKind::install, slot, 0, older}),
                               {false, true})
                .allowed());
    REQUIRE(Construction::deliver(panel, panel.key(), {{"steel", 3}}, 4, true).allowed());
    REQUIRE(Construction::advance(panel, panel.key(), 1).allowed());
    REQUIRE(Construction::activate(panel, panel.key()).result.allowed());
    REQUIRE(Construction::plan(panel, panel.preview({panel.key(), ChangeKind::replace, slot, 1, older}))
                .allowed());
    REQUIRE(Construction::deliver(panel, panel.key(), {{"steel", 3}}, 5).allowed());
    REQUIRE(Construction::advance(panel, panel.key(), .5).allowed());
    REQUIRE(Construction::advance(panel, panel.key(), 1).allowed());
    REQUIRE(Construction::activate(panel, panel.key()).result.allowed());
    CHECK(panel.inventory().records().front().condition == 1);
    EquipmentPanel missing(2, 2, layout(), Inventory({{7, "gone:m", slot, 1}}, 7));
    const auto erase = missing.preview({missing.key(), ChangeKind::remove, slot, 7, {}});
    CHECK(Construction::plan(missing, erase).reason == Reason::confirmation_required);
    REQUIRE(Construction::plan(missing, erase, {false, false, true}, Confirmation::discard_placeholder)
                .allowed());
    const auto cleared = Construction::activate(missing, missing.key());
    REQUIRE(cleared.result.allowed());
    CHECK(cleared.waste.empty());
    CHECK(missing.inventory().records().empty());
}

TEST_CASE("A forged quote or stage cannot create money, materials or progress") {
    EquipmentPanel panel(1, 2, layout(), starting(), ready);
    auto ticket = upgrade(panel);
    ticket.cost.workdays = 0;
    CHECK_FALSE(Construction::plan(panel, ticket).allowed());
    auto policy = custom();
    policy.stages.front().cost.money = 0;
    CHECK_FALSE(Construction::plan(panel, upgrade(panel), policy).allowed());
    auto bad = layout();
    bad->details.at(older).recoverable["steel"] = 4;
    CHECK_THROWS_AS(EquipmentPanel(1, 2, bad), std::invalid_argument);
    REQUIRE(Construction::plan(panel, upgrade(panel)).allowed());
    const auto key = panel.key();
    CHECK_FALSE(Construction::plan(panel, upgrade(panel)).allowed());
    CHECK_THROWS_AS(panel.refresh(ready, WorkStatus{"override", 0, 1}), std::invalid_argument);
    for (double value :
         {-1., 6., std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()}) {
        CHECK_FALSE(Construction::deliver(panel, key, {{"plastic", 1}, {"steel", value}}, 1).allowed());
    }
    CHECK_FALSE(Construction::deliver(panel, key, {{"unknown", 1}}).allowed());
    CHECK(panel.order()->delivered.empty());
    CHECK(panel.order()->paid == 0);
    supply(panel);
    finish(panel);
    CHECK_FALSE(Construction::cancel(panel, key).result.allowed());
    REQUIRE(Construction::activate(panel, panel.key()).result.allowed());
}

TEST_CASE("Fractional deliveries and workdays close at the exact quote without accepting an excess") {
    auto rules = layout();
    rules->details.at(older).installation = {{{"steel", .3}}, .3, .3};
    rules->details.at(older).recoverable.clear();
    EquipmentPanel panel(50, 2, rules, {}, ready);
    WorkPolicy policy{
        false, true, true, {{"First", {{{"steel", .1}}, .1, .1}}, {"Last", {{{"steel", .2}}, .2, .2}}}};
    for (const bool cancel : {false, true}) {
        const auto ticket = panel.preview({panel.key(), ChangeKind::install, slot, 0, older});
        REQUIRE(Construction::plan(panel, ticket, policy).allowed());
        REQUIRE(Construction::deliver(panel, panel.key(), {{"steel", .1}}, .1).allowed());
        CHECK_FALSE(Construction::deliver(panel, panel.key(), {{"steel", .2000001}}, .2).allowed());
        CHECK_FALSE(Construction::deliver(panel, panel.key(), {{"steel", .2}}, .2000001).allowed());
        REQUIRE(Construction::deliver(panel, panel.key(), {{"steel", .2}}, .2).allowed());
        CHECK(panel.order()->paid == .3);
        CHECK(panel.order()->delivered.at("steel") == .3);
        REQUIRE(Construction::advance(panel, panel.key(), .1).allowed());
        for (int i = 0; i < 10; ++i) {
            REQUIRE(Construction::advance(panel, panel.key(), .02).allowed());
        }
        CHECK(panel.order()->phase == WorkPhase::activation);
        if (cancel) {
            auto result = Construction::cancel(panel, panel.key());
            REQUIRE(result.result.allowed());
            CHECK(result.unspent == 0);
            CHECK(result.unused.empty());
            CHECK(result.waste.at("steel") == .3);
        } else {
            REQUIRE(Construction::activate(panel, panel.key()).result.allowed());
        }
    }
}

const BuildingIdentity site{"xy", "plant", 1, "abc", 2};
const Identities identities{{"key", site}};
const LiveBuildings live{{57, site}};
BuildingState snapshot(const EquipmentPanel& panel) {
    return {
        identities, {{"key", panel.inventory()}}, {{"key", panel.work().value()}}, {{"key", *panel.order()}}};
}

TEST_CASE("A restart at each step preserves a custom work order and rejects the previous revision") {
    EquipmentPanel original(700, 57, layout(), starting(), ready);
    REQUIRE(Construction::plan(original, upgrade(original), custom()).allowed());
    auto* panel = &original;
    std::uint64_t session = 440;
    const RebuiltPanels profiles{{57, {layout(), ready, custom()}}};
    std::uint64_t handle = 0;
    for (int stage = 0; stage < 8; ++stage) {
        CAPTURE(stage);
        auto state = snapshot(*panel);
        const auto bytes = encode_buildings(state);
        const auto old = panel->key();
        InventoryRestore load(session, session + 1, decode_buildings(bytes), live, profiles);
        const auto bindings = load.commit();
        ++session;
        if (handle) {
            CHECK_FALSE(bound_panel(handle));
        }
        handle = bindings->at("key");
        panel = bound_panel(handle);
        REQUIRE(panel);
        REQUIRE(panel->order());
        CHECK(*panel->order() == state.orders.at("key"));
        CHECK(panel->inventory().records() == starting().records());
        CHECK(encode_buildings(capture_inventories(session, identities, live)) == bytes);
        CHECK_FALSE(Construction::cancel(*panel, old).result.allowed());
        switch (stage) {
        case 0:
            REQUIRE(Construction::deliver(*panel, panel->key(), {{"steel", 3}}, 7).allowed());
            break;
        case 1:
            REQUIRE(Construction::deliver(*panel, panel->key(), {{"steel", 2}, {"plastic", 2}}, 4).allowed());
            break;
        case 2:
            REQUIRE(Construction::approve(*panel, panel->key()).allowed());
            break;
        case 3:
            REQUIRE(Construction::advance(*panel, panel->key(), .25, 2, {"crane"}).allowed());
            break;
        case 4:
            REQUIRE(Construction::advance(*panel, panel->key(), .25, 2, {"crane"}).allowed());
            break;
        case 5:
            REQUIRE(Construction::advance(*panel, panel->key(), 2, 3, {"truck", "crane"}).allowed());
            break;
        case 6:
            REQUIRE(Construction::advance(*panel, panel->key(), 0, 1).allowed());
            break;
        default:
            REQUIRE(Construction::activate(*panel, panel->key()).result.allowed());
            break;
        }
    }
    CHECK(panel->inventory().records().back().id == newer);
    CHECK(capture_inventories(session, identities, live).orders.empty());
    REQUIRE(inventory_service().close(handle) == MBF_OK);
}

TEST_CASE("Inconsistent work data never replaces an existing inventory") {
    EquipmentPanel original(701, 57, layout(), starting(), ready);
    REQUIRE(Construction::plan(original, upgrade(original), custom()).allowed());
    supply(original);
    REQUIRE(Construction::approve(original, original.key()).allowed());
    auto state = snapshot(original);
    const auto bytes = encode_buildings(state);
    for (std::size_t n = 0; n < bytes.size(); ++n) {
        CHECK_THROWS_AS(decode_buildings(bytes.substr(0, n)), std::invalid_argument);
    }
    auto& job = state.orders.at("key");
    auto trusted = custom();
    SECTION("Unexpected volume") {
        job.delivered["steel"] = 4;
    }
    SECTION("Missing progress") {
        state.work.clear();
    }
    SECTION("Out of range stage") {
        job.index = 100;
    }
    SECTION("Work on missing equipment") {
        job.serial = 20;
    }
    SECTION("Incorrect machine requirements") {
        job.policy.stages.front().machines.clear();
    }
    SECTION("Changed difficulty") {
        trusted.paid_construction_allowed = true;
    }
    SECTION("Changed installation work") {
        job.policy.stages.front().cost.workdays = 9;
    }
    SECTION("Negative progress") {
        job.days = -1;
    }
    SECTION("Missing funds") {
        job.paid = 0;
    }
    SECTION("Invalid progress") {
        job.days = std::numeric_limits<double>::quiet_NaN();
    }
    const RebuiltPanels profiles{{57, {layout(), ready, trusted}}};
    CHECK_THROWS_AS(InventoryRestore(700, 701, state, live, profiles), std::invalid_argument);
    CHECK(encode_buildings(snapshot(original)) == bytes);
}
} // namespace
