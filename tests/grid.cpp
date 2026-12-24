#include "grid.hpp"
#include "effects.hpp"
#include "equipment.hpp"
#include "inventory_service.hpp"
#include "native_chain.hpp"
#include "save_codec.hpp"
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <mbf/buildings.h>
#include <mbf/effects.h>
using namespace mbf;
TEST_CASE("Native chain accepts original code and Tesmio jump only") {
    constexpr unsigned char original[16]{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    unsigned char jump[16]{0xff, 0x25, 0, 0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 8, 0x90, 0x90};
    CHECK(native::chain_size(original, original) == 16);
    CHECK(native::chain_size(jump, original) == 14);
    jump[15] = 0xcc;
    CHECK(native::chain_size(jump, original) == 0);
    jump[15] = 16;
    CHECK(native::chain_size(jump, original) == 14);
    jump[2] = 1;
    CHECK(native::chain_size(jump, original) == 0);
}
TEST_CASE("Grid preserves gaps, verifies anchors and rejects stale choices") {
    auto& api = equipment_service();
    const auto* ext = mbfGrid(&api);
    REQUIRE(ext);
    constexpr auto drive = "example:motor";
    constexpr auto turbo = "example:turbo";
    for (auto id : {drive, turbo}) {
        const MbfEquipment part{sizeof(MbfEquipment), id, "example:motors",
                                std::strcmp(id, drive) == 0 ? 1u : 2u};
        REQUIRE(api.registerEquipment(&part) == MBF_OK);
    }
    const MbfBuildingGroup group{"example:motors", "Motors", 4, 1, drive};
    const MbfBuildingProfile profile{sizeof(MbfBuildingProfile), 22, "works", 1, &group};
    const std::string pixels(120, '4');
    const MbfGridPart parts[]{{drive, "Motor", "Standard motor", nullptr, 4},
                              {turbo, "Turbo", "Double motor", pixels.c_str(), 1}};
    REQUIRE(ext->configure(&profile, parts, 2, nullptr) == MBF_OK);
    const grid::Site a{"works", 1, 2}, b{"works", 2, 3};
    const grid::Anchors sites{{a, "works:1"}, {b, "works:2"}, {{"works", 3, 4}, "works:3"}};
    const auto first = *grid::view(a, 22);
    REQUIRE(first.groups.at(0).cells.size() == 4);
    CHECK(first.groups[0].cells[0].installed->pixels.size() == 120);
    CHECK(first.groups[0].cells[1].choices.at(1).pixels == pixels);
    CHECK_FALSE(grid::change(first, 3, turbo));
    REQUIRE(grid::change(first, 2, turbo));
    CHECK_FALSE(grid::change(first, 1, drive));
    const auto next = *grid::view(a, 22);
    CHECK(next.groups[0].cells[2].serial == next.groups[0].cells[3].serial);
    CHECK_FALSE(next.groups[0].cells[1].installed);
    static int deposits{};
    grid::set_deposit(
        [](const grid::Site&, uint32_t type, std::string_view, const grid::Part& removed) noexcept {
            return ++deposits == 2 && type == 22 && removed.id == "example:motor";
        });
    CHECK_FALSE(grid::change(next, 0, {}));
    CHECK(grid::current(next));
    REQUIRE(grid::change(next, 0, {}));
    CHECK_FALSE(grid::change(next, 0, {}));
    CHECK(deposits == 2);
    grid::set_deposit(nullptr);
    CHECK(grid::view(b, 22)->groups[0].cells[0].installed != nullptr);
    const auto saved = grid::capture(sites);
    grid::clear();
    CHECK_THROWS(grid::restore(saved, {{a, "wrong"}, {b, "works:2"}}));
    CHECK_THROWS(grid::restore(saved.substr(1), sites));
    grid::restore(saved, sites);
    uint32_t unopened[2]{};
    CHECK(ext->counts("works", 3, 4, unopened, 2) == MBF_OK);
    CHECK(unopened[0] == 1);
    auto restored = *grid::view(a, 22);
    CHECK_FALSE(restored.groups[0].cells[0].installed);
    CHECK(restored.groups[0].cells[2].installed->id == turbo);
    CHECK_FALSE(restored.groups[0].cells[0].choices[1].available);
    uint32_t counts[2]{};
    CHECK(ext->counts("works", 1, 2, counts, 2) == MBF_OK);
    CHECK(counts[0] == 0);
    CHECK(counts[1] == 1);
    grid::clear(grid::Block::unavailable);
    CHECK_FALSE(grid::change(restored, 2, {}));
    CHECK(grid::view(a, 22)->blocked);
    CHECK_THROWS(grid::capture(sites));
    grid::clear();
}

TEST_CASE("Controller order reserves a slot through reload and commits only once") {
    auto& api = equipment_service();
    const auto* ext = mbfGrid(&api);
    auto id = "heating:plant.temperature_control";
    const MbfEquipment part{sizeof(MbfEquipment), id, "heating:aux", 1};
    REQUIRE(api.registerEquipment(&part) == MBF_OK);
    const MbfBuildingGroup group{"heating:aux", "Auxiliary", 3, 0, nullptr};
    const MbfBuildingProfile profile{sizeof(MbfBuildingProfile), 70, "heating_plant_small", 1, &group};
    const MbfGridPart parts[]{{id, "Controller", "Heat control", nullptr, 1}};
    REQUIRE(ext->configure(&profile, parts, 1, nullptr) == MBF_OK);
    grid::clear();
    grid::enable_installation(true);
    grid::Site site{"heating_plant_small", 1, 2};
    const grid::Anchors anchors{{site, "anchor"}};
    auto view = [&]() { return grid::view(site, 70, "anchor"); };
    grid::set_recipe_reader([](const char*) { return std::string("workdays:4,bricks:1"); });
    REQUIRE(grid::change(*view(), 1, id));
    REQUIRE(grid::installation(site)->recipe.days == 4);
    grid::set_recipe_reader(nullptr);
    REQUIRE(grid::installation(site)->recipe.days == 4);
    REQUIRE(view()->installing);
    REQUIRE_FALSE(view()->groups[0].cells[1].installed);
    REQUIRE_FALSE(grid::change(*view(), 0, id));
    auto ticket = *grid::installation(site);
    REQUIRE_FALSE(grid::activate(ticket));
    REQUIRE_FALSE(grid::transition(ticket, grid::InstallPhase::complete));
    REQUIRE(grid::abandon(ticket));
    REQUIRE_FALSE(view()->pending);
    REQUIRE(grid::change(*view(), 1, id));
    REQUIRE_FALSE(grid::abandon(ticket));
    REQUIRE(view()->queued);
    REQUIRE(grid::transition(*grid::installation(site), grid::InstallPhase::active));
    REQUIRE_FALSE(view()->queued);
    auto snapshot = grid::capture(anchors);
    grid::clear();
    REQUIRE_FALSE(grid::installation(site));
    REQUIRE_THROWS(grid::restore(snapshot, {{site, "wrong"}}));
    grid::restore("MBFI1 1 1 anchor\n" + snapshot.substr(snapshot.find('\n', snapshot.find('\n') + 1) + 1),
                  anchors);
    REQUIRE(grid::installation(site)->module == id);
    grid::restore(snapshot, anchors);
    REQUIRE(view()->installing);
    REQUIRE_FALSE(grid::activate(*grid::installation(site)));
    REQUIRE(grid::transition(*grid::installation(site), grid::InstallPhase::complete));
    auto done = *grid::installation(site);
    REQUIRE(grid::activate(done));
    REQUIRE_FALSE(grid::activate(done));
    REQUIRE_FALSE(grid::installation(site));
    REQUIRE(view()->groups[0].cells[1].installed);
    grid::clear();
    grid::enable_installation(false);
}

TEST_CASE("Construction bills and orders are independent across buildings") {
    auto& api = equipment_service();
    auto* ext = mbfConstruction(&api);
    REQUIRE(ext);
    const MbfEquipment first{sizeof(MbfEquipment), "test:fan", "test:vent", 1},
        second{sizeof(MbfEquipment), "test:pump", "test:vent", 1};
    REQUIRE(api.registerEquipment(&first) == MBF_OK);
    REQUIRE(api.registerEquipment(&second) == MBF_OK);
    const MbfBuildingGroup group{"test:vent", "Ventilation", 2, 0, nullptr};
    const MbfBuildingProfile profile{sizeof(MbfBuildingProfile), 55, "test_factory", 1, &group};
    const MbfGridPart parts[]{{"test:fan", "Fan", "Air", nullptr, 1},
                              {"test:pump", "Pump", "Water", nullptr, 1}};
    MbfConstructionMaterial materials[]{{"steel", 0.9F}, {"steel", 2}};
    MbfConstructionBill bills[]{{"test:fan", 3.6F, 2, materials}, {"test:pump", 5, 0, nullptr}};
    static int calls{};
    auto configure = [&]() {
        return ext->configureConstruction(
            &profile, parts, 2,
            [](uint64_t, const char*, uint32_t) -> uint32_t { return ++calls == 1 ? MBF_DENIED : MBF_OK; },
            nullptr, bills);
    };
    REQUIRE(configure() == MBF_INVALID);
    materials[1].resource = "bricks";
    REQUIRE(configure() == MBF_OK);
    materials[0].tonnes = 9;
    grid::clear();
    grid::enable_installation(true);
    grid::Site a{"test_factory", 1, 2}, b{"test_factory", 3, 4};
    grid::Anchors anchors{{a, "one"}, {b, "two"}};
    auto view = [&](const auto& site) { return grid::view(site, 55, anchors.at(site)); };
    REQUIRE(grid::change(*view(a), 0, "test:fan"));
    REQUIRE_FALSE(grid::change(*view(a), 1, "test:pump"));
    REQUIRE(grid::change(*view(b), 1, "test:pump"));
    REQUIRE(grid::transition(*grid::installation(a), grid::InstallPhase::active));
    auto old = *grid::installation(a);
    auto save = grid::capture(anchors);
    grid::clear();
    grid::restore(save, anchors);
    REQUIRE(grid::installations().size() == 2);
    REQUIRE_FALSE(grid::abandon(old));
    REQUIRE(grid::installation(a)->recipe == grid::parse_recipe("workdays:3.6,steel:0.9,bricks:2"));
    REQUIRE(grid::installation(b)->recipe.days == 5);
    REQUIRE(grid::abandon(*grid::installation(b)));
    REQUIRE(grid::change(*view(b), 1, "test:fan"));
    REQUIRE(grid::transition(*grid::installation(b), grid::InstallPhase::active));
    REQUIRE(grid::transition(*grid::installation(a), grid::InstallPhase::complete));
    REQUIRE(grid::activate(*grid::installation(a)));
    REQUIRE(view(a)->groups[0].cells[0].installed);
    REQUIRE(grid::installation(b)->phase == grid::InstallPhase::active);
    REQUIRE_FALSE(view(b)->groups[0].cells[1].installed);
    grid::link(b, 73, Inventory{});
    REQUIRE(grid::transition(*grid::installation(b), grid::InstallPhase::complete));
    auto completed = *grid::installation(b);
    REQUIRE_FALSE(grid::activate(completed));
    REQUIRE(grid::activate(completed));
    REQUIRE_FALSE(grid::activate(completed));
    REQUIRE(calls == 2);
    REQUIRE(grid::installation(b));
    REQUIRE(grid::capture(anchors).starts_with("MBFI2 1"));
    grid::sync(73, Inventory({Installed{1, "test:fan", "test:vent", 1, "Fan"}}, 1));
    REQUIRE_FALSE(grid::installation(b));
    REQUIRE(view(b)->groups[0].cells[1].installed);
    REQUIRE_FALSE(grid::activate(completed));
    grid::clear();
    grid::enable_installation(false);
}
TEST_CASE("Grid production uses stored, initial and linked inventories") {
    auto& api = equipment_service();
    const auto* ext = mbfGrid(&api);
    constexpr char package[] = R"({"version":1,"equipment":[
{"id":"power:boost","category":"power:unit","slots":1,"effects":[{"id":"power:boost_rate",
 "property":"mbf:production_rate","group":"mbf:additive","value":0.5,"electricity":"keep"}]},
{"id":"power:wired","category":"power:unit","slots":1,
 "operation":[{"property":"power:supply","min":1,"message":"Supply power."}],
 "effects":[{"id":"power:wired_rate","property":"mbf:production_rate","group":"mbf:additive","value":1,
 "electricity":"scale"}]}]})";
    REQUIRE(effect_service().loadEquipment("power", package, sizeof(package) - 1) == MBF_OK);
    const MbfGridPart parts[]{{"power:boost", "Boost", "Boost", nullptr, 4},
                              {"power:wired", "Wired", "Wired", nullptr, 4}};
    const MbfBuildingGroup group{"power:unit", "Units", 4, 1, "power:boost"};
    const MbfBuildingProfile local{sizeof(MbfBuildingProfile), 6, "power_local", 1, &group};
    const MbfBuildingProfile owned{sizeof(MbfBuildingProfile), 6, "power_owned", 1, &group};
    REQUIRE(ext->configure(&local, parts, 2, nullptr) == MBF_OK);
    REQUIRE(ext->configure(&owned, parts, 2,
                           [](uint64_t, const char*, uint32_t) -> uint32_t { return MBF_DENIED; }) == MBF_OK);
    grid::clear();
    const grid::Site site{"power_local", 1, 2}, other{"power_owned", 1, 2};
    const auto amount = [&](const grid::Site& at, std::string_view anchor) {
        const auto value = grid::production(at, 6, anchor);
        return value ? value->amount : -1.;
    };
    // The initial inventory. The query creates no store.
    CHECK(amount(site, "one") == 1.5);
    CHECK(amount(site, "one") == 1.5);
    CHECK(grid::production(site, 6, "one")->electricity == 1);
    uint32_t counts[2]{};
    CHECK(ext->counts("power_local", 1, 2, counts, 2) == MBF_NOT_FOUND);
    CHECK(amount(site, "one") == 1.5);
    CHECK_FALSE(grid::production(site, 7, "one"));
    CHECK_FALSE(grid::production({"power_missing", 1, 2}, 6, "one"));
    // A stored inventory, with a change after the first calculation.
    REQUIRE(grid::change(*grid::view(site, 6, "one"), 1, "power:boost"));
    CHECK(amount(site, "one") == 2);
    CHECK(amount(site, "two") == 1.5);
    // The operation of this module requires a property. It stays inactive.
    REQUIRE(grid::change(*grid::view(site, 6, "one"), 2, "power:wired"));
    CHECK(amount(site, "one") == 2);
    REQUIRE(grid::change(*grid::view(site, 6, "one"), 1, {}));
    CHECK(amount(site, "one") == 1.5);
    // A consumer simulation owns this inventory.
    CHECK(amount(other, "one") == -1);
    REQUIRE(grid::view(other, 6, "one"));
    CHECK(amount(other, "one") == -1);
    // A linked inventory uses only the set value.
    const auto actual = Inventory({Installed{1, "power:boost", "power:unit", 1, "Boost"}}, 1);
    const grid::Production value{3, .5};
    for (const auto& at : {site, other}) {
        const uint64_t handle = at == site ? 41 : 42;
        grid::link(at, handle, actual);
        CHECK(amount(at, "one") == -1);
        grid::set_production(handle, &value);
        CHECK(amount(at, "one") == 3);
        CHECK(grid::production(at, 6, "one")->electricity == .5);
        grid::link(at, handle, actual);
        CHECK(amount(at, "one") == 3);
        grid::set_production(handle, nullptr);
        CHECK(amount(at, "one") == -1);
        grid::set_production(handle, &value);
        grid::link(at, handle + 100, actual);
        CHECK(amount(at, "one") == -1);
        grid::set_production(handle + 100, &value);
        grid::unlink(handle + 100);
        CHECK(amount(at, "one") == (at == site ? 1.5 : -1.));
    }
    grid::clear(grid::Block::unavailable);
    CHECK(amount(site, "one") == -1);
    grid::clear();
}

