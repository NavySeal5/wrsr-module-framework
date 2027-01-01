#include "building_wear.hpp"
#include "equipment.hpp"
#include "grid.hpp"
#include "installation_bill.hpp"
#include <catch2/catch_test_macros.hpp>
#include <deque>
#include <limits>
#include <string>
#include <vector>

namespace {
double value = .25;
uint32_t status = MBF_OK;
uint32_t fake(const void*, const char*, float, float, double& wear) noexcept {
    wear = value;
    return status;
}
} // namespace

TEST_CASE("The wear service checks the call and keeps the output on failure") {
    const auto& api = mbf::building_wear::service();
    REQUIRE(api.structSize == sizeof(MbfWearRulesApi));
    REQUIRE(api.apiVersion == MBF_WEAR_VERSION);
    const int building{};
    MbfWear out{sizeof(out), 7};
    const auto read = [&](const char* asset, double x = 1, double z = 2) {
        return api.read(&building, asset, x, z, &out);
    };
    mbf::building_wear::set_reader(nullptr);
    CHECK(read("a") == MBF_DENIED);
    mbf::building_wear::set_reader(fake);
    CHECK(api.read(nullptr, "a", 1, 2, &out) == MBF_INVALID);
    CHECK(api.read(&building, "a", 1, 2, nullptr) == MBF_INVALID);
    CHECK(read(nullptr) == MBF_INVALID);
    CHECK(read("") == MBF_INVALID);
    CHECK(read(std::string(128, 'a').c_str()) == MBF_INVALID);
    CHECK(read("a", std::numeric_limits<double>::quiet_NaN()) == MBF_INVALID);
    CHECK(read("a", 1, std::numeric_limits<double>::infinity()) == MBF_INVALID);
    out.structSize = sizeof(out) - 1;
    CHECK(read("a") == MBF_INVALID);
    out.structSize = sizeof(out);
    for (const double bad :
         {-.1, 1.1, std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()}) {
        value = bad;
        CHECK(read("a") == MBF_NOT_FOUND);
    }
    value = .25;
    status = MBF_NOT_FOUND;
    CHECK(read("a") == MBF_NOT_FOUND);
    CHECK(out.building == 7);
    status = MBF_OK;
    for (const double good : {0., .25, 1.}) {
        value = good;
        CHECK(read("a") == MBF_OK);
        CHECK(out.building == good);
    }
    mbf::building_wear::set_reader(nullptr);
}

namespace {
using namespace mbf;
// One group of 12 slots. initial items of the first ID are installed at the start.
void profile(uint32_t type, const char* asset, std::initializer_list<const char*> ids, uint32_t initial) {
    static std::deque<std::string> groups;
    const auto* category = groups.emplace_back("wear:group" + std::to_string(type)).c_str();
    std::vector<MbfGridPart> parts;
    for (const auto* id : ids) {
        const MbfEquipment part{sizeof(MbfEquipment), id, category, 1};
        REQUIRE(equipment_service().registerEquipment(&part) == MBF_OK);
        parts.push_back({id, "Part", "Part", nullptr, 12});
    }
    const MbfBuildingGroup group{category, "Group", 12, initial, initial ? *ids.begin() : nullptr};
    const MbfBuildingProfile spec{sizeof(MbfBuildingProfile), type, asset, 1, &group};
    REQUIRE(mbfGrid(&equipment_service())
                ->configure(&spec, parts.data(), static_cast<uint32_t>(parts.size()), nullptr) == MBF_OK);
}
std::string recipes(const char* id) {
    const std::string name(id);
    if (name == "wear:boiler" || name == "wear:other_boiler")
        return "workdays:8,steel:2";
    if (name == "wear:pump")
        return "workdays:4,steel:1,bricks:2";
    if (name == "wear:press" || name == "wear:service")
        return "workdays:8,steel:4";
    if (name == "wear:roof")
        return "workdays:4,bricks:2";
    if (name == "wear:control")
        return "workdays:100,steel:100";
    return "broken";
}
} // namespace

TEST_CASE("Wear bindings check the equipment and the share") {
    const auto* rules = mbfWearRules(&equipment_service());
    REQUIRE(rules);
    const MbfEquipment part{sizeof(MbfEquipment), "wear:bound", "wear:any", 1};
    CHECK(rules->bindBuilding(part.id, .25) == MBF_NOT_FOUND);
    REQUIRE(equipment_service().registerEquipment(&part) == MBF_OK);
    CHECK(rules->bindBuilding(nullptr, .25) == MBF_INVALID);
    CHECK(rules->bindBuilding("bad id", .25) == MBF_INVALID);
    for (const double share :
         {-.1, 1.1, std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()})
        CHECK(rules->bindBuilding(part.id, share) == MBF_INVALID);
    CHECK(rules->bindBuilding(part.id, .25) == MBF_OK);
    CHECK(rules->bindBuilding(part.id, .25) == MBF_OK);
    CHECK(rules->bindBuilding(part.id, .5) == MBF_DUPLICATE);
}

