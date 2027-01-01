#include "grid.hpp"
#include "building_modules.hpp"
#include "effects.hpp"
#include "equipment.hpp"
#include "inventory_service.hpp"
#include "native_chain.hpp"
#include "providers.hpp"
#include "save_codec.hpp"
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <mbf/buildings.h>
#include <mbf/effects.h>
using namespace mbf;
namespace {
auto ready_heads() {
    return std::ranges::count_if(grid::heads(), [](const auto& head) { return !head.second; });
}
} // namespace
TEST_CASE("A checked site link requires both services and rejects changed counts") {
    struct Calls {
        unsigned reads{}, links{}, changed{}, missing{};
        uint32_t status{MBF_OK};
    };
    static Calls calls;
    calls = {};
    auto buildings = *mbfBuildings(&equipment_service());
    buildings.link = [](const char* asset, uint32_t epoch, double x, double z, uint64_t handle) {
        ++calls.links;
        return std::strcmp(asset, "test_plant") == 0 && epoch == 3 && x == 5 && z == 8 && handle == 42
                   ? calls.status
                   : MBF_INVALID;
    };
    auto gridApi = *mbfGrid(&equipment_service());
    gridApi.counts = [](const char* asset, double x, double z, uint32_t* values, uint32_t count) {
        if (std::strcmp(asset, "test_plant") != 0 || x != 5 || z != 8 || count != 2)
            return MBF_INVALID;
        if (++calls.reads == calls.missing)
            return MBF_NOT_FOUND;
        values[0] = 1;
        values[1] = calls.reads == calls.changed ? 3 : 2;
        return MBF_OK;
    };
    MbfGridExtension service{{equipment_service(), &buildings}, &gridApi};
    auto& api = service.previous.base;
    const MbfInventorySite site{"test_plant", 3, 5, 8};
    uint32_t expected[]{1, 2}, scratch[2]{};
    const auto bind = [&](uint32_t missing = 0u) {
        return mbfBindSite(&api, &site, 42, 2, expected, missing, scratch);
    };
    api.structSize = sizeof(MbfApi);
    CHECK(bind() == MBF_NOT_FOUND);
    api.structSize = sizeof(MbfExtendedApi);
    CHECK(bind() == MBF_NOT_FOUND);
    CHECK(calls.links == 0);
    CHECK(calls.reads == 0);
    api.structSize = sizeof(service);
    calls = {};
    CHECK(mbfBindSite(&api, &site, 42, 2, expected, 0, expected) == MBF_INVALID);
    CHECK(bind(2) == MBF_INVALID);
    CHECK(calls.reads == 0);
    calls.missing = 1;
    CHECK(bind() == MBF_NOT_FOUND);
    CHECK(calls.links == 0);
    calls = {};
    calls.missing = 1;
    CHECK(bind(1) == MBF_OK);
    CHECK(calls.links == 1);
    CHECK(calls.reads == 2);
    calls = {};
    calls.missing = 2;
    CHECK(bind(1) == MBF_NOT_FOUND);
    CHECK(calls.links == 1);
    for (unsigned read : {1u, 2u}) {
        calls = {};
        calls.changed = read;
        CHECK(bind() == MBF_STALE);
        CHECK(calls.links == read - 1);
        CHECK(calls.reads == read);
    }
    calls = {};
    calls.status = MBF_DUPLICATE;
    CHECK(bind() == MBF_DUPLICATE);
    CHECK(calls.reads == 1);
    CHECK(calls.links == 1);
}

TEST_CASE("Static grid extensions preserve the original inventory, bill sources and DLL counts") {
    grid::clear();
    const auto& api = equipment_service();
    const auto& gridApi = grid::service();
    const MbfEquipment motor{sizeof(MbfEquipment), "extendbase:motor", "extendbase:drive", 1};
    const MbfEquipment filter{sizeof(MbfEquipment), "extendaddon:filter", "extendaddon:air", 1};
    const MbfEquipment fan{sizeof(MbfEquipment), "extendaddon:fan", "extendaddon:air", 1};
    const MbfEquipment foreign{sizeof(MbfEquipment), "extendaddon:private", "extendbase:drive", 1};
    for (const auto* part : {&motor, &filter, &fan, &foreign})
        REQUIRE(api.registerEquipment(part) == MBF_OK);
    const MbfBuildingGroup drive{motor.category, "Drive", 2, 1, motor.id};
    const MbfBuildingProfile base{sizeof(base), 6, "extended_mill", 1, &drive};
    const MbfGridPart old{motor.id, "Motor", "Original", nullptr, 2};
    REQUIRE(gridApi.configure(&base, &old, 1, nullptr) == MBF_OK);
    const auto owner = grid::extension_base(base.asset);
    REQUIRE(owner);
    CHECK(owner->categories.at(motor.category) == 2);
    CHECK(owner->equipment.contains(motor.id));
    const auto originalRows = building_rows(base.asset, 6, 0, 0);
    REQUIRE(originalRows);
    const MbfBuildingGroup air{filter.category, "Air", 2, 1, filter.id};
    const MbfBuildingProfile additions{sizeof(additions), 6, base.asset, 1, &air};
    const MbfGridPart parts[]{{filter.id, "Filter", "Dust", nullptr, 2},
                              {fan.id, "Fan", "Ventilation", nullptr, 2}};
    const MbfConstructionBill bills[]{{filter.id, 7, 0, nullptr}, {fan.id, 8, 0, nullptr}};
    const MbfReplacementBill valid{filter.id, fan.id, 3, 0, nullptr};
    const MbfReplacementBill invalid{motor.id, fan.id, 3, 0, nullptr};
    const auto append = [&](const MbfReplacementBill& swap) {
        return grid::configure_package(&additions, parts, 2, nullptr, bills, 1, nullptr, nullptr, nullptr, {},
                                       {}, true, std::span(&swap, 1));
    };
    CHECK(append(invalid) != MBF_OK);
    CHECK(building_rows(base.asset, 6, 0, 0) == originalRows);
    CHECK(grid::extension_base(base.asset)->categories.size() == 1);
    const MbfGridPart privatePart{foreign.id, "Private", "Owner only", nullptr, 2};
    CHECK(grid::configure_package(&additions, &privatePart, 1, nullptr, nullptr, 1, nullptr, nullptr, nullptr,
                                  {}, {}, true) != MBF_OK);
    CHECK(building_rows(base.asset, 6, 0, 0) == originalRows);
    REQUIRE(append(valid) == MBF_OK);
    CHECK(append(valid) != MBF_OK);
    const auto mergedRows = building_rows(base.asset, 6, 0, 0);
    REQUIRE(mergedRows);
    CHECK(mergedRows->lines.size() > originalRows->lines.size());
    const auto merged = grid::extension_base(base.asset);
    REQUIRE(merged);
    CHECK(merged->equipment.size() == 3);
    CHECK(merged->categories.size() == 2);
    grid::set_recipe_reader([](const char*) { return std::string("workdays:5"); });
    const auto library = grid::library();
    CHECK(library.at(motor.id).buildings.at(base.asset).part.recipe.days == 5);
    CHECK(library.at(filter.id).buildings.at(base.asset).part.recipe.days == 7);
    CHECK(library.at(fan.id).buildings.at(base.asset).part.recipe.days == 8);
    grid::set_recipe_reader(nullptr);
    const grid::Site site{base.asset, 2, 3};
    const grid::Anchors sites{{site, "extended"}};
    const auto view = grid::view(site, 6, "extended");
    REQUIRE(view);
    REQUIRE(view->groups.size() == 2);
    CHECK(view->groups.at(0).category == motor.category);
    CHECK(view->groups.at(1).category == filter.category);
    CHECK(view->groups.at(1).cells.at(0).index == 2);
    REQUIRE(grid::change(*view, 3, fan.id));
    auto saved = grid::capture(sites);
    grid::clear();
    grid::restore(saved, sites);
    uint32_t ownerCount{};
    CHECK(gridApi.counts(base.asset, 2, 3, &ownerCount, 1) == MBF_OK);
    CHECK(ownerCount == 1);
    std::array<uint32_t, 3> counts{};
    CHECK(gridApi.counts(base.asset, 2, 3, counts.data(), 3) == MBF_OK);
    CHECK(counts == std::array<uint32_t, 3>{1, 1, 1});
    CHECK(gridApi.counts(base.asset, 2, 3, counts.data(), 2) == MBF_INVALID);
    CHECK_FALSE(grid::extension_base(base.asset));
    grid::clear();
}

TEST_CASE("Extensions leave dynamic, linked and active mirrored layouts with their owner") {
    grid::clear();
    const auto& api = equipment_service();
    const MbfEquipment old{sizeof(MbfEquipment), "extendowned:original", "extendowned:drive", 1};
    const MbfEquipment next{sizeof(MbfEquipment), "extendextra:fan", "extendextra:air", 1};
    REQUIRE(api.registerEquipment(&old) == MBF_OK);
    REQUIRE(api.registerEquipment(&next) == MBF_OK);
    const MbfBuildingGroup drive{old.category, "Drive", 2, 0, nullptr};
    const MbfBuildingGroup air{next.category, "Air", 1, 0, nullptr};
    const MbfGridPart motor{old.id, "Motor", "Original", nullptr, 2};
    const MbfGridPart fan{next.id, "Fan", "Extra", nullptr, 1};
    MbfBuildingProfile profile{sizeof(profile), 6, "extend_dynamic", 1, &drive};
    const auto reject = [&] {
        CHECK_FALSE(grid::extension_base(profile.asset));
        const MbfBuildingProfile additions{sizeof(profile), 6, profile.asset, 1, &air};
        CHECK(grid::configure_package(&additions, &fan, 1, nullptr, nullptr, 1, nullptr, nullptr, nullptr, {},
                                      {}, true) != MBF_OK);
        CHECK(grid::library().at(next.id).buildings.empty());
    };
    REQUIRE(grid::configure_package(&profile, &motor, 1, nullptr, nullptr, 1,
                                    [](const char*, float, float) -> uint32_t { return 1; }) == MBF_OK);
    reject();
    profile.asset = "extend_linked";
    REQUIRE(grid::service().configure(&profile, &motor, 1, [](uint64_t, const char*, uint32_t) -> uint32_t {
        return MBF_OK;
    }) == MBF_OK);
    reject();
    profile.asset = "extend_mirrored";
    REQUIRE(grid::service().configure(&profile, &motor, 1, nullptr) == MBF_OK);
    REQUIRE(grid::extension_base(profile.asset));
    REQUIRE(grid::view({"MIRRORZ_extend_mirrored", 1, 2}, 6));
    reject();
    grid::clear();
}

TEST_CASE("Invalid package replacement bills cannot publish a partial profile") {
    const MbfEquipment part{sizeof(MbfEquipment), "extendbad:unit", "extendbad:units", 1};
    REQUIRE(equipment_service().registerEquipment(&part) == MBF_OK);
    const MbfBuildingGroup group{part.category, "Units", 1, 0, nullptr};
    const MbfBuildingProfile base{sizeof(base), 6, "extend_bad_bill", 1, &group};
    const MbfGridPart option{part.id, "Unit", "Original", nullptr, 1};
    const MbfReplacementBill invalid{part.id, part.id, 1, 0, nullptr};
    CHECK(grid::configure_package(&base, &option, 1, nullptr, nullptr, 1, nullptr, nullptr, nullptr, {}, {},
                                  false, std::span(&invalid, 1)) == MBF_INVALID);
    CHECK_FALSE(grid::has_profile(base.asset));
    CHECK_FALSE(has_building_profile(base.asset));
    REQUIRE(grid::configure_package(&base, &option, 1, nullptr, nullptr, .5) == MBF_OK);
    const MbfEquipment addon{sizeof(MbfEquipment), "extendbill:extra", "extendbill:extras", 1};
    REQUIRE(equipment_service().registerEquipment(&addon) == MBF_OK);
    const MbfBuildingGroup addonGroup{addon.category, "Extras", 1, 0, nullptr};
    const MbfBuildingProfile additions{sizeof(base), 6, base.asset, 1, &addonGroup};
    const MbfGridPart extra{addon.id, "Extra", "Optional", nullptr, 1};
    REQUIRE(grid::configure_package(&additions, &extra, 1, nullptr, nullptr, 1, nullptr, nullptr, nullptr, {},
                                    {}, true) == MBF_OK);
    const auto production = grid::production({base.asset, 1, 2}, 6, "base");
    REQUIRE(production);
    CHECK(production->amount == .5);
}

