#include "transformer.hpp"
#include "definitions.hpp"
#include "port_manifest.hpp"
#include "spot_pick.hpp"
#include "terrain_import.hpp"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <fstream>
#include <limits>
#include <set>
#include <vector>
using namespace mbf::ports;
TEST_CASE("Saved native ports keep the building, spot, type, geometry, index and cable state") {
    Building definition;
    definition.moduleSlots = 3;
    definition.spots = {{"east", Access::shared, {1, 0, 0}, {2, 0, 0}, {}},
                        {"west", Access::shared, {-1, 0, 0}, {-2, 0, 0}, {}}};
    definition.spots[0].contacts[0] = {{1, 2, 3}, {1, 2, 4}};
    auto installed = definition.slots(4).added(0, 0).added(1, 1);
    installed.occupied[0] = true;
    const auto capture = [](const Building& d, const Slots& ports, std::string_view anchor = "plant|7|1#a") {
        PortManifest manifest;
        manifest.add(anchor, d, ports, {});
        return manifest;
    };
    auto original = capture(definition, installed);
    const auto saved = original.encode();
    CHECK(saved.starts_with("MBFP1\n"));
    CHECK(saved.find("east port 4 wired mbf.test_mv") != saved.npos);
    CHECK(saved.find("west port 5 free mbf.test_hv") != saved.npos);
    CHECK_THROWS(original.verify({}));
    CHECK_THROWS_AS(original.verify("MBFP2\n"), std::invalid_argument);
    CHECK_THROWS_AS(original.verify(saved + saved), std::invalid_argument);
    CHECK_THROWS_AS(original.verify(saved.substr(0, saved.size() - 1)), std::invalid_argument);
    CHECK_THROWS_AS(original.add("plant|7|2#a", definition, installed, {}), std::invalid_argument);
    CHECK_THROWS_AS(capture(definition, installed, "plant|7|1#b").verify(saved), std::invalid_argument);
    CHECK_THROWS_AS(PortManifest{}.verify(saved), std::invalid_argument);
    CHECK_THROWS_AS(capture(definition, definition.slots(4).added(0, 0)).verify(saved),
                    std::invalid_argument);

    // Definition order, an unused spot and the native building index can change.
    auto revised = definition;
    std::swap(revised.spots[0], revised.spots[1]);
    revised.spots.push_back({"new", Access::mv, {}, {}, {}});
    auto remapped = revised.slots(4).added(1, 0).added(0, 1);
    remapped.occupied[1] = true;
    CHECK_NOTHROW(capture(revised, remapped, "plant|7|27#a").verify(saved));
    for (unsigned change = 0; change < 8; ++change) {
        auto d = definition;
        auto ports = installed;
        switch (change) {
        case 0:
            d.spots[0].id = "renamed";
            break;
        case 1:
            d.spots[0].position.x += 0.001F; // Within the native recognition tolerance.
            break;
        case 2:
            d.spots[0].direction.y += 1;
            break;
        case 3:
            d.spots[0].contacts[0][1].z += 1;
            break;
        case 4:
            ports.occupied[0] = false;
            break;
        case 5:
            std::swap(ports.index[0], ports.index[1]);
            break;
        case 6:
            ports.typeCode[1] = 1;
            break;
        case 7:
            ports.index[1] = ports.index[0];
            break;
        }
        INFO("change " << change);
        CHECK_THROWS_AS(capture(d, ports).verify(saved), std::invalid_argument);
    }
}
TEST_CASE("Only reviewed forest height hooks can forward the terrain import") {
    using namespace mbf::native::terrain;
    constexpr uintptr_t module = 0x10000000;
    constexpr uintptr_t engine = 0x20000000;
    std::vector<unsigned char> image(0x24a000);
    auto check = [&](uintptr_t address, auto& value) {
        if (address < module || address - module > image.size() - sizeof(value))
            return false;
        std::memcpy(&value, image.data() + (address - module), sizeof(value));
        return true;
    };
    REQUIRE(verified(slot, engine, 0, engine, check));
    REQUIRE_FALSE(verified(slot, 0, module, 0, check));
    REQUIRE_FALSE(verified(slot, module - 1, module, engine, check));
    REQUIRE_FALSE(verified(slot, module + image.size() - 1, module, engine, check));

    struct Sample {
        unsigned entry, call, saved;
        uint32_t displacement;
    };
    // Workshop, two local builds and a synthetic relocation with a different data layout.
    constexpr Sample samples[]{{0x41940, 0x41ae4, 0x1a6d20, 0x165230},
                               {0x66a70, 0x66c17, 0x22b6e0, 0x1c4abd},
                               {0x66b00, 0x66ca7, 0x2336e0, 0x1cca2d},
                               {0x70000, 0x701a7, 0x240000, 0x1cfe4d}};
    for (const auto& s : samples) {
        std::fill(image.begin(), image.end(), 0);
        const auto hook = module + s.entry;
        const unsigned char prologue[]{0x40, 0x53, 0x55, 0x56, 0x57, 0x41, 0x56,
                                       0x48, 0x83, 0xec, 0x40, 0x48, 0x8b, 0x05};
        const unsigned char forward[]{0x48, 0x8b, 0xd3, 0x48, 0x8b, 0xce, 0xff, 0x15};
        std::memcpy(image.data() + s.entry, prologue, sizeof(prologue));
        std::memcpy(image.data() + s.call, forward, sizeof(forward));
        std::memcpy(image.data() + s.call + 8, &s.displacement, sizeof(s.displacement));
        std::memcpy(image.data() + s.saved, &engine, sizeof(engine));
        REQUIRE(verified(slot, hook, module, engine, check));
        REQUIRE_FALSE(verified(slot, hook, 0, engine, check));
        REQUIRE_FALSE(verified(slot, hook + 1, module, engine, check));
        REQUIRE_FALSE(verified(0x8b1860, hook, module, engine, check));
        for (auto offset : {s.entry, s.call, s.call + 7, s.call + 8, s.call + 9, s.call + 11, s.saved}) {
            image[offset] ^= 1;
            REQUIRE_FALSE(verified(slot, hook, module, engine, check));
            image[offset] ^= 1;
        }
    }
}
namespace {
// Installation with the automatic order.
Slots install(const Slots& ports, unsigned type) {
    return ports.added(ports.target(type), type);
}
unsigned code(const Slots& ports, const Layout& layout, unsigned cell) {
    return layout.cells[cell] == none ? 0 : ports.typeCode[layout.cells[cell]];
}
} // namespace
TEST_CASE("The line tool blocks immediate changes to unwired ports and keeps reservations") {
    Slots ports{{Access::mv, Access::mv, Access::mv}, 2, 3};
    for (unsigned count : {1U, 2U}) {
        ports = install(ports, 0);
        const auto layout = Layout::restore(ports);
        auto busy = ports;
        busy.toolBusy = true;
        CHECK(busy != ports);
        CHECK_FALSE(layout.accepts_add(busy, count, count, 0));
        CHECK(busy.added(count, 0) == busy);
        for (unsigned cell = 0; cell < count; ++cell) {
            CHECK_FALSE(layout.accepts_removal(busy, cell, Move::movable));
            CHECK(busy.removal(cell, Move::movable).block == Block::tool);
            CHECK(busy.removed(cell, Move::movable) == busy);
            CHECK(layout.accepts_removal(ports, cell, Move::movable));
        }
        const auto reserved = project(busy, layout, {{count, count, 0}});
        CHECK(reserved.cells.at(0) == count);
        CHECK(reserved.slots.toolBusy);
        CHECK(layout.accepts_add(ports, count, count, 0));
    }
}
TEST_CASE("Dedicated and shared spots have separate limits") {
    Slots fixed{{Access::mv, Access::hv, Access::mv}, 2, 3};
    fixed = install(fixed, 1);
    REQUIRE(fixed.index[1] == 2);
    REQUIRE(fixed.target(1) == none);
    REQUIRE(fixed.target(0) == 0);
    fixed = install(fixed, 0);
    REQUIRE(fixed.target(0) == 2);
    Slots mixed{{Access::shared, Access::hv, Access::mv}, 2, 3};
    REQUIRE(mixed.target(0) == 2);
    REQUIRE(mixed.target(1) == 1);
    auto two = install(install(mixed, 1), 1);
    REQUIRE(two.removal(0, Move::movable).block == Block::none);
    REQUIRE(two.target(0) == 2);
    REQUIRE(two.target(1) == none);
    auto other = install(install(two.removed(0, Move::movable), 0), 0);
    REQUIRE(other.typeCode[0] == 1);
    REQUIRE(other.typeCode[1] == 2);
    REQUIRE(other.typeCode[2] == 1);
    const auto all = install(install(install(Slots{Profile(3, Access::shared), 2, 3}, 0), 1), 0);
    REQUIRE(all.index == std::vector<unsigned>{2, 3, 4});
    auto gap = all.removed(1, Move::movable);
    REQUIRE(gap.target(1) == 1);
    REQUIRE(gap.target(0) == 1);
    REQUIRE(gap.index[2] == 3);
    REQUIRE(gap.typeCode[1] == 0);
}
TEST_CASE("All three-spot profiles use fixed order independent of the selected cell") {
    for (unsigned profile = 0; profile < 27; ++profile) {
        Slots base{Profile(3), 2, 3};
        auto digits = profile;
        for (auto& rule : base.profile) {
            rule = static_cast<Access>(digits % 3 + 1);
            digits /= 3;
        }
        for (unsigned sequence = 0; sequence < 8; ++sequence) {
            std::array<unsigned, 3> order{0, 1, 2};
            do {
                Slots ports = base;
                Layout layout = Layout::restore(ports);
                for (unsigned step = 0; step < 3; ++step) {
                    unsigned v = (sequence >> step) & 1;
                    unsigned expected = none;
                    for (unsigned p = 0; p < ports.profile.size(); ++p) {
                        if (ports.index[p] != none)
                            continue;
                        if (base.profile[p] == static_cast<Access>(v + 1)) {
                            expected = p;
                            break;
                        }
                        if (base.profile[p] == Access::shared && expected == none)
                            expected = p;
                    }
                    REQUIRE(ports.target(v) == expected);
                    REQUIRE(layout.accepts_add(ports, order[step], ports.target(v), v) == (expected != none));
                    if (expected == none)
                        continue;
                    ports = ports.added(expected, v);
                    layout.cells[order[step]] = expected;
                    REQUIRE(ports.valid());
                    REQUIRE(ports.typeCode[expected] == v + 1);
                    REQUIRE_FALSE(layout.accepts_add(ports, order[step], expected, v));
                }
                std::array<unsigned, 3> removal{0, 1, 2};
                do {
                    auto state = ports;
                    auto cells = layout;
                    for (auto cell : removal) {
                        const auto spot = cells.cells[cell];
                        if (spot == none)
                            continue;
                        REQUIRE(cells.accepts_removal(state, cell, Move::movable));
                        auto after = state.removed(spot, Move::movable);
                        REQUIRE(after.valid());
                        auto expected = state.typeCode;
                        expected[spot] = 0;
                        REQUIRE(after.typeCode == expected);
                        cells.cells[cell] = none;
                        state = after;
                    }
                    REQUIRE(state == base);
                } while (std::next_permutation(removal.begin(), removal.end()));
            } while (std::next_permutation(order.begin(), order.end()));
        }
    }
}
TEST_CASE("A wired spot blocks its removal and a fixed last record blocks a move") {
    for (unsigned v : {0U, 1U}) {
        auto one = install(Slots{Profile(3, Access::shared), 2, 3}, v);
        one.occupied[0] = true;
        REQUIRE(one.removal(0, Move::movable).block == Block::wired);
        REQUIRE(one.removed(0, Move::movable) == one);
        auto two = install(one, v);
        REQUIRE(two.removal(1, Move::movable).block == Block::none);
        REQUIRE(two.removed(1, Move::movable) == one);
        auto three = install(two, 1 - v);
        three.occupied[0] = false;
        // A line on another spot that is not the last record has no effect.
        three.occupied[0] = true;
        REQUIRE(three.removal(1, Move::unlinked).block == Block::none);
        three.occupied[0] = false;
        three.occupied[2] = true;
        for (auto why : {Move::unlinked, Move::paired, Move::bad_node, Move::flagged}) {
            const auto blocked = three.removal(1, why);
            REQUIRE(blocked.block == Block::stuck);
            REQUIRE(blocked.spot == 2);
            REQUIRE(three.removed(1, why) == three);
        }
        REQUIRE(three.removal(1, Move::tool_busy).block == Block::tool);
        REQUIRE(three.removal(2, Move::movable).block == Block::wired);
        auto moved = three.removed(1, Move::movable);
        REQUIRE(moved.valid());
        REQUIRE(moved.index == std::vector<unsigned>{2, none, 3});
        REQUIRE(moved.occupied == std::vector<bool>{false, false, true});
        REQUIRE(Layout::restore(moved).cells == std::vector<unsigned>{0, 2, none});
        REQUIRE(moved.typeCode[2] == 2 - v);
        REQUIRE(three.removal(3, Move::movable).block == Block::absent);
        REQUIRE(moved.removal(1, Move::movable).block == Block::absent);
    }
}

