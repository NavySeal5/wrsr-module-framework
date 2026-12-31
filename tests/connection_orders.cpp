#include "connection_orders.hpp"
#include "equipment.hpp"
#include "port_manifest.hpp"
#include <bit>
#include <catch2/catch_test_macros.hpp>
#include <stdexcept>
using namespace mbf;
using grid::InstallPhase;
namespace {
const grid::Site yard{"123/My yard", 10, 20}, tank{"123/tank", -5, 6};
const std::string yardAnchor = "123/My yard|7|1|0|0|0|0|0", tankAnchor = "123/tank|0|2|0|0|0|0|0";
// The yard has a grid profile. The tank has none.
const grid::Anchors live{{yard, yardAnchor}};
const grid::Others others{{tankAnchor, tank}};
grid::Installation ticket(const grid::Site& site, const std::string& anchor, unsigned type = 15) {
    return {site,
            anchor,
            1,
            InstallPhase::queued,
            0,
            7,
            ports::types[type].id,
            connections::default_cost(type),
            "pipe_out.north"};
}
const auto yes = [](const grid::Installation&) { return true; };
const auto no = [](const grid::Installation&) { return false; };
std::vector<grid::Installation> parse(std::string_view payload) {
    return connections::decode(payload);
}
} // namespace

TEST_CASE("Each type has the default construction cost") {
    const auto mv = connections::default_cost(0);
    CHECK(grid::encode_recipe(mv) == "workdays:6,steel:0.5,ecomponents:0.2");
    constexpr const char* expected[]{"workdays:12,steel:1.5,ecomponents:0.5",
                                     "workdays:4,steel:0.5",
                                     "workdays:8,steel:1.5",
                                     "workdays:8,steel:1.2,mcomponents:0.1",
                                     "workdays:8,steel:1.2,mcomponents:0.1",
                                     "workdays:4,steel:0.4,concrete:0.5",
                                     "workdays:4,steel:0.4,concrete:0.5",
                                     "workdays:5,steel:0.3,concrete:1",
                                     "workdays:5,steel:0.3,concrete:1",
                                     "workdays:10,steel:2,mcomponents:0.3",
                                     "workdays:10,steel:2,mcomponents:0.3",
                                     "workdays:10,steel:2,mcomponents:0.3",
                                     "workdays:10,steel:2,mcomponents:0.3",
                                     "workdays:6,steel:0.8,mcomponents:0.1",
                                     "workdays:6,steel:0.8,mcomponents:0.1"};
    for (unsigned t = 1; t < ports::typeCount; ++t)
        CHECK(grid::encode_recipe(connections::default_cost(t)) == expected[t - 1]);
}

TEST_CASE("The file type key has priority over the file default, the setting and the built-in default") {
    const std::optional<grid::Recipe> none, type{{1, {}}}, file{{2, {}}}, setting{{3, {}}},
        free{grid::Recipe{}};
    CHECK(connections::resolve_cost(0, type, file, setting).days == 1);
    CHECK(connections::resolve_cost(0, none, file, setting).days == 2);
    CHECK(connections::resolve_cost(0, none, none, setting).days == 3);
    CHECK(connections::resolve_cost(0, none, none, none) == connections::default_cost(0));
    // FREE is a value. It has the priority of its place.
    CHECK(connections::resolve_cost(0, free, file, setting).days == 0);
    CHECK(connections::resolve_cost(0, type, free, setting).days == 1);
    CHECK(connections::resolve_cost(0, none, none, free).days == 0);
    CHECK(connections::parse_cost("free") == grid::Recipe{});
    CHECK(connections::parse_cost("workdays:5,steel:1") == grid::Recipe{5, {{"steel", 1}}});
    for (const auto* bad : {"", "FREE", "steel:1", "workdays:0", "workdays:1,heat:1"})
        CHECK_THROWS_AS(connections::parse_cost(bad), std::invalid_argument);
}

