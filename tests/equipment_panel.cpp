#include "equipment_dialog.hpp"
#include <algorithm>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <limits>
#include <stdexcept>
#include <utility>

namespace {
using namespace mbf;
using Catch::Approx;
const Properties ready{{"power", 1}, {"research", 1}};
constexpr auto drive = "base:drive";
constexpr auto basic = "base:basic";
constexpr auto better = "add:industrial";

std::shared_ptr<EquipmentLayout> layout() {
    auto result = std::make_shared<EquipmentLayout>();
    REQUIRE(result->slots.define("base", drive, {3, false, {"add"}}));
    REQUIRE(result->slots.define("base", "base:service", {1}));
    Rules standard;
    standard.display_name = "Standard motor";
    REQUIRE(result->catalog.add({sizeof(MbfEquipment), basic, drive, 1}, standard));
    Rules advanced;
    advanced.display_name = "Industrial motor";
    advanced.limit = 1;
    advanced.installation.push_back({"Complete research.", property_in("research", 1, 1)});
    advanced.operation.push_back({"Connect power.", property_in("power", 1, 1)});
    REQUIRE(result->catalog.add({sizeof(MbfEquipment), better, drive, 2}, advanced));
    REQUIRE(result->catalog.add({sizeof(MbfEquipment), "other:engine", drive, 1}));
    Rules controller;
    controller.operation.push_back({"Install a standard motor.", quantity_in(basic, 1, 3)});
    REQUIRE(result->catalog.add({sizeof(MbfEquipment), "base:control", "base:service", 1}, controller));
    result->details[basic].installation = {{{"steel", 3}}, 1, 5};
    result->details[basic].removal = {{{"steel", .1}}, .5, 1};
    result->details[better].installation = {{{"steel", 5}, {"copper", .3}}, 2, 20};
    result->details[better].upgrades_from.insert(basic);
    result->details[better].allow_same_type = false;
    const std::vector<PropertyDefinition> properties{{"base", "base:output", {{"base:add", Stacking::flat}}}};
    const std::vector<Modifier> effects{
        {"base", "base:basic_effect", basic, "base:output", "base:add", 5},
        {"add", "add:boost", better, "base:output", "base:add", 25},
        {"base", "base:control_effect", "base:control", "base:output", "base:add", 10}};
    result->effects = std::make_shared<ModifierPlan>(result->catalog, properties, effects);
    result->bases = {{"base:output", 100}};
    return result;
}

EquipmentChoice choice(const EquipmentPanel& panel, const std::string& id, InstanceId serial = 0,
                       const std::string& category = drive) {
    const auto choices = panel.choices(category, serial);
    const auto found = std::find_if(choices.begin(), choices.end(),
                                    [&](const auto& item) { return item.change.equipment == id; });
    REQUIRE(found != choices.end());
    return *found;
}

InstanceId install(EquipmentPanel& panel, const std::string& id, const std::string& category = drive) {
    const auto result = panel.apply(panel.preview(choice(panel, id, 0, category).change));
    REQUIRE(result.allowed());
    return result.serial;
}

TEST_CASE("Slot groups include empty capacity and stable unavailable choices") {
    EquipmentPanel panel(1, 1, layout());
    const auto view = panel.view();
    REQUIRE(view.groups.size() == 2);
    CHECK(view.groups[0].category == drive);
    CHECK(view.groups[0].free == 3);
    CHECK(view.groups[0].items.empty());
    CHECK(view.groups[1].free == 1);
    const auto choices = panel.choices(drive);
    REQUIRE(choices.size() == 3);
    CHECK(choices[0].name == "Industrial motor");
    CHECK(choices[0].slots == 2);
    CHECK(choices[0].installation.reason == Reason::unmet_requirement);
    CHECK(choices[0].installation.detail == "Complete research.");
    CHECK(choices[0].operating_requirements.front() == "Connect power.");
    CHECK(choices[0].installation_cost.materials.at("steel") == 5);
    CHECK(choices[1].installation.allowed());
    CHECK(choices[2].name == "other:engine");
    CHECK(choices[2].installation.reason == Reason::incompatible);
    CHECK(panel.choices("base:unknown").empty());
    const auto locked = panel.preview(choices[0].change);
    CHECK_FALSE(panel.apply(locked).allowed());
    CHECK(panel.inventory().records().empty());
}

TEST_CASE("Preview includes removal costs and all dependent operating effects") {
    EquipmentPanel panel(1, 3, layout(), {}, ready);
    const auto old = install(panel, basic);
    const auto controller = install(panel, "base:control", "base:service");
    const auto upgrade = choice(panel, better, old);
    CHECK(upgrade.change.kind == ChangeKind::upgrade);
    const auto before = panel.inventory().records();
    const auto next = panel.preview(upgrade.change);
    REQUIRE(next.result.allowed());
    CHECK(next.operation->allowed());
    REQUIRE(next.effects.size() == 1);
    CHECK(next.effects[0].before == 115);
    CHECK(next.effects[0].after == 125);
    CHECK(next.cost.money == 21);
    CHECK(next.cost.workdays == 2.5);
    CHECK(next.cost.materials.at("steel") == Approx(5.1));
    CHECK(next.cost.materials.at("copper") == Approx(.3));
    CHECK(panel.inventory().records() == before);
    const auto completed = panel.apply(next);
    REQUIRE(completed.allowed());
    CHECK(completed.serial > controller);
    const auto display = panel.view();
    CHECK(display.groups.front().used == 2);
    CHECK(display.groups.front().free == 1);
    CHECK(display.groups.front().items.front().source == "add");
    CHECK(display.groups.back().items.front().operation.detail == "Install a standard motor.");
    CHECK(choice(panel, better).installation.reason == Reason::quantity_limit);
    CHECK(choice(panel, better, completed.serial).installation.reason == Reason::incompatible);
    const auto downgrade = choice(panel, basic, completed.serial);
    CHECK(downgrade.change.kind == ChangeKind::replace);
    REQUIRE(panel.apply(panel.preview(downgrade.change)).allowed());
    CHECK(panel.view().groups.back().items.front().operation.allowed());
    const auto remove = panel.preview(panel.view().groups.front().items.front().removal);
    CHECK(remove.effects.front().after == 100);
    CHECK(remove.cost.workdays == .5);
    REQUIRE(panel.apply(remove).allowed());
    CHECK(panel.view().groups.front().free == 3);
}

TEST_CASE("Installation can succeed before operating requirements are met") {
    EquipmentPanel panel(1, 4, layout(), {}, {{"research", 1}});
    const auto ticket = panel.preview(choice(panel, better).change);
    CHECK(ticket.result.allowed());
    REQUIRE(ticket.operation.has_value());
    CHECK(ticket.operation->reason == Reason::unmet_requirement);
    CHECK(ticket.effects.empty());
    REQUIRE(panel.apply(ticket).allowed());
    CHECK_FALSE(panel.view().groups.front().items.front().operation.allowed());
    panel.refresh({{"power", 1}});
    CHECK(panel.view().groups.front().items.front().operation.allowed());
    const auto before = panel.preview(panel.view().groups.front().items.front().removal);
    CHECK(before.effects.front().before == 125);
    CHECK(before.effects.front().after == 100);
}

TEST_CASE("An unconfirmed placeholder retains its serial state name and occupied slots") {
    const Installed lost{76, "lost:motor", "lost:bay", 3, "Old motor", .32, "a", "b"};
    EquipmentPanel panel(1, 1, layout(), Inventory({lost}, 76));
    const auto view = panel.view();
    REQUIRE(view.groups.size() == 3);
    const auto& group = view.groups.back();
    CHECK(group.unavailable);
    CHECK(group.used == 3);
    CHECK(group.free == 0);
    const auto& row = group.items.front();
    CHECK(row.placeholder);
    CHECK(row.condition == Approx(.32));
    CHECK(row.name == "Old motor");
    CHECK(row.source == "lost");
    CHECK(row.operation.reason == Reason::missing_definition);
    const auto ticket = panel.preview(row.removal);
    CHECK(ticket.permanent_removal);
    CHECK(ticket.cost == WorkCost{});
    CHECK(panel.apply(ticket).reason == Reason::confirmation_required);
    CHECK(panel.inventory().records().front() == lost);
    CHECK(panel.apply(ticket, Confirmation::discard_placeholder).allowed());
    CHECK(panel.inventory().records().empty());
    CHECK(panel.inventory().last_serial() == 76);
    CHECK(panel.view().groups.size() == 2);
}

TEST_CASE("Changed definitions cannot replace a placeholder without explicit removal") {
    const Installed changed{3, basic, drive, 2, "Original motor", .25};
    EquipmentPanel panel(1, 1, layout(), Inventory({changed}, 3), ready);
    const auto display = panel.view();
    const auto& row = display.groups.front().items.front();
    CHECK(row.name == "Original motor");
    CHECK(row.placeholder);
    CHECK(row.operation.reason == Reason::incompatible);
    CHECK(choice(panel, better, 3).installation.reason == Reason::missing_definition);
    CHECK(panel.preview(row.removal).permanent_removal);
    CHECK(panel.inventory().records().front() == changed);
}

TEST_CASE("Refresh and successful edits invalidate all prior tickets across views") {
    const auto schema = layout();
    EquipmentPanel panel(1, 1, schema, {}, ready);
    EquipmentPanel other(1, 2, schema, {}, ready);
    EquipmentPanel later(2, 1, schema, {}, ready);
    const auto old = panel.preview(choice(panel, better).change);
    CHECK(other.apply(old).reason == Reason::stale_preview);
    CHECK(later.apply(old).reason == Reason::stale_preview);
    panel.refresh({});
    CHECK(panel.apply(old).reason == Reason::stale_preview);
    CHECK(panel.inventory().records().empty());
    const auto one = panel.preview(choice(panel, basic).change);
    const auto two = panel.preview(choice(panel, basic).change);
    REQUIRE(panel.apply(one).allowed());
    CHECK(panel.apply(one).reason == Reason::stale_preview);
    CHECK(panel.apply(two).reason == Reason::stale_preview);
    CHECK(panel.inventory().records().size() == 1);
    CHECK(other.inventory().records().empty());
}

TEST_CASE("Work can lock one item or the full building without deactivating equipment") {
    EquipmentPanel panel(1, 1, layout(), {}, ready);
    const auto serial = install(panel, basic);
    panel.refresh(ready, WorkStatus{"Install", .35, serial});
    const auto view = panel.view();
    CHECK(view.work->fraction == Approx(.35));
    CHECK(view.groups.front().items.front().operation.allowed());
    CHECK(panel.preview(view.groups.front().items.front().removal).result.reason == Reason::busy);
    CHECK(choice(panel, better, serial).installation.detail == "Install");
    CHECK(choice(panel, better).installation.allowed());
    panel.refresh(ready, WorkStatus{"Delivery", .1});
    CHECK(choice(panel, basic).installation.reason == Reason::busy);
    const auto key = panel.key();
    CHECK_THROWS_AS(panel.refresh({}, WorkStatus{"Delivery", 1.01}), std::invalid_argument);
    CHECK_THROWS_AS(panel.refresh({}, WorkStatus{"", 0}), std::invalid_argument);
    CHECK_THROWS_AS(panel.refresh({}, WorkStatus{"Removal", .1, 50}), std::invalid_argument);
    CHECK(panel.key() == key);
    CHECK(panel.view().work->stage == "Delivery");
    panel.refresh(ready);
    CHECK(choice(panel, basic).installation.allowed());
}

TEST_CASE("A replacement gives the old item to the deposit before it commits") {
    EquipmentPanel panel(1, 1, layout(), {}, ready);
    const auto serial = install(panel, basic);
    const auto ticket = panel.preview(choice(panel, better, serial).change);
    std::vector<std::string> removed;
    const auto refused = panel.apply(ticket, Confirmation::normal, [&](const std::string& id) {
        removed.push_back(id);
        return false;
    });
    CHECK(refused.reason == Reason::insufficient_space);
    CHECK(panel.inventory().records().front().id == basic);
    const auto done = panel.apply(ticket, Confirmation::normal, [&](const std::string& id) {
        removed.push_back(id);
        return true;
    });
    REQUIRE(done.allowed());
    CHECK(removed == std::vector<std::string>{basic, basic});
    CHECK(panel.inventory().records().front().id == better);
    // An installation has nothing to deposit.
    EquipmentPanel empty(1, 2, layout(), {}, ready);
    const auto added = empty.apply(empty.preview(choice(empty, basic).change), Confirmation::normal,
                                   [](const std::string&) { return false; });
    CHECK(added.allowed());
}

TEST_CASE("Wrong action category and modified costs cannot bypass the current checks") {
    EquipmentPanel panel(1, 1, layout(), {}, ready);
    const auto serial = install(panel, basic);
    auto request = choice(panel, better, serial).change;
    request.kind = ChangeKind::replace;
    CHECK(panel.preview(request).result.reason == Reason::invalid_request);
    request.kind = ChangeKind::upgrade;
    request.category = "base:service";
    CHECK(panel.preview(request).result.reason == Reason::incompatible);
    request.category = drive;
    request.serial = 999;
    CHECK(panel.preview(request).result.reason == Reason::unknown_instance);
    request.serial = serial;
    auto ticket = panel.preview(request);
    ticket.cost.money = 0;
    CHECK(panel.apply(ticket).reason == Reason::stale_preview);
    ticket = panel.preview(request);
    ticket.effects.clear();
    CHECK(panel.apply(ticket).reason == Reason::stale_preview);
    CHECK(panel.inventory().records().front().serial == serial);
}

TEST_CASE("Changing a callback result cannot silently change the approved action") {
    auto schema = layout();
    bool enabled = true;
    Rules extra;
    extra.operation.push_back({"Requires service.", [&](const Conditions&) { return enabled; }});
    REQUIRE(schema->catalog.add({sizeof(MbfEquipment), "base:test", drive, 1}, extra));
    EquipmentPanel panel(1, 1, schema);
    const auto ticket = panel.preview(choice(panel, "base:test").change);
    CHECK(ticket.operation->allowed());
    enabled = false;
    CHECK(panel.apply(ticket).reason == Reason::stale_preview);
    CHECK(panel.inventory().records().empty());
}

TEST_CASE("Invalid costs and failed property previews leave inventory unchanged") {
    auto schema = layout();
    schema->details[better].removal.money = -1;
    CHECK_THROWS_AS(EquipmentPanel(1, 1, schema), std::invalid_argument);
    schema->details[better].removal.money = 0;
    schema->details[better].installation.workdays = std::numeric_limits<double>::quiet_NaN();
    CHECK_THROWS_AS(EquipmentPanel(1, 1, schema), std::invalid_argument);
    schema->details[better].installation.workdays = 2;
    schema->bases["base:absent"] = 1;
    EquipmentPanel panel(1, 1, schema);
    const auto ticket = panel.preview(choice(panel, basic).change);
    CHECK(ticket.result.reason == Reason::invalid_check);
    CHECK_FALSE(panel.apply(ticket).allowed());
    CHECK(panel.inventory().records().empty());
}

TEST_CASE("The panel uses a compact group for large capacities and checks every replacement size") {
    auto schema = layout();
    REQUIRE(schema->slots.define("base", "base:large", {std::numeric_limits<std::uint32_t>::max()}));
    EquipmentPanel panel(1, 1, schema, {}, ready);
    const auto original = panel.view();
    REQUIRE(original.groups.size() == 3);
    CHECK(original.groups[1].free == std::numeric_limits<std::uint32_t>::max());
    const auto serial = install(panel, basic);
    static_cast<void>(install(panel, basic));
    static_cast<void>(install(panel, basic));
    CHECK(choice(panel, better, serial).installation.reason == Reason::insufficient_space);
    CHECK(choice(panel, basic, serial).installation.allowed());
}
} // namespace

