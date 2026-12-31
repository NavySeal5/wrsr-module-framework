#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "package_loader.hpp"
#include "building_modules.hpp"
#include "building_scan.hpp"
#include "effects.hpp"
#include "equipment.hpp"
#include "grid.hpp"
#include "inventory_service.hpp"
#include "local_input.hpp"
#include "native_effects.hpp"
#include "resource_requests.hpp"
#include "save_codec.hpp"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <mbf/effects.h>
#include <mbf/grid.h>
#include <mbf/wear.h>

namespace {
using namespace mbf;
namespace fs = std::filesystem;

// Registries are process global. Each test case uses its own namespaces and assets.
struct Folder {
    fs::path path;
    std::vector<fs::path> roots;
    explicit Folder(const std::string& name) : path(fs::path(MBF_FIXTURE_ROOT) / "package-loader" / name) {
        fs::remove_all(path);
        fs::create_directories(path);
        roots = {path / "wip", path / "workshop"};
    }
};
void write(const fs::path& file, const std::string& text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}
std::string manifest(const std::string& id, const std::string& extra = {},
                     const std::string& files = R"("definitions":["equipment.jsonc"])") {
    return R"({"format":1,"id":")" + id + R"(","version":"1.0.0",)" + files + extra + "}";
}
std::string equipment(const std::string& id, const std::string& extra = {}) {
    const auto space = id.substr(0, id.find(':'));
    return R"({"version":1,"equipment":[{"id":")" + id + R"(","category":")" + space + R"(:unit","slots":1)" +
           extra + "}]}";
}
std::string module_entry(const std::string& id, const std::string& extra = {}) {
    return R"({"equipment":")" + id + R"(","details":"Test.")" + extra + "}";
}
std::string buildings(const std::string& asset, const std::string& space, const std::string& modules,
                      const std::string& profile = {}, const std::string& group = {}) {
    return R"({"version":1,"profiles":[{"asset":")" + asset + "\"" + profile + R"(,"groups":[{"category":")" +
           space + R"(:unit","label":"Units","capacity":4)" + group + R"(}],"modules":[)" + modules + "]}]}";
}
constexpr auto both = R"("definitions":["equipment.jsonc"],"buildings":["buildings.jsonc"])";
void package(const fs::path& root, const std::string& item, const std::string& id,
             const std::string& asset = {}, const std::string& extra = {}) {
    const auto folder = root / item / "mbf";
    write(folder / "manifest.jsonc",
          manifest(id, extra, asset.empty() ? R"("definitions":["equipment.jsonc"])" : both));
    write(folder / "equipment.jsonc", equipment(id + ":a"));
    if (!asset.empty())
        write(folder / "buildings.jsonc", buildings(asset, id, module_entry(id + ":a")));
}
std::string needs(const std::string& id) {
    return R"(,"requires":[{"id":")" + id + R"("}])";
}
bool registered(const std::string& id) {
    return equipment_service().findEquipment(id.c_str()) != nullptr;
}
bool mentions(const std::vector<PackageMessage>& messages, const std::string& first,
              const std::string& second = {}) {
    return std::any_of(messages.begin(), messages.end(), [&](const auto& m) {
        return m.text.find(first) != std::string::npos && m.text.find(second) != std::string::npos;
    });
}
std::vector<std::string> ids(const CommitResult& result) {
    std::vector<std::string> out;
    for (const auto& p : result.accepted)
        out.push_back(p.id);
    return out;
}

TEST_CASE("Bundled and DLC schools keep their game asset IDs") {
    const Folder f("school_assets");
    const auto media = f.path / "media_soviet";
    const std::vector<fs::path> roots{media / "workshop_wip"};
    fs::create_directories(roots.front());
    for (const auto* file : {"buildings_types/school.ini", "cwc/buildings/School1/building.ini",
                             "dlc3/buildings/school_small/building.ini"})
        write(media / file, "$TYPE_SCHOOL\n$WORKERS_NEEDED 10\n");
    std::vector<PackageMessage> messages;
    const auto designs = scan_designs(roots, messages);
    REQUIRE(designs.size() == 3);
    for (const auto* id : {"school", "CWC_School1", "DLC3_school_small"})
        CHECK(designs.at(id).values.at("type").contains("school"));
    CHECK(designs.at("CWC_School1").values.at("source").contains("vanilla"));
    CHECK(designs.at("DLC3_school_small").values.at("source").contains("dlc"));
    for (const auto& owner : {std::string("schooljobs"), std::string("schoolwaste")}) {
        const auto folder = roots.front() / (owner == "schooljobs" ? "9001" : "9002") / "mbf";
        write(folder / "manifest.jsonc", manifest(owner, {}, both));
        write(folder / "equipment.jsonc", equipment(owner + ":a"));
        write(folder / "buildings.jsonc",
              R"({"version":1,"profiles":[{"selector":{"type":"school","source":["vanilla","dlc"]},)"
              R"("groups":[{"category":")" +
                  owner + R"(:unit","label":"Test","capacity":1}],"modules":[)" + module_entry(owner + ":a") +
                  "]}]}");
    }
    PackageLoader loader;
    REQUIRE(loader.prepare(roots, {}).accepted == 2);
    REQUIRE(loader.commit()->accepted.size() == 2);
    for (const auto* id : {"school", "CWC_School1", "DLC3_school_small"}) {
        const auto view = grid::view({id, 1, 1}, 6);
        REQUIRE(view);
        REQUIRE(view->groups.size() == 2);
        for (const auto& group : view->groups)
            CHECK(group.cells.size() == 1);
    }
    grid::clear();
}

TEST_CASE("Buildings and packages use the loader Workshop path") {
    const Folder f("override");
    const auto game = f.path / "steamapps/common/game";
    const auto ini = game / "tesmioloader/tesmioloader.ini";
    const auto standard = f.path / "steamapps/workshop/content/784150";
    const auto custom = f.path / "other library";
    const auto defaults = local::item_roots(game);
    CHECK(defaults[0] == game / "media_soviet/workshop_wip");
    CHECK(defaults[1] == standard);
    package(standard, "10", "unused");
    package(custom, "20", "custom");
    const auto building = custom / "20/plant";
    write(building / "building.ini", "synthetic");
    write(building / "mbf.building.jsonc",
          R"({"format":1,"moduleSlots":1,"powerConnections":[{"id":"a","voltage":"MV",)"
          R"("position":[4,0,1],"directionPoint":[3,0,1]}]})");
    SECTION("Absolute path") {
        write(ini, "[tesmioloader]\r\nworkshop_path=" + custom.string() + "\r\n");
    }
    SECTION("Relative path") {
        write(ini, "[tesmioloader]\r\nworkshop_path=../../../other library\r\n");
    }
    SECTION("Empty override") {
        write(ini, "[tesmioloader]\r\nworkshop_path=\r\n");
        CHECK(local::item_roots(game) == defaults);
        return;
    }
    SECTION("A truncated setting cannot select a different item directory") {
        write(ini, "[tesmioloader]\r\nworkshop_path=" + std::string(MAX_PATH + 1, 'a'));
        REQUIRE_THROWS(local::item_roots(game));
        return;
    }
    const auto roots = local::item_roots(game);
    CHECK(roots[0] == defaults[0]);
    CHECK(roots[1] == custom);
    CHECK(scan_building_costs(roots).buildings.contains("20/plant"));
    package(standard, "11", "unused.second");
    CHECK(PackageLoader{}.prepare(roots, {}).accepted == 1);
}