TEST_CASE("Repeated connections reserve distinct compatible spots and queue together") {
    using namespace ports;
    const Slots slots({Access::shared, Access::mv, Access::hv, Access::mv}, 0, 4);
    const auto after = project(slots, Layout::restore(slots), {{1, 3, 0}});
    const auto automatic = placements(after, 3, 0, 4);
    REQUIRE(automatic.size() == 2);
    CHECK(automatic[0].cell == 3);
    CHECK(automatic[0].spot == 1);
    CHECK(automatic[1].cell == 0);
    CHECK(automatic[1].spot == 0);
    CHECK(placements(after, 3, 0, 2, {0, 0}).size() == 1);
    CHECK(placements(after, 3, 0, 2, {0, 1}).size() == 2);
    CHECK(placements(after, 1, 0, 2).empty());
    grid::clear();
    auto a = ticket(tank, tankAnchor), b = a;
    CHECK_FALSE(connections::add_all({a, b}));
    CHECK(connections::queued(tank).empty());
    b.spot = "pipe_out.south";
    b.slot = 0;
    REQUIRE(connections::add_all({a, b}));
    CHECK(connections::queued(tank).size() == 2);
    a.spot = "pipe_out.west";
    CHECK_FALSE(connections::add_all({a, b}));
    CHECK(connections::queued(tank).size() == 2);
    grid::clear();
}

TEST_CASE("A spot has one order and a stale ticket changes nothing") {
    grid::clear();
    REQUIRE(connections::add(ticket(tank, tankAnchor)));
    CHECK_FALSE(connections::add(ticket(tank, tankAnchor, 14)));
    auto free = ticket(yard, yardAnchor);
    free.recipe = {};
    CHECK_FALSE(connections::add(free));
    const auto queued = *connections::installation(tank);
    CHECK(queued.phase == InstallPhase::queued);
    CHECK(queued.generation != 0);
    CHECK_FALSE(connections::transition(queued, InstallPhase::complete));
    REQUIRE(connections::transition(queued, InstallPhase::active));
    CHECK_FALSE(connections::transition(queued, InstallPhase::active));
    CHECK_FALSE(connections::abandon(queued));
    const auto active = *connections::order(tank);
    CHECK_FALSE(connections::transition(active, InstallPhase::queued));
    REQUIRE(connections::transition(active, InstallPhase::complete));
    const auto complete = *connections::order(tank);
    REQUIRE(connections::abandon(complete));
    CHECK_FALSE(connections::order(tank));
    // A new order has a new generation.
    REQUIRE(connections::add(ticket(tank, tankAnchor)));
    CHECK(connections::order(tank)->generation != queued.generation);
    CHECK_FALSE(connections::abandon(queued));
    REQUIRE(connections::add(ticket(yard, yardAnchor)));
    // The installation service searches by site, independent of the order of the requests.
    const auto heads = connections::installations();
    REQUIRE(heads.size() == 2);
    CHECK(heads[0].site == yard);
    CHECK(heads[1].site == tank);
    grid::clear();
    CHECK(connections::installations().empty());
}

TEST_CASE("A blocked inventory accepts no order and a clear removes all orders") {
    for (const auto reason : {grid::Block::waiting, grid::Block::unavailable, grid::Block::file}) {
        grid::clear();
        REQUIRE(connections::add(ticket(tank, tankAnchor)));
        grid::clear(reason);
        CHECK_FALSE(connections::add(ticket(tank, tankAnchor)));
        CHECK_FALSE(connections::order(tank));
        CHECK(connections::installations().empty());
        CHECK(connections::encode(live, others).empty());
    }
    grid::clear();
}