namespace {
TEST_CASE("Navigation consumes Escape only when an equipment page is open") {
    EquipmentPanel panel(22, 4, layout(), {}, ready);
    EquipmentDialog ui;
    CHECK_FALSE(ui.escape());
    ui.open(panel);
    CHECK(ui.page() == EquipmentPage::overview);
    CHECK_FALSE(ui.select(panel, "missing:category"));
    CHECK_FALSE(ui.select(panel, drive, 17));
    REQUIRE(ui.select(panel, drive));
    CHECK(ui.page() == EquipmentPage::selection);
    REQUIRE(ui.options().size() == 3);
    CHECK(ui.inspect(panel, ui.options()[2].change).reason == Reason::incompatible);
    CHECK(ui.inspect(panel, choice(panel, "base:control", 0, "base:service").change).reason ==
          Reason::invalid_request);
    CHECK_FALSE(ui.review());
    REQUIRE(ui.inspect(panel, ui.options()[0].change).allowed());
    REQUIRE(ui.review().has_value());
    CHECK(ui.review()->cost.workdays == 2);
    CHECK(ui.escape());
    CHECK_FALSE(ui.review());
    CHECK(ui.page() == EquipmentPage::selection);
    CHECK(ui.escape());
    CHECK(ui.options().empty());
    CHECK(ui.page() == EquipmentPage::overview);
    CHECK(ui.escape());
    CHECK_FALSE(ui.escape());
    CHECK(ui.overview().groups.empty());
    CHECK(panel.inventory().records().empty());
}

TEST_CASE("Dialog refresh discards outdated selections and invalidates the previous building") {
    const auto schema = layout();
    EquipmentPanel first(8, 4, schema, {}, ready);
    EquipmentPanel second(8, 5, schema, {}, ready);
    EquipmentPanel replacement(9, 4, schema, {}, ready);
    EquipmentDialog dialog;
    dialog.open(first);
    REQUIRE(dialog.select(first, drive));
    first.refresh({});
    CHECK(dialog.inspect(first, dialog.options().front().change).reason == Reason::stale_preview);
    CHECK(dialog.page() == EquipmentPage::overview);
    REQUIRE(dialog.select(first, drive));
    REQUIRE(dialog.inspect(first, dialog.options()[1].change).allowed());
    CHECK(dialog.submit(second).reason == Reason::stale_preview);
    CHECK(dialog.page() == EquipmentPage::closed);
    CHECK(second.inventory().records().empty());
    dialog.open(first);
    REQUIRE(dialog.select(first, drive));
    REQUIRE(dialog.inspect(first, dialog.options()[1].change).allowed());
    first.refresh(ready);
    CHECK(dialog.submit(first).reason == Reason::stale_preview);
    CHECK_FALSE(dialog.review());
    CHECK_FALSE(dialog.synchronize(replacement));
    CHECK(dialog.page() == EquipmentPage::closed);
    CHECK(first.inventory().records().empty());
}

TEST_CASE("Equipment confirmation updates the overview once and a failed callback clears the ticket") {
    auto schema = layout();
    bool permit = true;
    Rules gated;
    gated.installation.push_back({"Requires access.", [&](const Conditions&) { return permit; }});
    REQUIRE(schema->catalog.add({sizeof(MbfEquipment), "base:gated", drive, 1}, gated));
    EquipmentPanel panel(1, 1, schema, {}, ready);
    EquipmentDialog dialog;
    dialog.open(panel);
    REQUIRE(dialog.select(panel, drive));
    REQUIRE(dialog.inspect(panel, choice(panel, "base:gated").change).allowed());
    permit = false;
    CHECK(dialog.submit(panel).reason == Reason::unmet_requirement);
    CHECK_FALSE(dialog.review());
    CHECK(panel.inventory().records().empty());
    CHECK(dialog.page() == EquipmentPage::overview);
    REQUIRE(dialog.select(panel, drive));
    REQUIRE(dialog.inspect(panel, choice(panel, basic).change).allowed());
    const auto first = dialog.submit(panel);
    REQUIRE(first.allowed());
    CHECK(dialog.overview().groups.front().free == 2);
    CHECK_FALSE(dialog.submit(panel).allowed());
    REQUIRE(dialog.select(panel, drive, first.serial));
    REQUIRE(dialog.inspect(panel, choice(panel, better, first.serial).change).allowed());
    REQUIRE(dialog.submit(panel).allowed());
    CHECK(dialog.overview().groups.front().free == 1);
    CHECK(panel.inventory().records().size() == 1);
    CHECK(panel.inventory().records().front().id == better);
}

TEST_CASE("Missing equipment always requires a separate warning and explicit confirmation") {
    const Installed lost{76, "lost:motor", "lost:bay", 3, "Old motor", .32, "a", "b"};
    EquipmentPanel panel(1, 1, layout(), Inventory({lost}, 76));
    EquipmentDialog dialog;
    dialog.open(panel);
    REQUIRE(dialog.select(panel, "lost:bay", 76));
    REQUIRE(dialog.removal().has_value());
    CHECK(dialog.options().empty());
    REQUIRE(dialog.inspect(panel, *dialog.removal()).allowed());
    CHECK(dialog.submit(panel, Confirmation::discard_placeholder).reason == Reason::confirmation_required);
    CHECK(dialog.page() == EquipmentPage::confirm_loss);
    CHECK(dialog.escape());
    CHECK(dialog.page() == EquipmentPage::review);
    CHECK(dialog.submit(panel).reason == Reason::confirmation_required);
    CHECK(dialog.submit(panel).reason == Reason::confirmation_required);
    CHECK(panel.inventory().records().front() == lost);
    CHECK(dialog.submit(panel, Confirmation::discard_placeholder).allowed());
    CHECK(dialog.page() == EquipmentPage::overview);
    CHECK(panel.inventory().records().empty());
}
} // namespace