TEST_CASE("Discovery uses numeric order, the first root and one fixed path") {
    const Folder f("discovery");
    package(f.roots[0], "20", "disc.wip");
    package(f.roots[1], "20", "disc.shadowed");
    package(f.roots[1], "3", "disc.three");
    package(f.roots[1], "100", "disc.hundred");
    package(f.roots[1], "name", "disc.letters");
    package(f.roots[1], "123456789012345678901", "disc.long");
    package(f.roots[1] / "7" / "sub", "8", "disc.deep");
    fs::create_directories(f.roots[1] / "9");
    // An item of the first root without a manifest hides the second root.
    fs::create_directories(f.roots[0] / "30");
    package(f.roots[1], "30", "disc.hidden");
    // A rejected item also hides the second root.
    write(f.roots[0] / "40" / "mbf" / "manifest.jsonc", "{");
    package(f.roots[1], "40", "disc.masked");

    PackageLoader loader;
    const auto found = loader.prepare(f.roots, {});
    CHECK(found.accepted == 3);
    CHECK(found.rejected == 1);
    CHECK(mentions(found.messages, "manifest.jsonc:1:"));
    CHECK_FALSE(grid::library().contains("disc.wip:a"));
    const auto result = loader.commit();
    REQUIRE(result);
    const auto library = grid::library();
    CHECK(library.contains("disc.wip:a"));
    CHECK_FALSE(library.contains("disc.shadowed:a"));
    CHECK_FALSE(library.contains("disc.masked:a"));
    // Independent packages load in the order of their IDs.
    CHECK(ids(*result) == std::vector<std::string>{"disc.hundred", "disc.three", "disc.wip"});
}

TEST_CASE("Items are read in numeric order") {
    const Folder f("numeric");
    for (const auto* item : {"100", "20", "3"})
        write(f.roots[item[0] == '2' ? 1 : 0] / item / "mbf" / "manifest.jsonc", "{");
    PackageLoader loader;
    const auto found = loader.prepare(f.roots, {});
    REQUIRE(found.messages.size() == 3);
    CHECK(found.messages[0].text.find("/3/mbf/") != std::string::npos);
    CHECK(found.messages[1].text.find("/20/mbf/") != std::string::npos);
    CHECK(found.messages[2].text.find("/100/mbf/") != std::string::npos);
}

TEST_CASE("A missing root is normal and a commit occurs one time") {
    const Folder f("empty");
    PackageLoader loader;
    const auto found = loader.prepare(f.roots, {});
    CHECK(found.messages.empty());
    CHECK(found.accepted == 0);
    REQUIRE(loader.commit());
    CHECK_FALSE(loader.commit());
    package(f.roots[0], "1", "once.late");
    CHECK(loader.prepare(f.roots, {}).accepted == 0);
    CHECK_FALSE(loader.commit());
    CHECK_FALSE(registered("once.late:a"));
}

TEST_CASE("Disabled and missing packages also remove their users") {
    const Folder f("disabled");
    package(f.roots[0], "1", "off.base");
    package(f.roots[0], "2", "off.user", {}, needs("off.base"));
    package(f.roots[0], "3", "off.top", {}, needs("off.user"));
    package(f.roots[0], "4", "off.lost", {}, needs("off.absent"));
    package(f.roots[0], "5", "off.other");
    PackageLoader loader;
    const auto found = loader.prepare(f.roots, {"off.base"});
    CHECK(found.accepted == 1);
    CHECK(found.rejected == 3);
    CHECK(mentions(found.messages, "off.user", "required package off.base is disabled"));
    CHECK(mentions(found.messages, "off.top", "disabled"));
    CHECK(mentions(found.messages, "missing required package off.absent"));
    CHECK(ids(*loader.commit()) == std::vector<std::string>{"off.other"});
}

TEST_CASE("A failure in a dependency chain stops the users only") {
    const Folder f("chain");
    package(f.roots[0], "1", "chain.a");
    package(f.roots[0], "2", "chain.b", {}, needs("chain.a"));
    package(f.roots[0], "3", "chain.c", {}, needs("chain.b"));
    package(f.roots[0], "4", "chain.d", {}, needs("chain.a"));
    // A syntax error rejects at the first stage.
    write(f.roots[0] / "2" / "mbf" / "equipment.jsonc", "{\n \"version\": }");
    // An unknown asset module rejects at the second stage.
    package(f.roots[0], "5", "chain.e", "chain_e");
    write(f.roots[0] / "5" / "mbf" / "buildings.jsonc",
          buildings("chain_e", "chain.e", module_entry("chain.e:unknown")));
    package(f.roots[0], "6", "chain.f", {}, needs("chain.e"));
    PackageLoader loader;
    const auto found = loader.prepare(f.roots, {});
    CHECK(found.accepted == 4);
    CHECK(mentions(found.messages, "equipment.jsonc:2:"));
    CHECK(mentions(found.messages, "chain.c", "rejected required package chain.b"));
    const auto result = loader.commit();
    CHECK(ids(*result) == std::vector<std::string>{"chain.a", "chain.d"});
    CHECK(mentions(result->messages, "buildings.jsonc:1:", "unknown equipment chain.e:unknown"));
    CHECK(mentions(result->messages, "chain.f", "required package chain.e did not load"));
    CHECK_FALSE(registered("chain.e:a"));
    CHECK_FALSE(registered("chain.f:a"));
    CHECK_FALSE(grid::has_profile("chain_e"));
    CHECK_FALSE(has_building_profile("chain_e"));
}

TEST_CASE("One incorrect file leaves all registries unchanged") {
    const Folder f("multi");
    const auto folder = f.roots[0] / "1" / "mbf";
    write(
        folder / "manifest.jsonc",
        manifest("multi", {},
                 R"("definitions":["equipment.jsonc","more/second.jsonc"],"buildings":["buildings.jsonc"])"));
    write(folder / "equipment.jsonc", equipment("multi:a"));
    // The same ID again. Each file alone is correct.
    write(folder / "more" / "second.jsonc", equipment("multi:a"));
    write(folder / "buildings.jsonc", buildings("multi_asset", "multi", module_entry("multi:a")));
    const auto size = registered_catalog().definitions().size();
    PackageLoader loader;
    CHECK(loader.prepare(f.roots, {}).accepted == 1);
    const auto result = loader.commit();
    CHECK(result->accepted.empty());
    CHECK(mentions(result->messages, "second.jsonc:1:", "Duplicate equipment ID"));
    CHECK(registered_catalog().definitions().size() == size);
    CHECK_FALSE(grid::has_profile("multi_asset"));
    CHECK_FALSE(has_building_profile("multi_asset"));
}