namespace {
void configure_works() {
    static bool done{};
    if (!done) {
        done = true;
        auto& api = equipment_service();
        const MbfEquipment part{sizeof(MbfEquipment), "test:pump", "test:pumps", 1};
        REQUIRE(api.registerEquipment(&part) == MBF_OK);
        const MbfBuildingGroup group{"test:pumps", "Pumps", 3, 0, nullptr};
        const MbfBuildingProfile profile{sizeof(MbfBuildingProfile), 7, "works", 1, &group};
        const MbfGridPart option{part.id, "Pump", "Pump", nullptr, 3};
        REQUIRE(mbfGrid(&api)->configure(&profile, &option, 1, nullptr) == MBF_OK);
    }
    grid::set_recipe_reader([](const char*) { return std::string("workdays:1"); });
    grid::enable_installation(true, true);
    grid::clear();
}
const grid::Site works{"works", 1, 2};
const std::string worksAnchor = "works|7|3";
const grid::Anchors worksLive{{works, worksAnchor}};
bool pump(unsigned cell) {
    return grid::change(*grid::view(works, 7, worksAnchor), cell, "test:pump");
}
grid::Installation port(const char* spot, unsigned type = 15) {
    auto t = ticket(works, worksAnchor, type);
    t.spot = spot;
    return t;
}
// True for each connection order, in queue order.
std::vector<bool> kinds() {
    std::vector<bool> result;
    for (const auto& entry : grid::queue(works))
        result.push_back(entry.connection);
    return result;
}
std::string save_all() {
    return connections::encode(worksLive, {}) + grid::capture(worksLive);
}
void load_all(const std::string& saved) {
    std::string_view payload = saved;
    auto rows = connections::decode(payload);
    grid::restore(payload, worksLive);
    CHECK(connections::restore(std::move(rows), worksLive, {}, yes).empty());
}
void end_works() {
    grid::set_recipe_reader(nullptr);
    grid::enable_installation(false, false);
    grid::clear();
}
} // namespace

TEST_CASE("A new building index applies to both types of work in the saved queue") {
    configure_works();
    REQUIRE(pump(0));
    REQUIRE(connections::add(port("a")));
    REQUIRE(pump(1));
    const auto original = save_all();
    const std::string moved = "works|7|1";
    const std::map<std::string, std::string> keys{{worksAnchor, moved}};
    const auto stored = connections::encode(worksLive, {}, keys) + grid::capture(worksLive, {}, keys);
    CHECK(save_all() == original);
    grid::clear();
    std::string_view payload = stored;
    auto rows = connections::decode(payload);
    REQUIRE(rows.size() == 1);
    REQUIRE(rows.front().anchor == moved);
    const grid::Anchors current{{works, moved}};
    grid::restore(payload, current);
    CHECK(connections::restore(std::move(rows), current, {}, yes).empty());
    CHECK(kinds() == std::vector<bool>{false, true, false});
    end_works();
}

TEST_CASE("A lost grid row does not move a connection behind the next module") {
    configure_works();
    for (bool middle : {false, true}) {
        grid::clear();
        REQUIRE(pump(0));
        if (middle)
            REQUIRE(pump(2));
        REQUIRE(connections::add(port("a")));
        REQUIRE(pump(1));
        REQUIRE(connections::add(port("b")));
        auto saved = save_all();
        const auto first = saved.find("test:pump");
        REQUIRE(first != std::string::npos);
        saved.replace(middle ? saved.find("test:pump", first + 1) : first, 9, "gone:pump");
        load_all(saved);
        const auto expected =
            middle ? std::vector<bool>{false, true, false, true} : std::vector<bool>{true, false, true};
        CHECK(kinds() == expected);
        load_all(save_all());
        CHECK(kinds() == expected);
    }
    end_works();
}

