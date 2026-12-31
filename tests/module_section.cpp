#include "module_section.hpp"
#include "building_modules.hpp"
#include "equipment.hpp"
#include <catch2/catch_test_macros.hpp>

using namespace mbf;

TEST_CASE("A rejected layout extension leaves all default rows unchanged") {
    const MbfBuildingGroup group{"atomic:base", "Base", 1, 0, nullptr};
    const MbfBuildingGroup newGroup{"other:slots", "Extra", 2, 0, nullptr};
    const MbfBuildingProfile base{sizeof(MbfBuildingProfile), 77, "atomic_site", 1, &group};
    const MbfBuildingProfile addition{sizeof(MbfBuildingProfile), 77, base.asset, 1, &newGroup};
    REQUIRE(building_service().registerProfile(&base) == MBF_OK);
    const auto old = building_rows(base.asset, 77, 0, 0);
    REQUIRE(old);
    CHECK(extend_building_profile(&addition, [] { return MBF_DENIED; }) == MBF_DENIED);
    CHECK(building_rows(base.asset, 77, 0, 0) == old);
    CHECK(extend_building_profile(&addition, [] { return MBF_OK; }) == MBF_OK);
    CHECK(extend_building_profile(&addition) == MBF_DUPLICATE);
    const auto rows = building_rows(base.asset, 77, 0, 0);
    REQUIRE(rows);
    CHECK(rows->lines.size() == old->lines.size() + 1);
    CHECK(rows->lines.back() == L"Extra    2 of 2 slots free");
}
TEST_CASE("Modules follow the window and count units separately from slots") {
    EquipmentView view{{1, 2, 1}, {}, {}};
    ModuleSection left, right;
    left.update(view);
    CHECK_FALSE(left.visible());
    CHECK_FALSE(left.toggle(view.key));
    view.groups.push_back({"base:drive", 3, 0, 3, false, {}});
    left.update(view);
    right.update(view);
    CHECK(left.visible());
    CHECK(left.installed() == 0);
    REQUIRE(right.toggle(view.key));
    CHECK_FALSE(left.expanded());
    const auto old = view.key;
    ++view.key.revision;
    auto& group = view.groups.front();
    group.items.resize(1);
    group.items.front().slots = group.used = 2;
    group.free = 1;
    right.update(view);
    CHECK_FALSE(right.toggle(old));
    CHECK(right.expanded());
    CHECK(right.installed() == 1);
    CHECK(right.free_slots() == 1);
    group.unavailable = true;
    group.items.front().placeholder = true;
    group.capacity = group.free = 0;
    right.update(view);
    CHECK(right.visible());
    ++view.key.building;
    right.update(view);
    CHECK_FALSE(right.expanded());
    REQUIRE(right.toggle(view.key));
    ++view.key.session;
    right.update(view);
    CHECK_FALSE(right.expanded());
}

TEST_CASE("A small heating plant shows two boilers and five free slots") {
    // Synthetic Heating Rework standard_small profile. The trial IDs are local to the consumer.
    auto layout = std::make_shared<EquipmentLayout>();
    constexpr auto boilers = "heating:boiler";
    constexpr auto auxiliary = "heating:plant_auxiliary";
    constexpr auto coal = "heating:boiler.standard_coal";
    REQUIRE(layout->slots.define("heating", boilers, {4}));
    REQUIRE(layout->slots.define("heating", auxiliary, {3}));
    REQUIRE(layout->catalog.add({sizeof(MbfEquipment), coal, boilers, 1}));
    EquipmentPanel plant(1, 42, layout);
    ModuleSection section;
    section.update(plant.view());
    REQUIRE(section.toggle(plant.key()));
    for (int i = 0; i < 2; ++i) {
        const auto ticket = plant.preview({plant.key(), ChangeKind::install, boilers, 0, coal});
        REQUIRE(plant.apply(ticket).allowed());
    }
    section.update(plant.view());
    CHECK(section.expanded());
    CHECK(section.installed() == 2);
    CHECK(section.free_slots() == 5);
    EquipmentPanel stop(1, 43, std::make_shared<EquipmentLayout>());
    section.update(stop.view());
    CHECK_FALSE(section.visible());
}

