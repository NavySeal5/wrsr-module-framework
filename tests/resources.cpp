// Material names, requests to Construction Resources and delivery states. No game code runs.
#include "building_scan.hpp"
#include "connection_orders.hpp"
#include "equipment.hpp"
#include "grid.hpp"
#include "resource_requests.hpp"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <map>
#include <mbf/grid.h>
#include <stdexcept>

using namespace mbf;
namespace {
namespace fs = std::filesystem;
std::vector<std::string> sent;
void sink(const char* name) noexcept {
    sent.emplace_back(name);
}
size_t times(const std::string& name) {
    return static_cast<size_t>(std::count(sent.begin(), sent.end(), name));
}
grid::Recipe bill(std::vector<std::string> names) {
    grid::Recipe recipe{1, {}};
    for (auto& name : names)
        recipe.materials.push_back({std::move(name), 1});
    return recipe;
}
// One module in a building of its own. The profiles are process global.
uint32_t add_profile(const char* asset, const char* id, const char* material, uint32_t capacity = 2) {
    auto& api = equipment_service();
    const MbfEquipment part{sizeof(MbfEquipment), id, "res:unit", 1};
    api.registerEquipment(&part);
    const MbfBuildingGroup group{"res:unit", "Units", capacity, 0, nullptr};
    const MbfBuildingProfile profile{sizeof(MbfBuildingProfile), 51, asset, 1, &group};
    const MbfGridPart option{id, "Unit", "Test unit", nullptr, 2};
    const MbfConstructionMaterial item{material, 2};
    const MbfConstructionBill values{id, 3, 1, &item};
    return mbfConstruction(&api)->configureConstruction(&profile, &option, 1, nullptr, nullptr, &values);
}
std::map<std::string, resources::Supply> world;
bool noWorld{};
unsigned checks{};
std::optional<resources::Supply> check(const std::string& name) noexcept {
    ++checks;
    if (noWorld)
        return std::nullopt;
    const auto found = world.find(name);
    return found == world.end() ? resources::Supply::unknown : found->second;
}
const grid::Part& choice(const grid::View& view) {
    return view.groups.at(0).cells.at(0).choices.at(0);
}
void write(const fs::path& file, const std::string& text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}
} // namespace

TEST_CASE("A material name has at most 31 safe characters and is cargo") {
    const std::string longest(31, 'a');
    CHECK(grid::parse_recipe("workdays:1,wood:1,My.mod-2_x:2," + longest + ":3").materials.size() == 3);
    for (const std::string& name :
         {std::string(32, 'a'), std::string("two words"), std::string("a/b"), std::string("workers"),
          std::string("eletric"), std::string("heat"), std::string("vehicles"), std::string("trains")})
        CHECK_THROWS_AS(grid::parse_recipe("workdays:1," + name + ":1"), std::invalid_argument);
    CHECK_THROWS_AS(grid::check_recipe(bill({"workdays"})), std::invalid_argument);
    CHECK_THROWS_AS(grid::check_recipe(bill({""})), std::invalid_argument);
    CHECK_THROWS_AS(grid::check_recipe(bill({"wood", "wood"})), std::invalid_argument);
    CHECK_NOTHROW(grid::check_recipe(bill({"a", "b", "c", "d", "e", "f", "g", "h", "i"})));
    CHECK_THROWS_AS(grid::check_recipe(bill({"a", "b", "c", "d", "e", "f", "g", "h", "i", "j"})),
                    std::invalid_argument);
}

TEST_CASE("Known materials have a label and other materials show their name") {
    CHECK(grid::is_native_material("steel"));
    CHECK(grid::is_native_material("ecomponents"));
    CHECK_FALSE(grid::is_native_material("aluminium"));
    CHECK(grid::is_vanilla_material("steel"));
    CHECK(grid::is_vanilla_material("uranium"));
    CHECK_FALSE(grid::is_vanilla_material("modstuff"));
    const auto lines = grid::describe(
        bill({"aluminium", "yellowcake", "waste_plastic", "plants", "eletronics", "modstuff"}));
    CHECK(lines == std::vector<std::wstring>{L"1 workdays", L"Aluminium 1 t", L"Uranium oxide 1 t",
                                             L"Plastic waste 1 t", L"Crops 1 t", L"Electronics 1 t",
                                             L"modstuff 1 t"});
}