TEST_CASE("Module orders and connection orders share one queue") {
    configure_works();
    REQUIRE(pump(0));
    REQUIRE(connections::add(port("a")));
    CHECK_FALSE(connections::add(port("a")));
    REQUIRE(pump(1));
    REQUIRE(connections::add(port("b")));
    CHECK(kinds() == std::vector<bool>{false, true, false, true});
    const auto view = grid::view(works, 7, worksAnchor);
    REQUIRE(view->queue.size() == 4);
    std::vector<grid::Installation> ports;
    CHECK(grid::queue(works, &ports) == view->queue);
    CHECK(grid::queue_size(works) == 4);
    REQUIRE(ports.size() == 2);
    CHECK(ports[0].generation == view->queue[1].generation);
    CHECK(ports[1].generation == view->queue[3].generation);
    // A connection order has no cell in the module view. It has a place.
    CHECK(view->queue.at(1).slot == -1);
    CHECK(view->queue.at(2).place == 3);
    CHECK(view->queue.at(3).name == L"Fluid output");
    // One head for each building. The connection order cannot start before it.
    REQUIRE(connections::installations().size() == 1);
    CHECK(connections::installation(works)->spot.empty());
    CHECK_FALSE(connections::transition(*connections::order(works), InstallPhase::active));
    REQUIRE(connections::transition(*connections::installation(works), InstallPhase::active));
    CHECK_FALSE(connections::cancel(works, grid::queue(works).at(0).generation, false));
    REQUIRE(connections::abandon(*connections::installation(works)));
    CHECK(connections::installation(works)->spot == "a");
    REQUIRE(connections::installations().size() == 1);
    CHECK(connections::installations()[0].spot == "a");
    // The module order cannot start before the connection order.
    CHECK_FALSE(grid::transition(*grid::installation(works), InstallPhase::active));
    REQUIRE(connections::cancel(works, connections::order(works)->generation, true));
    CHECK(kinds() == std::vector<bool>{false, true});
    CHECK(grid::queue_size(works) == 2);
    CHECK(connections::queue_size(works) == 1);
    REQUIRE(connections::transition(*connections::installation(works), InstallPhase::active));
    // The started module order stays the head. The new order joins at the end.
    REQUIRE(connections::add(port("c")));
    CHECK(connections::installation(works)->spot.empty());
    CHECK_FALSE(connections::transition(*connections::order(works), InstallPhase::active));
    end_works();
    CHECK(grid::queue_size(works) == 0);
    CHECK(grid::queue(works, &ports).empty());
    CHECK(ports.empty());
}

TEST_CASE("A mixed queue keeps its order over a save and a load") {
    configure_works();
    REQUIRE(connections::add(port("a")));
    REQUIRE(pump(0));
    REQUIRE(connections::add(port("b")));
    REQUIRE(connections::add(port("c")));
    REQUIRE(pump(1));
    REQUIRE(connections::transition(*connections::installation(works), InstallPhase::active));
    const auto order = kinds();
    REQUIRE(order == std::vector<bool>{true, false, true, true, false});
    const auto saved = save_all();
    REQUIRE(saved.starts_with("MBFL1 3\n"));
    grid::clear();
    load_all(saved);
    CHECK(kinds() == order);
    CHECK(connections::installation(works)->spot == "a");
    CHECK(connections::installation(works)->phase == InstallPhase::active);
    CHECK(save_all() == saved);
    // A new order joins after the loaded orders.
    REQUIRE(connections::add(port("d")));
    CHECK(grid::queue(works).back().connection);
    CHECK(grid::queue(works).back().place == 6);
    end_works();
}

TEST_CASE("A building has one started order after a load") {
    configure_works();
    REQUIRE(pump(0));
    REQUIRE(grid::transition(*grid::installation(works), InstallPhase::active));
    const auto modules = grid::capture(worksLive);
    const std::string row = "1 0 7 mbf.connection.pipe_output a workdays:1 0 " + worksAnchor + "\n";
    std::string_view payload = "MBFL1 1\n";
    const auto saved = std::string(payload) + row + modules;
    payload = saved;
    auto rows = connections::decode(payload);
    grid::restore(payload, worksLive);
    CHECK(connections::restore(std::move(rows), worksLive, {}, yes).size() == 1);
    CHECK_FALSE(connections::order(works));
    CHECK(grid::installation(works)->phase == InstallPhase::active);
    end_works();
}