TEST_CASE("The repair cost uses the installed modules of one building") {
    const auto* rules = mbfWearRules(&equipment_service());
    const std::string boilers = "wear:boiler", pumps = "wear:pump", others = "wear:other_boiler",
                      controls = "wear:control";
    profile(21, "wear_plant", {"wear:boiler"}, 10);
    profile(22, "wear_station", {"wear:pump", "wear:other_boiler", "wear:control"}, 0);
    profile(23, "wear_broken", {"wear:broken"}, 1);
    grid::clear();
    grid::set_recipe_reader(recipes);
    const grid::Site plant{"wear_plant", 1, 2}, station{"wear_station", 1, 2};
    const auto cost = [&](double wear, const char* anchor = "a") {
        return grid::repair_cost(plant, 21, anchor, wear);
    };
    CHECK(cost(.5).modules == 0); // Nothing is bound.
    for (const auto& id : {boilers, pumps, others, std::string("wear:broken")})
        REQUIRE(rules->bindBuilding(id.c_str(), .25) == MBF_OK);

    // No store: the initial equipment. No store is made.
    auto result = cost(.5);
    CHECK(result.modules == 10);
    CHECK(result.recipe == grid::Recipe{10, {{"steel", 2.5F}}});
    uint32_t counts{};
    CHECK(mbfGrid(&equipment_service())->counts("wear_plant", 1, 2, &counts, 1) == MBF_NOT_FOUND);
    CHECK(cost(1).recipe == grid::Recipe{20, {{"steel", 5}}});
    for (const double wear : {0., -.5, 1.5, std::numeric_limits<double>::quiet_NaN()})
        CHECK(cost(wear).recipe == grid::Recipe{});
    CHECK(grid::repair_cost(plant, 22, "a", .5).modules == 0);
    CHECK(grid::repair_cost({"unknown", 1, 2}, 21, "a", .5).modules == 0);

    // A store counts for its own building only.
    REQUIRE(grid::change(*grid::view(plant, 21, "a"), 0, {}));
    CHECK(cost(.5).modules == 9);
    CHECK(cost(.5, "b").modules == 10);

    // Two module types merge. An unbound auxiliary module does not count.
    const auto view = [&]() { return grid::view(station, 22, "s"); };
    REQUIRE(grid::change(*view(), 0, pumps));
    REQUIRE(grid::change(*view(), 1, others));
    REQUIRE(grid::change(*view(), 2, controls));
    result = grid::repair_cost(station, 22, "s", 1);
    CHECK(result.modules == 2);
    CHECK(result.recipe == grid::Recipe{3, {{"steel", .75F}, {"bricks", .5F}}});

    // A pending order does not count.
    grid::enable_installation(true);
    REQUIRE(grid::change(*view(), 3, pumps));
    REQUIRE(grid::installation(station));
    CHECK(grid::repair_cost(station, 22, "s", 1).modules == 2);
    grid::enable_installation(false);

    // An invalid recipe and a blocked store give no cost.
    CHECK(grid::repair_cost({"wear_broken", 1, 2}, 23, "a", 1).modules == 0);
    grid::clear(grid::Block::unavailable);
    CHECK(cost(.5).modules == 0);
    grid::clear();
    CHECK(cost(.5).modules == 10);
    grid::set_recipe_reader(nullptr);
}