TEST_CASE("Construction recipes reject invalid quantities and names") {
    for (auto text : {"steel:1", "workdays:0", "workdays:nan", "workdays:2,steel:inf", "workdays:2,coal:1",
                      "workdays:1,steel:-1", "workdays:1,steel:2,steel:3", "workdays:2,workdays:3"})
        REQUIRE_THROWS(grid::parse_recipe(text));
}

namespace {
constexpr uint32_t ruleType = 22;
const grid::Part& choice(const grid::View& model, unsigned cell, std::string_view id) {
    const auto& choices = model.groups.at(0).cells.at(cell).choices;
    const auto it =
        std::find_if(choices.begin(), choices.end(), [&](const grid::Part& part) { return part.id == id; });
    REQUIRE(it != choices.end());
    return *it;
}
// Registry and profiles are process global. Configure them one time.
void configure_rules() {
    static bool done{};
    if (done)
        return;
    done = true;
    constexpr char package[] = R"({"version":1,"equipment":[
{"id":"rule:a","category":"rule:unit","slots":1,"excludes":["rule:b"]},
{"id":"rule:b","category":"rule:unit","slots":1},
{"id":"rule:c","category":"rule:unit","slots":1,"exclusiveGroup":"rule:cooling"},
{"id":"rule:d","category":"rule:unit","slots":1,"exclusiveGroup":"rule:cooling"},
{"id":"rule:low","category":"rule:unit","slots":1,"limit":1},
{"id":"rule:high","category":"rule:unit","slots":1,"limit":4},
{"id":"rule:pump","category":"rule:unit","slots":1},
{"id":"rule:needs","category":"rule:unit","slots":1,
 "installation":[{"equipment":"rule:pump","min":1,"message":"Install a pump \u00e9 \u20ac \ud83d\ude00."}]},
{"id":"rule:powered","category":"rule:unit","slots":1,
 "installation":[{"property":"rule:power","min":1,"message":"Supply power."}]}]})";
    REQUIRE(effect_service().loadEquipment("rule", package, sizeof(package) - 1) == MBF_OK);
    const MbfGridPart parts[]{{"rule:a", "A", "A", nullptr, 4},
                              {"rule:b", "B", "B", nullptr, 4},
                              {"rule:c", "C", "C", nullptr, 4},
                              {"rule:d", "D", "D", nullptr, 4},
                              {"rule:low", "Low", "Low", nullptr, 4},
                              {"rule:high", "High", "High", nullptr, 1},
                              {"rule:pump", "Pump", "Pump", nullptr, 4},
                              {"rule:needs", "Needs", "Needs", nullptr, 4},
                              {"rule:powered", "Powered", "Powered", nullptr, 4}};
    const MbfBuildingGroup group{"rule:unit", "Units", 8, 0, nullptr};
    const MbfBuildingProfile local{sizeof(MbfBuildingProfile), ruleType, "rule_local", 1, &group};
    const MbfBuildingProfile owned{sizeof(MbfBuildingProfile), ruleType, "rule_owned", 1, &group};
    const auto* ext = mbfGrid(&equipment_service());
    REQUIRE(ext->configure(&local, parts, 9, nullptr) == MBF_OK);
    REQUIRE(ext->configure(&owned, parts, 9,
                           [](uint64_t, const char*, uint32_t) -> uint32_t { return MBF_OK; }) == MBF_OK);
    mbfBuildings(&equipment_service())->reset("rule_owned", 1);
}
void blocked_with(const grid::Site& site, unsigned cell, std::string_view id, std::wstring_view reason) {
    const auto model = grid::view(site, ruleType);
    const auto& part = choice(*model, cell, id);
    CHECK_FALSE(part.available);
    CHECK(part.reason == reason);
    // The change is refused also if the caller ignores the availability.
    CHECK_FALSE(grid::change(*model, cell, id));
}
void install(const grid::Site& site, unsigned cell, std::string_view id) {
    const auto model = grid::view(site, ruleType);
    CHECK(choice(*model, cell, id).available);
    REQUIRE(grid::change(*model, cell, id));
}
void remove(const grid::Site& site, unsigned cell) {
    REQUIRE(grid::change(*grid::view(site, ruleType), cell, {}));
}
} // namespace