TEST_CASE("Provider deadlines spread across sites and survive a save between updates") {
    grid::clear();
    grid::enable_installation(false);
    constexpr unsigned count = 20;
    static std::array<unsigned, 9> events{};
    static std::array<double, count> ticks{}, days{};
    static unsigned tickCalls{}, dayCalls{}, checked{};
    static bool invalid{};
    events = {};
    ticks = days = {};
    tickCalls = dayCalls = checked = 0;
    invalid = false;
    const auto callback = +[](const MbfBehaviourContext* ctx, uint32_t event) -> uint32_t {
        ++events.at(event);
        if (event != MBF_BEHAVIOUR_UPDATE)
            return MBF_OK;
        const auto i = static_cast<unsigned>(ctx->site->x);
        const std::string_view binding(ctx->binding);
        if (binding == "short") {
            ++tickCalls;
            ticks.at(i) += ctx->elapsedDays;
        } else if (binding == "daily") {
            ++dayCalls;
            days.at(i) += ctx->elapsedDays;
        } else
            invalid = true;
        return MBF_OK;
    };
    const MbfBehaviour behaviour{sizeof(MbfBehaviour),    1, "timer:meter", nullptr, callback, 0, nullptr,
                                 {MBF_UPDATE_TICKS, 4, 1}};
    REQUIRE(providers::service().registerBehaviour(&behaviour) == MBF_OK);
    constexpr char json[] = R"({"version":1,"equipment":[
      {"id":"timer:part","category":"timer:slot","slots":1,"behaviours":[
        {"id":"timer:meter","binding":"short"},
        {"id":"timer:meter","binding":"daily","schedule":{"minutes":1440}},
        {"id":"timer:meter","binding":"passive","schedule":{"eventsOnly":true}}]}]})";
    REQUIRE(effect_service().loadEquipment("timer", json, sizeof(json) - 1) == MBF_OK);
    const MbfBuildingGroup group{"timer:slot", "Meters", 1, 0, nullptr};
    const MbfBuildingProfile profile{sizeof(profile), 6, "timer_plant", 1, &group};
    const MbfGridPart part{"timer:part", "Meter", "Meter", nullptr, 1};
    REQUIRE(grid::service().configure(&profile, &part, 1, nullptr) == MBF_OK);
    grid::set_anchor_check([](std::string_view) {
        ++checked;
        return true;
    });
    grid::Anchors sites;
    for (unsigned i = 0; i < count; ++i) {
        const grid::Site site{profile.asset, static_cast<float>(i), 1};
        const auto anchor = "plant:" + std::to_string(i);
        sites.emplace(site, anchor);
        REQUIRE(grid::change(*grid::view(site, 6, anchor), 0, part.id));
    }
    grid::update_providers(100.);
    REQUIRE(events[MBF_BEHAVIOUR_ACTIVATE] == count * 3);
    for (unsigned step = 1; step <= 8; ++step) {
        const auto now = 100. + .25 * step;
        checked = 0;
        const auto before = tickCalls;
        grid::update_providers(now);
        CHECK(tickCalls == before + count / 4);
        CHECK(checked < count);
        const auto visited = checked;
        grid::update_providers(now);
        CHECK(checked == visited);
        CHECK(tickCalls == before + count / 4);
        if (step == 5) {
            const auto prior = events;
            const auto saved = grid::capture(sites);
            CHECK(events == prior);
            grid::clear();
            REQUIRE(grid::restore(saved, sites) == 0);
            grid::update_providers(now);
            CHECK(events[MBF_BEHAVIOUR_LOAD] == count * 3);
            CHECK(events[MBF_BEHAVIOUR_UPDATE] == prior[MBF_BEHAVIOUR_UPDATE]);
        }
    }
    CHECK(dayCalls == count * 2);
    for (unsigned i = 0; i < count; ++i) {
        CHECK(ticks[i] >= 1.25);
        CHECK(ticks[i] <= 2.);
        CHECK(days[i] >= 1.25);
        CHECK(days[i] <= 2.);
    }
    const auto& [first, key] = *sites.begin();
    REQUIRE(grid::change(*grid::view(first, 6, key), 0, {}));
    grid::update_providers(102.);
    CHECK(events[MBF_BEHAVIOUR_REMOVE] == 3);
    const auto priorDays = dayCalls;
    grid::update_providers(112.);
    CHECK(dayCalls == priorDays + count - 1);
    for (unsigned i = 1; i < count; ++i)
        CHECK(days[i] == 12.);
    CHECK_FALSE(invalid);
    grid::clear();
    grid::set_anchor_check(nullptr);
    grid::update_providers(113.);
    CHECK(dayCalls == priorDays + count - 1);
}
TEST_CASE("Provider updates skip idle sites and wake bindings on inventory changes") {
    grid::clear();
    static std::array<unsigned, 9> events{};
    static unsigned checked{};
    static bool valid{};
    events = {};
    checked = 0;
    valid = true;
    const MbfBehaviour behaviour{sizeof(MbfBehaviour),
                                 1,
                                 "dispatch:meter",
                                 nullptr,
                                 [](const MbfBehaviourContext*, uint32_t event) -> uint32_t {
                                     ++events.at(event);
                                     return MBF_OK;
                                 },
                                 0,
                                 nullptr,
                                 {MBF_UPDATE_TICKS, 1, 0}};
    REQUIRE(providers::service().registerBehaviour(&behaviour) == MBF_OK);
    constexpr char json[] = R"({"version":1,"equipment":[
        {"id":"dispatch:gauge","category":"dispatch:slot","slots":1,
         "operation":[{"equipment":"dispatch:cell","min":1,"message":"Needs a cell."}],
         "behaviours":[{"id":"dispatch:meter","binding":"monitor"}]},
        {"id":"dispatch:cell","category":"dispatch:slot","slots":1}]})";
    REQUIRE(effect_service().loadEquipment("dispatch", json, sizeof(json) - 1) == MBF_OK);
    const MbfBuildingGroup group{"dispatch:slot", "Meters", 2, 0, nullptr};
    const MbfBuildingProfile profile{sizeof(profile), 6, "dispatch_plant", 1, &group};
    const MbfGridPart parts[]{{"dispatch:gauge", "Gauge", "Meter", nullptr, 1},
                              {"dispatch:cell", "Cell", "Power", nullptr, 1}};
    REQUIRE(grid::service().configure(&profile, parts, 2, nullptr) == MBF_OK);
    grid::set_anchor_check([](std::string_view) {
        ++checked;
        return valid;
    });
    const grid::Site site{profile.asset, 1, 1};
    const auto view = [&] { return grid::view(site, 6, "dispatch"); };
    for (int i = 2; i < 40; ++i)
        REQUIRE(grid::view({profile.asset, static_cast<float>(i), 1}, 6, "idle" + std::to_string(i)));
    REQUIRE(grid::change(*grid::view(site, 6), 0, parts[0].id));
    grid::update_providers(1);
    CHECK(events[MBF_BEHAVIOUR_INSTALL] == 0);
    REQUIRE(view());
    grid::update_providers(1);
    CHECK(events[MBF_BEHAVIOUR_INSTALL] == 1);
    CHECK(events[MBF_BEHAVIOUR_ACTIVATE] == 0);
    checked = 0;
    grid::update_providers(2);
    CHECK(checked == 0);
    REQUIRE(grid::change(*view(), 1, parts[1].id));
    grid::update_providers(2);
    CHECK(events[MBF_BEHAVIOUR_ACTIVATE] == 1);
    checked = 0;
    grid::update_providers(3);
    CHECK(checked == 1);
    CHECK(events[MBF_BEHAVIOUR_UPDATE] == 1);
    grid::update_providers(3);
    grid::update_providers(std::numeric_limits<double>::quiet_NaN());
    CHECK(checked == 1);
    CHECK(events[MBF_BEHAVIOUR_UPDATE] == 1);
    grid::update_providers(1);
    CHECK(events[MBF_BEHAVIOUR_RELEASE] == 1);
    CHECK(events[MBF_BEHAVIOUR_LOAD] == 1);
    REQUIRE(grid::change(*view(), 1, {}));
    grid::update_providers(2);
    CHECK(events[MBF_BEHAVIOUR_DEACTIVATE] == 2);
    checked = 0;
    grid::update_providers(3);
    CHECK(checked == 0);
    REQUIRE(grid::change(*view(), 0, {}));
    grid::update_providers(3);
    CHECK(events[MBF_BEHAVIOUR_REMOVE] == 1);
    REQUIRE(grid::change(*view(), 0, parts[0].id));
    grid::update_providers(4);
    valid = false;
    checked = 0;
    grid::check_lifetime({"missing", 0, 0});
    CHECK(checked == 0);
    grid::check_lifetime(site);
    CHECK(checked == 1);
    CHECK(events[MBF_BEHAVIOUR_RELEASE] == 2);
    grid::check_lifetime(site);
    CHECK(events[MBF_BEHAVIOUR_RELEASE] == 2);
    grid::clear();
    grid::set_anchor_check(nullptr);
    CHECK(events[MBF_BEHAVIOUR_RELEASE] == 2);
}
TEST_CASE("The lifetime check releases a sleeping property provider without an update callback") {
    grid::clear();
    static int held{};
    static bool valid{};
    held = 0;
    valid = true;
    const MbfGroup groupRule{"dispatchprop:bonus", MBF_ADDITIVE};
    const MbfProperty property{"dispatchprop", "dispatchprop:capacity", "m3", 100, 0, 1000, 1, &groupRule};
    REQUIRE(effect_service().defineProperty(&property) == MBF_OK);
    const MbfPropertyProvider provider{
        sizeof(MbfPropertyProvider),
        "dispatchprop:target",
        property.id,
        nullptr,
        [](const MbfProviderSite*, const char*, const MbfEffectResult* result) -> uint32_t {
            held += result ? 1 : -1;
            return MBF_OK;
        },
        nullptr};
    REQUIRE(providers::service().registerProvider(&provider) == MBF_OK);
    constexpr char json[] = R"({"version":1,"equipment":[
        {"id":"dispatchprop:tank","category":"dispatchprop:slot","slots":1,
         "effects":[{"id":"dispatchprop:more","property":"dispatchprop:capacity","group":"dispatchprop:bonus","value":0.2}]}]})";
    REQUIRE(effect_service().loadEquipment("dispatchprop", json, sizeof(json) - 1) == MBF_OK);
    const MbfBuildingGroup group{"dispatchprop:slot", "Tanks", 1, 1, "dispatchprop:tank"};
    const MbfBuildingProfile profile{sizeof(profile), 6, "dispatch_tank", 1, &group};
    const MbfGridPart tank{"dispatchprop:tank", "Tank", "Water", nullptr, 1};
    REQUIRE(grid::service().configure(&profile, &tank, 1, nullptr) == MBF_OK);
    grid::set_anchor_check([](std::string_view) { return valid; });
    grid::init_provider_site({profile.asset, 1, 1}, 6, "tank");
    grid::update_providers(1);
    grid::update_providers(2);
    CHECK(held == 1);
    valid = false;
    grid::check_lifetimes();
    CHECK(held == 0);
    grid::clear();
    grid::set_anchor_check(nullptr);
    CHECK(held == 0);
}