TEST_CASE("A commit binds the wear of accepted packages only") {
    const Folder f("wear");
    const auto machine = std::string(R"(,"wear":{"input":"machine","repairShare":0.5})");
    const auto item = [&](const std::string& number, const std::string& id, const std::string& extra) {
        const auto folder = f.roots[0] / number / "mbf";
        write(folder / "manifest.jsonc", manifest(id, {}, R"("definitions":["equipment.jsonc","b.jsonc"])"));
        write(folder / "equipment.jsonc", equipment(id + ":a", extra));
        write(folder / "b.jsonc", equipment(id + ":b", R"(,"wear":{"input":"building"})"));
        return folder;
    };
    item("1", "worn.ok", machine);
    // The second file fails at the commit. The first file is correct.
    write(item("2", "worn.bad", machine) / "b.jsonc", equipment("worn.bad:a"));
    PackageLoader loader;
    loader.prepare(f.roots, {});
    CHECK_FALSE(registered("worn.ok:a"));
    // Nothing is bound before the commit.
    const auto result = loader.commit();
    CHECK(ids(*result) == std::vector<std::string>{"worn.ok"});
    CHECK(grid::bind_wear("worn.ok:a", .5, WearSource::native) == MBF_OK);
    CHECK(grid::bind_wear("worn.ok:a", .5) == MBF_DUPLICATE);
    CHECK(grid::bind_wear("worn.ok:a", .25, WearSource::native) == MBF_DUPLICATE);
    const auto* rules = mbfWearRules(&equipment_service());
    REQUIRE(rules);
    CHECK(rules->bindBuilding("worn.ok:a", .5) == MBF_DUPLICATE);
    CHECK(rules->bindBuilding("worn.ok:b", .25) == MBF_OK);
    CHECK(rules->bindBuilding("worn.ok:b", .5) == MBF_DUPLICATE);
    // A rejected package leaves no binding. A first binding with other values is possible.
    CHECK_FALSE(registered("worn.bad:a"));
    CHECK(grid::bind_wear("worn.bad:a", .9) == MBF_OK);
}

TEST_CASE("A commit applies the base production of accepted packages only") {
    const Folder f("base");
    const auto item = [&](const std::string& number, const std::string& id, const std::string& asset) {
        package(f.roots[0], number, id, asset);
        write(f.roots[0] / number / "mbf" / "buildings.jsonc",
              buildings(asset, id, module_entry(id + ":a"), R"(,"type":17,"baseProduction":0)"));
    };
    item("1", "base.ok", "base_ok_plant");
    item("2", "base.bad", "base_bad_plant");
    // This package fails at the commit.
    write(f.roots[0] / "2" / "mbf" / "equipment.jsonc", equipment("base.bad:other"));
    PackageLoader loader;
    // The equipment has no production effect. The base alone needs the hooks.
    CHECK(loader.prepare(f.roots, {}).production);
    CHECK_FALSE(grid::has_profile("base_ok_plant"));
    const auto result = loader.commit();
    CHECK(ids(*result) == std::vector<std::string>{"base.ok"});
    CHECK_FALSE(grid::has_profile("base_bad_plant"));
    grid::clear();
    const auto value = grid::production({"base_ok_plant", 1, 2}, 17, "a");
    REQUIRE(value);
    CHECK(value->amount == 0);
    CHECK(value->electricity == 0);
    CHECK_FALSE(grid::production({"base_bad_plant", 1, 2}, 17, "a"));
}

TEST_CASE("Factory recipe and emission changes follow one installation through reload and removal") {
    const Folder f("factory_effects");
    package(f.roots[0], "1", "abatement", "factory_filter");
    write(
        f.roots[0] / "1/mbf/equipment.jsonc",
        equipment(
            "abatement:a",
            R"(,"effects":[{"id":"abatement:air","property":"mbf:pollution_production","group":"mbf:additive","value":-0.25},)"
            R"({"id":"abatement:light","property":"mbf:electricity_consumption","component":"lighting","group":"mbf:additive","value":-0.25},)"
            R"({"id":"abatement:bins","property":"mbf:waste_production","group":"mbf:additive","value":0.5},)"
            R"({"id":"abatement:rate","property":"mbf:production","group":"mbf:additive","resource":"steel","value":0.25}])"));
    PackageLoader loader;
    const auto flags = loader.prepare(f.roots, {});
    REQUIRE(flags.production);
    REQUIRE(flags.pollution);
    CHECK(flags.electricity.contains("lighting"));
    REQUIRE(flags.waste);
    REQUIRE(loader.commit()->accepted.size() == 1);
    grid::enable_installation(false);
    const grid::Site site{"factory_filter", 2, 2};
    const grid::Anchors sites{{site, "filter:1"}};
    CHECK_FALSE(grid::may_have_effects(site.asset, 6, site.x, site.z));
    const auto view = grid::view(site, 6, "filter:1");
    REQUIRE(view);
    const auto& preview = view->groups.at(0).cells.at(0).choices.at(0).effectSummary;
    CHECK(std::ranges::find(preview, L"After installation") != preview.end());
    CHECK_FALSE(grid::may_have_effects(site.asset, 6, site.x, site.z));
    CHECK_FALSE(grid::may_have_effects(queries::lighting));
    CHECK_FALSE(grid::may_have_effects(site.asset, 6, site.x, site.z, queries::production));
    REQUIRE(grid::change(*view, 0, "abatement:a"));
    const auto checkSite = [&] {
        for (auto bit : {queries::lighting, queries::air, queries::waste, queries::production}) {
            CHECK(grid::may_have_effects(bit));
            CHECK(grid::may_have_effects(site.asset, 6, site.x, site.z, bit));
            CHECK_FALSE(grid::may_have_effects(site.asset, 6, site.x + 1, site.z, bit));
        }
        for (auto bit : {queries::living, queries::powerLoad, queries::workers, queries::load})
            CHECK_FALSE(grid::may_have_effects(site.asset, 6, site.x, site.z, bit));
        const auto result = grid::production(site, 6, "filter:1");
        REQUIRE(result);
        CHECK(grid::may_have_effects(site.asset, 6, site.x, site.z));
        CHECK_FALSE(grid::may_have_effects(site.asset, 6, site.x + 1, site.z));
        CHECK_FALSE(grid::may_have_effects(site.asset, 7, site.x, site.z));
        const auto snapshot = grid::site_effects(site, 6, "filter:1");
        REQUIRE(snapshot);
        grid::ReadyEffects ready;
        REQUIRE(grid::may_have_effects(site.asset, 6, site.x, site.z, queries::air, &ready));
        CHECK(ready.effects == snapshot);
        REQUIRE(ready.anchor);
        CHECK(*ready.anchor == "filter:1");
        CHECK_FALSE(grid::may_have_effects(site.asset, 6, site.x + 1, site.z, queries::air, &ready));
        CHECK_FALSE(ready.effects);
        CHECK(snapshot->resolve_base("mbf:waste_production", 1) == 1.5);
        CHECK(snapshot->resolve_base("mbf:pollution_production", 1) == .75);
        CHECK(snapshot->electricity("lighting", 8) == 6);
        CHECK(snapshot->electricity("loading", 8) == 8);
        CHECK_FALSE(grid::site_effects(site, 6, "filter:2"));
        CHECK_FALSE(grid::site_effects(site, 6, ""));
        CHECK_FALSE(grid::site_effects(site, 7, "filter:1"));
        CHECK(result->waste == 1.5);
        CHECK(result->air == .75);
        REQUIRE(result->recipe);
        CHECK(result->recipe->factor(site.asset, "steel", false) == 1.25);
        CHECK(result->recipe->factor(site.asset, "coal", false) == 1);
        CHECK_FALSE(grid::production({"factory_filter", 3, 3}, 6, "filter:2"));
    };
    checkSite();
    const auto saved = grid::capture(sites);
    grid::clear();
    CHECK_FALSE(grid::may_have_effects(queries::lighting));
    REQUIRE(grid::restore(saved, sites) == 0);
    checkSite();
    const auto loaded = grid::view(site, 6, "filter:1");
    REQUIRE(loaded);
    const auto& removal = loaded->groups.at(0).cells.at(0).installed->effectSummary;
    CHECK(std::ranges::find(removal, L"On removal") != removal.end());
    REQUIRE(grid::change(*loaded, 0, {}));
    CHECK_FALSE(grid::may_have_effects(site.asset, 6, site.x, site.z));
    CHECK_FALSE(grid::production(site, 6, "filter:1"));
    CHECK_FALSE(grid::site_effects(site, 6, "filter:1"));
    CHECK_FALSE(grid::may_have_effects(queries::lighting));
    // Removing the last building with a module clears the global bit without an event listener.
    const grid::Site other{site.asset, 3, 2};
    REQUIRE(grid::change(*grid::view(site, 6, "filter:1"), 0, "abatement:a"));
    REQUIRE(grid::change(*grid::view(other, 6, "other"), 0, "abatement:a"));
    const auto shared = grid::site_effects(other, 6, "other");
    REQUIRE(shared);
    CHECK(grid::site_effects(site, 6, "filter:1") == shared);
    grid::modifiers_changed();
    const auto rebuilt = grid::site_effects(other, 6, "other");
    REQUIRE(rebuilt);
    CHECK(rebuilt != shared);
    CHECK(grid::site_effects(site, 6, "filter:1") == rebuilt);
    REQUIRE(grid::change(*grid::view(site, 6, "filter:1"), 0, {}));
    CHECK(grid::may_have_effects(queries::lighting));
    CHECK_FALSE(grid::may_have_effects(site.asset, 6, site.x, site.z, queries::lighting));
    grid::set_anchor_check([](std::string_view key) { return key != "other"; });
    grid::check_lifetimes();
    grid::set_anchor_check(nullptr);
    CHECK_FALSE(grid::may_have_effects(queries::lighting));
    REQUIRE(grid::view(other, 6, "new"));
    CHECK_FALSE(grid::may_have_effects(queries::lighting));
    grid::clear();
}