TEST_CASE("Orders survive encode and decode in all phases with exact recipes") {
    grid::clear();
    CHECK(connections::encode(live, others).empty());
    auto first = ticket(yard, yardAnchor);
    // Values without a short decimal form.
    first.recipe = {std::bit_cast<float>(0x3f9e0652U), {{"steel", 0.1F}, {"concrete", 1.0F / 3.0F}}};
    REQUIRE(connections::add(first));
    REQUIRE(connections::add(ticket(tank, tankAnchor, 0)));
    for (const auto phase : {InstallPhase::queued, InstallPhase::active, InstallPhase::complete}) {
        if (phase != InstallPhase::queued)
            REQUIRE(connections::transition(*connections::order(yard), phase));
        const auto text = connections::encode(live, others);
        REQUIRE(text.starts_with("MBFL1 2\n"));
        const std::string saved = text + "grid payload";
        std::string_view payload = saved;
        auto rows = connections::decode(payload);
        CHECK(payload == "grid payload");
        REQUIRE(rows.size() == 2);
        const auto before = *connections::order(yard);
        CHECK(connections::restore(rows, live, others, yes).empty());
        auto after = *connections::order(yard);
        after.generation = before.generation;
        after.rank = before.rank;
        CHECK(after == before);
        CHECK(connections::encode(live, others) == text);
    }
    // A building that is not live is not written.
    CHECK(connections::encode({}, others).starts_with("MBFL1 1\n"));
    CHECK(connections::encode({}, {}).empty());
    std::string_view plain = "MBFO1 data";
    CHECK(connections::decode(plain).empty());
    CHECK(plain == "MBFO1 data");
    grid::clear();
}

TEST_CASE("A saved connection order reserves the same spot and geometry until installation") {
    using namespace ports;
    grid::clear();
    Building definition;
    definition.moduleSlots = 2;
    definition.spots = {{"pipe_out.north", only(15), {0, 0, 3}, {0, 0, 4}, {}},
                        {"pipe_out.south", only(15), {0, 0, -3}, {0, 0, -4}, {}}};
    auto north = ticket(yard, yardAnchor);
    auto south = north;
    south.slot = 0;
    south.spot = "pipe_out.south";
    REQUIRE(connections::add_all({north, south}));
    const auto capture = [&](const Building& d) {
        PortManifest result;
        result.add(yardAnchor, d, d.slots(1), connections::queued(yard));
        return result;
    };
    for (const auto phase : {InstallPhase::queued, InstallPhase::active, InstallPhase::complete}) {
        if (phase != InstallPhase::queued)
            REQUIRE(connections::transition(*connections::order(yard), phase));
        const auto saved = capture(definition).encode();
        const auto rows = parse(connections::encode(live, others));
        grid::clear();
        REQUIRE(connections::restore(rows, live, others, yes).empty());
        auto revised = definition;
        std::swap(revised.spots[0], revised.spots[1]);
        CHECK_NOTHROW(capture(revised).verify(saved));
        revised.spots[1].position.z = 5;
        CHECK_THROWS_AS(capture(revised).verify(saved), std::invalid_argument);
        revised.spots[1].id = "changed";
        CHECK_THROWS_AS(capture(revised), std::invalid_argument);
        revised = definition;
        revised.spots[0].accepts = only(14);
        CHECK_THROWS_AS(capture(revised), std::invalid_argument);
        revised = definition;
        revised.moduleSlots = 1;
        CHECK_THROWS_AS(capture(revised), std::invalid_argument);
        // A missing row must cause a mismatch even if the remaining order can start.
        REQUIRE(connections::restore({rows.front()}, live, others, yes).empty());
        CHECK_THROWS_AS(capture(definition).verify(saved), std::invalid_argument);
        REQUIRE(connections::restore(rows, live, others, yes).empty());
    }
    PortManifest manifest;
    auto installed = definition.slots(1).added(0, 15);
    CHECK_THROWS_AS(manifest.add(yardAnchor, definition, installed, {north}), std::invalid_argument);
    CHECK_THROWS_AS(manifest.add(yardAnchor, definition, definition.slots(1), {north, north}),
                    std::invalid_argument);
    grid::clear();
}