TEST_CASE("Consumer definitions drive the four test buildings") {
    for (auto folder : {"mbf_transformer", "mbf_shared", "mbf_fixed", "mbf_yard"}) {
        std::string file = std::string(MBF_BUILDING_EXAMPLES) + "/" + folder + "/mbf.building.jsonc";
        std::ifstream input(file);
        REQUIRE(input.good());
        std::string text{std::istreambuf_iterator<char>(input), {}};
        auto b = read_building(file, text);
        bool yard = std::string_view(folder) == "mbf_yard";
        REQUIRE(b.spots.size() == (yard ? 5U : 3U));
        REQUIRE(b.moduleSlots == (yard ? 4U : 3U));
        for (auto& spot : b.spots) {
            REQUIRE(spot.contacts[0].size() == (spot.accepts == Access::hv ? 0U : 6U));
            REQUIRE(spot.contacts[1].size() == (spot.accepts == Access::mv ? 0U : 12U));
        }
        if (yard) {
            auto state = b.slots(7);
            for (unsigned p : {0U, 3U, 4U, 2U}) {
                REQUIRE(state.target(0) == p);
                state = install(state, 0);
            }
            REQUIRE(state.target(1) == none);
            REQUIRE(state.removal(2, Move::movable).block == Block::none);
            state = state.removed(2, Move::movable);
            REQUIRE(state.target(1) == 1);
            REQUIRE(Layout::restore(state).cells.size() == 4);
        }
    }
}
TEST_CASE("The number of connection positions does not depend on the grid size or base ports") {
    std::string json = R"({"moduleSlots":5,"powerConnections":[)";
    for (unsigned i = 0; i < 150; ++i)
        json += R"({"id":"p)" + std::to_string(i) + R"(","voltage":"ANY","position":[)" + std::to_string(i) +
                R"(,0,1],"directionPoint":[0,0,0]},)";
    auto b = read_building("many", json + "]}");
    REQUIRE(b.spots.size() == 150);
    REQUIRE(b.spots[0].contacts[0].empty());
    for (unsigned base : {0U, 1U, 7U}) {
        auto state = b.slots(base);
        for (unsigned i = 0; i < 5; ++i) {
            state = install(state, i % 2);
            REQUIRE(state.index[i] == base + i);
        }
        REQUIRE(state.target(0) == none);
        REQUIRE_FALSE(state.can_add(5, 0));
        REQUIRE(state.removed(0, Move::movable).size() == base + 4);
        const auto restored = Layout::restore(state);
        REQUIRE(restored.cells[0] == 0);
        REQUIRE(code(state, restored, 0) == 1);
    }
}
TEST_CASE("Reject invalid consumer power data") {
    const std::string valid = R"({"id":"a","voltage":"MV","position":[0,0,1],"directionPoint":[0,0,0]})";
    auto parse = [](const std::string& body) {
        return read_building("sample", "{\"powerConnections\":[" + body + "]}");
    };
    REQUIRE(parse(valid).moduleSlots == 1);
    REQUIRE_THROWS_AS(parse(""), mbf::DefinitionError);
    auto duplicate = valid;
    duplicate.replace(duplicate.find("0,0,1"), 5, "0,0,2");
    REQUIRE_THROWS_AS(parse(valid + "," + duplicate), mbf::DefinitionError);
    auto overlap = valid;
    overlap.replace(overlap.find("\"a\""), 3, "\"b\"");
    REQUIRE_THROWS_AS(parse(valid + "," + overlap), mbf::DefinitionError);
    for (auto bad : {"MVV", "LV", "any", ""}) {
        auto s = valid;
        s.replace(s.find("MV"), 2, bad);
        REQUIRE_THROWS_AS(parse(s), mbf::DefinitionError);
    }
    for (auto coords : {"0,0,0", "0,0", "0,0,1,1", "0,0,1e100"}) {
        auto s = valid;
        s.replace(s.find("0,0,1"), 5, coords);
        REQUIRE_THROWS_AS(parse(s), mbf::DefinitionError);
    }
    REQUIRE_THROWS_AS(parse(valid.substr(0, valid.size() - 1) + R"(,"mvAttachmentPoints":[[1,2,3]]})"),
                      mbf::DefinitionError);
    REQUIRE(workshop_asset("12345/Example-1"));
    for (auto bad : {"stock", "123/../x", "123/..", "/test", "123/a:b", "123/f\\x", "abc/item"})
        REQUIRE_FALSE(workshop_asset(bad));
}