TEST_CASE("A price change invalidates a quote but preserves the saved order") {
    const Folder f("site_cost");
    package(f.roots[0], "1", "priced", "priced");
    write(f.roots[0] / "1/mbf/buildings.jsonc",
          buildings("priced", "priced",
                    module_entry("priced:a", R"(,"bill":{"workdays":5,"materials":{"steel":1.2}})"),
                    R"(,"type":17,"capacityProvider":"priced")"));
    PackageLoader loader;
    REQUIRE(loader.prepare(f.roots, {}).accepted == 1);
    static uint32_t scale;
    scale = 500;
    const auto result = loader.commit([](const char*) -> const MbfCapacityApi* {
        static const MbfCapacityCostApi api{
            {{sizeof(MbfCapacityCostApi), MBF_CAPACITY_COST_VERSION,
              [](const char*, float, float) { return 1u; }},
             [](const char*, float, float, const char*) { return 1u; }},
            [](const char*, float x, float) { return x == 1 ? scale : 1000u; }};
        return &api.fit.base;
    });
    REQUIRE(result->accepted.size() == 1);
    grid::clear();
    grid::enable_installation(true, true);
    const grid::Site site{"priced", 1, 2};
    const auto view = [&] { return grid::view(site, 17, "house"); };
    const auto choice = [](const grid::View& v) { return v.groups.at(0).cells.at(0).choices.at(0); };
    const auto stale = view();
    REQUIRE(stale);
    CHECK(choice(*stale).recipe == grid::parse_recipe("workdays:2.5,steel:0.6"));
    CHECK(choice(*stale).requirements.at(0) == L"2.5 workdays");
    CHECK(choice(*grid::view({"priced", 4, 2}, 17, "other")).recipe ==
          grid::parse_recipe("workdays:5,steel:1.2"));
    scale = 0;
    CHECK_FALSE(grid::current(*stale));
    CHECK_FALSE(grid::change(*stale, 0, "priced:a"));
    CHECK_FALSE(choice(*view()).available);
    CHECK_FALSE(grid::change(*view(), 0, "priced:a"));
    scale = 2500;
    const auto bill = grid::parse_recipe("workdays:12.5,steel:3");
    CHECK(choice(*view()).recipe == bill);
    REQUIRE(grid::change(*view(), 0, "priced:a"));
    REQUIRE(grid::installation(site));
    CHECK(grid::installation(site)->recipe == bill);
    const grid::Anchors live{{site, "house"}};
    const auto saved = grid::capture(live);
    grid::clear();
    scale = 500;
    grid::restore(saved, live);
    REQUIRE(grid::installation(site));
    CHECK(grid::installation(site)->recipe == bill);
    grid::enable_installation(false);
    grid::clear();
}