TEST_CASE("Grid choices apply the registered installation rules") {
    configure_rules();
    grid::clear();
    const grid::Site site{"rule_local", 1, 2};
    install(site, 0, "rule:a");
    blocked_with(site, 1, "rule:b", L"Conflicts with A");
    remove(site, 0);
    install(site, 0, "rule:b");
    blocked_with(site, 1, "rule:a", L"Conflicts with B");
    remove(site, 0);
    install(site, 0, "rule:c");
    blocked_with(site, 1, "rule:d", L"Conflicts with C");
    remove(site, 0);
    install(site, 0, "rule:low");
    blocked_with(site, 1, "rule:low", L"Module limit reached");
    install(site, 1, "rule:high");
    blocked_with(site, 2, "rule:high", L"Module limit reached");
    blocked_with(site, 2, "rule:needs", L"Install a pump \u00e9 \u20ac \U0001F600.");
    install(site, 2, "rule:pump");
    install(site, 3, "rule:needs");
    blocked_with(site, 4, "rule:powered", L"Supply power.");
    grid::clear();
}

TEST_CASE("Grid choices use the properties of the linked inventory") {
    configure_rules();
    grid::clear();
    constexpr std::array ids{"rule:pump", "rule:powered"};
    const MbfSlotGroup group{sizeof(MbfSlotGroup), 8, "rule:unit"};
    const MbfInventorySpec spec{sizeof(MbfInventorySpec), 1, 9, 1, &group, 2, ids.data()};
    const auto& inventory = *equipment_service().inventory;
    const auto& effects = effect_service();
    uint64_t handle{};
    REQUIRE(inventory.create(&spec, &handle) == MBF_OK);
    const grid::Site site{"rule_owned", 1, 2};
    // A condition before the link is effective.
    REQUIRE(effects.condition(handle, "rule:power", 1) == MBF_OK);
    REQUIRE(mbfBuildings(&equipment_service())->link("rule_owned", 1, 1, 2, handle) == MBF_OK);
    CHECK(choice(*grid::view(site, ruleType), 0, "rule:powered").available);
    REQUIRE(effects.condition(handle, "rule:power", 0) == MBF_OK);
    blocked_with(site, 0, "rule:powered", L"Supply power.");
    REQUIRE(effects.condition(handle, "rule:power", 1) == MBF_OK);
    // An inventory change keeps the properties.
    MbfInventoryState state{sizeof(MbfInventoryState)};
    REQUIRE(inventory.state(handle, &state) == MBF_OK);
    const MbfInventoryChange change{sizeof(MbfInventoryChange), handle, state.revision, 0, "rule:pump"};
    MbfInventoryTicket ticket{sizeof(MbfInventoryTicket)};
    REQUIRE(inventory.preview(&change, &ticket) == MBF_OK);
    REQUIRE(inventory.apply(handle, ticket.token) == MBF_OK);
    const auto model = grid::view(site, ruleType);
    CHECK(choice(*model, 1, "rule:powered").available);
    CHECK(grid::change(*model, 1, "rule:powered"));
    REQUIRE(inventory.close(handle) == MBF_OK);
    blocked_with(site, 1, "rule:powered", L"Supply power.");
    grid::clear();
}