TEST_CASE("Native chain accepts original code and Tesmio jump only") {
    constexpr unsigned char original[16]{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    unsigned char jump[16]{0xff, 0x25, 0, 0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 8, 0x90, 0x90};
    CHECK(native::inspect_chain(original, original).length == 16);
    CHECK(native::inspect_chain(jump, original).redirected);
    constexpr unsigned char load[]{0x48, 0x8b, 0x8d, 0xd0, 3, 0, 0, 0x4c, 0x8b, 0x91, 0x48, 0x17, 0, 0};
    constexpr unsigned char unload[]{0xf3, 0x0f, 0x10, 0x78, 8,    0xf3, 0x0f,
                                     0x5d, 0xfe, 0x4c, 0x8b, 0x54, 0x24, 0x60};
    constexpr unsigned char redirect[14]{0xff, 0x25, 0, 0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 8};
    CHECK(native::inspect_chain(load, load).length == 14);
    CHECK_FALSE(native::inspect_chain(load, load).redirected);
    CHECK(native::inspect_chain(unload, unload).length == 14);
    CHECK_FALSE(native::inspect_chain(unload, unload).redirected);
    CHECK(native::inspect_chain(redirect, load).redirected);
    CHECK(native::inspect_chain(redirect, unload).length == 14);
    CHECK(native::inspect_chain(load, unload).length == 0);
    CHECK(native::inspect_chain(jump, original).length == 14);
    jump[15] = 0xcc;
    CHECK(native::inspect_chain(jump, original).length == 0);
    jump[15] = 16;
    CHECK(native::inspect_chain(jump, original).length == 14);
    jump[2] = 1;
    CHECK(native::inspect_chain(jump, original).length == 0);
}
TEST_CASE("Linked consumer registrations dispatch and release per inventory") {
    const auto& api = equipment_service();
    const auto* linked = mbfLinkedEffects(&api);
    REQUIRE(linked);
    static int held{};
    const char* properties[]{"mbf:production_rate"};
    const auto accept = [](uint64_t, const char*, const MbfEffectResult* value) -> uint32_t {
        held += value ? 1 : -1;
        return MBF_OK;
    };
    REQUIRE(linked->registerConsumer("demo:linked", 1, properties, accept) == MBF_OK);
    CHECK(linked->registerConsumer("demo:linked", 1, properties, accept) == MBF_DUPLICATE);
    const MbfSlotGroup group{sizeof(MbfSlotGroup), 1, "demo:slot"};
    MbfInventorySpec spec{sizeof(MbfInventorySpec), 1, 551, 1, &group, 0, nullptr};
    uint64_t first{}, second{};
    CHECK(linked->createBound("demo:missing", &spec, &first) == MBF_NOT_FOUND);
    REQUIRE(linked->createBound("demo:linked", &spec, &first) == MBF_OK);
    CHECK(held == 1);
    spec.building = 2;
    REQUIRE(linked->createBound("demo:linked", &spec, &second) == MBF_OK);
    CHECK(held == 2);
    REQUIRE(api.inventory->close(first) == MBF_OK);
    REQUIRE(api.inventory->close(second) == MBF_OK);
    CHECK(held == 0);
}
TEST_CASE("A player can override defaults from a content plugin") {
    const auto& api = equipment_service();
    const auto* defaults = mbfRecipeDefaults(&api);
    REQUIRE(defaults);
    const MbfEquipment part{sizeof(MbfEquipment), "costdemo:fan", "costdemo:motor", 1};
    REQUIRE(api.registerEquipment(&part) == MBF_OK);
    CHECK(defaults->setDefault(part.id, "invalid") == MBF_INVALID);
    CHECK(defaults->setDefault("costdemo:absent", "workdays:1") == MBF_NOT_FOUND);
    REQUIRE(defaults->setDefault(part.id, "workdays:6,steel:1.5") == MBF_OK);
    CHECK(defaults->setDefault(part.id, "workdays:4") == MBF_DUPLICATE);
    const MbfBuildingGroup group{part.category, "Motors", 2, 0, nullptr};
    const MbfBuildingProfile profile{sizeof(profile), 6, "costdemo_mill", 1, &group};
    const MbfGridPart fan{part.id, "Fan", "Ventilation", nullptr, 2};
    REQUIRE(mbfGrid(&api)->configure(&profile, &fan, 1, nullptr) == MBF_OK);
    grid::enable_installation(true, true);
    const auto days = [&]() {
        return grid::library().at(part.id).buildings.at(profile.asset).part.recipe.days;
    };
    grid::set_recipe_reader([](const char*) { return std::string{}; });
    CHECK(days() == 6);
    grid::set_recipe_reader([](const char*) { return std::string("workdays:8"); });
    CHECK(days() == 8);
    grid::set_recipe_reader(nullptr);
    grid::enable_installation(false);
}
TEST_CASE("The library lists each loaded module once before a building exists") {
    const auto& api = equipment_service();
    const MbfEquipment motor{sizeof(MbfEquipment), "library:motor", "library:power", 2};
    REQUIRE(api.registerEquipment(&motor) == MBF_OK);
    const auto unbound = grid::library();
    CHECK(unbound.at(motor.id).buildings.empty());
    CHECK(unbound.at(motor.id).categoryName == L"Power");
    const MbfBuildingGroup group{motor.category, "Drive systems", 4, 0, nullptr};
    MbfBuildingProfile profile{sizeof(profile), grid::anyType, "library_mill", 1, &group};
    MbfGridPart part{motor.id, "Large motor", "Drives the mill.", nullptr, 3};
    REQUIRE(mbfGrid(&api)->configure(&profile, &part, 1, nullptr) == MBF_OK);
    profile.asset = "library_pump";
    part.details = "Drives the pump.";
    part.limit = 1;
    REQUIRE(mbfGrid(&api)->configure(&profile, &part, 1, nullptr) == MBF_OK);
    grid::enable_installation(true);
    const auto library = grid::library();
    const auto& module = library.at(motor.id);
    CHECK(module.category == motor.category);
    CHECK(module.categoryName == L"Drive systems");
    CHECK(module.name == L"Large motor");
    CHECK(module.slots == 2);
    REQUIRE(module.buildings.size() == 2);
    const auto& mill = module.buildings.at("library_mill");
    CHECK(mill.group == L"Drive systems");
    CHECK(mill.limit == 2);
    CHECK(mill.capacity == 4);
    CHECK(mill.part.details == L"Drives the mill.");
    CHECK_FALSE(mill.part.requirements.empty());
    CHECK(module.buildings.at("library_pump").limit == 1);
    CHECK(module.buildings.at("library_pump").part.details == L"Drives the pump.");
    CHECK(grid::bound_type("library_mill") == grid::anyType);
    grid::set_free(true);
    const auto free = grid::library();
    CHECK(free.at(motor.id).buildings.at("library_mill").part.requirements.empty());
    CHECK_FALSE(mill.part.requirements.empty());
    grid::set_free(false);
    grid::enable_installation(false);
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
    REQUIRE(view()->queue.size() == 1);
    REQUIRE_FALSE(view()->groups[0].cells[1].installed);
    REQUIRE_FALSE(grid::change(*view(), 0, id));
    auto ticket = *grid::installation(site);
    REQUIRE_FALSE(grid::activate(ticket));
    REQUIRE_FALSE(grid::transition(ticket, grid::InstallPhase::complete));
    REQUIRE(grid::abandon(ticket));
    REQUIRE_FALSE(view()->pending);
    REQUIRE(grid::change(*view(), 1, id));
    REQUIRE_FALSE(grid::abandon(ticket));
    REQUIRE(view()->queue.at(0).queued);
    const auto queuedView = view();
    CHECK(queuedView->queue.at(0).slot == 1);
    CHECK(queuedView->queue.at(0).slots == 1);
    CHECK(queuedView->queue.at(0).pixels.size() == 120);
    CHECK(queuedView->queue.at(0).module == id);
    REQUIRE(grid::transition(*grid::installation(site), grid::InstallPhase::active));
    CHECK(view() != queuedView);
    REQUIRE_FALSE(view()->queue.at(0).queued);
    CHECK(view()->queue.at(0).slot == 1);
    auto snapshot = grid::capture(anchors);
    grid::clear();
    REQUIRE_FALSE(grid::installation(site));
    REQUIRE_THROWS(grid::restore(snapshot, {{site, "wrong"}}));
    CHECK_THROWS(grid::restore("MBFI1 1 1 anchor\n" + snapshot.substr(snapshot.find("INV1")), anchors));
    grid::restore(snapshot, anchors);
    REQUIRE(view()->queue.size() == 1);
    REQUIRE_FALSE(grid::activate(*grid::installation(site)));
    REQUIRE(grid::transition(*grid::installation(site), grid::InstallPhase::complete));
    auto done = *grid::installation(site);
    REQUIRE(grid::activate(done));
    REQUIRE_FALSE(grid::activate(done));
    REQUIRE_FALSE(grid::installation(site));
    REQUIRE(view()->groups[0].cells[1].installed);
    CHECK(view()->queue.empty());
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
    // The cell of a queued order takes no second order.
    REQUIRE_FALSE(grid::change(*view(a), 0, "test:pump"));
    REQUIRE(grid::change(*view(b), 1, "test:pump"));
    REQUIRE(grid::transition(*grid::installation(a), grid::InstallPhase::active));
    auto old = *grid::installation(a);
    auto save = grid::capture(anchors);
    grid::clear();
    grid::restore(save, anchors);
    REQUIRE(ready_heads() == 2);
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
    REQUIRE(grid::capture(anchors).starts_with("MBFO1 1"));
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
    const auto& view = grid::view(site, 6, "one");
    REQUIRE(view);
    const auto& descriptions = view->groups.at(0).cells.at(0).installed->effectSummary;
    REQUIRE_FALSE(descriptions.empty());
    CHECK(descriptions.front() == L"Production rate +50%");
    CHECK(std::ranges::find(descriptions, L"Production rate — Adapter off") != descriptions.end());
    CHECK(std::ranges::find(descriptions, L"Installed — operating conditions met") != descriptions.end());
    // A stored inventory, with a change after the first calculation.
    REQUIRE(grid::change(*grid::view(site, 6, "one"), 1, "power:boost"));
    CHECK(amount(site, "one") == 2);
    CHECK(amount(site, "two") == 1.5);
    // The operation of this module requires a property. It stays inactive.
    REQUIRE(grid::change(*grid::view(site, 6, "one"), 2, "power:wired"));
    const auto wired = grid::view(site, 6, "one");
    const auto& inactiveLines = wired->groups.at(0).cells.at(2).installed->effectSummary;
    CHECK(std::ranges::find(inactiveLines, L"Installed — inactive") != inactiveLines.end());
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

TEST_CASE("A base production applies before the module effects and while module data is blocked") {
    constexpr char package[] = R"({"version":1,"equipment":[
{"id":"base:turbine","category":"base:unit","slots":1,"effects":[{"id":"base:turbine_rate",
 "property":"mbf:production_rate","group":"mbf:flat","value":0.25,"electricity":"scale"}]},
{"id":"base:plain","category":"base:unit","slots":1}]})";
    REQUIRE(effect_service().loadEquipment("base", package, sizeof(package) - 1) == MBF_OK);
    const MbfGridPart parts[]{{"base:turbine", "Turbine", "Turbine", nullptr, 4},
                              {"base:plain", "Plain", "Plain", nullptr, 4}};
    const MbfInstallation info[]{{"base:turbine", {"None", nullptr}, "Free slot", nullptr, {"None", nullptr}},
                                 {"base:plain", {"None", nullptr}, "Free slot", nullptr, {"None", nullptr}}};
    const MbfBuildingGroup group{"base:unit", "Units", 4, 0, nullptr};
    const auto add = [&](const char* asset, const MbfGridPart* list, const MbfInstallation* texts,
                         uint32_t count, double base) {
        const MbfBuildingProfile profile{sizeof(MbfBuildingProfile), 0x11, asset, 1, &group};
        return grid::configure_package(&profile, list, count, texts, nullptr, base);
    };
    CHECK(add("base_bad", parts, info, 2, -.5) == MBF_INVALID);
    CHECK(add("base_bad", parts, info, 2, 1.5) == MBF_INVALID);
    CHECK_FALSE(grid::has_profile("base_bad"));
    REQUIRE(add("base_zero", parts, info, 2, 0) == MBF_OK);
    REQUIRE(add("base_one", parts, info, 2, 1) == MBF_OK);
    // No module of this profile has a production effect.
    REQUIRE(add("base_plain", parts + 1, info + 1, 1, 0) == MBF_OK);
    grid::clear();
    const grid::Site zero{"base_zero", 1, 2}, one{"base_one", 1, 2}, plain{"base_plain", 1, 2};
    const auto check = [&](const grid::Site& site, double amount, double electricity) {
        const auto value = grid::production(site, 0x11, "a");
        REQUIRE(value);
        CHECK(value->amount == amount);
        CHECK(value->electricity == electricity);
    };
    check(zero, 0, 0);
    check(one, 1, 1);
    check(plain, 0, 0);
    REQUIRE(grid::change(*grid::view(plain, 0x11, "a"), 0, "base:plain"));
    check(plain, 0, 0);
    REQUIRE(grid::change(*grid::view(zero, 0x11, "a"), 0, "base:turbine"));
    check(zero, .25, .25);
    REQUIRE(grid::change(*grid::view(zero, 0x11, "a"), 1, "base:turbine"));
    check(zero, .5, .5);
    REQUIRE(grid::change(*grid::view(zero, 0x11, "a"), 0, {}));
    REQUIRE(grid::change(*grid::view(zero, 0x11, "a"), 1, {}));
    check(zero, 0, 0);
    // Dormant records only.
    grid::restore(
        save::encode_equipment(
            {{"a", Inventory({Installed{1, "gone:pump", "base:unit", 1, "Gone", .25, "slot1:0", ""}}, 1)}}),
        {{zero, "a"}});
    check(zero, 0, 0);
    grid::clear(grid::Block::unavailable);
    check(zero, 0, 0);
    check(plain, 0, 0);
    CHECK_FALSE(grid::production(one, 0x11, "a"));
    CHECK_FALSE(grid::production(zero, 6, "a"));
    grid::clear();
}

TEST_CASE("Construction recipes reject invalid quantities and names") {
    for (auto text : {"steel:1", "workdays:0", "workdays:nan", "workdays:2,steel:inf", "workdays:2,heat:1",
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

TEST_CASE("One inventory links to one site and only after the grid accepts it") {
    configure_rules();
    const auto& buildings = building_service();
    const auto& inventory = *equipment_service().inventory;
    const MbfSlotGroup group{sizeof(MbfSlotGroup), 8, "rule:unit"};
    const char* ids[]{"rule:pump"};
    const MbfInventorySpec spec{sizeof(MbfInventorySpec), 1, 10, 1, &group, 1, ids};
    uint64_t handle{};
    REQUIRE(inventory.create(&spec, &handle) == MBF_OK);
    const MbfBuildingGroup displayGroup{"rule:unit", "Units", 8, 0, nullptr};
    const MbfBuildingProfile display{sizeof(MbfBuildingProfile), ruleType, "rule_display", 1, &displayGroup};
    REQUIRE(buildings.registerProfile(&display) == MBF_OK);
    buildings.reset(display.asset, 1);
    buildings.reset("rule_local", 1);
    for (auto block : {grid::Block::waiting, grid::Block::file}) {
        grid::clear(block);
        CHECK(buildings.link("rule_owned", 1, 1, 2, handle) == MBF_STALE);
        CHECK_FALSE(building_rows("rule_owned", ruleType, 1, 2)->live);
        REQUIRE(buildings.link(display.asset, 1, 1, 2, handle) == MBF_OK);
        buildings.reset(display.asset, 1);
    }
    const grid::Anchors sites{{{"rule_owned", 1, 2}, "first"},
                              {{"rule_owned", 3, 2}, "second"},
                              {{"MIRRORZ_rule_owned", 1, 2}, "mirror"},
                              {{"rule_local", 1, 2}, "other"}};
    grid::restore(save::encode_equipment({{"first", Inventory{}}}), sites);
    REQUIRE(buildings.link("rule_owned", 1, 1, 2, handle) == MBF_OK);
    CHECK(buildings.link("rule_owned", 1, 1, 2, handle) == MBF_OK);
    CHECK(buildings.link("rule_owned", 1, 3, 2, handle) == MBF_DUPLICATE);
    CHECK(buildings.link("rule_local", 1, 1, 2, handle) == MBF_DUPLICATE);
    CHECK(buildings.link("MIRRORZ_rule_owned", 1, 1, 2, handle) == MBF_DUPLICATE);
    CHECK_FALSE(building_rows("MIRRORZ_rule_owned", ruleType, 1, 2)->live);
    MbfInventoryState state{sizeof(MbfInventoryState)};
    REQUIRE(inventory.state(handle, &state) == MBF_OK);
    const MbfInventoryChange change{sizeof(MbfInventoryChange), handle, state.revision, 0, ids[0]};
    MbfInventoryTicket ticket{sizeof(MbfInventoryTicket)};
    REQUIRE(inventory.preview(&change, &ticket) == MBF_OK);
    REQUIRE(inventory.apply(handle, ticket.token) == MBF_OK);
    REQUIRE(inventory.state(handle, &state) == MBF_OK);
    REQUIRE(state.count == 1);
    const auto saved = save::decode_equipment(grid::capture(sites));
    CHECK(saved.at("first").records().size() == state.count);
    for (auto name : {"second", "mirror", "other"})
        CHECK(saved.at(name).records().empty());
    REQUIRE(inventory.close(handle) == MBF_OK);
    grid::clear();
}

TEST_CASE("Cancelling a replacement removes new conflicts and keeps independent orders") {
    configure_rules();
    grid::clear();
    const grid::Site site{"rule_local", 1, 2};
    const auto view = [&] { return grid::view(site, ruleType, "anchor"); };
    REQUIRE(grid::change(*view(), 0, "rule:a"));
    grid::enable_installation(true);
    grid::set_recipe_reader([](const char*) { return std::string("workdays:1"); });
    REQUIRE_FALSE(grid::change(*view(), 1, "rule:b"));
    REQUIRE(grid::replace(*view(), 0, "rule:pump"));
    REQUIRE(grid::change(*view(), 1, "rule:b"));
    REQUIRE(grid::change(*view(), 2, "rule:needs"));
    REQUIRE(grid::change(*view(), 3, "rule:c"));
    REQUIRE(grid::cancel(site, grid::installation(site)->generation));
    REQUIRE(view()->queue.size() == 1);
    CHECK(view()->queue.front().module == "rule:c");
    CHECK(view()->groups[0].cells[0].installed->id == "rule:a");
    grid::enable_installation(false);
    grid::set_recipe_reader(nullptr);
    grid::clear();
}

TEST_CASE("A lost order cannot supply a registered requirement after load") {
    configure_rules();
    const grid::Site site{"rule_local", 1, 2};
    const grid::Anchors sites{{site, "anchor"}};
    const auto view = [&] { return grid::view(site, ruleType, "anchor"); };
    grid::set_recipe_reader([](const char*) { return std::string("workdays:1"); });
    for (const bool replace : {false, true}) {
        grid::clear();
        grid::enable_installation(false);
        if (replace)
            REQUIRE(grid::change(*view(), 0, "rule:a"));
        REQUIRE(grid::change(*view(), 3, "rule:low"));
        grid::enable_installation(true);
        if (replace)
            REQUIRE(grid::replace(*view(), 0, "rule:pump"));
        else
            REQUIRE(grid::change(*view(), 0, "rule:pump"));
        REQUIRE(grid::change(*view(), 1, "rule:needs"));
        REQUIRE(grid::replace(*view(), 3, "rule:needs"));
        REQUIRE(grid::change(*view(), 2, "rule:c"));
        auto saved = grid::capture(sites);
        grid::restore(saved, sites);
        CHECK(view()->queue.size() == 4);
        saved.replace(saved.find("rule:pump"), 9, "gone:pump");
        grid::restore(saved, sites);
        REQUIRE(view()->queue.size() == 1);
        CHECK(view()->queue.front().module == "rule:c");
        CHECK(view()->groups[0].cells[3].installed->id == "rule:low");
        if (replace)
            CHECK(view()->groups[0].cells[0].installed->id == "rule:a");
    }
    // The consumer restores live properties after the saved orders.
    const grid::Site linked{"rule_owned", 1, 2};
    const grid::Anchors owned{{linked, "owned"}};
    const auto payload = "MBFO1 1\n0 0 " + std::to_string(ruleType) +
                         " rule:powered - rule:unit 1 workdays:1 owned\n" +
                         save::encode_equipment({{"owned", Inventory{}}});
    grid::restore(payload, owned);
    REQUIRE(grid::queue(linked).size() == 1);
    CHECK(grid::queue(linked).front().module == "rule:powered");
    grid::enable_installation(false);
    grid::set_recipe_reader(nullptr);
    grid::clear();
}

TEST_CASE("Returning slots and reload select the same modules for production and repair") {
    grid::clear();
    static uint32_t capacity = 4;
    constexpr char package[] = R"({"version":1,"equipment":[
{"id":"return:a","category":"return:unit","slots":1,"limit":1,"excludes":["return:b"],
 "effects":[{"id":"return:rate","property":"mbf:production_rate","group":"mbf:additive",
 "value":0.5,"electricity":"keep"}]},
{"id":"return:b","category":"return:unit","slots":1}]})";
    REQUIRE(effect_service().loadEquipment("return", package, sizeof(package) - 1) == MBF_OK);
    const MbfGridPart parts[]{{"return:a", "A", "A", nullptr, 4}, {"return:b", "B", "B", nullptr, 4}};
    const MbfBuildingGroup group{"return:unit", "Units", 4, 0, nullptr};
    const MbfBuildingProfile profile{sizeof(MbfBuildingProfile), ruleType, "return_factory", 1, &group};
    REQUIRE(grid::configure_package(&profile, parts, 2, nullptr, nullptr, 1,
                                    [](const char*, float, float) { return capacity; }) == MBF_OK);
    for (const auto& part : parts)
        REQUIRE(grid::bind_wear(part.id, 1) == MBF_OK);
    grid::set_recipe_reader([](const char*) { return std::string("workdays:2,steel:1"); });
    const grid::Site site{profile.asset, 1, 2};
    const grid::Anchors sites{{site, "anchor"}};
    const auto view = [&] { return grid::view(site, ruleType, "anchor"); };
    const auto counts = [&] {
        std::array<uint32_t, 2> result{};
        REQUIRE(grid::service().counts(profile.asset, 1, 2, result.data(), 2) == MBF_OK);
        return result;
    };
    for (const auto& part : parts) {
        grid::clear();
        capacity = 4;
        REQUIRE(grid::change(*view(), 3, parts[0].id));
        capacity = 2;
        REQUIRE(grid::change(*view(), 0, part.id));
        CHECK(grid::inactive().outside == 1);
        CHECK(grid::inactive().modules == 1);
        CHECK(grid::inactive().buildings == 1);
        const auto reduced = grid::capture(sites);
        capacity = 4;
        for (int pass = 0; pass < 2; ++pass) {
            CHECK(counts() == std::array<uint32_t, 2>{1, 0});
            CHECK(grid::inactive().modules == 1);
            CHECK(view()->groups[0].cells[0].installed->placeholder);
            CHECK_FALSE(view()->groups[0].cells[3].installed->placeholder);
            REQUIRE(grid::production(site, ruleType, "anchor"));
            CHECK(grid::production(site, ruleType, "anchor")->amount == 1.5);
            const auto cost = grid::repair_cost(site, ruleType, "anchor", .5);
            CHECK(cost.modules == 1);
            CHECK(cost.recipe.days == 1);
            const auto saved = grid::capture(sites);
            CHECK(save::decode_equipment(saved).at("anchor").records().size() == 2);
            grid::clear();
            grid::restore(saved, sites);
        }
        capacity = 2;
        grid::restore(reduced, sites);
        CHECK(view()->groups[0].cells[0].installed->id == part.id);
        CHECK_FALSE(view()->groups[0].cells[0].installed->placeholder);
        capacity = 4;
        CHECK(counts() == std::array<uint32_t, 2>{1, 0});
    }
    grid::set_recipe_reader(nullptr);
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
    REQUIRE(grid::transition(*grid::installation(site), grid::InstallPhase::active));
    grid::link(site, 91, Inventory({Installed{1, "rule:b", "rule:unit", 1, "B"}}, 1));
    grid::unlink(91);
    const auto saved = grid::capture(anchors);
    grid::clear();
    grid::restore(saved, anchors);
    CHECK(grid::capture(anchors) == saved);
    REQUIRE(grid::installation(site)->phase == grid::InstallPhase::active);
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
    // Alternate versions of the same layout for save migration tests.
    MbfBuildingGroup updated[]{{"dorm:aux", "Auxiliary", 2, 0, nullptr},
                               {"dorm:unit", "Units", 5, 0, nullptr}};
    MbfBuildingProfile profile{sizeof(MbfBuildingProfile), dormantType, "dorm_reordered", 2, updated};
    REQUIRE(ext->configure(&profile, parts, 3, nullptr) == MBF_OK);
    profile.asset = "dorm_missing";
    const MbfGridPart fewer[]{parts[0], parts[2]};
    REQUIRE(ext->configure(&profile, fewer, 2, nullptr) == MBF_OK);
    profile.asset = "dorm_small";
    updated[1].capacity = 2;
    REQUIRE(ext->configure(&profile, parts, 3, nullptr) == MBF_OK);
}
Installed record(InstanceId serial, const char* id, unsigned cell, uint32_t slots = 1,
                 const char* category = "dorm:unit") {
    return {serial, id, category, slots, "Saved name", .25, "slot1:" + std::to_string(cell), "opaque state"};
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
    CHECK(kept.at("a").records() ==
          std::vector<Installed>{record(1, "gone:pump", 0), record(2, "dorm:a", 1)});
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
    auto result = "MBFO1 " + std::to_string(rows.size()) + "\n";
    for (const auto& row : rows)
        result += row + "\n";
    return result + save::encode_equipment(inventories);
}
std::string order_row(grid::InstallPhase phase, unsigned slot, const char* module, const char* anchor = "a") {
    return std::to_string(static_cast<unsigned>(phase)) + " " + std::to_string(slot) + " " +
           std::to_string(dormantType) + " " + module + " - dorm:unit " +
           (std::string_view(module) == "dorm:b" ? "2 " : "1 ") + orderRecipe + " " + anchor;
}
size_t order_count(const std::string& payload) {
    return payload.starts_with("MBFO1 ") ? std::stoul(payload.substr(6)) : 0;
}
} // namespace