TEST_CASE("A package can use the fitted slot count of each building") {
    const Folder f("site_capacity");
    for (const auto& id : {std::string("fitted"), std::string("nocapacity")}) {
        const auto number = id == "fitted" ? "1" : "2";
        package(f.roots[0], number, id, id);
        const auto folder = f.roots[0] / number / "mbf";
        write(folder / "buildings.jsonc",
              buildings(id, id, module_entry(id + ":a", R"(,"bill":{"workdays":2})"),
                        R"(,"type":17,"baseProduction":0,"capacityProvider":")" + id + "\""));
    }
    write(f.roots[0] / "1/mbf/equipment.jsonc", equipment("fitted:a", R"(,"limit":4,"effects":[
        {"id":"fitted:rate","property":"mbf:production_rate","group":"mbf:flat","value":0.25,"electricity":"scale"}])"));
    PackageLoader loader;
    REQUIRE(loader.prepare(f.roots, {}).accepted == 2);
    static unsigned count = 2;
    const auto result = loader.commit([](const char* service) -> const MbfCapacityApi* {
        if (std::string_view(service) != "mbf.slots.fitted")
            return nullptr;
        static const MbfCapacityApi provider{
            sizeof(MbfCapacityApi), MBF_CAPACITY_VERSION,
            [](const char* asset, float x, float z) -> uint32_t {
                return std::string_view(asset) == "fitted" && x == 1 && z == 2 ? count : 0;
            }};
        return &provider;
    });
    REQUIRE(result->accepted.size() == 2);
    CHECK(mentions(result->messages, "nocapacity", "Missing service"));
    grid::clear();
    const grid::Site site{"fitted", 1, 2};
    CHECK(grid::may_have_effects(queries::production));
    CHECK(grid::may_have_effects(site.asset, 17, 1, 2, queries::production));
    CHECK_FALSE(grid::may_have_effects(site.asset, 17, 1, 2, queries::workers));
    const auto view = [&] { return grid::view(site, 17, "house"); };
    const auto slots = [&] { return view()->groups.at(0).cells.size(); };
    REQUIRE(slots() == 2);
    CHECK(grid::view({"fitted", 3, 2}, 17)->groups.at(0).cells.empty());
    CHECK(grid::view({"nocapacity", 1, 2}, 17)->groups.at(0).cells.empty());
    CHECK_FALSE(grid::change(*view(), 2, "fitted:a"));
    REQUIRE(grid::change(*view(), 1, "fitted:a"));
    CHECK(grid::production(site, 17, "house")->amount == .25);
    auto stale = view();
    count = 0;
    CHECK_FALSE(grid::current(*stale));
    CHECK_FALSE(grid::change(*stale, 0, "fitted:a"));
    CHECK(slots() == 0);
    CHECK(grid::production(site, 17, "house")->amount == 0);
    const grid::Anchors live{{site, "house"}};
    const auto saved = grid::capture(live);
    grid::clear();
    grid::restore(saved, live);
    count = 5; // Invalid result above the profile maximum.
    CHECK(slots() == 0);
    CHECK_FALSE(grid::site_effects(site, 17, "house"));
    count = 4;
    // The effect read must restore the module even if the player never opens the panel.
    REQUIRE(grid::may_have_effects(site.asset, 17, site.x, site.z));
    REQUIRE(grid::site_effects(site, 17, "house"));
    REQUIRE(slots() == 4);
    CHECK(view()->groups[0].cells[1].installed);
    CHECK(grid::production(site, 17, "house")->amount == .25);
    grid::enable_installation(true, true);
    REQUIRE(grid::change(*view(), 3, "fitted:a"));
    const auto order = grid::installation(site);
    REQUIRE(order);
    count = 2;
    CHECK(grid::heads().at(0).second);
    CHECK_FALSE(grid::transition(*order, grid::InstallPhase::active));
    count = 4;
    REQUIRE(grid::transition(*order, grid::InstallPhase::active));
    REQUIRE(grid::transition(*grid::installation(site), grid::InstallPhase::complete));
    count = 2;
    CHECK_FALSE(grid::activate(*grid::installation(site)));
    count = 4;
    REQUIRE(grid::activate(*grid::installation(site)));
    CHECK(grid::production(site, 17, "house")->amount == .5);
    grid::enable_installation(false);
    grid::clear();
}

TEST_CASE("A plugin profile and an earlier package have priority for an asset") {
    const MbfEquipment part{sizeof(MbfEquipment), "dll:a", "dll:unit", 1};
    REQUIRE(equipment_service().registerEquipment(&part) == MBF_OK);
    const MbfBuildingGroup group{"dll:unit", "Units", 2, 0, nullptr};
    const MbfGridPart parts{"dll:a", "Part", "Plugin part", nullptr, 1};
    const MbfBuildingProfile gridProfile{sizeof(MbfBuildingProfile), 6, "dll_grid", 1, &group};
    REQUIRE(mbfGrid(&equipment_service())->configure(&gridProfile, &parts, 1, nullptr) == MBF_OK);
    const MbfBuildingProfile rows{sizeof(MbfBuildingProfile), 6, "dll_rows", 1, &group};
    REQUIRE(building_service().registerProfile(&rows) == MBF_OK);

    const Folder f("conflict");
    package(f.roots[0], "1", "asset.grid", "dll_grid");
    package(f.roots[0], "2", "asset.rows", "dll_rows");
    package(f.roots[0], "3", "asset.first", "shared_asset");
    package(f.roots[0], "4", "asset.second", "shared_asset");
    // The duplicate check is exact. A mirrored asset can have its own profile.
    package(f.roots[0], "5", "asset.twin", "MIRRORZ_dll_grid");
    PackageLoader loader;
    CHECK(loader.prepare(f.roots, {}).accepted == 5);
    const auto result = loader.commit();
    CHECK(ids(*result) == std::vector<std::string>{"asset.first", "asset.twin"});
    CHECK(mentions(result->messages, "asset.grid", "already has a profile of a plugin"));
    CHECK(mentions(result->messages, "asset.rows", "already has a profile of a plugin"));
    CHECK(mentions(result->messages, "asset.second", "already has a profile of package asset.first"));
    CHECK_FALSE(registered("asset.grid:a"));
    CHECK_FALSE(registered("asset.second:a"));
    CHECK_FALSE(grid::has_profile("dll_rows"));
}

TEST_CASE("Plugin dependencies can register before or after the first stage") {
    const Folder f("plugins");
    int item = 0;
    for (const auto* id : {"early", "late", "prop", "absent"})
        write(f.roots[0] / std::to_string(++item) / "mbf" / "manifest.jsonc",
              manifest(id, {}, R"("definitions":[])"));
    const auto user = [&](const std::string& item, const std::string& id, const std::string& plugin,
                          const std::string& module) {
        const auto folder = f.roots[0] / item / "mbf";
        write(folder / "manifest.jsonc", manifest(id, needs(plugin), both));
        write(folder / "equipment.jsonc", equipment(id + ":a"));
        write(folder / "buildings.jsonc", R"({"version":1,"profiles":[{"asset":")" + id +
                                              R"(","groups":[{"category":")" + id +
                                              R"(:unit","label":"Own","capacity":1},{"category":")" + plugin +
                                              R"(:unit","label":"Plugin","capacity":1}],"modules":[)" +
                                              module_entry(id + ":a") + "," + module_entry(module) + "]}]}");
    };
    user("101", "use.early", "early", "early:a");
    user("102", "use.late", "late", "late:a");
    user("103", "use.absent", "absent", "absent:a");
    user("104", "use.typo", "early", "early:typo");
    write(f.roots[0] / "105" / "mbf" / "manifest.jsonc", manifest("use.prop", needs("prop")));
    write(
        f.roots[0] / "105" / "mbf" / "equipment.jsonc",
        equipment("use.prop:a",
                  R"(,"effects":[{"id":"use.prop:e","property":"prop:heat","group":"prop:sum","value":1}])"));

    const MbfEquipment early{sizeof(MbfEquipment), "early:a", "early:unit", 1};
    REQUIRE(equipment_service().registerEquipment(&early) == MBF_OK);
    PackageLoader loader;
    loader.prepare(f.roots, {});
    const MbfEquipment late{sizeof(MbfEquipment), "late:a", "late:unit", 1};
    REQUIRE(equipment_service().registerEquipment(&late) == MBF_OK);
    const MbfGroup group{"prop:sum", MBF_FLAT, 0, nullptr, 0, nullptr};
    const MbfProperty property{"prop", "prop:heat", "K", 0, 0, 100, 1, &group};
    REQUIRE(effect_service().defineProperty(&property) == MBF_OK);

    const auto result = loader.commit();
    const auto loaded = ids(*result);
    const auto has = [&](const std::string& id) {
        return std::find(loaded.begin(), loaded.end(), id) != loaded.end();
    };
    CHECK(has("use.early"));
    CHECK(has("use.late"));
    CHECK(has("use.prop"));
    CHECK_FALSE(has("use.absent"));
    CHECK_FALSE(has("use.typo"));
    CHECK(mentions(result->messages, "absent", "no plugin registered"));
    CHECK(mentions(result->messages, "use.absent", "required package absent did not load"));
    CHECK(mentions(result->messages, "use.typo", "unverified equipment from a plugin: early:typo"));
    CHECK_FALSE(registered("use.absent:a"));
    CHECK_FALSE(registered("use.typo:a"));
}