TEST_CASE("Requests wait for the sink and go out one time") {
    resources::set_sink(nullptr);
    sent.clear();
    resources::request(bill({"early", "steel", "early"}));
    resources::request(bill({"early", "concrete"}));
    CHECK(sent.empty());
    resources::set_sink(sink);
    CHECK(times("early") == 1);
    CHECK(times("steel") == 0);
    CHECK(times("concrete") == 0);
    resources::request(bill({"later", "early", "gravel"}));
    resources::request(bill({"later"}));
    CHECK(times("later") == 1);
    CHECK(times("early") == 1);
    CHECK(times("gravel") == 0);
    resources::set_sink(nullptr);
}

TEST_CASE("A registration requests its materials only if it succeeds") {
    resources::set_sink(sink);
    sent.clear();
    REQUIRE(add_profile("res_api", "res:api", "api_wood") == MBF_OK);
    CHECK(times("api_wood") == 1);
    CHECK(add_profile("res_api", "res:api", "api_duplicate") != MBF_OK);
    CHECK(add_profile("res_bad", "res:api", "two words") != MBF_OK);
    CHECK(add_profile("res_large", "res:api", "api_large", 200) != MBF_OK);
    CHECK(times("api_duplicate") == 0);
    CHECK(times("api_large") == 0);

    const MbfEquipment second{sizeof(MbfEquipment), "res:api2", "res:unit", 1};
    REQUIRE(equipment_service().registerEquipment(&second) == MBF_OK);
    const MbfBuildingGroup group{"res:unit", "Units", 2, 0, nullptr};
    const MbfBuildingProfile profile{sizeof(MbfBuildingProfile), 51, "res_swap", 1, &group};
    const MbfGridPart parts[]{{"res:api", "One", "One", nullptr, 2}, {"res:api2", "Two", "Two", nullptr, 2}};
    REQUIRE(mbfGrid(&equipment_service())->configure(&profile, parts, 2, nullptr) == MBF_OK);
    const MbfConstructionMaterial item{"swap_wood", 1};
    const MbfReplacementBill swaps[]{{"res:api", "res:api2", 1, 1, &item},
                                     {"res:api", "res:unknown", 1, 1, &item}};
    const auto* replacement = mbfReplacement(&equipment_service());
    CHECK(replacement->configureReplacement("res_swap", nullptr, 2, swaps) == MBF_INVALID);
    CHECK(times("swap_wood") == 0);
    REQUIRE(replacement->configureReplacement("res_swap", nullptr, 1, swaps) == MBF_OK);
    CHECK(times("swap_wood") == 1);
    resources::set_sink(nullptr);
}

TEST_CASE("Recipe settings request their materials, also for an earlier registration") {
    resources::set_sink(sink);
    sent.clear();
    const MbfEquipment part{sizeof(MbfEquipment), "res:ini", "res:unit", 1};
    REQUIRE(equipment_service().registerEquipment(&part) == MBF_OK);
    const MbfBuildingGroup group{"res:unit", "Units", 1, 0, nullptr};
    MbfBuildingProfile profile{sizeof(MbfBuildingProfile), 51, "res_ini", 1, &group};
    const MbfGridPart option{"res:ini", "Unit", "Unit", nullptr, 1};
    const auto* api = mbfGrid(&equipment_service());
    REQUIRE(api->configure(&profile, &option, 1, nullptr) == MBF_OK);
    CHECK(sent.empty());
    grid::set_recipe_reader([](const char* id) {
        return std::string(std::string_view(id) == "res:ini" ? "workdays:1,ini_wood:1" : "workdays:1");
    });
    CHECK(times("ini_wood") == 1);
    grid::set_recipe_reader([](const char*) { return std::string("workdays:1,next_wood:1"); });
    profile.asset = "res_ini_next";
    REQUIRE(api->configure(&profile, &option, 1, nullptr) == MBF_OK);
    CHECK(times("next_wood") == 1);
    grid::set_recipe_reader([](const char*) { return std::string("workdays:1,early_setting:1"); });
    grid::request_setting("res:other");
    CHECK(times("early_setting") == 1);
    grid::set_recipe_reader(nullptr);
    resources::set_sink(nullptr);
}