TEST_CASE("Recovery retains verified modules and stops work when a saved owner is missing") {
    configure_dormant();
    grid::clear();
    const auto data = save::encode_equipment(
        {{"a", Inventory({record(1, "dorm:a", 0)}, 1)}, {"lost", Inventory({record(2, "gone:pump", 1)}, 2)}});
    const grid::Anchors sites{{dormantSite, "a"}};
    const auto payload = "MBFM1 1\ndorm:unit 0.5 0 0 - lost\nMBFO1 1\n" +
                         order_row(grid::InstallPhase::active, 1, "dorm:a", "lost") + "\n" + data;
    REQUIRE(grid::restore(payload, sites, {}, {{"a", "a"}}, {"lost"}) == 1);
    CHECK_FALSE(grid::usable());
    CHECK(grid::heads().empty());
    const auto view = dormant_view();
    CHECK(view.blocked);
    CHECK(view.reason == grid::Block::recovery);
    CHECK(cell_at(view, 0).installed);
    CHECK(installed_count(dormantSite, 0) == 1);
    CHECK_FALSE(grid::change(view, 0, {}));
    CHECK_THROWS(grid::capture(sites));
    grid::clear();
    REQUIRE(grid::restore(data, sites, {{"lost", goneSite}}, {}, {"unrelated"}) == 0);
    CHECK(grid::usable());
    CHECK(grid::inactive().missing == 1);
    grid::read_only();
    CHECK_FALSE(grid::usable());
    CHECK(cell_at(dormant_view(), 0).installed);
    CHECK_THROWS(grid::capture(sites));
    grid::clear();
}

TEST_CASE("Saved queue limits include the last row and reject overflow") {
    CHECK(grid::room_for_orders(grid::maximum_orders - 1, 1));
    CHECK_FALSE(grid::room_for_orders(grid::maximum_orders, 1));
    CHECK_FALSE(grid::room_for_orders(1, static_cast<size_t>(-1)));
    CHECK_THROWS(grid::restore("MBFO1 100001\n", {}));
}

TEST_CASE("Relative cells keep their category when groups move") {
    configure_dormant();
    grid::clear();
    grid::enable_installation(true);
    using enum grid::InstallPhase;
    const grid::Site changed{"dorm_reordered", 1, 2};
    const grid::Anchors original{{dormantSite, "a"}}, moved{{changed, "b"}};
    // Both old targets have the same ID. Absolute cell 2 after the move is the wrong one.
    const auto initial =
        "MBFO1 2\n1 1 31 dorm:c - dorm:aux 1 workdays:2 a\n0 2 31 dorm:b dorm:a dorm:unit 2 workdays:3 a\n" +
        save::encode_equipment({{"a", Inventory({record(1, "dorm:a", 0), record(2, "dorm:a", 2)}, 8)}});
    grid::restore(initial, original);
    const auto upgraded = grid::capture(original);
    REQUIRE(upgraded.starts_with("MBFO1 2\n1 1 31 dorm:c - dorm:aux 1 workdays:2 a\n"
                                 "0 2 31 dorm:b dorm:a dorm:unit 2 workdays:3 a\n"));
    grid::restore(upgraded, moved, {}, {{"a", "b"}});
    const auto queue = grid::queue(changed);
    REQUIRE(queue.size() == 2);
    CHECK(queue[0].slot == 1);
    CHECK(queue[1].slot == 4);
    REQUIRE(grid::transition(*grid::installation(changed), complete));
    REQUIRE(grid::activate(*grid::installation(changed)));
    REQUIRE(grid::transition(*grid::installation(changed), active));
    const auto started = grid::capture(moved);
    grid::restore(started, original, {}, {{"b", "a"}});
    REQUIRE(grid::installation(dormantSite));
    CHECK(grid::installation(dormantSite)->slot == 2);
    REQUIRE(grid::transition(*grid::installation(dormantSite), complete));
    REQUIRE(grid::activate(*grid::installation(dormantSite)));
    const auto view = dormant_view();
    CHECK(cell_at(view, 0).serial == 1);
    CHECK(cell_at(view, 2).installed->id == "dorm:b");
    CHECK(cell_at(view, 3).serial == cell_at(view, 2).serial);
    CHECK(cell_at(view, 5).installed->id == "dorm:c");
    grid::enable_installation(false);
    grid::clear();
}

TEST_CASE("A removed slot parks paid work and dormant modules until their original slot returns") {
    configure_dormant();
    grid::clear();
    grid::enable_installation(true);
    using enum grid::InstallPhase;
    const grid::Site small{"dorm_small", 1, 2}, missing{"dorm_missing", 1, 2};
    const grid::Anchors original{{dormantSite, "a"}}, reduced{{small, "a"}}, partial{{missing, "a"}};
    std::string paid;
    SECTION("Installation") {
        grid::restore(
            order_payload({order_row(active, 2, "dorm:b")}, {{"a", Inventory({record(1, "dorm:a", 0)}, 1)}}),
            original);
        paid = grid::capture(original);
    }
    SECTION("Replacement") {
        grid::restore("MBFO1 1\n1 2 31 dorm:b dorm:a dorm:unit 2 workdays:3 a\n" +
                          save::encode_equipment(
                              {{"a", Inventory({record(1, "dorm:a", 0), record(2, "dorm:a", 2)}, 2)}}),
                      original);
        paid = grid::capture(original);
    }
    grid::restore(paid, reduced);
    REQUIRE(grid::installation(small));
    CHECK(grid::queue(small).at(0).slot == -1);
    CHECK(grid::capture(reduced) == paid);
    REQUIRE(grid::transition(*grid::installation(small), complete));
    REQUIRE(grid::activate(*grid::installation(small)));
    CHECK_FALSE(grid::installation(small));
    CHECK(grid::inactive().orders == 1);
    CHECK(cell_at(dormant_view(small), 2).serial == 1);
    const auto parked = grid::capture(reduced);
    grid::restore(parked, partial);
    CHECK(grid::inactive().orders == 1);
    CHECK(grid::capture(partial) == parked);
    const grid::Others others{{"other", goneSite}};
    grid::restore(parked, {}, others, {{"a", "other"}});
    grid::restore(grid::capture({}, others), original, {}, {{"other", "a"}});
    REQUIRE(grid::installation(dormantSite));
    CHECK(grid::installation(dormantSite)->phase == complete);
    REQUIRE(grid::activate(*grid::installation(dormantSite)));
    CHECK(cell_at(dormant_view(), 0).serial == 1);
    CHECK(cell_at(dormant_view(), 2).installed->id == "dorm:b");
    CHECK(grid::inactive().orders == 0);
    CHECK(grid::inactive().modules == 0);
    grid::enable_installation(false);
    grid::clear();
}

TEST_CASE("Saved categories and widths must agree before modules and orders can resume") {
    configure_dormant();
    grid::clear();
    grid::enable_installation(true);
    const grid::Site missing{"dorm_missing", 1, 2};
    const grid::Anchors original{{dormantSite, "a"}}, partial{{missing, "a"}};
    const auto items = save::encode_equipment(
        {{"a", Inventory({record(1, "dorm:b", 1, 2), record(2, "dorm:a", 0, 1, "dorm:aux")}, 2)}});
    grid::restore(items, partial);
    CHECK(grid::inactive().modules == 2);
    const auto view = dormant_view(missing);
    CHECK(cell_at(view, 3).installed->placeholder);
    CHECK(cell_at(view, 4).serial == 1);
    CHECK(cell_at(view, 0).installed->placeholder);
    CHECK(grid::capture(partial) == items);
    save::GridImage history;
    CHECK(grid::capture(partial, {}, {}, &history) == items);
    REQUIRE(history.extensions.at("mbf.inactive").payload == "11");
    grid::restore(items, original, {}, {}, {}, &history);
    CHECK(grid::inactive().reactivated == 1);
    history.extensions.at("mbf.inactive").payload = "bad";
    grid::restore(items, original, {}, {}, {}, &history);
    CHECK(grid::inactive().historyInvalid);
    CHECK(grid::inactive().reactivated == 0);
    grid::restore(items, original);
    CHECK(grid::inactive().reactivated == 0);
    CHECK(grid::inactive().modules == 1);
    CHECK(cell_at(dormant_view(), 1).serial == 1);
    CHECK_FALSE(cell_at(dormant_view(), 1).installed->placeholder);
    // A changed category or width cannot turn an old order into a different paid item.
    for (const auto* target : {"dorm:aux 1", "dorm:unit 2"}) {
        const auto row = std::string(" 0 31 dorm:a - ") + target + " workdays:3 a\n";
        grid::restore("MBFO1 2\n2" + row + "0" + row + items, original);
        CHECK(grid::inactive().orders == 1);
        CHECK(grid::take_dropped().size() == 1);
        CHECK_FALSE(grid::installation(dormantSite));
        CHECK(grid::capture(original) == "MBFO1 1\n2" + row + items);
    }
    // The old module is present but the next slot has become occupied. Slots 2 and 3 are free.
    const auto blocked =
        "MBFO1 1\n2 0 31 dorm:b dorm:a dorm:unit 2 workdays:3 a\n" +
        save::encode_equipment({{"a", Inventory({record(1, "dorm:a", 0), record(2, "dorm:a", 1)}, 2)}});
    grid::restore(blocked, original);
    CHECK_FALSE(grid::installation(dormantSite));
    CHECK(grid::inactive().orders == 1);
    CHECK(grid::capture(original) == blocked);
    grid::enable_installation(false);
    grid::clear();
}

TEST_CASE("Invalid slot metadata and duplicate remapped anchors cannot change the active grid") {
    configure_dormant();
    grid::clear();
    const grid::Anchors sites{{dormantSite, "a"}};
    const auto initial = save::encode_equipment({{"a", Inventory({record(1, "dorm:a", 0)}, 1)}});
    grid::restore(initial, sites);
    for (const auto* text : {"0", "7", "slot1:", "slot1:128", "slot1:-1", "slot1:0x"}) {
        auto item = record(1, "dorm:a", 0);
        item.settings = text;
        CHECK_THROWS(grid::restore(save::encode_equipment({{"a", Inventory({item}, 1)}}), sites));
    }
    for (const auto* target : {"dorm:unit 0", "dorm:unit 129", "- 0", "- 1", "DORM:unit 1"})
        CHECK_THROWS(grid::restore(
            std::string("MBFO1 1\n2 0 31 dorm:a - ") + target + " workdays:2 a\n" + initial, sites));
    const auto collision = save::encode_equipment({{"a", Inventory{}}, {"b", Inventory{}}});
    CHECK_THROWS(grid::restore(collision, sites, {}, {{"b", "a"}}));
    CHECK_THROWS(grid::restore("MBFO1 1\n2 0 31 dorm:a - dorm:unit 1 workdays:2 b\n" + initial, sites, {},
                               {{"b", "a"}}));
    CHECK(grid::capture(sites) == initial);
    grid::clear();
}