TEST_CASE("A profile without a type takes the native type at the first use") {
    const Folder f("type");
    const auto folder = f.roots[0] / "1" / "mbf";
    write(folder / "manifest.jsonc", manifest("bind", {}, both));
    write(folder / "equipment.jsonc", equipment("bind:a"));
    write(folder / "buildings.jsonc", buildings("bind_asset", "bind", module_entry("bind:a")));
    PackageLoader loader;
    loader.prepare(f.roots, {});
    REQUIRE(loader.commit()->accepted.size() == 1);
    static std::vector<std::pair<uint32_t, uint32_t>> reports;
    grid::set_type_report(
        [](const char*, uint32_t profile, uint32_t game) noexcept { reports.emplace_back(profile, game); });
    CHECK(grid::bound_type("bind_asset") == grid::anyType);
    CHECK(building_rows("bind_asset", 17, 0, 0));
    CHECK_FALSE(building_rows("bind_asset", 18, 0, 0));
    CHECK_FALSE(grid::supports("bind_asset", grid::anyType));
    REQUIRE(grid::supports("bind_asset", 17));
    CHECK(reports.empty());
    CHECK_FALSE(grid::supports("bind_asset", 18));
    CHECK_FALSE(grid::view({"bind_asset", 1, 1}, 18));
    CHECK(reports == std::vector<std::pair<uint32_t, uint32_t>>{{17, 18}});
    grid::set_type_report(nullptr);

    const grid::Site site{"bind_asset", 1, 1};
    const grid::Anchors live{{site, "bind:1"}};
    grid::enable_installation(true, true);
    const auto view = grid::view(site, 17, "bind:1");
    REQUIRE(view);
    REQUIRE(grid::change(*view, 0, "bind:a"));
    const auto order = grid::installation(site);
    REQUIRE(order);
    CHECK(order->type == 17);
    const auto saved = grid::capture(live);
    CHECK(saved.find(" 17 bind:a ") != std::string::npos);
    grid::clear();
    grid::restore(saved, live);
    REQUIRE(grid::installation(site));
    CHECK(grid::installation(site)->type == 17);
    grid::clear();
    grid::enable_installation(false);
}

TEST_CASE("Saved modules survive the removal of a package") {
    const Folder f("removal");
    const auto folder = f.roots[0] / "1" / "mbf";
    write(folder / "manifest.jsonc", manifest("kept", {}, both));
    write(folder / "equipment.jsonc", equipment("kept:a"));
    write(folder / "buildings.jsonc", buildings("kept_asset", "kept", module_entry("kept:a")));
    PackageLoader loader;
    loader.prepare(f.roots, {});
    REQUIRE(loader.commit()->accepted.size() == 1);
    // A record of a package that is gone, in a group of an installed profile.
    const Installed gone{1, "gone:a", "kept:unit", 1, "Old module", 1, "slot1:0"};
    const auto saved = save::encode_equipment({{"kept:1", Inventory({gone}, 1)}});
    const grid::Site site{"kept_asset", 2, 2};
    grid::restore(saved, {{site, "kept:1"}});
    const auto view = grid::view(site, 6, "kept:1");
    REQUIRE(view);
    REQUIRE(view->groups.at(0).cells.at(0).installed);
    CHECK(view->groups[0].cells[0].installed->placeholder);
    const auto again = grid::capture({{site, "kept:1"}});
    CHECK(save::decode_equipment(again).at("kept:1").records().at(0).id == "gone:a");
    // Without the profile the building keeps its records.
    const Installed missing{1, "gone:b", "gone:unit", 1, "Gone", 1, "slot1:0"};
    const auto other = save::encode_equipment({{"gone:1", Inventory({missing}, 1)}});
    const grid::Others others{{"gone:1", {"gone_asset", 3, 3}}};
    grid::restore(other, {}, others);
    CHECK_FALSE(grid::view({"gone_asset", 3, 3}, 6));
    CHECK(save::decode_equipment(grid::capture({}, others)).at("gone:1").records().at(0).id == "gone:b");
    grid::clear();
}

TEST_CASE("The loader registers the replacement bills of a package") {
    const Folder f("swap");
    const auto folder = f.roots[0] / "1" / "mbf";
    write(folder / "manifest.jsonc", manifest("swp", {}, both));
    write(folder / "equipment.jsonc", R"({"version":1,"equipment":[
      {"id":"swp:a","category":"swp:unit","slots":1},{"id":"swp:b","category":"swp:unit","slots":1}]})");
    write(folder / "buildings.jsonc",
          buildings("swp_asset", "swp",
                    module_entry("swp:a") + "," +
                        module_entry("swp:b", R"(,"replacements":[{"equipment":"swp:a",
                                     "bill":{"workdays":9,"materials":{"bricks":2}}}])"),
                    R"(,"type":6)", R"(,"initial":{"equipment":"swp:a","count":1})"));
    PackageLoader loader;
    loader.prepare(f.roots, {});
    REQUIRE(loader.commit()->accepted.size() == 1);
    grid::enable_installation(true, true);
    CHECK(grid::may_have_effects(queries::initial));
    CHECK(grid::has_initial_modules("MIRRORZ_swp_asset", 6));
    CHECK_FALSE(grid::has_initial_modules("swp_missing", 6));
    CHECK(grid::may_have_effects("swp_asset", 6, 1, 1));
    CHECK(grid::may_have_effects("MIRRORZ_swp_asset", 6, 1, 1));
    CHECK_FALSE(grid::may_have_effects("swp_missing", 6, 1, 1));
    const auto view = grid::view({"swp_asset", 1, 1}, 6);
    REQUIRE(view);
    const auto& choices = view->groups.at(0).cells.at(0).choices;
    REQUIRE(choices.size() == 1);
    CHECK(choices[0].recipe == grid::parse_recipe("workdays:9,bricks:2"));
    CHECK(mbfReplacement(&equipment_service())->configureReplacement("swp_asset", nullptr, 0, nullptr) ==
          MBF_DUPLICATE);
    grid::enable_installation(false);
    grid::clear();
}

std::vector<std::string> requested;
void collect(const char* name) noexcept {
    requested.emplace_back(name);
}