TEST_CASE("Framework profiles display the linked inventory only at its active location") {
    const auto& api = equipment_service();
    const auto* buildings = mbfBuildings(&api);
    REQUIRE(buildings);
    const MbfEquipment part{sizeof(MbfEquipment), "example:drive.standard_motor", "example:drive", 2};
    REQUIRE(api.registerEquipment(&part) == MBF_OK);
    const MbfBuildingGroup groups[]{{part.category, "Drives", 5, 1, part.id},
                                    {"example:controls", "Controls", 2, 0, nullptr}};
    const MbfBuildingProfile spec{sizeof(MbfBuildingProfile), 81, "example_factory", 2, groups};
    REQUIRE(buildings->registerProfile(&spec) == MBF_OK);
    CHECK(buildings->registerProfile(&spec) == MBF_DUPLICATE);
    CHECK_FALSE(building_rows("example_factory", 80, 10, 20));
    CHECK_FALSE(building_rows("other_factory", 81, 10, 20));
    const auto initial = building_rows(spec.asset, 81, 10, 20);
    REQUIRE(initial);
    CHECK_FALSE(initial->live);
    CHECK(initial->lines.at(1) == L"Drives    3 of 5 slots free");
    CHECK(initial->lines.at(2) == L"    1 x Standard motor");
    const MbfSlotGroup slots[]{{sizeof(MbfSlotGroup), 5, part.category},
                               {sizeof(MbfSlotGroup), 2, "example:controls"}};
    const MbfInventorySpec inventory{sizeof(MbfInventorySpec), 2, 801, 4, slots, 1, &part.id};
    uint64_t handle{};
    const auto* inv = api.inventory;
    REQUIRE(inv->create(&inventory, &handle) == MBF_OK);
    buildings->reset(spec.asset, 2);
    CHECK(buildings->link(spec.asset, 1, 10, 20, handle) == MBF_STALE);
    REQUIRE(buildings->link(spec.asset, 2, 10, 20, handle) == MBF_OK);
    CHECK(extend_building_profile(&spec) == MBF_DENIED);
    auto current = building_rows(spec.asset, 81, 10, 20);
    REQUIRE(current);
    CHECK(current->live);
    CHECK(current->lines.at(0) == L"Drives    5 of 5 slots free");
    CHECK_FALSE(building_rows(spec.asset, 81, 10, 21)->live);
    for (int i = 0; i < 2; ++i) {
        MbfInventoryState state{sizeof(MbfInventoryState)};
        REQUIRE(inv->state(handle, &state) == MBF_OK);
        const MbfInventoryChange change{sizeof(MbfInventoryChange), handle, state.revision, 0, part.id};
        MbfInventoryTicket ticket{sizeof(MbfInventoryTicket)};
        REQUIRE(inv->preview(&change, &ticket) == MBF_OK);
        REQUIRE(inv->apply(handle, ticket.token) == MBF_OK);
    }
    const auto changed = building_rows(spec.asset, 81, 10, 20);
    REQUIRE(changed);
    CHECK(changed->lines.at(0) == L"Drives    1 of 5 slots free");
    CHECK(changed->lines.at(1) == L"    2 x Standard motor");
    CHECK(changed->lines.at(2) == L"Controls    2 of 2 slots free");
    CHECK(current->lines.size() == 2);
    buildings->reset(spec.asset, 3);
    CHECK_FALSE(building_rows(spec.asset, 81, 10, 20)->live);
    REQUIRE(buildings->link(spec.asset, 3, 10, 20, handle) == MBF_OK);
    REQUIRE(inv->close(handle) == MBF_OK);
    CHECK_FALSE(building_rows(spec.asset, 81, 10, 20)->live);
}

TEST_CASE("A mirrored building shares the rows profile and has its own link") {
    const auto& api = equipment_service();
    const auto* buildings = mbfBuildings(&api);
    REQUIRE(buildings);
    const MbfBuildingGroup group{"mirrorrows:unit", "Units", 2, 0, nullptr};
    const MbfBuildingProfile spec{sizeof(MbfBuildingProfile), 81, "mirror_rows", 1, &group};
    REQUIRE(buildings->registerProfile(&spec) == MBF_OK);
    constexpr auto twin = "MIRRORZ_mirror_rows";
    CHECK(building_rows(twin, 81, 10, 20));
    CHECK_FALSE(has_building_profile(twin));
    CHECK_FALSE(building_rows("MIRRORZ_mirror_none", 81, 10, 20));
    const MbfSlotGroup slots[]{{sizeof(MbfSlotGroup), 2, "mirrorrows:unit"}};
    const MbfInventorySpec inventory{sizeof(MbfInventorySpec), 1, 802, 4, slots, 0, nullptr};
    uint64_t handle{};
    REQUIRE(api.inventory->create(&inventory, &handle) == MBF_OK);
    buildings->reset(spec.asset, 2);
    REQUIRE(buildings->link(twin, 2, 10, 20, handle) == MBF_OK);
    CHECK(building_rows(twin, 81, 10, 20)->live);
    CHECK_FALSE(building_rows(spec.asset, 81, 30, 20)->live);
    // Reset of the mirrored name uses the same profile as link.
    buildings->reset(twin, 3);
    CHECK_FALSE(building_rows(twin, 81, 10, 20)->live);
    CHECK(buildings->link(spec.asset, 2, 10, 20, handle) == MBF_STALE);
    // An explicit mirrored profile wins.
    const MbfBuildingProfile own{sizeof(MbfBuildingProfile), 82, twin, 1, &group};
    REQUIRE(buildings->registerProfile(&own) == MBF_OK);
    CHECK_FALSE(building_rows(twin, 81, 10, 20));
    CHECK(building_rows(twin, 82, 10, 20));
    REQUIRE(api.inventory->close(handle) == MBF_OK);
}