TEST_CASE("Changed and unknown records stay inactive and retain their data") {
    configure_dormant();
    grid::clear();
    const grid::Anchors sites{{dormantSite, "a"}};
    // A missing category, changed width and two unknown modules. One slot is outside the profile.
    const auto outside = record(4, "gone:odd", 8);
    const auto payload = save::encode_equipment(
        {{"a", Inventory({record(1, "dorm:a", 0, 1, "dorm:other"), record(2, "dorm:a", 1, 2),
                          record(3, "gone:pump", 3), outside, record(5, "dorm:a", 2)},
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

TEST_CASE("Unavailable relative slots keep their original positions") {
    configure_dormant();
    grid::clear();
    const grid::Anchors sites{{dormantSite, "a"}};
    // Cell 7 is outside the group. The unknown module keeps cell 0.
    grid::restore(
        save::encode_equipment({{"a", Inventory({record(1, "gone:pump", 0), record(2, "dorm:a", 7)}, 2)}}),
        sites);
    CHECK_FALSE(cell_at(dormant_view(), 1).installed);
    auto kept = save::decode_equipment(grid::capture(sites)).at("a").records();
    CHECK(kept.at(1) == record(2, "dorm:a", 7));
    // A smaller group: five modules for four cells.
    std::vector<Installed> records;
    for (unsigned i = 1; i <= 5; ++i)
        records.push_back(record(i, "dorm:a", i - 1));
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
    CHECK(save::decode_equipment(grid::capture(sites, others)).at("g").records() ==
          std::vector<Installed>{record(1, "gone:pump", 0), record(3, "dorm:a", 1)});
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
    CHECK_THROWS(grid::restore("MBFO1 4000000000\n", sites));
    CHECK(grid::capture(sites) == save::encode_equipment({{"a", Inventory({record(1, "gone:pump", 0)}, 1)}}));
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
    CHECK(dormant_view().queue.at(0).name == L"Pump");
    REQUIRE(grid::transition(*grid::installation(dormantSite), complete));
    const auto ticket = *grid::installation(dormantSite);
    CHECK(grid::activate(ticket));
    CHECK_FALSE(grid::activate(ticket));
    CHECK_FALSE(grid::installation(dormantSite));
    CHECK(ready_heads() == 0);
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

TEST_CASE("Paid orders survive disabled construction and retain their exact slots") {
    configure_dormant();
    grid::clear();
    grid::enable_installation(false);
    using enum grid::InstallPhase;
    const grid::Anchors sites{{dormantSite, "a"}};
    const save::Inventories used{{"a", Inventory({record(1, "dorm:a", 0)}, 1)}};
    const auto payload = order_payload(
        {order_row(queued, 1, "dorm:a"), order_row(active, 2, "dorm:a"), order_row(complete, 0, "dorm:a")},
        used);
    for (const bool available : {false, true}) {
        grid::enable_installation(available, false);
        grid::restore(payload, sites);
        CHECK_FALSE(grid::installation(dormantSite));
        const auto kept = grid::capture(sites);
        CHECK(kept == std::string("MBFO1 2\n1 2 31 dorm:a - dorm:unit 1 ") + orderRecipe +
                          " a\n2 0 31 dorm:a - dorm:unit 1 " + orderRecipe + " a\n" +
                          save::encode_equipment({{"a", Inventory({record(1, "dorm:a", 0)}, 1)}}));
    }
    // The started order is the head. The queued order stays behind it.
    grid::enable_installation(true);
    grid::restore(payload, sites);
    REQUIRE(grid::installation(dormantSite));
    CHECK(grid::installation(dormantSite)->phase == active);
    CHECK(grid::installation(dormantSite)->slot == 2);
    CHECK(ready_heads() == 1);
    CHECK(order_count(grid::capture(sites)) == 3);
    // A paid order waits for its own slot even if an adjacent slot is free.
    grid::restore(order_payload({order_row(complete, 0, "dorm:a")}, used), sites);
    CHECK_FALSE(grid::installation(dormantSite));
    CHECK_FALSE(cell_at(dormant_view(), 1).installed);
    CHECK(grid::inactive().orders == 1);
    // Without room the order stays, and the building is free.
    const save::Inventories full{{"a", Inventory({record(1, "dorm:b", 0, 2), record(2, "dorm:b", 2, 2)}, 2)}};
    grid::restore(order_payload({order_row(complete, 0, "dorm:a")}, full), sites);
    CHECK_FALSE(grid::installation(dormantSite));
    CHECK(order_count(grid::capture(sites)) == 1);
    // A queued order without room is dropped.
    grid::restore(order_payload({order_row(queued, 0, "dorm:a")}, full), sites);
    CHECK_FALSE(grid::installation(dormantSite));
    CHECK(order_count(grid::capture(sites)) == 0);
    grid::enable_installation(false);
    grid::clear();
}

namespace {
constexpr uint32_t queueType = 81;
constexpr uint64_t queueConsumer = 88;
// One core cell and six unit cells.
void configure_queue() {
    static bool done{};
    if (done)
        return;
    done = true;
    auto& api = equipment_service();
    constexpr char package[] = R"({"version":1,"equipment":[
{"id":"q:base","category":"q:core","slots":1},
{"id":"q:dep","category":"q:unit","slots":1},
{"id":"q:lim","category":"q:unit","slots":1},
{"id":"q:needs","category":"q:unit","slots":1,
 "installation":[{"equipment":"q:lim","min":1,"message":"Install a limited unit."}]}]})";
    REQUIRE(effect_service().loadEquipment("q", package, sizeof(package) - 1) == MBF_OK);
    const MbfBuildingGroup groups[]{{"q:core", "Core", 1, 0, nullptr}, {"q:unit", "Units", 6, 0, nullptr}};
    const MbfBuildingProfile local{sizeof(MbfBuildingProfile), queueType, "queue_works", 2, groups};
    const MbfBuildingProfile linked{sizeof(MbfBuildingProfile), queueType, "queue_linked", 2, groups};
    const MbfGridPart parts[]{{"q:base", "Base", "Base", nullptr, 1},
                              {"q:dep", "Dependent", "Dependent", nullptr, 6},
                              {"q:lim", "Limited", "Limited", nullptr, 2},
                              {"q:needs", "Needs", "Needs", nullptr, 6}};
    const auto line = [](const char* id, const char* required) {
        return MbfInstallation{id, {"Cost", nullptr}, "Slot", required, {"Effect", nullptr}};
    };
    const MbfInstallation info[]{line("q:base", nullptr), line("q:dep", "q:core"), line("q:lim", nullptr),
                                 line("q:needs", nullptr)};
    const auto* ext = mbfInstaller(&api);
    REQUIRE(ext);
    REQUIRE(ext->configureInstaller(&local, parts, 4, nullptr, info) == MBF_OK);
    REQUIRE(ext->configureInstaller(
                &linked, parts, 4, [](uint64_t, const char*, uint32_t) -> uint32_t { return MBF_OK; },
                info) == MBF_OK);
}
const grid::Site queueSite{"queue_works", 1, 2}, linkedSite{"queue_linked", 1, 2};
std::shared_ptr<const grid::View> queue_view(const grid::Site& site = queueSite) {
    return grid::view(site, queueType, "q");
}
bool order(unsigned cell, const char* id, const grid::Site& site = queueSite) {
    return grid::change(*queue_view(site), cell, id);
}
std::vector<std::string> waiting_modules(const grid::Site& site = queueSite) {
    std::vector<std::string> result;
    for (const auto& t : grid::orders_of_all())
        if (t.site == site)
            result.push_back(t.module);
    return result;
}
uint64_t generation_at(size_t place, const grid::Site& site = queueSite) {
    return grid::queue(site).at(place - 1).generation;
}
void finish_head(const grid::Site& site = queueSite) {
    REQUIRE(grid::transition(*grid::installation(site), grid::InstallPhase::active));
    REQUIRE(grid::transition(*grid::installation(site), grid::InstallPhase::complete));
    REQUIRE(grid::activate(*grid::installation(site)));
}
void start_queue_test() {
    configure_queue();
    grid::clear();
    grid::set_recipe_reader([](const char*) { return std::string("workdays:1"); });
    grid::enable_installation(true);
}
void end_queue_test() {
    grid::set_recipe_reader(nullptr);
    grid::enable_installation(false);
    grid::clear();
}
using Modules = std::vector<std::string>;
} // namespace

TEST_CASE("Repeated orders start at the selected slot and respect the projected category") {
    start_queue_test();
    CHECK(grid::install_limit(*queue_view(), 3, "q:dep") == 0);
    REQUIRE(order(0, "q:base"));
    const auto view = queue_view();
    CHECK(view->groups[1].category == "q:unit");
    CHECK(grid::install_limit(*view, 3, "q:lim") == 2);
    CHECK_FALSE(grid::change(*view, 3, "q:lim", 3));
    CHECK_FALSE(grid::change(*view, 3, "q:lim", 0));
    REQUIRE(grid::change(*view, 3, "q:lim", 2));
    CHECK_FALSE(grid::change(*view, 2, "q:dep", 2));
    CHECK(grid::install_limit(*queue_view(), 2, "q:lim") == 0);
    CHECK(grid::install_limit(*queue_view(), 6, "q:dep") == 4);
    REQUIRE(grid::change(*queue_view(), 6, "q:dep", 4));
    const auto list = queue_view()->queue;
    REQUIRE(list.size() == 7);
    const int slots[]{0, 3, 1, 6, 2, 4, 5};
    for (size_t i = 0; i < list.size(); ++i) {
        CHECK(list[i].slot == slots[i]);
        CHECK(list[i].place == i + 1);
        finish_head();
    }
    CHECK(queue_view()->queue.empty());
    end_queue_test();
}

TEST_CASE("Five queued modules complete one at a time and in order") {
    start_queue_test();
    // A dependency can be an earlier queued order.
    CHECK_FALSE(order(1, "q:dep"));
    REQUIRE(order(0, "q:base"));
    REQUIRE(order(1, "q:dep"));
    REQUIRE(order(2, "q:lim"));
    REQUIRE(order(3, "q:lim"));
    REQUIRE(order(4, "q:dep"));
    // A queued order keeps its cell. It counts for the limit.
    CHECK_FALSE(order(2, "q:dep"));
    CHECK_FALSE(order(5, "q:lim"));
    const auto view = queue_view();
    CHECK_FALSE(view->pending);
    REQUIRE(view->queue.size() == 5);
    CHECK(view->queue.at(3).place == 4);
    CHECK(view->queue.at(3).slot == 3);
    CHECK(view->groups[1].cells[1].choices.empty());
    for (const auto& choice : view->groups[1].cells[4].choices)
        if (choice.id == "q:lim")
            CHECK(choice.reason == L"Module limit reached");
    // Only the head can start.
    CHECK_FALSE(grid::transition(grid::orders_of_all().at(1), grid::InstallPhase::active));
    const Modules expected{"q:base", "q:dep", "q:lim", "q:lim", "q:dep"};
    for (unsigned i = 0; i < expected.size(); ++i) {
        CHECK(ready_heads() == 1);
        CHECK(grid::installation(queueSite)->module == expected[i]);
        finish_head();
    }
    CHECK(grid::queue(queueSite).empty());
    const auto done = queue_view();
    CHECK(done->groups[0].cells[0].installed->id == "q:base");
    for (unsigned i = 0; i < 4; ++i)
        CHECK(done->groups[1].cells[i].installed->id == expected[i + 1]);
    end_queue_test();
}

TEST_CASE("Cancel drops the orders that depend on it and refuses a started order") {
    start_queue_test();
    CHECK_FALSE(order(1, "q:needs"));
    REQUIRE(order(2, "q:lim"));
    REQUIRE(order(0, "q:base"));
    REQUIRE(order(1, "q:dep"));
    REQUIRE(order(3, "q:needs"));
    REQUIRE(order(4, "q:lim"));
    REQUIRE(grid::cancel(queueSite, generation_at(2)));
    CHECK(waiting_modules() == Modules{"q:lim", "q:needs", "q:lim"});
    REQUIRE(grid::take_dropped().size() == 1);
    CHECK(grid::take_dropped().empty());
    // The registered rule of q:needs passes with the second limited unit.
    REQUIRE(grid::cancel(queueSite, generation_at(1)));
    CHECK(waiting_modules() == Modules{"q:lim"});
    const auto dropped = grid::take_dropped();
    REQUIRE(dropped.size() == 1);
    CHECK(dropped[0].module == "q:needs");
    REQUIRE(grid::transition(*grid::installation(queueSite), grid::InstallPhase::active));
    CHECK_FALSE(grid::cancel(queueSite, generation_at(1)));
    CHECK(grid::queue(queueSite).size() == 1);
    end_queue_test();
}

TEST_CASE("Removal and immediate installation wait for the queue") {
    start_queue_test();
    REQUIRE(order(0, "q:base"));
    finish_head();
    REQUIRE(order(1, "q:lim"));
    finish_head();
    REQUIRE(order(2, "q:lim"));
    CHECK_FALSE(grid::change(*queue_view(), 1, {}));
    grid::enable_installation(false);
    const auto waiting = queue_view();
    CHECK(grid::install_limit(*waiting, 3, "q:dep") == 0);
    const auto& choice = waiting->groups[1].cells[2].choices.front();
    REQUIRE(choice.id == "q:dep");
    CHECK_FALSE(choice.available);
    CHECK(choice.reason == L"Wait for the queue");
    CHECK_FALSE(grid::change(*waiting, 3, "q:dep", 2));
    CHECK_FALSE(order(3, "q:lim"));
    CHECK_FALSE(grid::change(*queue_view(), 1, {}));
    REQUIRE(grid::cancel(queueSite, generation_at(1)));
    CHECK(grid::install_limit(*queue_view(), 3, "q:dep") == 5);
    CHECK(grid::change(*queue_view(), 1, {}));
    end_queue_test();
}

TEST_CASE("A saved queue returns in the same order") {
    start_queue_test();
    const grid::Anchors sites{{queueSite, "q"}};
    REQUIRE(order(0, "q:base"));
    REQUIRE(order(3, "q:dep"));
    REQUIRE(order(1, "q:lim"));
    REQUIRE(grid::transition(*grid::installation(queueSite), grid::InstallPhase::active));
    const auto saved = grid::capture(sites);
    REQUIRE(saved.starts_with("MBFO1 3\n"));
    grid::clear();
    grid::restore(saved, sites);
    CHECK(waiting_modules() == Modules{"q:base", "q:dep", "q:lim"});
    CHECK(grid::installation(queueSite)->phase == grid::InstallPhase::active);
    CHECK(grid::queue(queueSite).at(1).slot == 3);
    CHECK(grid::capture(sites) == saved);
    end_queue_test();
}

TEST_CASE("A linked inventory change prunes the queue and completion avoids reserved cells") {
    start_queue_test();
    const auto unit = [](InstanceId serial, const char* id) {
        return Installed{serial, id, std::string_view(id) == "q:base" ? "q:core" : "q:unit", 1, "Saved"};
    };
    grid::link(linkedSite, queueConsumer, Inventory({unit(1, "q:base")}, 1));
    REQUIRE(order(1, "q:lim", linkedSite));
    REQUIRE(order(2, "q:lim", linkedSite));
    REQUIRE(order(3, "q:dep", linkedSite));
    REQUIRE(grid::transition(*grid::installation(linkedSite), grid::InstallPhase::active));
    // The consumer loses the dependency. It takes the cell of the started order.
    grid::sync(queueConsumer, Inventory({unit(2, "q:needs")}, 2));
    CHECK(waiting_modules(linkedSite) == Modules{"q:lim", "q:lim"});
    REQUIRE(grid::take_dropped().size() == 1);
    CHECK(queue_view(linkedSite)->groups[1].cells[0].installed);
    REQUIRE(grid::transition(*grid::installation(linkedSite), grid::InstallPhase::complete));
    REQUIRE(grid::activate(*grid::installation(linkedSite)));
    // The consumer waits. No order of this building gets work.
    CHECK(ready_heads() == 0);
    grid::sync(queueConsumer, Inventory({unit(2, "q:needs"), unit(3, "q:lim")}, 3));
    const auto view = queue_view(linkedSite);
    // Cell 2 stays reserved. The finished module uses the next one.
    REQUIRE(view->queue.size() == 1);
    CHECK(view->queue.at(0).slot == 2);
    CHECK_FALSE(view->groups[1].cells[1].installed);
    CHECK(view->groups[1].cells[2].installed->id == "q:lim");
    // A full group drops the order. Nothing is paid.
    grid::sync(queueConsumer, Inventory({unit(2, "q:dep"), unit(3, "q:dep"), unit(4, "q:dep"),
                                         unit(5, "q:dep"), unit(6, "q:dep"), unit(7, "q:dep")},
                                        7));
    CHECK(grid::queue(linkedSite).empty());
    CHECK(grid::take_dropped().size() == 1);
    grid::unlink(queueConsumer);
    end_queue_test();
}

TEST_CASE("A mirrored building uses the profile of its base asset") {
    auto& api = equipment_service();
    const auto* ext = mbfGrid(&api);
    REQUIRE(ext);
    const MbfEquipment part{sizeof(MbfEquipment), "mirror:a", "mirror:unit", 1};
    REQUIRE(api.registerEquipment(&part) == MBF_OK);
    const MbfBuildingGroup group{"mirror:unit", "Units", 2, 0, nullptr};
    const MbfBuildingProfile profile{sizeof(MbfBuildingProfile), 6, "mirror_works", 1, &group};
    const MbfGridPart parts[]{{"mirror:a", "Part", "Test part", nullptr, 2}};
    REQUIRE(ext->configure(&profile, parts, 1, nullptr) == MBF_OK);
    grid::clear();
    grid::enable_installation(true);
    const grid::Site usual{"mirror_works", 1, 1}, twin{"MIRRORZ_mirror_works", 2, 1};
    const grid::Anchors sites{{usual, "usual"}, {twin, "twin"}};
    const auto view = [&](const grid::Site& site) { return grid::view(site, 6, sites.at(site)); };

    CHECK(grid::supports(twin.asset, 6));
    CHECK(grid::bound_type(twin.asset) == 6);
    CHECK_FALSE(grid::has_profile(twin.asset));
    CHECK_FALSE(grid::supports("MIRRORZ_mirror_unknown", 6));
    CHECK_FALSE(grid::supports("MIRRORZ_MIRRORZ_mirror_works", 6));
    CHECK_FALSE(grid::view({"MIRRORZ_mirror_unknown", 1, 1}, 6));
    uint32_t count{9};
    CHECK(ext->counts("MIRRORZ_mirror_unknown", 2, 1, &count, 1) == MBF_NOT_FOUND);

    // Each building has its own inventory and queue.
    REQUIRE(view(usual));
    REQUIRE(view(twin));
    REQUIRE(grid::change(*view(twin), 0, "mirror:a"));
    CHECK(view(usual)->queue.empty());
    REQUIRE(view(twin)->queue.size() == 1);
    CHECK(view(twin)->queue.at(0).pixels.size() == 120);
    REQUIRE(grid::installation(twin));
    CHECK(grid::installation(twin)->site.asset == twin.asset);

    const auto saved = grid::capture(sites);
    grid::clear();
    grid::restore(saved, sites);
    CHECK(grid::capture(sites) == saved);
    REQUIRE(grid::installation(twin));
    CHECK(grid::installation(twin)->site.asset == twin.asset);
    CHECK_FALSE(grid::installation(usual));
    REQUIRE(grid::transition(*grid::installation(twin), grid::InstallPhase::active));
    REQUIRE(grid::transition(*grid::installation(twin), grid::InstallPhase::complete));
    REQUIRE(grid::activate(*grid::installation(twin)));
    CHECK(view(twin)->groups[0].cells[0].installed);
    CHECK_FALSE(view(usual)->groups[0].cells[0].installed);
    REQUIRE(ext->counts(twin.asset.c_str(), 2, 1, &count, 1) == MBF_OK);
    CHECK(count == 1);
    REQUIRE(ext->counts(usual.asset.c_str(), 1, 1, &count, 1) == MBF_OK);
    CHECK(count == 0);

    // A linked inventory of a mirrored building.
    const Installed record{1, "mirror:a", "mirror:unit", 1, "Part", 1, "0"};
    grid::link(twin, 91, Inventory({record}, 1));
    grid::sync(91, Inventory({}, 1));
    CHECK(grid::usable());
    CHECK_FALSE(view(twin)->groups[0].cells[0].installed);
    grid::unlink(91);

    // An explicit mirrored profile wins. It can be registered after the base profile.
    const MbfBuildingGroup one{"mirror:unit", "Units", 1, 0, nullptr};
    const MbfBuildingProfile own{sizeof(MbfBuildingProfile), 6, "MIRRORZ_mirror_works", 1, &one};
    REQUIRE(ext->configure(&own, parts, 1, nullptr) == MBF_OK);
    CHECK(ext->configure(&own, parts, 1, nullptr) == MBF_DUPLICATE);
    CHECK(grid::has_profile(twin.asset));
    grid::clear();
    CHECK(view(twin)->groups[0].cells.size() == 1);
    CHECK(view(usual)->groups[0].cells.size() == 2);
    grid::clear();
    grid::enable_installation(false);
}

namespace {
const grid::Site dependSite{"depend_local", 1, 2}, dependLinked{"depend_owned", 1, 2};
int dependRequests{};
// The helpers above use ruleType. These profiles use the same type.
void configure_depend() {
    static bool done{};
    if (done)
        return;
    done = true;
    auto& api = equipment_service();
    constexpr char package[] = R"({"version":1,"equipment":[
{"id":"dep:boost","category":"dep:unit","slots":1},
{"id":"dep:control","category":"dep:unit","slots":1,
 "installation":[{"equipment":"dep:boost","min":1,"message":"Install a boost."}]},
{"id":"dep:pair","category":"dep:unit","slots":1,
 "installation":[{"equipment":"dep:boost","min":2,"message":"Install two boosts."}]},
{"id":"dep:capped","category":"dep:unit","slots":1,
 "installation":[{"equipment":"dep:boost","max":5,"message":"Too many boosts."}]},
{"id":"dep:powered","category":"dep:unit","slots":1,
 "installation":[{"property":"dep:power","min":1,"message":"Supply power."}]},
{"id":"dep:both","category":"dep:unit","slots":1,
 "installation":[{"property":"dep:power","min":1,"message":"Supply power."},
                 {"equipment":"dep:boost","min":1,"message":"Install a boost."}]},
{"id":"dep:core","category":"dep:core","slots":1},
{"id":"dep:engine","category":"dep:unit","slots":1},
{"id":"dep:helper","category":"dep:aux","slots":1},
{"id":"dep:follower","category":"dep:aux","slots":1}]})";
    REQUIRE(effect_service().loadEquipment("dep", package, sizeof(package) - 1) == MBF_OK);
    const MbfBuildingGroup groups[]{{"dep:unit", "Units", 6, 0, nullptr},
                                    {"dep:core", "Core", 2, 0, nullptr},
                                    {"dep:aux", "Auxiliary", 2, 0, nullptr}};
    const MbfBuildingProfile local{sizeof(MbfBuildingProfile), ruleType, "depend_local", 3, groups};
    const MbfBuildingProfile owned{sizeof(MbfBuildingProfile), ruleType, "depend_owned", 3, groups};
    const MbfGridPart parts[]{{"dep:boost", "Boost", "Boost", nullptr, 6},
                              {"dep:control", "Control", "Control", nullptr, 6},
                              {"dep:pair", "Pair", "Pair", nullptr, 6},
                              {"dep:capped", "Capped", "Capped", nullptr, 6},
                              {"dep:powered", "Powered", "Powered", nullptr, 6},
                              {"dep:both", "Both", "Both", nullptr, 6},
                              {"dep:core", "Core", "Core", nullptr, 2},
                              {"dep:engine", "Engine", "Engine", nullptr, 6},
                              {"dep:helper", "Helper", "Helper", nullptr, 2},
                              {"dep:follower", "Follower", "Follower", nullptr, 2}};
    constexpr auto count = static_cast<uint32_t>(std::size(parts));
    std::vector<MbfInstallation> info;
    for (const auto& part : parts) {
        const std::string_view id = part.id;
        const char* required = id == "dep:engine" ? "dep:core" : id == "dep:follower" ? "dep:aux" : nullptr;
        info.push_back({part.id, {"Cost", nullptr}, "Slot", required, {"Effect", nullptr}});
    }
    const auto* ext = mbfInstaller(&api);
    REQUIRE(ext);
    REQUIRE(ext->configureInstaller(&local, parts, count, nullptr, info.data()) == MBF_OK);
    REQUIRE(ext->configureInstaller(
                &owned, parts, count,
                [](uint64_t, const char*, uint32_t) -> uint32_t {
                    ++dependRequests;
                    return MBF_OK;
                },
                info.data()) == MBF_OK);
}
} // namespace