TEST_CASE("A connection setting requests its materials") {
    resources::set_sink(sink);
    sent.clear();
    CHECK(connections::setting_cost("workdays:2,set_wood:1,steel:1").materials.size() == 2);
    CHECK(sent == std::vector<std::string>{"set_wood"});
    CHECK_THROWS_AS(connections::setting_cost("workdays:2,set_bad:0"), std::invalid_argument);
    CHECK(times("set_bad") == 0);
    resources::set_sink(nullptr);
}

TEST_CASE("The scan requests the materials of building files with the priority of the roots") {
    const auto root = fs::path(MBF_FIXTURE_ROOT) / "building-scan";
    fs::remove_all(root);
    const std::vector<fs::path> roots{root / "wip", root / "workshop", root / "missing"};
    const auto file = [](const std::string& key, const std::string& material) {
        return R"({"connections":[{"id":"a","accepts":["PIPE_OUTPUT"],"position":[0,0,1],)"
               R"("directionPoint":[0,0,0]}],"connectionCosts":{")" +
               key + R"(":{"workdays":1,"materials":{")" + material + R"(":1}}}})";
    };
    const auto building = [&](const fs::path& folder, const std::string& text) {
        write(folder / "building.ini", "$TYPE");
        if (!text.empty())
            write(folder / "mbf.building.jsonc", text);
    };
    building(roots[0] / "11" / "typed", file("PIPE_OUTPUT", "scan_type"));
    building(roots[1] / "12" / "default", file("DEFAULT", "scan_default"));
    building(roots[1] / "13" / "broken", "{");
    // The first root with a building has priority, also without a building file.
    building(roots[0] / "14" / "plain", "");
    building(roots[1] / "14" / "plain", file("DEFAULT", "scan_hidden"));
    // Not at the level of a building file, and not an item.
    building(roots[1] / "15", file("DEFAULT", "scan_item"));
    building(roots[1] / "16" / "a" / "deep", file("DEFAULT", "scan_deep"));
    building(roots[1] / "name" / "a", file("DEFAULT", "scan_name"));
    write(roots[1] / "17" / "bare" / "mbf.building.jsonc", file("DEFAULT", "scan_bare"));
    resources::set_sink(sink);
    sent.clear();
    const auto result = scan_building_costs(roots);
    CHECK(result.files == 2);
    CHECK(result.rejected == 1);
    REQUIRE(result.buildings.size() == 2);
    CHECK(result.buildings.at("11/typed").moduleSlots == 1);
    CHECK(result.buildings.at("12/default").spots.size() == 1);
    std::sort(sent.begin(), sent.end());
    CHECK(sent == std::vector<std::string>{"scan_default", "scan_type"});
    resources::set_sink(nullptr);
}