TEST_CASE("Grid rules keep saved modules, paid orders and removal") {
    configure_rules();
    grid::clear();
    const grid::Site site{"rule_local", 1, 2};
    const grid::Anchors anchors{{site, "anchor"}};
    const auto view = [&] { return grid::view(site, ruleType, "anchor"); };
    grid::enable_installation(true);
    grid::set_recipe_reader([](const char*) { return std::string("workdays:4,bricks:1"); });
    // A paid order for A. Then the actual inventory gets B, which conflicts.
    REQUIRE(grid::change(*view(), 1, "rule:a"));
    grid::link(site, 91, Inventory({Installed{1, "rule:b", "rule:unit", 1, "B"}}, 1));
    grid::unlink(91);
    const auto saved = grid::capture(anchors);
    grid::clear();
    grid::restore(saved, anchors);
    CHECK(grid::capture(anchors) == saved);
    REQUIRE(grid::transition(*grid::installation(site), grid::InstallPhase::active));
    REQUIRE(grid::transition(*grid::installation(site), grid::InstallPhase::complete));
    REQUIRE(grid::activate(*grid::installation(site)));
    CHECK(view()->groups[0].cells[0].installed->id == "rule:b");
    CHECK(view()->groups[0].cells[1].installed->id == "rule:a");
    const auto violating = grid::capture(anchors);
    grid::clear();
    grid::restore(violating, anchors);
    CHECK(grid::capture(anchors) == violating);
    // Removal of a module in conflict.
    REQUIRE(grid::change(*view(), 1, {}));
    CHECK_FALSE(view()->groups[0].cells[1].installed);
    // A queued order also obeys the rules.
    CHECK_FALSE(grid::change(*view(), 1, "rule:a"));
    CHECK_FALSE(grid::installation(site));
    grid::set_recipe_reader(nullptr);
    grid::enable_installation(false);
    grid::clear();
}