TEST_CASE("A module stays while another installed module depends on it") {
    configure_depend();
    grid::clear();
    static int deposits{};
    deposits = 0;
    grid::set_deposit([](const grid::Site&, uint32_t, std::string_view, const grid::Part&) noexcept {
        ++deposits;
        return true;
    });
    install(dependSite, 0, "dep:boost");
    install(dependSite, 1, "dep:control");
    const auto model = grid::view(dependSite, ruleType);
    CHECK(cell_at(*model, 0).keep == L"Control");
    CHECK(cell_at(*model, 1).keep.empty());
    CHECK_FALSE(grid::change(*model, 0, {}));
    CHECK(grid::current(*model));
    CHECK(deposits == 0);
    CHECK(grid::view(dependSite, ruleType)->groups[0].cells[0].installed);
    // The dependent module goes first.
    remove(dependSite, 1);
    CHECK(cell_at(*grid::view(dependSite, ruleType), 0).keep.empty());
    remove(dependSite, 0);
    CHECK(deposits == 2);
    grid::set_deposit(nullptr);
    grid::clear();
}

TEST_CASE("One of two required modules can go, and a category dependency counts") {
    configure_depend();
    grid::clear();
    const auto keep = [](unsigned cell) { return cell_at(*grid::view(dependSite, ruleType), cell).keep; };
    const auto refused = [](unsigned cell) {
        return !grid::change(*grid::view(dependSite, ruleType), cell, {});
    };
    install(dependSite, 0, "dep:boost");
    install(dependSite, 1, "dep:boost");
    install(dependSite, 2, "dep:control");
    CHECK(keep(0).empty());
    remove(dependSite, 0);
    CHECK(keep(1) == L"Control");
    CHECK(refused(1));
    // The requirement of two boosts.
    install(dependSite, 0, "dep:boost");
    install(dependSite, 3, "dep:pair");
    CHECK(keep(0) == L"Pair");
    CHECK(refused(0));
    CHECK(refused(1));
    remove(dependSite, 3);
    remove(dependSite, 0);
    // The plugin field requiredCategory. The core group has two cells.
    REQUIRE(grid::change(*grid::view(dependSite, ruleType), 6, "dep:core"));
    install(dependSite, 4, "dep:engine");
    CHECK(keep(6) == L"Engine");
    CHECK(refused(6));
    REQUIRE(grid::change(*grid::view(dependSite, ruleType), 7, "dep:core"));
    CHECK(keep(6).empty());
    remove(dependSite, 7);
    CHECK(refused(6));
    remove(dependSite, 4);
    remove(dependSite, 6);
    // The module that depends on its own group does not count itself.
    REQUIRE(grid::change(*grid::view(dependSite, ruleType), 8, "dep:helper"));
    REQUIRE(grid::change(*grid::view(dependSite, ruleType), 9, "dep:follower"));
    CHECK(keep(8) == L"Follower");
    CHECK(keep(9).empty());
    CHECK(refused(8));
    remove(dependSite, 9);
    remove(dependSite, 8);
    grid::clear();
}

TEST_CASE("Broken, maximum and property requirements do not block a removal") {
    configure_depend();
    grid::clear();
    const auto unit = [](InstanceId serial, const char* id) {
        return Installed{serial, id, "dep:unit", 1, "Saved"};
    };
    const auto keep = [](unsigned cell) { return cell_at(*grid::view(dependLinked, ruleType), cell).keep; };
    // A linked inventory can have any set. Each cell has the module of the same position.
    grid::link(dependLinked, 61, Inventory({unit(1, "dep:boost"), unit(2, "dep:pair")}, 2));
    // The requirement of two boosts is broken now.
    CHECK(keep(0).empty());
    grid::sync(61, Inventory({unit(1, "dep:boost"), unit(3, "dep:capped"), unit(4, "dep:powered")}, 4));
    CHECK(keep(0).empty());
    grid::set_properties(61, {{"dep:power", 1}});
    for (unsigned cell = 0; cell < 6; ++cell)
        CHECK(keep(cell).empty());
    // Each requirement is separate. The broken property does not hide the module requirement.
    grid::sync(61, Inventory({unit(1, "dep:boost"), unit(5, "dep:both")}, 5));
    grid::set_properties(61, {});
    CHECK(keep(0) == L"Both");
    grid::unlink(61);
    CHECK_FALSE(grid::change(*grid::view(dependLinked, ruleType), 0, {}));
    grid::clear();
}