TEST_CASE("Each repair cost counts only the modules of its wear source") {
    const auto* rules = mbfWearRules(&equipment_service());
    profile(24, "wear_mixed", {"wear:press", "wear:roof"}, 0);
    grid::clear();
    grid::set_recipe_reader(recipes);
    const grid::Site site{"wear_mixed", 1, 2};
    const auto view = [&]() { return grid::view(site, 24, "m"); };
    REQUIRE(grid::change(*view(), 0, "wear:press"));
    REQUIRE(grid::change(*view(), 1, "wear:roof"));
    const auto cost = [&](WearSource source) { return grid::repair_cost(site, 24, "m", 1, source); };

    REQUIRE(grid::bind_wear("wear:press", .5, WearSource::native) == MBF_OK);
    CHECK(cost(WearSource::building).modules == 0);
    REQUIRE(rules->bindBuilding("wear:roof", .25) == MBF_OK);
    CHECK(cost(WearSource::native).recipe == grid::Recipe{4, {{"steel", 2}}});
    CHECK(cost(WearSource::native).modules == 1);
    CHECK(cost(WearSource::building).recipe == grid::Recipe{1, {{"bricks", .5F}}});
    CHECK(cost(WearSource::building).modules == 1);

    // One ID follows one source with one share.
    CHECK(grid::bind_wear("wear:press", .5, WearSource::native) == MBF_OK);
    CHECK(grid::bind_wear("wear:press", .25, WearSource::native) == MBF_DUPLICATE);
    CHECK(grid::bind_wear("wear:press", .5) == MBF_DUPLICATE);
    CHECK(rules->bindBuilding("wear:press", .5) == MBF_DUPLICATE);
    CHECK(grid::bind_wear("wear:roof", .25, WearSource::native) == MBF_DUPLICATE);
    CHECK(cost(WearSource::native).modules == 1);
    grid::clear();
    grid::set_recipe_reader(nullptr);
}

TEST_CASE("The repair cost merges into a copy of the native bill") {
    using namespace mbf::native::installation;
    const Bill native{{5, 0, 3}, {7, 0, 1}};
    const Bill extra{{7, 0, .5F}, {8, 0, 2}};
    const auto merged = add_cost(native, 5, 10, extra);
    REQUIRE(merged);
    CHECK(*merged == Bill{{5, 0, 13}, {7, 0, 1.5F}, {8, 0, 2}});
    CHECK(native == Bill{{5, 0, 3}, {7, 0, 1}});
    constexpr auto nan = std::numeric_limits<float>::quiet_NaN();
    constexpr auto huge = std::numeric_limits<float>::max();
    for (const auto& bad : {Bill{}, Bill{{7, 0, 1}}, Bill{{5, 0, 3}, {5, 0, 3}}, Bill{{5, 0, 3}, {0, 0, 1}},
                            Bill{{5, 0, nan}}, Bill{{5, -1, 3}}})
        CHECK_FALSE(add_cost(bad, 5, 10, extra));
    CHECK_FALSE(add_cost(native, 0, 10, extra));
    CHECK_FALSE(add_cost(native, 5, -1, extra));
    CHECK_FALSE(add_cost(native, 5, nan, extra));
    for (const auto& item : {Item{0, 0, 1}, Item{5, 0, 1}, Item{8, 0, -1}, Item{8, 0, nan}})
        CHECK_FALSE(add_cost(native, 5, 10, Bill{{7, 0, 1}, item}));
    CHECK_FALSE(add_cost(Bill{{5, 0, huge}}, 5, huge, {}));
    CHECK_FALSE(add_cost(Bill{{5, 0, 1}, {7, 0, huge}}, 5, 1, Bill{{7, 0, huge}}));
}

TEST_CASE("A service order restores one category without an inventory change") {
    profile(37, "service_plant", {"wear:service"}, 2);
    grid::clear();
    grid::enable_installation(true);
    grid::set_free(false);
    grid::set_recipe_reader(recipes);
    grid::set_service_days([](const char*) { return 100u; });
    const grid::Site site{"service_plant", 1, 2};
    const grid::Anchors live{{site, "anchor"}};
    const auto sample = [&](double date) {
        auto rows = grid::maintenance(site, 37, "anchor", date);
        REQUIRE(rows.size() == 1);
        return rows.front();
    };
    CHECK(sample(100).wear == 0);
    auto row = sample(150);
    CHECK(row.wear == .5);
    CHECK(row.cost == grid::Recipe{8, {{"steel", 4}}});
    CHECK_FALSE(grid::service_due(.5F, false, .4F));
    CHECK_FALSE(grid::service_due(.5F, true, .6F));
    CHECK(grid::service_due(.5F, true, .5F));
    CHECK_FALSE(grid::order_service(site, 37, "other", row));
    REQUIRE(grid::order_service(site, 37, "anchor", row));
    CHECK_FALSE(grid::order_service(site, 37, "anchor", row));
    REQUIRE(grid::heads().size() == 1);
    CHECK(grid::heads().front().first == *grid::installation(site));
    CHECK(grid::cancel(site, sample(151).cancel));
    CHECK(grid::heads().empty());
    CHECK(sample(151).wear == .5);
    REQUIRE(grid::order_service(site, 37, "anchor", row));
    REQUIRE(grid::transition(*grid::installation(site), grid::InstallPhase::active));
    const auto saved = grid::capture(live);
    grid::clear();
    CHECK(grid::heads().empty());
    grid::restore(saved, live);
    REQUIRE(grid::installation(site));
    REQUIRE(grid::heads().size() == 1);
    CHECK(grid::heads().front().first.phase == grid::InstallPhase::active);
    CHECK(sample(200).ordered);
    CHECK_FALSE(grid::activate(*grid::installation(site)));
    REQUIRE(grid::transition(*grid::installation(site), grid::InstallPhase::complete));
    REQUIRE(grid::activate(*grid::installation(site)));
    CHECK(grid::heads().empty());
    CHECK(sample(200).wear == 0);
    CHECK(sample(250).cost == row.cost);
    grid::set_free(true);
    CHECK(grid::maintenance(site, 37, "anchor", 300).empty());
    grid::set_free(false);
    CHECK(sample(350).wear == .5);
    REQUIRE(grid::order_service(site, 37, "anchor", sample(350)));
    CHECK_THROWS(grid::restore("MBFM1 1\nbad", live));
    CHECK(sample(350).wear == .5);
    REQUIRE(grid::heads().size() == 1);
    REQUIRE(grid::abandon(*grid::installation(site)));
    CHECK(grid::heads().empty());
    REQUIRE(grid::order_service(site, 37, "anchor", sample(350)));
    REQUIRE(grid::view(site, 37, "replacement"));
    CHECK(grid::heads().empty());
    grid::set_service_days(nullptr);
    grid::enable_installation(false);
    grid::set_recipe_reader(nullptr);
    grid::clear();
}