TEST_CASE("The first stage requests the materials of the bills of accepted packages") {
    const Folder f("materials");
    const auto folder = f.roots[0] / "1" / "mbf";
    write(folder / "manifest.jsonc", manifest("mat", {}, both));
    write(folder / "equipment.jsonc", R"({"version":1,"equipment":[
      {"id":"mat:a","category":"mat:unit","slots":1},{"id":"mat:b","category":"mat:unit","slots":1}]})");
    write(folder / "buildings.jsonc",
          buildings("mat_asset", "mat",
                    module_entry("mat:a", R"(,"bill":{"workdays":1,"materials":{"mat_bill":1,"steel":1}})") +
                        "," + module_entry("mat:b", R"(,"replacements":[{"equipment":"mat:a",
                                     "bill":{"workdays":9,"materials":{"mat_swap":2}}}])"),
                    R"(,"type":6)"));
    // A profile without a bill uses the recipe settings.
    const auto plain = f.roots[0] / "2" / "mbf";
    write(plain / "manifest.jsonc", manifest("set", {}, both));
    write(plain / "equipment.jsonc", equipment("set:a"));
    write(plain / "buildings.jsonc", buildings("set_asset", "set", module_entry("set:a")));
    // A rejected package requests nothing.
    const auto bad = f.roots[0] / "3" / "mbf";
    write(bad / "manifest.jsonc", manifest("bad", needs("missing"), both));
    write(bad / "equipment.jsonc", equipment("bad:a"));
    write(bad / "buildings.jsonc",
          buildings("bad_asset", "bad",
                    module_entry("bad:a", R"(,"bill":{"workdays":1,"materials":{"mat_bad":1}})")));
    grid::set_recipe_reader([](const char* id) {
        return std::string(std::string_view(id) == "set:a" ? "workdays:1,mat_setting:1" : "workdays:1");
    });
    resources::set_sink(collect);
    PackageLoader loader;
    CHECK(loader.prepare(f.roots, {}).accepted == 2);
    CHECK_FALSE(registered("mat:a"));
    std::sort(requested.begin(), requested.end());
    CHECK(requested == std::vector<std::string>{"mat_bill", "mat_setting", "mat_swap"});
    resources::set_sink(nullptr);
    grid::set_recipe_reader(nullptr);
}

TEST_CASE("Conversion supplies names, limits, texts and bills") {
    const Folder f("convert");
    const auto folder = f.roots[0] / "1" / "mbf";
    write(folder / "manifest.jsonc", manifest("conv", {}, both));
    write(folder / "equipment.jsonc", R"({"version":1,"equipment":[
      {"id":"conv:plain_unit_with_a_very_long_identifier_text","category":"conv:unit","slots":1},
      {"id":"conv:billed","category":"conv:unit","slots":1,"name":"Billed","limit":2,
       "installation":[{"equipment":"conv:billed","max":1,"message":"One only"}]}]})");
    const auto plain = std::string("conv:plain_unit_with_a_very_long_identifier_text");
    write(folder / "buildings.jsonc",
          buildings(
              "conv_asset", "conv",
              module_entry(plain) + "," +
                  module_entry("conv:billed",
                               R"(,"effects":["First"],"requirements":["Large bay.","Keep the vent clear."],
                                      "bill":{"workdays":4,"materials":{"steel":1.5}})"),
              R"(,"type":6)", R"(,"initial":{"equipment":"conv:billed","count":1})"));
    PackageLoader loader;
    loader.prepare(f.roots, {});
    const auto result = loader.commit();
    REQUIRE(result->accepted.size() == 1);
    CHECK(result->accepted[0].equipment == 2);
    CHECK(result->accepted[0].profiles == 1);
    grid::enable_installation(true, true);
    const auto view = grid::view({"conv_asset", 1, 1}, 6);
    REQUIRE(view);
    CHECK(view->groups.at(0).cells.at(0).installed->name == L"Billed");
    const auto& choices = view->groups[0].cells.at(1).choices;
    REQUIRE(choices.size() == 2);
    CHECK(choices[0].name == L"Plain unit with a very long identif");
    CHECK(choices[0].dependency == L"Free slot");
    CHECK(choices[0].effects[0] == L"See module details");
    // One bill in the profile gives the default bill to the other modules.
    CHECK(choices[0].recipe == grid::parse_recipe(grid::defaultRecipe));
    CHECK(choices[1].recipe == grid::parse_recipe("workdays:4,steel:1.5"));
    CHECK(choices[1].effects[0] == L"First");
    CHECK(choices[1].dependency == L"Has requirements");
    const grid::RequirementNotes notes{L"Large bay.", L"Keep the vent clear."};
    CHECK(choices[0].requirementNotes.empty());
    CHECK(choices[1].requirementNotes == notes);
    CHECK(choices[1].available);
    CHECK(grid::library().at("conv:billed").buildings.at("conv_asset").part.requirementNotes == notes);
    grid::enable_installation(false);
    const auto freeView = grid::view({"conv_asset", 1, 1}, 6);
    REQUIRE(freeView);
    const auto& freePart = freeView->groups.at(0).cells.at(1).choices.at(1);
    CHECK(freePart.requirements.empty());
    CHECK(freePart.requirementNotes == notes);
    CHECK(freePart.available);
    CHECK(grid::change(*freeView, 1, freePart.id));
    grid::clear();
}
TEST_CASE("Four independent contributions combine and share a category on one design") {
    const Folder f("selector-combined");
    write(f.roots[0] / "91234/plant/building.ini",
          "$TYPE_FACTORY\n$PRODUCTION steel 10\n$WORKERS_NEEDED 125\n");
    write(f.roots[0] / "91234/unrelated/building.ini", "$TYPE_FACTORY\n$CONSUMPTION steel 10\n");
    int n = 10;
    for (const std::string id : {"extraunit", "motors", "controllers", "filters"}) {
        const auto folder = f.roots[0] / std::to_string(n--) / "mbf";
        const bool extra = id == "extraunit";
        write(folder / "manifest.jsonc", manifest(id, extra ? needs("motors") : "", both));
        write(folder / "equipment.jsonc",
              extra ? R"({"version":1,"equipment":[{"id":"extraunit:a","category":"motors:unit","slots":1}]})"
                    : equipment(id + ":a"));
        const auto group =
            extra
                ? std::string{}
                : R"("groups":[{"category":")" + id +
                      R"(:unit","label":"Machines","shared":true,"capacity":{"basedOn":"workers","per":50}}],)";
        write(folder / "buildings.jsonc",
              R"({"version":1,"profiles":[{"selector":{"type":"factory","produces":"steel"},)" + group +
                  R"("modules":[)" + module_entry(id + ":a") + "]}]}");
    }
    PackageLoader loader;
    REQUIRE(loader.prepare(f.roots, {}).accepted == 4);
    const auto report = loader.commit();
    REQUIRE(report->accepted.size() == 4);
    CHECK_FALSE(grid::has_profile("91234/unrelated"));
    grid::enable_installation(false);
    const auto view = grid::view({"91234/plant", 1, 1}, 6);
    REQUIRE(view);
    REQUIRE(view->groups.size() == 3);
    const auto library = grid::library();
    CHECK(library.at("extraunit:a").buildings.at("91234/plant").capacity == 2);
    bool installed = false;
    unsigned cell = 0;
    for (const auto& group : view->groups) {
        for (const auto& choice : group.cells.front().choices)
            if (choice.id == "extraunit:a")
                installed = grid::change(*view, cell, choice.id);
        cell += static_cast<unsigned>(group.cells.size());
    }
    CHECK(installed);
    const auto other = grid::view({"91234/plant", 2, 2}, 6);
    REQUIRE(other);
    for (const auto& group : other->groups)
        CHECK_FALSE(group.cells.front().installed);
    grid::clear();
}
// Use independent namespaces because the library and plugin registries live for this process.
TEST_CASE("Named category dependencies resolve before exclusions, regardless of package order") {
    const Folder f("selector-chain");
    const auto root = f.roots.front();
    write(root / "95201/foundry/building.ini", "$TYPE_FACTORY\n$PRODUCTION steel 8\n");
    write(root / "95201/consumer/building.ini", "$TYPE_FACTORY\n$CONSUMPTION steel 2\n");
    auto add = [&](std::string item, std::string id, std::string target, std::string selectors = {}) {
        const auto folder = root / item / "mbf";
        write(folder / "manifest.jsonc", manifest(id, {}, both));
        write(folder / "equipment.jsonc", equipment(id + ":a"));
        write(folder / "buildings.jsonc", R"({"version":1,)" + selectors + R"("profiles":[{"selector":)" +
                                              target + R"(,"groups":[{"category":")" + id +
                                              R"(:unit","label":"Unit","capacity":1}],"modules":[)" +
                                              module_entry(id + ":a") + "]}]}");
    };
    add("1", "achain", R"("achain:chosen")",
        R"("selectors":{"achain:chosen":{"anyOf":["achain:inner",{"type":"school"}]},"achain:inner":{"hasCategory":"mchain:unit"}},)");
    add("2", "bchain", R"({"type":"factory","exclude":{"hasCategory":"zchain:unit"}})");
    add("3", "mchain", R"({"hasCategory":["zchain:unit","missing:unit"]})");
    add("4", "zchain", R"({"produces":"steel"})");
    PackageLoader loader;
    REQUIRE(loader.prepare(f.roots, {}).accepted == 4);
    const auto report = loader.commit();
    REQUIRE(report);
    REQUIRE(report->accepted.size() == 4);
    CHECK(report->messages.empty());
    const auto library = grid::library();
    CHECK(library.at("achain:a").buildings.contains("95201/foundry"));
    CHECK(library.at("mchain:a").buildings.contains("95201/foundry"));
    CHECK_FALSE(library.at("bchain:a").buildings.contains("95201/foundry"));
    CHECK(library.at("bchain:a").buildings.contains("95201/consumer"));
    CHECK(matches_provider("achain:chosen", "95201/foundry"));
    CHECK_FALSE(matches_provider("achain:chosen", "95201/consumer"));
    grid::clear();
}