TEST_CASE("Kind and flags identify one connection type") {
    REQUIRE(typeCount == 16);
    const std::array<std::string_view, 16> names{"MV",
                                                 "HV",
                                                 "HEATING_SMALL",
                                                 "HEATING_BIG",
                                                 "STEAM_INPUT",
                                                 "STEAM_OUTPUT",
                                                 "WATERPIPE_INPUT",
                                                 "WATERPIPE_OUTPUT",
                                                 "SEWAGE_INPUT",
                                                 "SEWAGE_OUTPUT",
                                                 "BULK_INPUT",
                                                 "BULK_OUTPUT",
                                                 "CONVEYOR_INPUT",
                                                 "CONVEYOR_OUTPUT",
                                                 "PIPE_INPUT",
                                                 "PIPE_OUTPUT"};
    const std::array<unsigned, 16> kind{8, 7, 11, 12, 15, 15, 19, 19, 20, 20, 16, 16, 6, 6, 4, 4};
    std::set<std::string_view> ids;
    for (unsigned t = 0; t < typeCount; ++t) {
        const auto& type = types[t];
        REQUIRE(type.name == names[t]);
        // The family mask in the settings has one bit for each pair of port types.
        REQUIRE(static_cast<unsigned>(type.family) == t / 2);
        if (t >= 2) {
            std::string id = "mbf.connection.";
            for (const char c : names[t])
                id += static_cast<char>(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c);
            REQUIRE(id == type.id);
        }
        REQUIRE(type.kind == kind[t]);
        REQUIRE(type.input == (t < 4 || !(t % 2)));
        REQUIRE(type.output == (t < 4 || t % 2));
        REQUIRE(type.keepsHeight == (t >= 2));
        REQUIRE(ids.insert(type.id).second);
        REQUIRE(find_type(type.kind, type.input, type.output) == t);
    }
    REQUIRE(find_type(8, true, false) == none);
    REQUIRE(find_type(19, true, true) == none);
    REQUIRE(find_type(1, true, true) == none);
    REQUIRE(std::string_view(types[0].id) == "mbf.test_mv");
    REQUIRE(std::string_view(types[1].id) == "mbf.test_hv");
}
TEST_CASE("Height is part of the match only for ports that keep it") {
    const Matrix turned{0, 0, -1, 0, 0, 1, 0, 0, 1, 0, 0, 0, 100, 20, 200, 1};
    const Point local{2, -3, 5};
    REQUIRE(matches(turned, local, {105, 17, 198}, true));
    REQUIRE(matches(turned, local, {105.04F, 17.04F, 198}, true));
    REQUIRE_FALSE(matches(turned, local, {105, 17.1F, 198}, true));
    REQUIRE(matches(turned, local, {105, 40, 198}, false));
    REQUIRE_FALSE(matches(turned, local, {105.1F, 17, 198}, false));
    REQUIRE_FALSE(matches(turned, local, {105, 17, 198.1F}, true));
    REQUIRE_FALSE(matches(turned, local, {105, std::numeric_limits<float>::quiet_NaN(), 198}, false));
}
namespace {
std::string entry(const std::string& id, const std::string& accepts, const std::string& position,
                  const std::string& extra = {}) {
    return R"({"id":")" + id + R"(","accepts":[)" + accepts + R"(],"position":[)" + position +
           R"(],"directionPoint":[50,0,50])" + extra + "}";
}
Building general(const std::string& entries) {
    return read_building("general", R"({"format":1,"connections":[)" + entries + "]}");
}
} // namespace
TEST_CASE("Read general connections and each type name") {
    for (unsigned t = 0; t < typeCount; ++t) {
        auto b = general(entry("a", '"' + std::string(types[t].name) + '"', "0,-3,1"));
        REQUIRE(b.spots.size() == 1);
        REQUIRE(b.moduleSlots == 1);
        REQUIRE(b.spots[0].accepts == only(t));
        REQUIRE(b.spots[0].position.y == -3);
    }
    const std::string power = R"({"id":"p","voltage":"ANY","position":[9,0,9],"directionPoint":[0,0,0]})";
    // Power connections are first, also if the file has the other key first.
    auto b = read_building("both", R"({"connections":[)" + entry("g", R"("PIPE_OUTPUT","MV")", "0,0,1") +
                                       R"(],"powerConnections":[)" + power + "]}");
    REQUIRE(b.spots.size() == 2);
    REQUIRE(b.spots[0].id == "p");
    REQUIRE(b.spots[0].accepts == Access::shared);
    REQUIRE(b.spots[1].id == "g");
    REQUIRE(static_cast<std::uint32_t>(b.spots[1].accepts) == (1U | 1U << 15));
    REQUIRE(read_building("one", R"({"connections":[],"powerConnections":[)" + power + "]}").spots.size() ==
            1);
    for (auto bad :
         {"", R"("LV")", R"("ANY")", R"("mv")", R"("MV","MV")", R"("PIPE_INPUT","PIPE_INPUT")", "1"})
        REQUIRE_THROWS_AS(general(entry("a", bad, "0,0,1")), mbf::DefinitionError);
    REQUIRE_THROWS_AS(general(""), mbf::DefinitionError);
    REQUIRE_THROWS_AS(general(R"({"id":"a","position":[0,0,1],"directionPoint":[0,0,0]})"),
                      mbf::DefinitionError);
    REQUIRE_THROWS_AS(general(R"({"id":"a","voltage":"MV","position":[0,0,1],"directionPoint":[0,0,0]})"),
                      mbf::DefinitionError);
    REQUIRE_THROWS_AS(read_building("x", R"({"powerConnections":[)" + entry("a", R"("MV")", "0,0,1") + "]}"),
                      mbf::DefinitionError);
    REQUIRE_THROWS_AS(read_building("x", R"({"connections":[)" + entry("p", R"("MV")", "0,0,1") +
                                             R"(],"powerConnections":[)" + power + "]}"),
                      mbf::DefinitionError);
    try {
        general(entry("a", R"("LV")", "0,0,1"));
        FAIL("No error");
    } catch (const mbf::DefinitionError& e) {
        REQUIRE(std::string_view(e.what()).find("general:1:") != std::string_view::npos);
    }
}
TEST_CASE("Attachment points need the applicable voltage") {
    const auto list = [](unsigned count) {
        std::string out = "[[1,2,3]";
        for (unsigned i = 1; i < count; ++i)
            out += ",[1,2,3]";
        return out + "]";
    };
    const auto mv = R"(,"mvAttachmentPoints":)" + list(6);
    const auto hv = R"(,"hvAttachmentPoints":)" + list(12);
    auto b = general(entry("a", R"("MV","HV","HEATING_BIG")", "0,0,1", mv + hv));
    REQUIRE(b.spots[0].contacts[0].size() == 6);
    REQUIRE(b.spots[0].contacts[1].size() == 12);
    REQUIRE_THROWS_AS(general(entry("a", R"("HV")", "0,0,1", mv)), mbf::DefinitionError);
    REQUIRE_THROWS_AS(general(entry("a", R"("MV")", "0,0,1", hv)), mbf::DefinitionError);
    REQUIRE_THROWS_AS(general(entry("a", R"("STEAM_INPUT")", "0,0,1", mv)), mbf::DefinitionError);
}
TEST_CASE("Vertical separation counts only between spots that keep the height") {
    const auto pair = [](const std::string& first, const std::string& second, const std::string& position) {
        return general(entry("a", first, "0,0,1") + "," + entry("b", second, position));
    };
    const std::string water = R"("WATERPIPE_INPUT")", sewage = R"("SEWAGE_OUTPUT")";
    REQUIRE(pair(water, sewage, "0,-3,1").spots.size() == 2);
    REQUIRE(pair(water, sewage, "0,0.2,1").spots.size() == 2);
    REQUIRE(pair(water, sewage, "0.1,0.12,1").spots.size() == 2);
    REQUIRE_THROWS_AS(pair(water, sewage, "0,0.1,1"), mbf::DefinitionError);
    for (auto power : {R"("MV")", R"("HV","WATERPIPE_INPUT")"}) {
        REQUIRE_THROWS_AS(pair(power, sewage, "0,-3,1"), mbf::DefinitionError);
        REQUIRE_THROWS_AS(pair(water, power, "0,-3,1"), mbf::DefinitionError);
    }
}
TEST_CASE("Every type fills dedicated spots first, then shared spots") {
    // Spot 0 accepts all types. Spots 1 to 16 are dedicated in reverse type order. Spot 17 is mixed.
    Profile profile{static_cast<Access>(0xffff)};
    for (unsigned t = typeCount; t--;)
        profile.push_back(only(t));
    profile.push_back(static_cast<Access>(0x8005));
    const Slots empty{profile, 2, 32};
    REQUIRE(empty.valid());
    REQUIRE(empty.target(typeCount) == none);
    for (unsigned t = 0; t < typeCount; ++t) {
        const bool mixed = 0x8005 >> t & 1;
        auto state = empty;
        const unsigned dedicated = typeCount - t;
        REQUIRE(state.target(t) == dedicated);
        state = install(state, t);
        REQUIRE(state.target(t) == 0);
        state = install(state, t);
        REQUIRE(state.target(t) == (mixed ? 17 : none));
        if (mixed)
            state = install(state, t);
        REQUIRE(state.valid());
        const auto restored = Layout::restore(state);
        REQUIRE(restored.cells.size() == 32);
        REQUIRE(restored.cells[0] == dedicated);
        REQUIRE(restored.cells[1] == 0);
        REQUIRE(code(state, restored, 0) == t + 1);
        REQUIRE(code(state, restored, 1) == t + 1);
        REQUIRE(restored.accepts_removal(state, 0, Move::movable));
        REQUIRE_FALSE(restored.accepts_removal(state, 31, Move::movable));
        if (mixed)
            state = state.removed(17, Move::movable);
        state = state.removed(0, Move::movable);
        REQUIRE(state.removed(dedicated, Move::movable) == empty);
        // Explicit selection: every accepting free spot, and no other spot.
        for (unsigned p = 0; p < profile.size(); ++p) {
            REQUIRE(empty.can_add(p, t) == has(profile[p], t));
            if (has(profile[p], t))
                REQUIRE(empty.added(p, t).index[p] == 2);
            else
                REQUIRE(empty.added(p, t) == empty);
        }
    }
    auto invalid = install(Slots{Profile{only(3)}, 0, 1}, 3);
    invalid.typeCode[0] = 3;
    REQUIRE_FALSE(invalid.valid());
    REQUIRE_FALSE(Slots{Profile{static_cast<Access>(1U << 16)}, 0, 1}.valid());
    REQUIRE_FALSE(Slots{Profile{Access{}}, 0, 1}.valid());
}
TEST_CASE("A wired last record of another type moves only if it is movable") {
    auto state = install(install(Slots{Profile{only(6), only(9), only(12)}, 2, 3}, 6), 9);
    state.occupied[1] = true;
    REQUIRE(state.removal(0, Move::unlinked).spot == 1);
    REQUIRE(state.removed(0, Move::unlinked) == state);
    REQUIRE(state.removal(1, Move::movable).block == Block::wired);
    const auto moved = state.removed(0, Move::movable);
    REQUIRE(moved.index == std::vector<unsigned>{none, 2, none});
    REQUIRE(moved.occupied[1]);
    state = install(state, 12);
    REQUIRE(state.removal(2, Move::movable).block == Block::none);
    const auto after = state.removed(0, Move::unlinked);
    REQUIRE(after.index[2] == 2);
    REQUIRE(Layout::restore(after).cells == std::vector<unsigned>{2, 1, none});
}
TEST_CASE("A cableway port blocks installation but not removal") {
    for (unsigned kind = 0; kind < 32; ++kind)
        REQUIRE(forbids_added_ports(kind) == (kind == 9));
    for (const auto& type : types)
        REQUIRE_FALSE(forbids_added_ports(type.kind));
    for (unsigned t = 0; t < typeCount; ++t) {
        const Slots open{Profile(2, only(t)), 1, 2};
        auto state = install(open, t);
        state.sealed = true;
        REQUIRE(state.valid());
        REQUIRE(state.target(t) == none);
        REQUIRE_FALSE(state.can_add(1, t));
        REQUIRE(state.added(1, t) == state);
        REQUIRE_FALSE(Layout::restore(state).accepts_add(state, 1, 1, t));
        REQUIRE(Layout::restore(state).accepts_removal(state, 0, Move::movable));
        auto removed = state.removed(0, Move::movable);
        REQUIRE(removed.sealed);
        REQUIRE(removed.size() == 1);
        REQUIRE_FALSE(removed.can_add(0, t));
    }
}
TEST_CASE("The connections example has one spot for each nonpower type") {
    std::string file = std::string(MBF_BUILDING_EXAMPLES) + "/mbf_connections/mbf.building.jsonc";
    std::ifstream input(file);
    REQUIRE(input.good());
    std::string text{std::istreambuf_iterator<char>(input), {}};
    const auto b = read_building(file, text);
    REQUIRE(b.spots.size() == 15);
    REQUIRE(b.moduleSlots == 15);
    std::uint32_t accepted = 0;
    for (const auto& spot : b.spots)
        accepted |= static_cast<std::uint32_t>(spot.accepts);
    REQUIRE(accepted == 0xfffc);
    auto state = b.slots(2);
    for (unsigned t = 2; t < typeCount; ++t)
        state = install(state, t);
    REQUIRE(state.valid());
    REQUIRE(state.size() == 16);
    REQUIRE(install(state, 2).index[2] == 16);
}

