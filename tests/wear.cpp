#include "wear.hpp"
#include "construction.hpp"
#include "inventory_restore.hpp"
#include "inventory_service.hpp"
#include <algorithm>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>
namespace {
using namespace mbf;
using Catch::Approx;
constexpr auto slot = "base:bay";
constexpr auto pump = "base:pump";
constexpr auto second = "base:second";
constexpr auto drive = "base:drive";
constexpr auto exempt = "base:transformer";
constexpr auto meter = "base:meter";
constexpr auto filtration = "base:filter";
constexpr auto group = "base:bank";
const std::vector<WearPoint> curve{{0, {}}, {.25, {.98}}, {.5, {.90}}, {.75, {.75}}, {1, {.50}}};
WearRules rules() {
    return {{pump, {WearSource::native, group, 0, curve}},
            {second, {WearSource::native, group, 0, {{0, {}}, {1, {.75, .9, 1.05}}}}},
            {drive, {WearSource::elapsed, {}, .01}},
            {exempt, {}},
            {meter, {WearSource::use, {}, .02}},
            {filtration, {WearSource::use, "base:filters", .001}}};
}
std::shared_ptr<EquipmentLayout> layout(WearRules settings = rules()) {
    auto result = std::make_shared<EquipmentLayout>();
    REQUIRE(result->slots.define("base", slot, {128}));
    for (auto id : {pump, second, drive, exempt, meter, filtration}) {
        REQUIRE(result->catalog.add({sizeof(MbfEquipment), id, slot, 1}));
    }
    result->details[second].upgrades_from.emplace(pump);
    result->details[second].installation.workdays = 2;
    result->details[pump].removal.workdays = 1;
    result->wear = std::make_shared<WearPlan>(result->catalog, std::move(settings));
    return result;
}
Installed part(InstanceId id, const char* name, double condition = 1) {
    return {id, name, slot, 1, "", condition, "config", "memory"};
}
Inventory items() {
    return Inventory({part(1, pump, .8), part(2, second, .8), part(3, drive), part(4, drive, .75),
                      part(5, meter), part(6, filtration), part(7, filtration), part(8, exempt),
                      part(9, "absent:item", .2)},
                     9);
}
double condition(const EquipmentPanel& panel, std::size_t n) {
    return panel.inventory().records().at(n - 1).condition;
}
TEST_CASE("Wear changes the cached contribution without changing the count") {
    auto model = layout();
    EquipmentPanel panel(1, 2, model, Inventory({part(1, pump)}, 1));
    PropertyDefinition property{"base", "base:rate", {{"base:add", Stacking::additive_percentage}}};
    Modifier boost{"base", "base:boost", pump, property.id, "base:add", .2};
    PropertyCache cache(
        std::make_shared<ModifierPlan>(model->catalog, std::vector{property}, std::vector{boost}));
    auto read = [&] {
        auto inputs = panel.inputs(panel.inventory());
        return cache.resolve(property.id, 1, inputs.active, inputs.weights).value;
    };
    CHECK(read() == Approx(1.2));
    REQUIRE(WearBinding::advance(panel, panel.key(), {0, .5}) == 1);
    CHECK(read() == Approx(1.18));
    CHECK(read() == Approx(1.18));
}
TEST_CASE("Shared native condition uses separate technology curves and leaves exempt modules intact") {
    const auto model = layout();
    EquipmentPanel panel(1, 2, model, items());
    CHECK(panel.wear().size() == 5);
    const auto offer = panel.preview({panel.key(), ChangeKind::install, slot, 0, drive});
    REQUIRE(offer.result.allowed());
    const auto original = panel.key();
    CHECK(WearBinding::advance(panel, original, {0, .5}) == 2);
    CHECK_FALSE(panel.apply(offer).allowed());
    CHECK_THROWS_AS(WearBinding::advance(panel, original, {0, .75}), std::invalid_argument);
    const auto& records = panel.inventory().records();
    CHECK(records[0].condition == .5);
    CHECK(records[1].condition == .5);
    CHECK(model->wear->performance(records[0]) == Performance{.90});
    const auto other = model->wear->performance(records[1]);
    CHECK(other.output == Approx(.875));
    CHECK(other.efficiency == Approx(.95));
    CHECK(other.consumption == Approx(1.025));
    CHECK(model->wear->performance(records[7]) == Performance{});
    CHECK(model->wear->performance(records[8]) == Performance{});
    CHECK(records[8].condition == .2);
    const auto key = panel.key();
    CHECK(WearBinding::advance(panel, key, {0, .5}) == 0);
    CHECK(WearBinding::advance(panel, key, {}) == 0);
    CHECK(panel.key() == key);
    CHECK(panel.inventory().last_serial() == 9);
    for (const auto& record : records) {
        CHECK(record.settings == "config");
        CHECK(record.state == "memory");
    }
}
TEST_CASE("Elapsed time is counted once per group and actual use is summed by serial") {
    auto config = rules();
    config.at(drive).group = "base:engines";
    const auto model = layout(config);
    EquipmentPanel panel(2, 1, model,
                         Inventory({part(1, drive), part(2, drive), part(3, filtration), part(4, filtration),
                                    part(5, meter), part(6, meter)},
                                   6));
    REQUIRE(panel.wear().size() == 4);
    long double duration = 0, consumed = 0, individual = 0;
    for (int tick = 1; tick <= 365 * 30; ++tick) {
        const double a = (tick % 13) / 100.;
        const double b = (tick % 7) / 200.;
        const double c = (tick % 29) / 1000.;
        const WearStep sample{1. / 30, {}, {{3, a}, {4, b}, {5, c}}};
        (void)WearBinding::advance(panel, panel.key(), sample);
        duration += 1.L / 30;
        consumed += a + b;
        individual += c;
        const auto expected = [](long double value) {
            return Approx(static_cast<double>(std::max(0.L, value))).margin(2e-12);
        };
        REQUIRE(condition(panel, 1) == expected(1 - duration / 100));
        REQUIRE(condition(panel, 1) == condition(panel, 2));
        REQUIRE(condition(panel, 3) == expected(1 - consumed / 1000));
        REQUIRE(condition(panel, 3) == condition(panel, 4));
        REQUIRE(condition(panel, 5) == expected(1 - individual / 50));
        REQUIRE(condition(panel, 6) == 1);
    }
    CHECK(condition(panel, 1) == 0);
    CHECK(condition(panel, 3) > 0);
    CHECK(condition(panel, 5) == 0);
}
TEST_CASE("Wear follows an independent piecewise reference on the whole curve") {
    const auto model = layout();
    constexpr double factors[]{1, .98, .90, .75, .50};
    for (int step = 0; step <= 10000; ++step) {
        auto item = part(1, pump, 1 - step / 10000.);
        const auto value = model->wear->performance(item);
        const auto section = std::min(3, step / 2500);
        const double t = (step - section * 2500) / 2500.;
        const double expected = (1 - t) * factors[section] + t * factors[section + 1];
        REQUIRE(value.output == Approx(expected).margin(1e-14).epsilon(1e-14));
        REQUIRE(value.efficiency == 1);
        REQUIRE(value.consumption == 1);
    }
}
TEST_CASE("Changing a group member cannot reset the other members") {
    EquipmentPanel panel(1, 1, layout(), items());
    const auto apply = [&](ChangeKind kind, InstanceId serial, const std::string& id) {
        const auto edit = panel.preview({panel.key(), kind, slot, serial, id});
        REQUIRE(panel.apply(edit).allowed());
    };
    apply(ChangeKind::upgrade, 1, second);
    CHECK(condition(panel, 1) == .8);
    CHECK(panel.inventory().records().front().serial == 10);
    apply(ChangeKind::install, 0, pump);
    CHECK(condition(panel, 10) == .8);
    apply(ChangeKind::remove, 2, {});
    REQUIRE(WearBinding::advance(panel, panel.key(), {0, .4}) == 2);
    CHECK(condition(panel, 1) == .4);
    CHECK(condition(panel, 9) == .4);
    CHECK(WearBinding::advance(panel, panel.key(), {0, 1}) == 2);
    CHECK(condition(panel, 1) == 1);
    CHECK(condition(panel, 9) == 1);
    CHECK_THROWS_AS(WearBinding::advance(panel, panel.key(), {2, {}, {{10, 4}}}), std::invalid_argument);
}
TEST_CASE("Hold the old machine during replacement and rebuild wear bindings at activation") {
    const auto model = layout();
    EquipmentPanel panel(1, 2, model, Inventory({part(1, pump, .56), part(2, drive)}, 2));
    const auto plan = [&]() {
        const auto ticket = panel.preview({panel.key(), ChangeKind::upgrade, slot, 1, second});
        REQUIRE(Construction::plan(panel, ticket).allowed());
        REQUIRE(Construction::advance(panel, panel.key(), 1).allowed());
        REQUIRE(WearBinding::advance(panel, panel.key(), {1, 1}) == 1);
        CHECK(condition(panel, 1) == .56);
        CHECK(panel.view().groups.front().items.front().operation.allowed());
    };
    plan();
    CHECK(Construction::cancel(panel, panel.key()).result.allowed());
    CHECK(condition(panel, 1) == .56);
    CHECK(condition(panel, 2) == Approx(.99));
    plan();
    REQUIRE(Construction::advance(panel, panel.key(), 2).allowed());
    CHECK(condition(panel, 1) == .56);
    REQUIRE(Construction::activate(panel, panel.key()).result.allowed());
    CHECK(condition(panel, 1) == 1);
    CHECK(condition(panel, 2) == Approx(.98));
    REQUIRE(WearBinding::advance(panel, panel.key(), {0, .9}) == 1);
    CHECK(condition(panel, 1) == .9);
}
TEST_CASE("Save, rebuild and change handles without adding time or use") {
    const auto model = layout();
    const save::BuildingIdentity site{"0/0", "plant", 10, "plant", 4};
    const save::Identities identity{{"west", site}};
    EquipmentPanel reference(1, 1, model, items());
    auto data = save::encode_buildings({identity, {{"west", items()}}});
    for (std::uint64_t t = 10; t < 45; ++t) {
        const save::LiveBuildings live{{t + 100, site}};
        InventoryRestore load(t - 1, t, save::decode_buildings(data), live, {{t + 100, {model}}});
        const auto handles = load.commit();
        auto* panel = bound_panel(handles->at("west"));
        REQUIRE(panel);
        REQUIRE(WearBinding::advance(*panel, panel->key(), {}) == 0);
        CHECK(save::encode_buildings(capture_inventories(t, identity, live)) == data);
        const WearStep step{.5, .4, {{5, .1}, {6, 2}, {7, 3}}};
        CHECK(WearBinding::advance(*panel, panel->key(), step) ==
              WearBinding::advance(reference, reference.key(), step));
        CHECK(panel->inventory().records() == reference.inventory().records());
        data = save::encode_buildings(capture_inventories(t, identity, live));
        REQUIRE(inventory_service().close(handles->at("west")) == MBF_OK);
    }
}
TEST_CASE("Invalid readings reject the complete interval without consuming a preview") {
    EquipmentPanel panel(2, 1, layout(), items());
    const auto old = panel.key();
    const auto before = panel.inventory().records();
    const auto reject = [&](const WearStep& step) {
        CHECK_THROWS_AS(WearBinding::advance(panel, old, step), std::invalid_argument);
        CHECK(panel.key() == old);
        CHECK(panel.inventory().records() == before);
    };
    const auto nan = std::numeric_limits<double>::quiet_NaN();
    const auto huge = std::numeric_limits<double>::max();
    reject({-1});
    reject({nan});
    reject({1, nan});
    reject({1, 1.01});
    reject({0, {}, {{5, 1}}});
    reject({1, .4, {{6, huge}, {7, huge}}});
    reject({1, .4, {{6, 2}, {7, -1}}});
    reject({1, .4, {{7, nan}}});
    reject({1, .4, {{9, 1}}});
    reject({1, .4, {{55, 1}}});
    CHECK_THROWS_AS(EquipmentPanel(1, 2, layout(), Inventory({part(1, pump, .5), part(2, second, .6)}, 2)),
                    std::invalid_argument);
}
TEST_CASE("Invalid policies and deterioration curves fail before installation") {
    const auto model = layout();
    const auto reject = [&](WearRule rule) {
        CHECK_THROWS_AS(WearPlan(model->catalog, {{pump, rule}}), std::invalid_argument);
    };
    reject({WearSource::native, {}, .1});
    reject({WearSource::use, {}, 0});
    reject({WearSource::elapsed, "broken", .2});
    reject({WearSource::exempt, group});
    reject({WearSource::use, {}, .1, {{0, {}}, {.5, {}}}});
    reject({WearSource::native, {}, 0, {{0, {}}, {.5, {.5}}, {.5, {.4}}, {1, {.1}}}});
    reject({WearSource::native, {}, 0, {{0, {}}, {1, {1.1}}}});
    reject({WearSource::native, {}, 0, {{0, {}}, {1, {1, 1, .75}}}});
    reject({WearSource::native, {}, 0, {{0, {}}, {1, {std::numeric_limits<double>::infinity()}}}});
    auto inconsistent = rules();
    inconsistent.at(pump) = {WearSource::use, group, .1};
    CHECK_THROWS_AS(WearPlan(model->catalog, inconsistent), std::invalid_argument);
    inconsistent = rules();
    inconsistent.at(filtration).group = "base:meters";
    inconsistent.at(meter).group = "base:meters";
    CHECK_THROWS_AS(WearPlan(model->catalog, inconsistent), std::invalid_argument);
    CHECK_THROWS_AS(WearPlan(model->catalog, {{"unknown:one", {}}}), std::invalid_argument);
}
TEST_CASE("Operating checks control usage and run only on a binding or property change") {
    auto model = std::make_shared<EquipmentLayout>();
    REQUIRE(model->slots.define("base", slot, {5}));
    std::size_t checks = 0;
    Rules power;
    power.operation.push_back({"Disconnected", [&](const Conditions& ctx) {
                                   ++checks;
                                   return ctx.properties.at("power") == 1;
                               }});
    REQUIRE(model->catalog.add({sizeof(MbfEquipment), drive, slot, 1}, power));
    REQUIRE(model->catalog.add({sizeof(MbfEquipment), meter, slot, 1}, power));
    REQUIRE(model->catalog.add({sizeof(MbfEquipment), filtration, slot, 1}));
    model->wear =
        std::make_shared<WearPlan>(model->catalog, WearRules{{drive, {WearSource::elapsed, {}, .01}},
                                                             {meter, {WearSource::use, group, .05}},
                                                             {filtration, {WearSource::use, group, .05}}});
    EquipmentPanel panel(1, 1, model,
                         Inventory({part(1, drive), part(2, drive), part(3, meter), part(4, filtration)}, 4),
                         {{"power", 0}});
    CHECK(checks == 2);
    for (int tick = 0; tick < 100; ++tick) {
        REQUIRE(WearBinding::advance(panel, panel.key(), {.25}) == 0);
    }
    CHECK_THROWS_AS(WearBinding::advance(panel, panel.key(), {1, {}, {{3, 1}}}), std::invalid_argument);
    REQUIRE(WearBinding::advance(panel, panel.key(), {1, {}, {{4, 2}}}) == 2);
    CHECK(condition(panel, 1) == 1);
    CHECK(condition(panel, 3) == Approx(.9));
    CHECK(condition(panel, 4) == condition(panel, 3));
    CHECK(checks == 2);
    panel.refresh({{"power", 1}});
    CHECK(checks == 4);
    REQUIRE(WearBinding::advance(panel, panel.key(), {1, {}, {{3, 1}, {4, 2}}}) == 4);
    CHECK(condition(panel, 1) == Approx(.99));
    CHECK(condition(panel, 3) == Approx(.75));
    CHECK(checks == 4);
}
TEST_CASE("A custom shutdown suspends elapsed wear and rejects reported use") {
    const auto model = layout();
    EquipmentPanel panel(1, 2, model, items());
    auto ticket = panel.preview({panel.key(), ChangeKind::upgrade, slot, 1, second});
    REQUIRE(Construction::plan(panel, ticket,
                               {false, false, false, {{"Stop", {{}, 3}, 0, {}, Shutdown::building}}})
                .allowed());
    REQUIRE(panel.order()->stops(5));
    const auto original = panel.inventory().records();
    CHECK(WearBinding::advance(panel, panel.key(), {1, .1}) == 0);
    CHECK_THROWS_AS(WearBinding::advance(panel, panel.key(), {1, .1, {{5, 2}}}), std::invalid_argument);
    CHECK(original == panel.inventory().records());
    REQUIRE(Construction::cancel(panel, panel.key()).result.allowed());
    CHECK(WearBinding::advance(panel, panel.key(), {1, .1, {{5, 2}}}) == 5);
}
TEST_CASE("Missing, exempt and incompatible equipment require no wear updates") {
    EquipmentPanel panel(
        1, 2, layout(),
        Inventory({part(1, exempt), part(2, "unknown:item", .5), {3, pump, slot, 2, "old", .6}}, 3));
    REQUIRE(panel.wear().size() == 0);
    const auto key = panel.key();
    CHECK(WearBinding::advance(panel, key, {12, .3}) == 0);
    CHECK(panel.key() == key);
    CHECK(condition(panel, 2) == .5);
    CHECK(condition(panel, 3) == .6);
    CHECK_THROWS_AS(WearBinding::advance(panel, key, {1, {}, {{1, 1}}}), std::invalid_argument);
}
WearRules structural() {
    auto result = rules();
    result.at(drive) = {WearSource::building};
    result.at(meter) = {WearSource::building, {}, 0, curve};
    return result;
}
TEST_CASE("Building-bound equipment shares one structural condition, apart from the machine") {
    const auto model = layout(structural());
    EquipmentPanel panel(1, 2, model, Inventory({part(1, pump), part(2, drive), part(3, meter)}, 3));
    REQUIRE(panel.wear().size() == 2);
    CHECK(WearBinding::advance(panel, panel.key(), {1, .9, {}, .5}) == 3);
    CHECK(condition(panel, 1) == .9);
    CHECK(condition(panel, 2) == .5);
    CHECK(condition(panel, 3) == .5);
    CHECK(model->wear->performance(panel.inventory().records()[2]) == Performance{.90});
    const auto key = panel.key();
    CHECK(WearBinding::advance(panel, key, {1}) == 0);
    CHECK(panel.key() == key);
    CHECK(WearBinding::advance(panel, key, {0, {}, {}, .8}) == 2);
    CHECK(condition(panel, 1) == .9);
    CHECK(condition(panel, 2) == .8);
    CHECK(condition(panel, 3) == .8);
}
TEST_CASE("Structural wear continues for inactive equipment and during work") {
    auto config = structural();
    config.at(second) = {WearSource::building};
    auto model = std::make_shared<EquipmentLayout>(*layout(config));
    Rules power;
    power.operation.push_back(
        {"Disconnected", [](const Conditions& ctx) { return ctx.properties.at("power") == 1; }});
    constexpr auto heater = "base:heater";
    REQUIRE(model->catalog.add({sizeof(MbfEquipment), heater, slot, 1}, power));
    config.emplace(heater, WearRule{WearSource::building});
    model->wear = std::make_shared<WearPlan>(model->catalog, config);
    EquipmentPanel inactive(1, 1, model, Inventory({part(1, heater)}, 1), {{"power", 0}});
    CHECK(WearBinding::advance(inactive, inactive.key(), {1, {}, {}, .7}) == 1);
    CHECK(condition(inactive, 1) == .7);

    EquipmentPanel panel(1, 2, model, Inventory({part(1, pump, .8), part(2, drive, .8)}, 2));
    const auto ticket = panel.preview({panel.key(), ChangeKind::replace, slot, 2, second});
    REQUIRE(Construction::plan(panel, ticket,
                               {false, false, false, {{"Stop", {{}, 2}, 0, {}, Shutdown::building}}})
                .allowed());
    REQUIRE(panel.order()->stops(1));
    CHECK(WearBinding::advance(panel, panel.key(), {1, .4, {}, .6}) == 1);
    CHECK(condition(panel, 1) == .8);
    CHECK(condition(panel, 2) == .6);
    REQUIRE(Construction::cancel(panel, panel.key()).result.allowed());

    const auto upgrade = panel.preview({panel.key(), ChangeKind::upgrade, slot, 1, second});
    REQUIRE(Construction::plan(panel, upgrade).allowed());
    REQUIRE(Construction::advance(panel, panel.key(), 1).allowed());
    CHECK(WearBinding::advance(panel, panel.key(), {1, .4, {}, .5}) == 1);
    CHECK(condition(panel, 1) == .8);
    CHECK(condition(panel, 2) == .5);
}
TEST_CASE("Installation joins the structural condition without renewal") {
    auto config = structural();
    EquipmentPanel panel(1, 1, layout(config), Inventory({part(1, drive, .4)}, 1));
    const auto apply = [&](ChangeKind kind, InstanceId serial, const std::string& id) {
        const auto edit = panel.preview({panel.key(), kind, slot, serial, id});
        REQUIRE(panel.apply(edit).allowed());
    };
    apply(ChangeKind::install, 0, meter);
    CHECK(condition(panel, 2) == .4);
    apply(ChangeKind::replace, 1, drive);
    CHECK(condition(panel, 1) == .4);
    CHECK(condition(panel, 2) == .4);
    apply(ChangeKind::remove, 2, {});
    apply(ChangeKind::remove, 3, {});
    apply(ChangeKind::install, 0, drive);
    CHECK(condition(panel, 1) == 1);
    CHECK(WearBinding::advance(panel, panel.key(), {0, {}, {}, .4}) == 1);
    CHECK(condition(panel, 1) == .4);
}
TEST_CASE("Differing saved structural conditions are made equal") {
    const auto model = layout(structural());
    EquipmentPanel panel(1, 2, model, Inventory({part(1, drive, .6), part(2, meter, .9)}, 2));
    CHECK(condition(panel, 1) == .6);
    CHECK(condition(panel, 2) == .6);
    CHECK_THROWS_AS(EquipmentPanel(1, 2, model, Inventory({part(1, pump, .5), part(2, second, .6)}, 2)),
                    std::invalid_argument);
}
TEST_CASE("Invalid structural rules, repair shares and readings fail") {
    const auto model = layout(structural());
    const auto reject = [&](WearRule rule) {
        CHECK_THROWS_AS(WearPlan(model->catalog, {{pump, rule}}), std::invalid_argument);
    };
    const auto nan = std::numeric_limits<double>::quiet_NaN();
    reject({WearSource::building, group});
    reject({WearSource::building, {}, .1});
    reject({WearSource::building, {}, 0, {{0, {}}, {.5, {}}}});
    for (const double share : {-.1, 1.1, nan, std::numeric_limits<double>::infinity()}) {
        reject({WearSource::exempt, {}, 0, {}, share});
        reject({WearSource::building, {}, 0, {}, share});
    }
    EquipmentPanel panel(1, 2, model, Inventory({part(1, drive)}, 1));
    const auto key = panel.key();
    for (const double reading : {-.1, 1.01, nan}) {
        CHECK_THROWS_AS(WearBinding::advance(panel, key, {0, {}, {}, reading}), std::invalid_argument);
    }
    CHECK(panel.key() == key);
    CHECK(condition(panel, 1) == 1);
}
TEST_CASE("Repair surcharge follows installation cost, wear and share") {
    auto model = layout(structural());
    model->details[drive].installation = {{{"steel", 2}, {"unused", 0}}, 8, 100};
    model->details[pump].installation = {{{"bricks", 4}}, 4};
    const Inventory four({part(1, drive, .5),
                          part(2, drive, .5),
                          part(3, drive, .5),
                          part(4, drive, .5),
                          part(5, pump, .5),
                          part(6, meter, .5),
                          part(7, "absent:item", .5),
                          {8, drive, slot, 2, "old", .5}},
                         8);
    EquipmentPanel panel(1, 2, model, four);
    const auto key = panel.key();
    CHECK(repair_surcharge(panel, WearSource::building) == WorkCost{{{"steel", 1}}, 4, 50});
    CHECK(repair_surcharge(panel, WearSource::native) == WorkCost{{{"bricks", .5}}, .5});
    CHECK(panel.key() == key);
    CHECK(panel.inventory().records() == four.records());
    for (const auto source : {WearSource::exempt, WearSource::elapsed, WearSource::use}) {
        CHECK_THROWS_AS((void)repair_surcharge(panel, source), std::invalid_argument);
    }

    auto config = structural();
    config.at(drive).repair_share = .5;
    model->wear = std::make_shared<WearPlan>(model->catalog, config);
    CHECK(repair_surcharge(EquipmentPanel(1, 2, model, four), WearSource::building) ==
          WorkCost{{{"steel", 2}}, 8, 100});
    config.at(drive).repair_share = 0;
    model->wear = std::make_shared<WearPlan>(model->catalog, config);
    CHECK(repair_surcharge(EquipmentPanel(1, 2, model, four), WearSource::building) == WorkCost{});
    CHECK(repair_surcharge(EquipmentPanel(1, 2, layout(structural()), Inventory({part(1, drive, .5)}, 1)),
                           WearSource::building) == WorkCost{});
    model->wear.reset();
    CHECK(repair_surcharge(EquipmentPanel(1, 2, model, four), WearSource::building) == WorkCost{});
    model = layout(structural());
    model->details[drive].installation.workdays = 8;
    CHECK(repair_surcharge(EquipmentPanel(1, 2, model, Inventory({part(1, drive)}, 1)),
                           WearSource::building) == WorkCost{});
}
} // namespace