TEST_CASE("Circular category dependencies leave unrelated rules available on the same asset") {
    const Folder f("selector-cycles");
    const auto root = f.roots.front();
    write(root / "95202/plant/building.ini", "$TYPE_FACTORY\n");
    write(root / "95202/shop/building.ini", "$TYPE_SHOP\n");
    const auto folder = root / "1/mbf";
    write(folder / "manifest.jsonc", manifest("loopcat", {}, both));
    write(folder / "equipment.jsonc", R"({"version":1,"equipment":[
        {"id":"loopcat:a","category":"loopcat:first","slots":1},
        {"id":"loopcat:b","category":"loopcat:second","slots":1},
        {"id":"loopcat:c","category":"loopcat:independent","slots":1},
        {"id":"loopcat:d","category":"loopcat:negative","slots":1}
    ]})");
    write(folder / "buildings.jsonc", R"({"version":1,
        "selectors":{"loopcat:gate":{"type":"factory","hasCategory":"loopcat:second"}},
        "profiles":[
          {"selector":"loopcat:gate","groups":[{"category":"loopcat:first","label":"A","capacity":1}],
           "modules":[{"equipment":"loopcat:a","details":"A"}]},
          {"selector":{"hasCategory":"loopcat:first"},"groups":[{"category":"loopcat:second","label":"B","capacity":1}],
           "modules":[{"equipment":"loopcat:b","details":"B"}]},
          {"selector":{"anyOf":[{"hasCategory":"loopcat:independent"},{"type":"factory"}]},
           "groups":[{"category":"loopcat:independent","label":"C","capacity":1}],
           "modules":[{"equipment":"loopcat:c","details":"C"}]},
          {"selector":{"type":"factory","exclude":{"hasCategory":"loopcat:negative"}},
           "groups":[{"category":"loopcat:negative","label":"D","capacity":1}],
           "modules":[{"equipment":"loopcat:d","details":"D"}]}
        ]})");
    PackageLoader loader;
    REQUIRE(loader.prepare(f.roots, {}).accepted == 1);
    const auto result = loader.commit();
    REQUIRE(result);
    REQUIRE(result->accepted.size() == 1);
    CHECK(mentions(result->messages, "95202/plant", "circular category dependency"));
    CHECK(mentions(result->messages, "loopcat:first", "loopcat:second"));
    CHECK(mentions(result->messages, "95202/plant", "loopcat:negative"));
    CHECK_FALSE(mentions(result->messages, "95202/shop", "loopcat:first"));
    CHECK_FALSE(grid::has_profile("95202/shop"));
    const auto view = grid::view({"95202/plant", 2, 3}, 6);
    REQUIRE(view);
    REQUIRE(view->groups.size() == 1);
    CHECK(grid::library().at("loopcat:c").buildings.contains("95202/plant"));
    CHECK_FALSE(matches_provider("loopcat:gate", "95202/plant"));
    grid::clear();
}

TEST_CASE("An automatic profile can add a separate category to a fixed plugin grid") {
    const auto asset = "95203/station";
    const MbfEquipment part{sizeof(MbfEquipment), "extenddll:a", "extenddll:unit", 1};
    REQUIRE(equipment_service().registerEquipment(&part) == MBF_OK);
    const MbfBuildingGroup group{"extenddll:unit", "Existing", 2, 0, nullptr};
    const MbfGridPart choice{"extenddll:a", "Part", "Original part", nullptr, 1};
    const MbfBuildingProfile spec{sizeof(MbfBuildingProfile), 6, asset, 1, &group};
    REQUIRE(mbfGrid(&equipment_service())->configure(&spec, &choice, 1, nullptr) == MBF_OK);
    const Folder f("plugin-addition");
    write(f.roots.front() / asset / "building.ini", "$TYPE_FACTORY\n");
    const auto folder = f.roots.front() / "1/mbf";
    write(folder / "manifest.jsonc", manifest("addonjson", {}, both));
    write(folder / "equipment.jsonc", equipment("addonjson:a"));
    write(folder / "buildings.jsonc", R"({"version":1,"profiles":[
       {"selector":{"hasCategory":"extenddll:unit"},"groups":[{"category":"addonjson:unit","label":"Addon","capacity":3}],
        "modules":[{"equipment":"addonjson:a","details":"Addon"}]}]})");
    PackageLoader loader;
    REQUIRE(loader.prepare(f.roots, {}).accepted == 1);
    const auto result = loader.commit();
    REQUIRE(result);
    CHECK(result->messages.empty());
    const auto view = grid::view({asset, 2, 3}, 6);
    REQUIRE(view);
    REQUIRE(view->groups.size() == 2);
    CHECK(view->groups[0].cells.size() == 2);
    CHECK(view->groups[1].cells.size() == 3);
    const auto library = grid::library();
    CHECK(library.at("extenddll:a").buildings.contains(asset));
    CHECK(library.at("addonjson:a").buildings.contains(asset));
    grid::clear();
}
} // namespace