namespace {
constexpr std::uint64_t home = 0x1000, away = 0x2000;
PortLink wire(unsigned kind, std::vector<NodeLink> links, std::uint64_t node) {
    return {kind, 0, 0, 0x50, node, true, std::move(links)};
}
PortLink open_port(unsigned kind) {
    PortLink p;
    p.kind = kind;
    return p;
}
// Two permanent roads, a free port, and a wired water port as the last record.
std::vector<PortLink> sample() {
    return {open_port(0), open_port(0), open_port(19), wire(19, {{away, 7, -1}, {home, 3, -1}}, 0x300)};
}
Move why(const std::vector<PortLink>& ports, unsigned gap = 2) {
    return plan_move(ports, home, gap, 5, false).why;
}
} // namespace
TEST_CASE("Plan the move of a connected last record") {
    const auto ports = sample();
    const auto plan = plan_move(ports, home, 2, 5, false);
    REQUIRE(plan == MovePlan{Move::movable, 1});
    REQUIRE(linked(ports, home));
    // A free last record and a removal of the last record need no patch.
    auto free = ports;
    free.back() = open_port(19);
    REQUIRE(plan_move(free, home, 2, lockedBuildingType, true) == MovePlan{});
    REQUIRE(plan_move(ports, home, 3, 5, true) == MovePlan{});

    REQUIRE(plan_move(ports, home, 2, 5, true).why == Move::tool_busy);
    REQUIRE(plan_move(ports, home, 2, lockedBuildingType, false).why == Move::special_building);
    auto bad = ports;
    bad.back().kind = 9;
    REQUIRE(why(bad) == Move::unknown_kind);
    bad = ports;
    bad.back().flag = 1;
    REQUIRE(why(bad) == Move::flagged);
    bad = ports;
    bad.back().internal = 1;
    REQUIRE(why(bad) == Move::internal);
    for (auto field : {0, 1, 2}) {
        bad = ports;
        if (field == 0)
            bad.back().segment = 0;
        else if (field == 1)
            bad.back().node = 0;
        else
            bad.back().segmentReadable = false;
        REQUIRE(why(bad) == Move::unlinked);
    }
    bad = ports;
    bad.back().links.reset();
    REQUIRE(why(bad) == Move::bad_node);
    bad = ports;
    bad.back().links->resize(nodeLimit + 1, {away, 0, -1});
    REQUIRE(why(bad) == Move::bad_node);
    bad = ports;
    bad.back().links = {{home, 2, -1}};
    REQUIRE(why(bad) == Move::no_entry);
    bad = ports;
    bad.back().links->push_back({home, 3, -1});
    REQUIRE(why(bad) == Move::no_entry);
    bad = ports;
    bad.back().links->at(1).paired = 0;
    REQUIRE(why(bad) == Move::paired);
    for (std::int32_t pair : {2, 3}) {
        bad = ports;
        bad.back().links->push_back({home, 0, pair});
        REQUIRE(why(bad) == Move::paired);
        bad.back().links->back().building = away;
        REQUIRE(why(bad) == Move::movable);
    }
    bad = ports;
    bad.back().links->push_back({home, 2, -1});
    REQUIRE(why(bad) == Move::gap_used);
}
TEST_CASE("All wired ports must have a valid node before a move") {
    auto ports = sample();
    ports[0] = wire(0, {{home, 0, -1}}, 0x100);
    ports[1] = wire(0, {{home, 1, -1}}, 0x200);
    REQUIRE(why(ports) == Move::movable);
    auto bad = ports;
    bad[0].links->front().index = 1;
    REQUIRE(why(bad) == Move::no_entry);
    REQUIRE_FALSE(linked(bad, home));
    bad = ports;
    bad[1].links.reset();
    REQUIRE(why(bad) == Move::bad_node);
    bad = ports;
    bad[1].links->push_back({home, 1, 3});
    REQUIRE(why(bad) == Move::paired);
    bad = ports;
    bad[1].links->push_back({home, 3, -1});
    REQUIRE(why(bad) == Move::no_entry);
}
TEST_CASE("Two ports on one node") {
    auto ports = sample();
    const std::vector<NodeLink> shared{{home, 1, -1}, {home, 3, -1}};
    ports[1] = wire(0, shared, 0x300);
    ports.back().links = shared;
    REQUIRE(plan_move(ports, home, 2, 5, false) == MovePlan{Move::movable, 1});
    // After the patch and the shrink, the verification finds the current indices.
    auto after = ports;
    after[1].links->at(1).index = 2;
    after[2] = after.back();
    after[2].links->at(1).index = 2;
    after.pop_back();
    REQUIRE(linked(after, home));
    after[2].links->at(1).index = 3;
    after[1].links->at(1).index = 3;
    REQUIRE_FALSE(linked(after, home));
}
TEST_CASE("Project world points to the screen") {
    const Matrix unit{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    // A perspective matrix for a camera at the origin that looks along +Z.
    const Matrix lens{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 1, 0, 0, -1, 0};
    REQUIRE(multiply(unit, lens) == lens);
    REQUIRE(multiply(lens, unit) == lens);
    Matrix moved = unit;
    moved[12] = -10;
    const auto view = multiply(moved, lens);
    auto s = project(view, {10, 0, 5}, 1920, 1080);
    REQUIRE(s.visible);
    REQUIRE(s.x == 960);
    REQUIRE(s.y == 540);
    s = project(view, {12, 1, 4}, 1920, 1080);
    REQUIRE(s.x == 1440);
    REQUIRE(s.y == 405);
    s = project(view, {100, 0, 5}, 1920, 1080);
    REQUIRE_FALSE(s.visible);
    REQUIRE(s.dx == 1);
    REQUIRE(s.dy == 0);
    s = project(view, {10, 100, 5}, 1920, 1080);
    REQUIRE_FALSE(s.visible);
    REQUIRE(s.dy == -1);
    // Behind the camera, the direction keeps the side of the point.
    s = project(view, {13, 0, -5}, 1920, 1080);
    REQUIRE_FALSE(s.visible);
    REQUIRE(s.dx == 1);
    s = project(view, {7, 0, -5}, 1920, 1080);
    REQUIRE(s.dx == -1);
    s = project(view, {10, 0, -5}, 1920, 1080);
    REQUIRE(s.dy == 1);
    s = project(Matrix{}, {1, 2, 3}, 1920, 1080);
    REQUIRE_FALSE(s.visible);
    REQUIRE(s.dy == 1);
}
TEST_CASE("The nearest marker wins and a selectable marker has priority") {
    const std::vector<Marker> markers{{{}, 0, false}, {{}, 1, true}, {{}, 2, true}, {{}, 3, true}};
    std::vector<Screen> at{{100, 100, true}, {108, 100, true}, {104, 100, true}, {101, 100, false}};
    REQUIRE(hit(markers, at, 100, 100, 14) == 2);
    REQUIRE(hit(markers, at, 109, 100, 14) == 1);
    REQUIRE(hit(markers, at, 90, 100, 14) == 2);
    REQUIRE(hit(markers, at, 89, 100, 14) == 0);
    REQUIRE(hit(markers, at, 100, 200, 14) == markers.size());
}
TEST_CASE("Pick mode arms after release and clicks on release") {
    Pick pick;
    REQUIRE_FALSE(pick.input(true));
    REQUIRE_FALSE(pick.frame(true));
    // The button is still down from the Install click.
    pick.start();
    REQUIRE(pick.input(true));
    REQUIRE_FALSE(pick.frame(true));
    REQUIRE(pick.input(false));
    REQUIRE_FALSE(pick.frame(true));
    REQUIRE(pick.input(true));
    REQUIRE_FALSE(pick.frame(true));
    REQUIRE(pick.input(false));
    REQUIRE(pick.frame(true));
    // A click on empty ground does not end the mode.
    REQUIRE(pick.active());
    // Cancel while the button is down. The game does not get this press.
    REQUIRE(pick.input(true));
    REQUIRE_FALSE(pick.frame(true));
    pick.stop();
    REQUIRE_FALSE(pick.active());
    REQUIRE(pick.input(true));
    REQUIRE_FALSE(pick.input(false));
    REQUIRE_FALSE(pick.input(true));
    // A stale revision stops the mode without a click.
    pick.start();
    pick.input(false);
    pick.frame(true);
    pick.input(true);
    pick.frame(true);
    pick.input(false);
    REQUIRE_FALSE(pick.frame(false));
    REQUIRE_FALSE(pick.active());
    REQUIRE_FALSE(pick.input(false));
    REQUIRE_FALSE(pick.input(true));
    // Without drawn frames the mode ends. Input is not blocked after that.
    pick.start();
    for (unsigned i = 0; i < Pick::patience; ++i)
        REQUIRE(pick.input(false));
    REQUIRE_FALSE(pick.input(false));
    REQUIRE_FALSE(pick.active());
    REQUIRE_FALSE(pick.input(true));
}
TEST_CASE("A highlight expires without renewal") {
    Hover hover;
    REQUIRE_FALSE(hover.frame());
    hover.renew();
    for (unsigned i = 0; i < Hover::life; ++i)
        REQUIRE(hover.frame());
    REQUIRE_FALSE(hover.frame());
}
TEST_CASE("A building file can set construction costs in any key order") {
    using mbf::grid::Recipe;
    const std::string spots =
        R"("connections":[{"id":"a","accepts":["PIPE_OUTPUT","PIPE_INPUT"],"position":[0,0,1],"directionPoint":[0,0,0]}])";
    const std::string costs =
        R"("connectionCosts":{"DEFAULT":"FREE","PIPE_OUTPUT":{"workdays":5,"materials":{"steel":1}}})";
    for (const auto& text : {"{" + spots + "," + costs + "}", "{" + costs + "," + spots + "}"}) {
        const auto b = read_building("costs", text);
        REQUIRE(b.defaultCost);
        REQUIRE(*b.defaultCost == Recipe{});
        REQUIRE(b.typeCosts[15] == Recipe{5, {{"steel", 1}}});
        REQUIRE_FALSE(b.typeCosts[14]);
    }
    const auto plain = read_building("plain", "{" + spots + "}");
    REQUIRE_FALSE(plain.defaultCost);
    const auto rejected = [&](const std::string& value, const char* why) {
        try {
            (void)read_building("bad", "{" + spots + ",\n\"connectionCosts\":" + value + "}");
            FAIL("Accepted " << value);
        } catch (const mbf::DefinitionError& e) {
            const std::string message = e.what();
            INFO(message);
            REQUIRE(message.find("bad") != std::string::npos);
            REQUIRE(message.find(":2:") != std::string::npos);
            REQUIRE(message.find(why) != std::string::npos);
        }
    };
    rejected(R"({"PIPE":"FREE"})", "Unknown connection cost key");
    rejected(R"({"MV":"FREE"})", "No spot accepts");
    rejected(R"({"DEFAULT":"free"})", "Expected FREE or a bill");
    rejected(R"({"DEFAULT":{}})", "requires workdays");
    rejected(R"({"DEFAULT":{"workdays":0}})", "positive number");
    rejected(R"({"DEFAULT":{"workdays":1,"materials":{"two words":1}}})", "Invalid material name");
    rejected(R"({"DEFAULT":{"workdays":1,"money":1}})", "Unknown bill property");
    rejected(R"({"DEFAULT":"FREE","DEFAULT":"FREE"})", "Duplicate property");
}
TEST_CASE("The sewage and storage examples set their costs") {
    const auto read = [](const char* folder) {
        const auto file = std::string(MBF_BUILDING_EXAMPLES) + "/" + folder + "/mbf.building.jsonc";
        std::ifstream input(file);
        REQUIRE(input.good());
        const std::string text{std::istreambuf_iterator<char>(input), {}};
        return read_building(file, text);
    };
    REQUIRE(read("mbf_sewage").defaultCost == mbf::grid::Recipe{});
    const auto storage = read("mbf_storage");
    REQUIRE_FALSE(storage.defaultCost);
    REQUIRE(storage.typeCosts[15] == mbf::grid::Recipe{5, {{"steel", 1}}});
    REQUIRE(storage.typeCosts[12] == mbf::grid::Recipe{});
    REQUIRE_FALSE(storage.typeCosts[14]);
}
TEST_CASE("Waiting orders reserve their spots and cells") {
    const Profile profile{only(14), only(14), only(14)};
    const Slots slots(profile, 2, 3);
    const auto layout = Layout::restore(slots);
    const auto two = project(slots, layout, {{1, 0, 14}, {1, 2, 14}});
    // The second order cannot use the same cell.
    CHECK(two.cells == std::vector<unsigned>{1, 0});
    CHECK(two.layout.cells == std::vector<unsigned>{2, 0, none});
    CHECK(two.slots.size() == 4);
    CHECK_FALSE(two.slots.can_add(0, 14));
    CHECK_FALSE(two.slots.can_add(2, 14));
    CHECK(two.slots.target(14) == 1);
    CHECK_FALSE(two.layout.accepts_add(two.slots, 1, 1, 14));
    // The real slots do not change.
    CHECK(slots.size() == 2);
    CHECK(project(slots, layout, {{0, 0, 14}, {1, 0, 14}}).cells == std::vector<unsigned>{0, none});
    // A new port uses its saved cell, or a free cell without a reservation.
    CHECK(free_cell({none, none, none}, 1, {1}) == 1);
    CHECK(free_cell({none, 5, none}, 1, {0}) == 2);
    CHECK(free_cell({none, 5, 6}, 1, {0}) == 0);
    CHECK(free_cell({4, 5, 6}, 1, {}) == none);
}
TEST_CASE("A mirrored building negates local Z of each port") {
    const auto contacts = R"(,"mvAttachmentPoints":[[1,2,3],[1,2,4],[1,2,5],[1,2,6],[1,2,7],[1,2,8]])";
    const auto base = general(entry("a", R"("MV")", "5,7,2", contacts) + "," +
                              entry("b", R"("WATERPIPE_INPUT")", "1,-3,-4"));
    const auto twin = mirrored(base);
    REQUIRE(twin.spots.size() == 2);
    CHECK(twin.spots[0].id == "a");
    CHECK(twin.spots[1].id == "b");
    CHECK(twin.spots[0].accepts == base.spots[0].accepts);
    CHECK(twin.moduleSlots == base.moduleSlots);
    CHECK(twin.spots[0].position == Point{5, 7, -2});
    CHECK(twin.spots[1].position == Point{1, -3, 4});
    CHECK(twin.spots[0].direction == Point{50, 0, -50});
    CHECK(twin.spots[0].contacts[0].front() == Point{1, 2, -3});
    CHECK(twin.spots[0].contacts[0].back() == Point{1, 2, -8});
    CHECK(twin.spots[0].contacts[1].empty());
    // A quarter turn and a translation. The game negates local Z of the port of the twin.
    const Matrix turned{0, 0, 1, 0, 0, 1, 0, 0, -1, 0, 0, 0, 100, 10, 200, 1};
    const auto live = transform(turned, {5, 7, -2});
    CHECK(matches(turned, twin.spots[0].position, live, true));
    CHECK_FALSE(matches(turned, base.spots[0].position, live, true));
    const auto back = mirrored(twin);
    for (size_t i = 0; i < base.spots.size(); ++i) {
        CHECK(back.spots[i].position == base.spots[i].position);
        CHECK(back.spots[i].direction == base.spots[i].direction);
        CHECK(back.spots[i].contacts == base.spots[i].contacts);
    }
}