namespace {
constexpr uint32_t dormantType = 31;
constexpr auto orderRecipe = "workdays:2,steel:0.2";
// Profiles are process global. A missing mod is a saved ID that no profile knows.
void configure_dormant() {
    static bool done{};
    if (done)
        return;
    done = true;
    auto& api = equipment_service();
    constexpr char package[] = R"({"version":1,"equipment":[
{"id":"dorm:a","category":"dorm:unit","slots":1,"effects":[{"id":"dorm:rate",
 "property":"mbf:production_rate","group":"mbf:additive","value":0.5,"electricity":"keep"}]},
{"id":"dorm:b","category":"dorm:unit","slots":2},
{"id":"dorm:c","category":"dorm:aux","slots":1}]})";
    REQUIRE(effect_service().loadEquipment("dorm", package, sizeof(package) - 1) == MBF_OK);
    const MbfBuildingGroup groups[]{{"dorm:unit", "Units", 4, 0, nullptr},
                                    {"dorm:aux", "Auxiliary", 2, 0, nullptr}};
    const MbfBuildingProfile local{sizeof(MbfBuildingProfile), dormantType, "dorm_works", 2, groups};
    const MbfBuildingProfile owned{sizeof(MbfBuildingProfile), dormantType, "dorm_linked", 2, groups};
    const MbfGridPart parts[]{{"dorm:a", "Alpha", "Alpha module", nullptr, 4},
                              {"dorm:b", "Beta", "Beta module", nullptr, 4},
                              {"dorm:c", "Gamma", "Gamma module", nullptr, 4}};
    const auto* ext = mbfGrid(&api);
    REQUIRE(ext->configure(&local, parts, 3, nullptr) == MBF_OK);
    REQUIRE(ext->configure(&owned, parts, 3,
                           [](uint64_t, const char*, uint32_t) -> uint32_t { return MBF_OK; }) == MBF_OK);
}
Installed record(InstanceId serial, const char* id, unsigned cell, uint32_t slots = 1,
                 const char* category = "dorm:unit") {
    return {serial, id, category, slots, "Saved name", .25, std::to_string(cell), "opaque state"};
}
} // namespace

TEST_CASE("A missing module does not block the other modules of the republic") {
    configure_dormant();
    grid::clear();
    const grid::Site a{"dorm_works", 1, 2}, b{"dorm_works", 3, 4};
    const grid::Anchors sites{{a, "a"}, {b, "b"}};
    const auto payload =
        save::encode_equipment({{"a", Inventory({record(1, "gone:pump", 0), record(2, "dorm:a", 1)}, 2)},
                                {"b", Inventory({record(1, "dorm:a", 0)}, 1)}});
    REQUIRE_NOTHROW(grid::restore(payload, sites));
    uint32_t counts[3]{};
    const auto* ext = mbfGrid(&equipment_service());
    CHECK(ext->counts("dorm_works", 1, 2, counts, 3) == MBF_OK);
    CHECK(counts[0] == 1);
    CHECK(ext->counts("dorm_works", 3, 4, counts, 3) == MBF_OK);
    CHECK(counts[0] == 1);
    const auto kept = save::decode_equipment(grid::capture(sites));
    CHECK(kept.at("a").records() == save::decode_equipment(payload).at("a").records());
    grid::clear();
}