TEST_CASE("Delivery states come from the world and are kept until the next world") {
    using resources::Supply;
    world = {{"wood", Supply::delivered}, {"coal", Supply::undelivered}};
    resources::set_check(check);
    checks = 0;
    noWorld = true;
    CHECK(resources::supply("modstuff") == Supply::delivered);
    noWorld = false;
    // The answer without a world is not kept.
    CHECK(resources::supply("modstuff") == Supply::unknown);
    CHECK(resources::supply("modstuff") == Supply::unknown);
    CHECK(checks == 2);
    CHECK(resources::supply("steel") == Supply::delivered);
    CHECK(checks == 2);
    CHECK(resources::describe(bill({"steel", "wood", "coal", "modstuff"})) ==
          std::vector<std::wstring>{L"1 workdays", L"Steel 1 t", L"Wood 1 t", L"Coal 1 t (no delivery)",
                                    L"modstuff 1 t (unknown)"});
    CHECK_FALSE(resources::has_unknown(bill({"wood", "coal"})));
    CHECK(resources::has_unknown(bill({"wood", "modstuff"})));
    world["modstuff"] = Supply::delivered;
    CHECK(resources::supply("modstuff") == Supply::unknown);
    grid::clear();
    CHECK(resources::supply("modstuff") == Supply::delivered);
    resources::set_check(nullptr);
}

TEST_CASE("An unknown material refuses a paid change and another state does not") {
    using resources::Supply;
    REQUIRE(add_profile("res_supply", "res:supply", "supply_wood") == MBF_OK);
    const grid::Site site{"res_supply", 1, 2};
    const auto view = [&] { return grid::view(site, 51, "anchor"); };
    grid::clear();
    grid::enable_installation(true);
    world.clear();
    resources::set_check(check);
    CHECK_FALSE(choice(*view()).available);
    CHECK(choice(*view()).reason == L"Unknown material");
    CHECK_FALSE(grid::change(*view(), 0, "res:supply"));
    CHECK_FALSE(grid::installation(site));
    // A connection order has the same rule.
    const grid::Installation port{
        site, "anchor", 0, grid::InstallPhase::queued, 0, 51, "mbf.test_mv", bill({"supply_wood"}), "spot"};
    CHECK_FALSE(connections::add(port));

    grid::clear();
    world = {{"supply_wood", Supply::undelivered}};
    CHECK(choice(*view()).available);
    CHECK(choice(*view()).requirements ==
          std::vector<std::wstring>{L"3 workdays", L"supply_wood 2 t (no delivery)"});

    // Without maintenance, and without module construction, costs do not apply.
    grid::clear();
    world.clear();
    grid::set_free(true);
    CHECK(choice(*view()).available);
    CHECK(choice(*view()).requirements.empty());
    grid::set_free(false);
    grid::clear();
    grid::enable_installation(false);
    CHECK(choice(*view()).available);
    REQUIRE(grid::change(*view(), 0, "res:supply"));
    resources::set_check(nullptr);
    grid::clear();
}

TEST_CASE("Saved orders keep the materials of other mods") {
    const auto longest = std::string(31, 'z');
    REQUIRE(add_profile("res_save", "res:save", longest.c_str()) == MBF_OK);
    const grid::Site site{"res_save", 1, 2};
    const grid::Anchors anchors{{site, "anchor"}};
    grid::clear();
    grid::enable_installation(true);
    REQUIRE(grid::change(*grid::view(site, 51, "anchor"), 0, "res:save"));
    REQUIRE(connections::add({site, "anchor", 1, grid::InstallPhase::queued, 0, 51, "mbf.test_mv",
                              bill({"wood", "My.mod-2_x", longest}), "spot"}));
    const auto grids = grid::capture(anchors);
    const auto ports = connections::encode(anchors, {});
    grid::clear();
    grid::restore(grids, anchors);
    CHECK(grid::installation(site)->recipe == grid::Recipe{3, {{longest, 2}}});
    CHECK(grid::capture(anchors) == grids);
    std::string_view payload = ports;
    const auto rows = connections::decode(payload);
    REQUIRE(rows.size() == 1);
    CHECK(rows[0].recipe == bill({"wood", "My.mod-2_x", longest}));
    // The largest recipe still fits the saved field.
    grid::Recipe largest{999999.9F, {}};
    for (char c = 'a'; c <= 'i'; ++c)
        largest.materials.push_back({std::string(31, c), 1.234567e-5F});
    CHECK(grid::parse_recipe(grid::encode_recipe(largest)) == largest);
    grid::enable_installation(false);
    grid::clear();
}