TEST_CASE("A restore drops rows without a building and queued rows that cannot start") {
    grid::clear();
    REQUIRE(connections::add(ticket(yard, yardAnchor)));
    REQUIRE(connections::add(ticket(tank, tankAnchor)));
    REQUIRE(connections::transition(*connections::order(tank), InstallPhase::active));
    const auto rows = parse(connections::encode(live, others));
    CHECK(connections::restore(rows, {}, others, yes).size() == 1);
    CHECK_FALSE(connections::order(yard));
    CHECK(connections::order(tank));
    // The paid order stays. The queued order goes.
    CHECK(connections::restore(rows, live, others, no).size() == 1);
    CHECK_FALSE(connections::order(yard));
    CHECK(connections::order(tank)->phase == InstallPhase::active);
    CHECK(connections::restore({}, live, others, yes).empty());
    CHECK(connections::installations().empty());
    grid::clear();
}

TEST_CASE("The new connection rows have the number of earlier module orders") {
    const std::string row = "0 1 7 mbf.connection.pipe_output out workdays:1 2 " + tankAnchor + "\n";
    const auto rows = parse("MBFL1 2\n" + row + row);
    REQUIRE(rows.size() == 2);
    CHECK(rows[0].rank == 2);
    CHECK(parse("MBFC1 2\n" + row + row).empty());
    for (const auto* number : {"x", "-1", "100001"})
        CHECK_THROWS_AS(parse("MBFL1 1\n0 1 7 mbf.connection.pipe_output out workdays:1 " +
                              std::string(number) + " " + tankAnchor + "\n"),
                        std::invalid_argument);
}

TEST_CASE("Malformed and truncated connection rows are rejected") {
    const std::string row = "0 1 7 mbf.connection.pipe_output out workdays:1 0 " + tankAnchor + "\n";
    CHECK(parse("MBFL1 1\n" + row).size() == 1);
    const std::string whole = "MBFL1 1\n" + row;
    for (size_t n = 6; n < whole.size(); ++n)
        CHECK_THROWS_AS(parse(whole.substr(0, n)), std::invalid_argument);
    const auto bad = [&](const std::string& fields) {
        CHECK_THROWS_AS(parse("MBFL1 1\n" + fields + " 0 " + tankAnchor + "\n"), std::invalid_argument);
    };
    bad("3 1 7 mbf.connection.pipe_output out workdays:1");
    bad("0 4096 7 mbf.connection.pipe_output out workdays:1");
    bad("0 1 -7 mbf.connection.pipe_output out workdays:1");
    bad("0 1 7 mbf.unknown out workdays:1");
    bad("0 1 7 mbf.connection.pipe_output " + std::string(65, 'a') + " workdays:1");
    bad("0 1 7 mbf.connection.pipe_output out steel:1");
    bad("0 1 7 mbf.connection.pipe_output out free");
    for (const auto* count : {"0", "100001", "x", "-1", ""})
        CHECK_THROWS_AS(parse("MBFL1 " + std::string(count) + "\n" + row), std::invalid_argument);
    CHECK_THROWS_AS(parse("MBFL1 2\n" + row), std::invalid_argument);
    CHECK_THROWS_AS(parse("MBFL1 1\n0 1 7 mbf.connection.pipe_output out workdays:1 " + tankAnchor + "\n"),
                    std::invalid_argument);
}