namespace {
const grid::Site dormantSite{"dorm_works", 1, 2}, goneSite{"gone_works", 5, 6};
grid::View dormant_view(const grid::Site& site = dormantSite, std::string_view anchor = "a") {
    return *grid::view(site, dormantType, anchor);
}
const grid::Cell& cell_at(const grid::View& model, unsigned index) {
    for (const auto& group : model.groups)
        for (const auto& cell : group.cells)
            if (cell.index == index)
                return cell;
    throw std::out_of_range("cell");
}
uint32_t installed_count(const grid::Site& site, size_t part) {
    uint32_t counts[3]{};
    REQUIRE(mbfGrid(&equipment_service())->counts(site.asset.c_str(), site.x, site.z, counts, 3) == MBF_OK);
    return counts[part];
}
std::string order_payload(const std::vector<std::string>& rows, const save::Inventories& inventories) {
    auto result = "MBFI2 " + std::to_string(rows.size()) + "\n";
    for (const auto& row : rows)
        result += row + "\n";
    return result + save::encode_equipment(inventories);
}
std::string order_row(grid::InstallPhase phase, unsigned slot, const char* module, const char* anchor = "a") {
    return std::to_string(static_cast<unsigned>(phase)) + " " + std::to_string(slot) + " " +
           std::to_string(dormantType) + " " + module + " " + orderRecipe + " " + anchor;
}
size_t order_count(const std::string& payload) {
    return payload.starts_with("MBFI2 ") ? std::stoul(payload.substr(6)) : 0;
}
} // namespace

TEST_CASE("Changed and unknown records stay inactive and return byte for byte") {
    configure_dormant();
    grid::clear();
    const grid::Anchors sites{{dormantSite, "a"}};
    // A wrong category, a wrong slot count and an unknown module. One record has a bad cell text.
    auto bad = record(4, "gone:odd", 0);
    bad.settings = "not a cell";
    const auto payload = save::encode_equipment(
        {{"a", Inventory({record(1, "dorm:a", 0, 1, "dorm:other"), record(2, "dorm:a", 1, 2),
                          record(3, "gone:pump", 3), bad, record(5, "dorm:a", 2)},
                         9)}});
    grid::restore(payload, sites);
    CHECK(grid::capture(sites) == payload);
    CHECK(installed_count(dormantSite, 0) == 1);
    CHECK(grid::production(dormantSite, dormantType, "a")->amount == 1.5);
    REQUIRE(grid::bind_wear("dorm:a", 1) == MBF_OK);
    CHECK(grid::repair_cost(dormantSite, dormantType, "a", .5).modules == 1);
    const auto idle = grid::inactive();
    CHECK(idle.modules == 4);
    CHECK(idle.buildings == 1);
    CHECK(idle.owners == "gone");
    const auto model = dormant_view();
    // The record with the other category has no group here. The two slot record covers cells 1 and 2,
    // but an active module uses cell 2.
    CHECK_FALSE(cell_at(model, 0).installed);
    CHECK_FALSE(cell_at(model, 1).installed);
    const auto& pump = cell_at(model, 3);
    REQUIRE(pump.installed);
    CHECK(pump.serial == 3);
    CHECK(pump.installed->placeholder);
    CHECK(pump.installed->name == L"Saved name");
    CHECK(pump.installed->details == L"Missing mod: gone. No effect.");
    CHECK(pump.installed->pixels.size() == 120);
    // New serials do not use a saved serial.
    REQUIRE(grid::change(model, 0, "dorm:a"));
    CHECK(cell_at(dormant_view(), 0).serial == 10);
    grid::clear();
}

TEST_CASE("A placeholder occupies its cells until the player removes it") {
    configure_dormant();
    grid::clear();
    grid::enable_installation(false);
    static int deposits{};
    deposits = 0;
    grid::set_deposit([](const grid::Site&, uint32_t, std::string_view, const grid::Part&) noexcept {
        ++deposits;
        return true;
    });
    auto unnamed = record(1, "gone:big_pump", 1, 2);
    unnamed.display_name.clear();
    const grid::Anchors sites{{dormantSite, "a"}};
    grid::restore(save::encode_equipment({{"a", Inventory({unnamed}, 1)}}), sites);
    const auto model = dormant_view();
    CHECK(cell_at(model, 1).installed->name == L"Big pump");
    CHECK(cell_at(model, 2).serial == 1);
    for (unsigned cell : {0u, 3u}) {
        const auto& choices = cell_at(model, cell).choices;
        CHECK(choices.at(0).available);
        // Two slots at cell 0 or 3 are not possible.
        CHECK(choices.at(1).reason == L"Needs adjacent slots");
    }
    CHECK_FALSE(grid::change(model, 0, "dorm:b"));
    CHECK_FALSE(grid::change(model, 1, "dorm:a"));
    REQUIRE(grid::change(model, 2, {}));
    CHECK_FALSE(grid::change(model, 2, {}));
    CHECK(deposits == 0);
    CHECK(save::decode_equipment(grid::capture(sites)).at("a").records().empty());
    CHECK(grid::change(dormant_view(), 0, "dorm:b"));
    grid::set_deposit(nullptr);
    grid::clear();
}