TEST_CASE("A placeholder depends on nothing and can always go") {
    configure_depend();
    grid::clear();
    const grid::Anchors sites{{dependSite, "a"}};
    // The changed slot count makes the control inactive.
    grid::restore(save::encode_equipment(
                      {{"a", Inventory({Installed{1, "dep:boost", "dep:unit", 1, "Boost", 1, "slot1:0"},
                                        Installed{2, "dep:control", "dep:unit", 2, "Control", 1, "slot1:1"}},
                                       2)}}),
                  sites);
    const auto view = [&] { return grid::view(dependSite, ruleType, "a"); };
    REQUIRE(cell_at(*view(), 1).installed->placeholder);
    CHECK(cell_at(*view(), 0).keep.empty());
    CHECK(cell_at(*view(), 1).keep.empty());
    REQUIRE(grid::change(*view(), 0, {}));
    REQUIRE(grid::change(*view(), 1, {}));
    grid::clear();
}

TEST_CASE("A refused removal of a linked inventory does not call the consumer") {
    configure_depend();
    grid::clear();
    static int deposits{};
    deposits = 0;
    grid::set_deposit([](const grid::Site&, uint32_t, std::string_view, const grid::Part&) noexcept {
        ++deposits;
        return true;
    });
    dependRequests = 0;
    grid::link(dependLinked, 62,
               Inventory({Installed{1, "dep:boost", "dep:unit", 1, "Boost"},
                          Installed{2, "dep:control", "dep:unit", 1, "Control"}},
                         2));
    const auto model = grid::view(dependLinked, ruleType);
    CHECK(cell_at(*model, 0).keep == L"Control");
    CHECK_FALSE(grid::change(*model, 0, {}));
    CHECK(dependRequests == 0);
    CHECK(deposits == 0);
    CHECK(grid::current(*model));
    CHECK_FALSE(grid::view(dependLinked, ruleType)->pending);
    REQUIRE(grid::change(*model, 1, {}));
    CHECK(dependRequests == 1);
    grid::set_deposit(nullptr);
    grid::unlink(62);
    grid::clear();
}

namespace {
const grid::Site swapSite{"swap_local", 1, 2}, swapLinked{"swap_owned", 1, 2},
    swapSilent{"swap_silent", 1, 2};
std::vector<std::pair<std::string, std::string>> swapCalls;
uint32_t swapResult = MBF_OK;
std::vector<std::string> binned;
int depositChecks{};
bool depositReady = true;
uint32_t swapRequest(uint64_t, const char* old, const char* id) {
    swapCalls.emplace_back(old, id);
    return swapResult;
}
// Registry and profiles are process global. Configure them one time.
void configure_swap() {
    static bool done{};
    if (done)
        return;
    done = true;
    auto& api = equipment_service();
    constexpr char package[] = R"({"version":1,"equipment":[
{"id":"swap:a","category":"swap:unit","slots":1},
{"id":"swap:b","category":"swap:unit","slots":1},
{"id":"swap:big","category":"swap:unit","slots":2},
{"id":"swap:once","category":"swap:unit","slots":1,"limit":1},
{"id":"swap:x","category":"swap:unit","slots":1,"exclusiveGroup":"swap:cooling"},
{"id":"swap:y","category":"swap:unit","slots":1,"exclusiveGroup":"swap:cooling"},
{"id":"swap:control","category":"swap:unit","slots":1,
 "installation":[{"equipment":"swap:b","min":1,"message":"Install a B."}]},
{"id":"swap:engine","category":"swap:unit","slots":1},
{"id":"swap:core","category":"swap:core","slots":1},
{"id":"swap:spare","category":"swap:core","slots":1},
{"id":"swap:self","category":"swap:core","slots":1}]})";
    REQUIRE(effect_service().loadEquipment("swap", package, sizeof(package) - 1) == MBF_OK);
    const MbfBuildingGroup groups[]{{"swap:unit", "Units", 4, 0, nullptr},
                                    {"swap:core", "Core", 2, 0, nullptr}};
    const MbfGridPart parts[]{{"swap:a", "A", "A", nullptr, 4},
                              {"swap:b", "B", "B", nullptr, 4},
                              {"swap:big", "Big", "Big", nullptr, 4},
                              {"swap:once", "Once", "Once", nullptr, 4},
                              {"swap:x", "X", "X", nullptr, 4},
                              {"swap:y", "Y", "Y", nullptr, 4},
                              {"swap:control", "Control", "Control", nullptr, 4},
                              {"swap:engine", "Engine", "Engine", nullptr, 4},
                              {"swap:core", "Core", "Core", nullptr, 2},
                              {"swap:spare", "Spare", "Spare", nullptr, 2},
                              {"swap:self", "Self", "Self", nullptr, 2}};
    constexpr auto count = static_cast<uint32_t>(std::size(parts));
    std::vector<MbfInstallation> info;
    for (const auto& part : parts) {
        const std::string_view id = part.id;
        const char* required = id == "swap:engine" || id == "swap:self" ? "swap:core" : nullptr;
        info.push_back({part.id, {"Cost", nullptr}, "Slot", required, {"Effect", nullptr}});
    }
    const auto* ext = mbfReplacement(&api);
    REQUIRE(ext);
    for (const char* asset : {"swap_local", "swap_owned", "swap_silent"}) {
        const MbfBuildingProfile profile{sizeof(MbfBuildingProfile), ruleType, asset, 2, groups};
        const bool linked = std::string_view(asset) != "swap_local";
        REQUIRE(ext->construction.installer.configureInstaller(
                    &profile, parts, count,
                    linked ? [](uint64_t, const char*, uint32_t) -> uint32_t { return MBF_OK; }
                           : MbfGridRequest{},
                    info.data()) == MBF_OK);
    }
    const MbfConstructionMaterial steel{"steel", 3};
    const MbfReplacementBill bill{"swap:a", "swap:b", 7, 1, &steel};
    const MbfReplacementBill wrong[]{
        {"swap:a", "swap:a", 1, 0, nullptr},    {"swap:a", "swap:core", 1, 0, nullptr},
        {"swap:a", "swap:gone", 1, 0, nullptr}, {nullptr, "swap:b", 1, 0, nullptr},
        {"swap:a", "swap:b", 0, 0, nullptr},    {"swap:a", "swap:b", 1, 1, nullptr}};
    CHECK(ext->configureReplacement("swap_missing", nullptr, 0, nullptr) == MBF_NOT_FOUND);
    CHECK(ext->configureReplacement("MIRRORZ_swap_local", nullptr, 0, nullptr) == MBF_NOT_FOUND);
    CHECK(ext->configureReplacement(nullptr, nullptr, 0, nullptr) == MBF_INVALID);
    CHECK(ext->configureReplacement("swap_local", nullptr, 1, nullptr) == MBF_INVALID);
    for (const auto& item : wrong)
        CHECK(ext->configureReplacement("swap_local", nullptr, 1, &item) == MBF_INVALID);
    const MbfReplacementBill twice[]{bill, bill};
    CHECK(ext->configureReplacement("swap_local", nullptr, 2, twice) == MBF_INVALID);
    REQUIRE(ext->configureReplacement("swap_local", nullptr, 1, &bill) == MBF_OK);
    CHECK(ext->configureReplacement("swap_local", nullptr, 0, nullptr) == MBF_DUPLICATE);
    REQUIRE(ext->configureReplacement("swap_owned", swapRequest, 0, nullptr) == MBF_OK);
}
void begin_swap(bool queued) {
    configure_swap();
    grid::clear();
    grid::enable_installation(queued, true);
    swapCalls.clear();
    swapResult = MBF_OK;
    binned.clear();
    depositChecks = 0;
    depositReady = true;
    grid::set_deposit(
        [](const grid::Site&, uint32_t, std::string_view, const grid::Part& part) noexcept {
            if (depositReady)
                binned.push_back(part.id);
            return depositReady;
        },
        nullptr,
        [](const grid::Site&, uint32_t, std::string_view, const grid::Part&) noexcept {
            ++depositChecks;
            return depositReady;
        });
}
void end_swap() {
    grid::set_deposit(nullptr);
    grid::enable_installation(false);
    grid::clear();
}
grid::View swap_view(const grid::Site& site = swapSite) {
    return *grid::view(site, ruleType, "swap");
}
bool put(unsigned cell, const char* id, const grid::Site& site = swapSite) {
    return grid::change(swap_view(site), cell, id);
}
bool swap_to(unsigned cell, const char* id, const grid::Site& site = swapSite) {
    return grid::replace(swap_view(site), cell, id);
}
std::string at(unsigned cell, const grid::Site& site = swapSite) {
    const auto model = swap_view(site);
    const auto& found = cell_at(model, cell).installed;
    return found ? found->id : std::string();
}
// The reason of one replacement choice. "-" means that the cell has no such choice.
std::wstring why(unsigned cell, std::string_view id, const grid::Site& site = swapSite) {
    const auto model = swap_view(site);
    for (const auto& part : cell_at(model, cell).choices)
        if (part.id == id)
            return part.reason;
    return L"-";
}
void complete_head(const grid::Site& site = swapSite) {
    REQUIRE(grid::transition(*grid::installation(site), grid::InstallPhase::active));
    REQUIRE(grid::transition(*grid::installation(site), grid::InstallPhase::complete));
}
const grid::Anchors swapAnchors{{swapSite, "swap"}};
} // namespace

TEST_CASE("Immediate copies need adjacent slots and stay in the selected category") {
    begin_swap(false);
    CHECK(grid::install_limit(swap_view(), 1, "swap:big") == 1);
    CHECK(grid::install_limit(swap_view(), 2, "swap:big") == 2);
    CHECK(grid::install_limit(swap_view(), 3, "swap:big") == 0);
    CHECK(grid::install_limit(swap_view(), 2, "swap:once") == 1);
    CHECK_FALSE(grid::change(swap_view(), 1, "swap:big", 2));
    CHECK(at(1).empty());
    REQUIRE(grid::change(swap_view(), 2, "swap:big", 2));
    CHECK(at(0) == "swap:big");
    CHECK(at(3) == "swap:big");
    CHECK(at(4).empty());
    CHECK_FALSE(grid::change(swap_view(), 0, {}, 2));
    end_swap();
}

TEST_CASE("A linked installation waits for each confirmation and stops on a mismatch") {
    const auto unit = [](InstanceId serial, const char* id) {
        return Installed{serial, id, "swap:unit", 1, "Saved"};
    };
    begin_swap(false);
    REQUIRE(grid::link(swapLinked, 71, Inventory{}) == MBF_OK);
    REQUIRE(grid::change(swap_view(swapLinked), 2, "swap:a", 3));
    CHECK(swap_view(swapLinked).pending);
    CHECK(grid::continue_installations());
    const Inventory first({unit(1, "swap:a")}, 1);
    grid::sync(71, first);
    CHECK(at(2, swapLinked) == "swap:a");
    CHECK_FALSE(swap_view(swapLinked).pending);
    REQUIRE(grid::continue_installations());
    CHECK(swap_view(swapLinked).pending);
    SECTION("All copies are confirmed") {
        grid::sync(71, Inventory({unit(1, "swap:a"), unit(2, "swap:a")}, 2));
        REQUIRE(grid::continue_installations());
        REQUIRE(swap_view(swapLinked).pending);
        grid::sync(71, Inventory({unit(1, "swap:a"), unit(2, "swap:a"), unit(3, "swap:a")}, 3));
        CHECK(at(0, swapLinked) == "swap:a");
        CHECK(at(1, swapLinked) == "swap:a");
    }
    SECTION("The second copy did not arrive") {
        grid::sync(71, first);
        CHECK(at(0, swapLinked).empty());
    }
    CHECK(grid::continue_installations());
    CHECK_FALSE(swap_view(swapLinked).pending);
    grid::unlink(71);
    end_swap();
}

TEST_CASE("Replacement keeps the first cell and needs free cells for a larger module") {
    begin_swap(false);
    REQUIRE(put(1, "swap:a"));
    REQUIRE(put(2, "swap:b"));
    const auto serial = cell_at(swap_view(), 1).serial;
    CHECK(why(1, "swap:a") == L"-");
    CHECK(why(1, "swap:core") == L"-");
    CHECK(why(1, "swap:big") == L"Needs adjacent slots");
    CHECK_FALSE(swap_to(1, "swap:big"));
    CHECK_FALSE(swap_to(1, "swap:a"));
    CHECK_FALSE(swap_to(1, "swap:core"));
    CHECK_FALSE(swap_to(1, ""));
    CHECK_FALSE(swap_to(0, "swap:b"));
    // An occupied cell still takes no installation.
    CHECK_FALSE(put(1, "swap:b"));
    REQUIRE(grid::change(swap_view(), 2, {}));
    REQUIRE(swap_to(1, "swap:big"));
    CHECK(at(0).empty());
    CHECK(at(1) == "swap:big");
    CHECK(at(2) == "swap:big");
    CHECK(cell_at(swap_view(), 1).serial > serial);
    const auto saved = save::decode_equipment(grid::capture(swapAnchors)).at("swap");
    REQUIRE(saved.records().size() == 1);
    CHECK(saved.records()[0].condition == 1);
    CHECK(saved.records()[0].settings == "slot1:1");
    CHECK(binned == std::vector<std::string>{"swap:b", "swap:a"});
    // Each cell of a large module has the same choices and accepts the change.
    CHECK(why(1, "swap:a") == why(2, "swap:a"));
    REQUIRE(swap_to(2, "swap:a"));
    CHECK(at(1) == "swap:a");
    CHECK(at(2).empty());
    // A failed request keeps the old module.
    depositReady = false;
    CHECK_FALSE(swap_to(1, "swap:b"));
    CHECK(at(1) == "swap:a");
    end_swap();
}

TEST_CASE("Replacement rules exclude the old module only") {
    begin_swap(false);
    REQUIRE(put(0, "swap:x"));
    // The old module is the reason of the conflict. A full group does not block.
    REQUIRE(put(1, "swap:once"));
    REQUIRE(put(2, "swap:a"));
    REQUIRE(put(3, "swap:a"));
    CHECK(why(0, "swap:y").empty());
    // Another module is the reason.
    CHECK(why(2, "swap:y") == L"Conflicts with X");
    CHECK(why(2, "swap:once") == L"Module limit reached");
    CHECK_FALSE(swap_to(2, "swap:y"));
    CHECK_FALSE(swap_to(2, "swap:once"));
    REQUIRE(swap_to(0, "swap:y"));
    // Installation requirements of the equipment file.
    CHECK(why(2, "swap:control") == L"Install a B.");
    REQUIRE(swap_to(3, "swap:b"));
    CHECK(why(3, "swap:control") == L"Install a B.");
    REQUIRE(swap_to(2, "swap:control"));
    CHECK(why(3, "swap:a") == L"Required by Control");
    CHECK_FALSE(swap_to(3, "swap:a"));
    REQUIRE(swap_to(2, "swap:a"));
    CHECK(why(3, "swap:a").empty());
    // The category dependency. The new module counts, the old one does not.
    REQUIRE(put(4, "swap:core"));
    CHECK(why(4, "swap:self") == L"Missing dependency");
    REQUIRE(swap_to(2, "swap:engine"));
    REQUIRE(swap_to(4, "swap:spare"));
    CHECK(cell_at(swap_view(), 4).keep == L"Engine");
    end_swap();
}