TEST_CASE("Category wear stays with a building and the selected category") {
    const MbfEquipment motor{sizeof(MbfEquipment), "maint:motor", "maint:motors", 1};
    const MbfEquipment fan{sizeof(MbfEquipment), "maint:fan", "maint:fans", 1};
    REQUIRE(equipment_service().registerEquipment(&motor) == MBF_OK);
    REQUIRE(equipment_service().registerEquipment(&fan) == MBF_OK);
    const MbfBuildingGroup groups[] = {{motor.category, "Motors", 3, 2, motor.id},
                                       {fan.category, "Fans", 2, 1, fan.id}};
    const MbfGridPart parts[] = {{motor.id, "Motor", "Motor", nullptr, 3},
                                 {fan.id, "Fan", "Fan", nullptr, 2}};
    const MbfBuildingProfile spec{sizeof(MbfBuildingProfile), 38, "maint_plant", 2, groups};
    grid::clear();
    grid::enable_installation(true);
    grid::set_recipe_reader([](const char*) { return std::string("workdays:2,steel:1"); });
    grid::set_service_days([](const char* id) { return std::string_view(id) == "maint:fans" ? 200u : 100u; });
    REQUIRE(mbfGrid(&equipment_service())->configure(&spec, parts, 2, nullptr) == MBF_OK);
    const grid::Site a{"maint_plant", 3, 4}, b{"maint_plant", 5, 6};
    const auto sample = [&](double date) { return grid::maintenance(a, 38, "a", date); };
    REQUIRE(sample(0).size() == 2);
    auto rows = sample(50);
    REQUIRE(rows.size() == 2);
    CHECK(rows[0].wear == .5);
    CHECK(rows[1].wear == .25);
    CHECK(rows[0].cost.days == 2);
    REQUIRE(grid::order_service(a, 38, "a", rows[0]));
    REQUIRE(grid::transition(*grid::installation(a), grid::InstallPhase::active));
    REQUIRE(grid::transition(*grid::installation(a), grid::InstallPhase::complete));
    REQUIRE(grid::activate(*grid::installation(a)));
    CHECK(sample(50)[0].wear == 0);
    CHECK(sample(50)[1].wear == .25);
    auto other = grid::maintenance(b, 38, "b", 50);
    REQUIRE(other.size() == 2);
    CHECK(other[1].wear == 0);
    const grid::Anchors live{{a, "a"}, {b, "b"}};
    const auto saved = grid::capture(live, {}, {{"a", "a1"}, {"b", "b1"}});
    grid::restore(saved, live, {}, {{"a1", "a"}, {"b1", "b"}});
    CHECK(sample(70)[1].wear == .25);
    REQUIRE(grid::change(*grid::view(a, 38, "a"), 3, {}));
    CHECK(sample(70).size() == 1);
    grid::set_service_days(nullptr);
    grid::enable_installation(false);
    grid::set_recipe_reader(nullptr);
    grid::clear();
}