TEST_CASE("Known records move in their group when a saved cell is not usable") {
    configure_dormant();
    grid::clear();
    const grid::Anchors sites{{dormantSite, "a"}};
    // Cell 7 is outside the group. The unknown module keeps cell 0.
    grid::restore(
        save::encode_equipment({{"a", Inventory({record(1, "gone:pump", 0), record(2, "dorm:a", 7)}, 2)}}),
        sites);
    CHECK(cell_at(dormant_view(), 1).serial == 2);
    auto kept = save::decode_equipment(grid::capture(sites)).at("a").records();
    CHECK(kept.at(1) == record(2, "dorm:a", 1));
    // A smaller group: five modules for four cells.
    std::vector<Installed> records;
    for (unsigned i = 1; i <= 5; ++i)
        records.push_back(record(i, "dorm:a", i + 3));
    const auto payload = save::encode_equipment({{"a", Inventory(records, 5)}});
    grid::restore(payload, sites);
    CHECK(installed_count(dormantSite, 0) == 4);
    CHECK(grid::inactive().modules == 1);
    CHECK(grid::inactive().owners.empty());
    kept = save::decode_equipment(grid::capture(sites)).at("a").records();
    REQUIRE(kept.size() == 5);
    // The record without room keeps its saved data.
    CHECK(kept.at(4) == records.at(4));
    grid::clear();
}

TEST_CASE("A building without a profile keeps its records") {
    configure_dormant();
    grid::clear();
    const auto saved = Inventory({record(1, "gone:pump", 0), record(3, "dorm:a", 1)}, 7);
    const auto payload = save::encode_equipment({{"g", saved}, {"e", Inventory({}, 0)}});
    const grid::Others others{{"g", goneSite}, {"e", {"gone_works", 7, 8}}, {"unsaved", {"x", 1, 1}}};
    grid::restore(payload, {}, others);
    CHECK(grid::inactive().modules == 2);
    CHECK(grid::inactive().buildings == 1);
    CHECK_FALSE(grid::view(goneSite, dormantType, "g"));
    const auto again = grid::capture({}, others);
    CHECK(again == payload);
    // The mod returns. The building has a profile again.
    const grid::Anchors sites{{dormantSite, "g"}};
    grid::restore(again, sites, {{"e", {"gone_works", 7, 8}}});
    CHECK(installed_count(dormantSite, 0) == 1);
    CHECK(save::decode_equipment(grid::capture(sites, others)).at("g").records() == saved.records());
    // A demolished building is dropped. A new building at its site gets no old data.
    grid::restore(payload, {}, others);
    CHECK(save::decode_equipment(grid::capture({}, {{"e", {"gone_works", 7, 8}}})).size() == 1);
    CHECK(save::decode_equipment(grid::capture({}, {{"new", goneSite}})).empty());
    grid::restore(payload, {}, {{"g", dormantSite}, {"e", goneSite}});
    const grid::Anchors rebuilt{{dormantSite, "new"}};
    CHECK(save::decode_equipment(grid::capture(rebuilt)).at("new").records().empty());
    CHECK(cell_at(dormant_view(dormantSite, "new"), 0).installed == nullptr);
    CHECK(save::decode_equipment(grid::capture(rebuilt)).at("new").last_serial() == 0);
    grid::clear();
}

TEST_CASE("Unmatched and corrupt data keep the previous state") {
    configure_dormant();
    grid::clear();
    const grid::Anchors sites{{dormantSite, "a"}};
    const auto payload = save::encode_equipment({{"a", Inventory({record(1, "gone:pump", 0)}, 1)}});
    grid::restore(payload, sites);
    CHECK_THROWS(
        grid::restore(save::encode_equipment({{"lost", Inventory({}, 0)}}), sites, {{"g", goneSite}}));
    CHECK_THROWS(grid::restore(payload.substr(0, payload.size() - 1), sites));
    auto unreadable = record(1, "dorm:a", 0);
    unreadable.settings = "x";
    CHECK_THROWS(grid::restore(save::encode_equipment({{"a", Inventory({unreadable}, 1)}}), sites));
    const auto row = order_row(grid::InstallPhase::active, 1, "gone:pump", "lost");
    CHECK_THROWS(grid::restore(order_payload({row}, {{"a", Inventory({}, 0)}}), sites));
    CHECK_THROWS(grid::restore("MBFI2 4000000000\n", sites));
    CHECK(grid::capture(sites) == payload);
    grid::clear();
}

TEST_CASE("Linked reconciliation ignores placeholders") {
    configure_dormant();
    grid::clear();
    const grid::Site site{"dorm_linked", 1, 2};
    const grid::Anchors sites{{site, "a"}};
    grid::restore(save::encode_equipment({{"a", Inventory({record(1, "gone:big", 0, 2)}, 1)}}), sites);
    const auto one = [](InstanceId serial) { return Installed{serial, "dorm:a", "dorm:unit", 1, "Alpha"}; };
    // Free cells without a placeholder are used first.
    grid::link(site, 51, Inventory({one(1), one(2)}, 2));
    auto model = dormant_view(site);
    CHECK(cell_at(model, 0).installed->placeholder);
    CHECK(cell_at(model, 2).installed->id == "dorm:a");
    CHECK(cell_at(model, 3).installed->id == "dorm:a");
    // A full group. The placeholder gives way and stays in the save data.
    grid::sync(51, Inventory({one(1), one(2), one(3), one(4)}, 4));
    model = dormant_view(site);
    CHECK_FALSE(model.blocked);
    CHECK(installed_count(site, 0) == 4);
    CHECK_FALSE(cell_at(model, 0).installed->placeholder);
    CHECK(save::decode_equipment(grid::capture(sites)).at("a").records().size() == 5);
    grid::sync(51, Inventory({one(1)}, 1));
    model = dormant_view(site);
    int placeholders{};
    for (const auto& cell : model.groups.at(0).cells)
        placeholders += cell.installed && cell.installed->placeholder;
    CHECK(placeholders > 0);
    // Removal of a placeholder does not call the consumer. Cell 0 or 1 is free for it.
    const auto records = save::decode_equipment(grid::capture(sites)).at("a").records();
    for (const auto& cell : model.groups.at(0).cells)
        if (cell.installed && cell.installed->placeholder) {
            REQUIRE(grid::change(model, cell.index, {}));
            break;
        }
    model = dormant_view(site);
    CHECK_FALSE(model.pending);
    CHECK(save::decode_equipment(grid::capture(sites)).at("a").records().size() == records.size() - 1);
    grid::unlink(51);
    CHECK_FALSE(dormant_view(site).blocked);
    grid::clear();
}