TEST_CASE("A replacement order waits and then exchanges one time") {
    begin_swap(true);
    REQUIRE(grid::change(swap_view(), 0, "swap:a"));
    complete_head();
    REQUIRE(grid::activate(*grid::installation(swapSite)));
    // The separate bill of the pair.
    const auto choices = cell_at(swap_view(), 0).choices;
    const auto pair = std::find_if(choices.begin(), choices.end(),
                                   [](const grid::Part& part) { return part.id == "swap:b"; });
    REQUIRE(pair != choices.end());
    CHECK(pair->recipe == grid::parse_recipe("workdays:7,steel:3"));
    CHECK(pair->requirements == std::vector<std::wstring>{L"7 workdays", L"Steel 3 t"});
    REQUIRE(swap_to(0, "swap:b"));
    const auto order = *grid::installation(swapSite);
    CHECK(order.replaces == "swap:a");
    CHECK(order.slot == 0);
    CHECK(order.recipe == pair->recipe);
    const auto model = swap_view();
    CHECK(model.queue.at(0).previous == L"A");
    CHECK(model.queue.at(0).name == L"B");
    CHECK(cell_at(model, 0).installed->id == "swap:a");
    CHECK(cell_at(model, 0).choices.empty());
    CHECK_FALSE(swap_to(0, "swap:x"));
    uint32_t counts[11]{};
    CHECK(mbfGrid(&equipment_service())->counts("swap_local", 1, 2, counts, 11) == MBF_OK);
    CHECK(counts[0] == 1);
    CHECK(counts[1] == 0);
    complete_head();
    CHECK(binned.empty());
    depositReady = false;
    CHECK_FALSE(grid::activate(*grid::installation(swapSite)));
    CHECK(at(0) == "swap:a");
    REQUIRE(grid::installation(swapSite));
    depositReady = true;
    REQUIRE(grid::activate(*grid::installation(swapSite)));
    CHECK(at(0) == "swap:b");
    CHECK_FALSE(grid::installation(swapSite));
    CHECK(binned == std::vector<std::string>{"swap:a"});
    end_swap();
}

TEST_CASE("A replacement order holds its cells and keeps the dependencies of the queue") {
    begin_swap(true);
    const auto install = [](unsigned cell, const char* id) {
        REQUIRE(put(cell, id));
        complete_head();
        REQUIRE(grid::activate(*grid::installation(swapSite)));
    };
    install(0, "swap:b");
    install(1, "swap:a");
    // An earlier order depends on the old module.
    REQUIRE(put(2, "swap:control"));
    CHECK(why(0, "swap:a") == L"Required by Control");
    CHECK_FALSE(swap_to(0, "swap:a"));
    REQUIRE(grid::cancel(swapSite, grid::installation(swapSite)->generation));
    CHECK(why(0, "swap:a").empty());
    // A later order can depend on the new module. A cancel drops it and changes nothing else.
    install(2, "swap:x");
    CHECK_FALSE(swap_to(1, "swap:big"));
    REQUIRE(swap_to(2, "swap:big"));
    CHECK(swap_view().queue.at(0).slots == 2);
    CHECK(cell_at(swap_view(), 3).choices.empty());
    CHECK_FALSE(put(3, "swap:a"));
    // Removal stays blocked, but another replacement can join the queue.
    CHECK_FALSE(grid::change(swap_view(), 1, {}));
    REQUIRE(swap_to(1, "swap:once"));
    CHECK(swap_view().queue.size() == 2);
    const auto first = grid::installation(swapSite)->generation;
    REQUIRE(grid::cancel(swapSite, first));
    CHECK(at(2) == "swap:x");
    CHECK(swap_view().queue.size() == 1);
    REQUIRE(grid::cancel(swapSite, grid::installation(swapSite)->generation));
    // A smaller module. The cell that becomes free stays held until the completion.
    REQUIRE(swap_to(2, "swap:big"));
    complete_head();
    REQUIRE(grid::activate(*grid::installation(swapSite)));
    REQUIRE(swap_to(2, "swap:a"));
    CHECK(swap_view().queue.at(0).slots == 2);
    CHECK_FALSE(put(3, "swap:x"));
    CHECK(cell_at(swap_view(), 3).choices.empty());
    end_swap();
}

TEST_CASE("A cancelled dependency drops the replacement and the orders after it") {
    begin_swap(true);
    REQUIRE(put(0, "swap:b"));
    complete_head();
    REQUIRE(grid::activate(*grid::installation(swapSite)));
    // Order a second B, then control, then replace the first B.
    REQUIRE(put(1, "swap:b"));
    REQUIRE(put(2, "swap:control"));
    REQUIRE(swap_to(0, "swap:a"));
    REQUIRE(put(3, "swap:x"));
    (void)grid::take_dropped();
    REQUIRE(grid::cancel(swapSite, grid::installation(swapSite)->generation));
    const auto dropped = grid::take_dropped();
    REQUIRE(dropped.size() == 1);
    CHECK(dropped[0].module == "swap:a");
    CHECK(dropped[0].replaces == "swap:b");
    CHECK(swap_view().queue.size() == 2);
    CHECK(at(0) == "swap:b");
    end_swap();
}

TEST_CASE("Linked replacement checks the request before it calls the consumer") {
    begin_swap(false);
    const auto unit = [](InstanceId serial, const char* id) {
        return Installed{serial, id, "swap:unit", 1, "Saved"};
    };
    grid::link(swapLinked, 71, Inventory({unit(1, "swap:a"), unit(2, "swap:x")}, 2));
    grid::link(swapSilent, 72, Inventory({unit(1, "swap:a")}, 1));
    // Without a callback there is no choice. An unlinked store of the profile can replace.
    CHECK(cell_at(swap_view(swapSilent), 0).choices.empty());
    CHECK_FALSE(swap_to(0, "swap:b", swapSilent));
    grid::unlink(72);
    CHECK(swap_to(0, "swap:b", swapSilent));
    binned.clear();

    depositReady = false;
    CHECK_FALSE(swap_to(0, "swap:b", swapLinked));
    CHECK(swapCalls.empty());
    CHECK(depositChecks == 1);
    CHECK_FALSE(grid::change(swap_view(swapLinked), 0, {}));
    CHECK(depositChecks == 2);
    CHECK(swapCalls.empty());
    CHECK(binned.empty());
    CHECK_FALSE(swap_view(swapLinked).pending);
    depositReady = true;
    swapResult = MBF_DENIED;
    CHECK_FALSE(swap_to(0, "swap:b", swapLinked));
    CHECK_FALSE(swap_view(swapLinked).pending);
    swapResult = MBF_OK;
    binned.clear();
    REQUIRE(swap_to(0, "swap:b", swapLinked));
    CHECK(swapCalls.back() == std::pair<std::string, std::string>{"swap:a", "swap:b"});
    CHECK(swap_view(swapLinked).pending);
    // The grid does not deposit. The inventory service of the consumer does it.
    CHECK(binned.empty());
    grid::sync(71, Inventory({unit(3, "swap:b"), unit(2, "swap:x")}, 3));
    CHECK(at(0, swapLinked) == "swap:b");
    CHECK(at(1, swapLinked) == "swap:x");
    // A change without a request. The new module takes the cell of the module that went away.
    grid::sync(71, Inventory({unit(3, "swap:b"), unit(4, "swap:a")}, 4));
    CHECK(at(1, swapLinked) == "swap:a");
    // An unknown old module has no waste. A removal of it is refused.
    binned.clear();
    CHECK(grid::deposit_bound(71, "swap:gone", true));
    CHECK(binned.empty());
    CHECK(grid::deposit_bound(71, "swap:a", true));
    CHECK(binned == std::vector<std::string>{"swap:a"});
    CHECK_FALSE(grid::deposit_bound(71, "swap:gone"));
    end_swap();
}

TEST_CASE("A linked removal without waste management needs no module and no building type") {
    begin_swap(false);
    static bool off{};
    static int calls{};
    off = false;
    calls = 0;
    const auto count = [](const grid::Site&, uint32_t, std::string_view, const grid::Part&) noexcept {
        ++calls;
        return false;
    };
    grid::set_deposit(count, nullptr, count, []() noexcept { return off; });
    // The game did not use this profile, so it has no building type.
    static bool configured{};
    if (!configured) {
        const MbfBuildingGroup group{"swap:unit", "Units", 1, 0, nullptr};
        const MbfGridPart part{"swap:a", "A", "A", nullptr, 1};
        const MbfInstallation info{"swap:a", {"Cost", nullptr}, "Slot", nullptr, {"Effect", nullptr}};
        const MbfBuildingProfile profile{sizeof(MbfBuildingProfile), grid::anyType, "swap_unbound", 1,
                                         &group};
        const auto* installer = mbfInstaller(&equipment_service());
        REQUIRE(installer->configureInstaller(&profile, &part, 1, nullptr, &info) == MBF_OK);
        configured = true;
    }
    const Inventory one({Installed{1, "swap:a", "swap:unit", 1, "A"}}, 1);
    grid::link(swapLinked, 74, one);
    grid::link({"swap_unbound", 1, 2}, 75, one);
    (void)swap_view(swapLinked);
    REQUIRE(grid::bound_type("swap_unbound") == grid::anyType);
    CHECK_FALSE(grid::deposit_bound(74, "swap:gone"));
    CHECK_FALSE(grid::deposit_bound(75, "swap:a"));
    off = true;
    CHECK(grid::deposit_bound(74, "swap:gone"));
    CHECK(grid::deposit_bound(75, "swap:a"));
    CHECK(calls == 0);
    end_swap();
}

TEST_CASE("A linked replacement order calls the callback at its completion") {
    begin_swap(true);
    grid::link(swapLinked, 73, Inventory({Installed{1, "swap:a", "swap:unit", 1, "A"}}, 1));
    REQUIRE(swap_to(0, "swap:b", swapLinked));
    CHECK(swapCalls.empty());
    complete_head(swapLinked);
    depositReady = false;
    CHECK_FALSE(grid::activate(*grid::installation(swapLinked)));
    CHECK(swapCalls.empty());
    depositReady = true;
    REQUIRE(grid::activate(*grid::installation(swapLinked)));
    CHECK(swapCalls.size() == 1);
    REQUIRE(grid::installation(swapLinked));
    grid::sync(73, Inventory({Installed{2, "swap:b", "swap:unit", 1, "B"}}, 2));
    CHECK_FALSE(grid::installation(swapLinked));
    CHECK(at(0, swapLinked) == "swap:b");
    end_swap();
}

TEST_CASE("Saved replacement orders keep the old module") {
    begin_swap(true);
    const auto row = [](unsigned phase, unsigned slot, const char* module, const char* old) {
        return std::to_string(phase) + " " + std::to_string(slot) + " " + std::to_string(ruleType) + " " +
               module + " " + old + " swap:unit 1 workdays:2 swap\n";
    };
    REQUIRE(put(0, "swap:a"));
    // A plain order has no old module.
    const auto plain = grid::capture(swapAnchors);
    CHECK(plain.starts_with("MBFO1 1\n0 0 22 swap:a - swap:unit 1 workdays:"));
    complete_head();
    REQUIRE(grid::activate(*grid::installation(swapSite)));
    const auto stored = grid::capture(swapAnchors);
    REQUIRE(swap_to(0, "swap:b"));
    REQUIRE(put(1, "swap:x"));
    const auto saved = grid::capture(swapAnchors);
    CHECK(saved.starts_with("MBFO1 2\n0 0 22 swap:b swap:a swap:unit 1 workdays:7,steel:3 swap\n"
                            "0 1 22 swap:x - swap:unit 1 "));
    grid::clear();
    grid::restore(saved, swapAnchors);
    CHECK(grid::installation(swapSite)->replaces == "swap:a");
    CHECK(grid::capture(swapAnchors) == saved);
    complete_head();
    // A started replacement stays.
    const auto started = grid::capture(swapAnchors);
    grid::restore(started, swapAnchors);
    CHECK(grid::installation(swapSite)->replaces == "swap:a");
    for (const char* bad : {"Swap:a", "swap", "swap:b"})
        CHECK_THROWS(grid::restore("MBFO1 1\n" + row(0, 0, "swap:b", bad) + stored, swapAnchors));
    CHECK_THROWS(grid::restore("MBFO1 1\n0 0 22 swap:b\n" + stored, swapAnchors));
    // The old module is not there. A queued order is dropped.
    (void)grid::take_dropped();
    grid::restore("MBFO1 1\n" + row(0, 0, "swap:b", "swap:x") + stored, swapAnchors);
    CHECK_FALSE(grid::installation(swapSite));
    REQUIRE(grid::take_dropped().size() == 1);
    // A paid replacement cannot take another slot when its previous module is missing.
    grid::restore("MBFO1 1\n" + row(2, 0, "swap:b", "swap:x") + stored, swapAnchors);
    binned.clear();
    CHECK_FALSE(grid::installation(swapSite));
    CHECK(grid::inactive().orders == 1);
    CHECK(at(0) == "swap:a");
    CHECK(at(1).empty());
    CHECK(binned.empty());
    end_swap();
}

TEST_CASE("Without maintenance each change is free and immediate") {
    begin_swap(true);
    grid::enable_installation(true, false); // No construction office binding.
    const auto paidView = swap_view();
    CHECK_FALSE(cell_at(paidView, 0).choices.at(0).available);
    CHECK(cell_at(paidView, 0).choices.at(0).reason == L"Construction unavailable");
    grid::set_free(true);
    CHECK_FALSE(grid::current(paidView));
    CHECK_FALSE(grid::change(paidView, 0, "swap:a"));
    const auto freeView = swap_view();
    const auto& choice = cell_at(freeView, 0).choices.at(0);
    CHECK(choice.available);
    CHECK(choice.reason.empty());
    CHECK(choice.requirements.empty());
    CHECK(choice.cost[0] == L"No materials needed.");
    CHECK(choice.cost[1] == L"Immediate installation.");
    // The same value keeps the view.
    grid::set_free(true);
    CHECK(grid::current(freeView));
    REQUIRE(grid::change(freeView, 0, "swap:a"));
    CHECK_FALSE(grid::installation(swapSite));
    CHECK(at(0) == "swap:a");
    // This replacement has a bill.
    CHECK(why(0, "swap:b").empty());
    REQUIRE(swap_to(0, "swap:b"));
    CHECK_FALSE(grid::installation(swapSite));
    CHECK(at(0) == "swap:b");
    // With maintenance, a change is a paid order again.
    grid::enable_installation(true);
    const auto before = swap_view();
    grid::set_free(false);
    CHECK_FALSE(grid::current(before));
    CHECK_FALSE(cell_at(swap_view(), 1).choices.at(0).requirements.empty());
    REQUIRE(put(1, "swap:a"));
    REQUIRE(grid::installation(swapSite));
    CHECK(at(1).empty());
    // A load keeps the queued order.
    const auto saved = grid::capture(swapAnchors);
    grid::set_free(true);
    grid::restore(saved, swapAnchors);
    REQUIRE(grid::installation(swapSite));
    CHECK(grid::installation(swapSite)->phase == grid::InstallPhase::queued);
    CHECK(grid::take_dropped().empty());
    grid::set_free(false);
    end_swap();
}