TEST_CASE("Orders for a missing module or profile do not block the load") {
    configure_dormant();
    grid::clear();
    grid::enable_installation(true);
    using enum grid::InstallPhase;
    const grid::Anchors sites{{dormantSite, "a"}};
    const save::Inventories empty{{"a", Inventory({}, 0)}};
    // Nothing is paid for a queued order.
    grid::restore(order_payload({order_row(queued, 0, "gone:pump")}, empty), sites);
    CHECK_FALSE(grid::installation(dormantSite));
    CHECK(order_count(grid::capture(sites)) == 0);
    // A started order stays live until the native work is complete.
    grid::restore(order_payload({order_row(active, 0, "gone:pump")}, empty), sites);
    REQUIRE(grid::installation(dormantSite));
    CHECK(dormant_view().installingName == L"Pump");
    REQUIRE(grid::transition(*grid::installation(dormantSite), complete));
    const auto ticket = *grid::installation(dormantSite);
    CHECK(grid::activate(ticket));
    CHECK_FALSE(grid::activate(ticket));
    CHECK_FALSE(grid::installation(dormantSite));
    CHECK(grid::installations().empty());
    CHECK_FALSE(dormant_view().pending);
    CHECK(grid::inactive().orders == 1);
    CHECK(grid::inactive().owners == "gone");
    const auto parked = grid::capture(sites);
    CHECK(order_count(parked) == 1);
    grid::restore(parked, sites);
    CHECK_FALSE(grid::installation(dormantSite));
    CHECK(grid::capture(sites) == parked);
    // A building without a profile.
    const grid::Others others{{"g", goneSite}};
    const auto lost =
        order_payload({order_row(queued, 0, "dorm:a", "g"), order_row(active, 1, "dorm:a", "g")},
                      {{"g", Inventory({}, 0)}});
    grid::restore(lost, {}, others);
    REQUIRE(grid::installation(goneSite));
    REQUIRE(grid::transition(*grid::installation(goneSite), complete));
    CHECK(grid::activate(*grid::installation(goneSite)));
    CHECK_FALSE(grid::installation(goneSite));
    const auto kept = grid::capture({}, others);
    CHECK(order_count(kept) == 1);
    // The profile returns. The complete order installs the module at its slot.
    const grid::Anchors returned{{dormantSite, "g"}};
    grid::restore(kept, returned);
    REQUIRE(grid::installation(dormantSite));
    REQUIRE(grid::activate(*grid::installation(dormantSite)));
    CHECK(cell_at(dormant_view(dormantSite, "g"), 1).installed->id == "dorm:a");
    CHECK(order_count(grid::capture(returned)) == 0);
    grid::enable_installation(false);
    grid::clear();
}

TEST_CASE("Paid orders survive disabled construction and use a free cell later") {
    configure_dormant();
    grid::clear();
    grid::enable_installation(false);
    using enum grid::InstallPhase;
    const grid::Anchors sites{{dormantSite, "a"}};
    const save::Inventories used{{"a", Inventory({record(1, "dorm:a", 0)}, 1)}};
    const auto payload = order_payload(
        {order_row(queued, 1, "dorm:a"), order_row(active, 0, "dorm:a"), order_row(complete, 0, "dorm:a")},
        used);
    for (const bool available : {false, true}) {
        grid::enable_installation(available, false);
        grid::restore(payload, sites);
        CHECK_FALSE(grid::installation(dormantSite));
        const auto kept = grid::capture(sites);
        CHECK(kept ==
              order_payload({order_row(active, 0, "dorm:a"), order_row(complete, 0, "dorm:a")}, used));
    }
    // One live order for each building. The started order has priority.
    grid::enable_installation(true);
    grid::restore(payload, sites);
    REQUIRE(grid::installation(dormantSite));
    CHECK(grid::installation(dormantSite)->phase == active);
    CHECK(grid::installation(dormantSite)->slot == 1);
    CHECK(grid::installations().size() == 1);
    CHECK(order_count(grid::capture(sites)) == 2);
    // The complete order gets a free cell, because its saved cell is in use.
    grid::restore(order_payload({order_row(complete, 0, "dorm:a")}, used), sites);
    REQUIRE(grid::activate(*grid::installation(dormantSite)));
    CHECK(cell_at(dormant_view(), 1).installed->id == "dorm:a");
    // Without room the order stays, and the building is free.
    const save::Inventories full{{"a", Inventory({record(1, "dorm:b", 0, 2), record(2, "dorm:b", 2, 2)}, 2)}};
    grid::restore(order_payload({order_row(complete, 0, "dorm:a")}, full), sites);
    CHECK(grid::activate(*grid::installation(dormantSite)));
    CHECK_FALSE(grid::installation(dormantSite));
    CHECK(order_count(grid::capture(sites)) == 1);
    // A queued order without room is dropped.
    grid::restore(order_payload({order_row(queued, 0, "dorm:a")}, full), sites);
    CHECK_FALSE(grid::installation(dormantSite));
    CHECK(order_count(grid::capture(sites)) == 0);
    grid::enable_installation(false);
    grid::clear();
}
