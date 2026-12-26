#include "save_transaction.hpp"
#include "building_identity.hpp"
#include "save_slot.hpp"
#include <catch2/catch_test_macros.hpp>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <utility>
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace {
namespace fs = std::filesystem;
using namespace mbf::save;

const Snapshot original{"test", "paused", "1"};
const Snapshot current{"test", "paused", "2"};
const BuildingIdentity building{"0/0", "example:site", 10, "permanent", 7};
const Participants pair_spec{
    {"ExampleClient", {3, [](std::string_view bytes) { return bytes.starts_with("client:"); }}},
    {"ModularFramework",
     {1, [](std::string_view bytes) { return decode_buildings(bytes).equipment.contains("building"); }}}};

Files data(const Snapshot& snapshot) {
    mbf::Inventory items({{1, "addon:device", "addon:bay", 2, "Device", 0.75, snapshot.generation, {}}}, 1);
    return {{"ModularFramework", encode_buildings({{{"building", building}}, {{"building", items}}})},
            {"ExampleClient", "client:" + snapshot.generation}};
}

fs::path fixture() {
    const auto base = fs::path(MBF_FIXTURE_ROOT) / "save-fixtures";
    fs::create_directories(base);
    for (unsigned i = 0; i < 1000; ++i) {
        const auto dir =
            base / (L"slot-\u0410-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(i));
        if (fs::create_directory(dir)) {
            return dir;
        }
    }
    throw std::runtime_error("No unused test directory");
}

void write_bytes(const fs::path& path, const std::string& bytes) {
    std::ofstream out;
    out.exceptions(std::ios::failbit | std::ios::badbit);
    out.open(path, std::ios::binary);
    out << bytes;
    out.close();
}

std::string contents(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    REQUIRE(in.is_open());
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void save_pair(const fs::path& dir, const Snapshot& snapshot) {
    Transaction tx(dir, snapshot.slot, snapshot.generation, pair_spec);
    tx.native_saved(snapshot.native, data(snapshot));
    tx.replace_next();
    tx.replace_next();
    tx.finish();
    REQUIRE_THROWS(tx.finish());
    REQUIRE_THROWS(tx.native_unchanged());
    REQUIRE_FALSE(fs::exists(dir / "ModularFramework.pending"));
    for (const auto& [owner, spec] : pair_spec) {
        REQUIRE_FALSE(fs::exists(dir / (owner + ".dat.tmp")));
    }
}

TEST_CASE("Paused overwrites update equipment settings even when the native snapshot repeats") {
    const auto dir = fixture();
    save_pair(dir, original);
    REQUIRE(load_files(dir, original, pair_spec) == data(original));
    save_pair(dir, current);
    REQUIRE_THROWS(load_files(dir, original, pair_spec));
    const auto loaded = load_files(dir, current, pair_spec);
    REQUIRE(loaded == data(current));
    const auto loaded_state = decode_buildings(loaded.at("ModularFramework"));
    const auto& items = loaded_state.equipment;
    REQUIRE(match_buildings(loaded_state.identities, {{42, building}}) == Matches{{"building", 42}});
    auto replacement = building;
    replacement.permanent = "replacement";
    REQUIRE_THROWS(match_buildings(loaded_state.identities, {{42, replacement}}));
    REQUIRE(items.at("building").records().front().settings == "2");
    REQUIRE(items.at("building").records().front().condition == 0.75);
    REQUIRE(items.at("building").occupied("addon:bay") == 2);
}

TEST_CASE("Save As and autosave have independent directories and slot identities") {
    const auto dir = fixture();
    save_pair(dir, original);
    for (const auto* slot : {"renamed", "autosave1"}) {
        const Snapshot other{slot, original.native, original.generation};
        const auto target = fixture();
        save_pair(target, other);
        REQUIRE(load_files(target, other, pair_spec) == data(other));
        REQUIRE_THROWS(load_files(target, original, pair_spec));
        REQUIRE_THROWS(load_files(dir, other, pair_spec));
    }
    REQUIRE(load_files(dir, original, pair_spec) == data(original));
}

TEST_CASE("A confirmed native failure preserves the previous pair byte for byte") {
    const auto dir = fixture();
    save_pair(dir, original);
    const auto before = contents(dir / "ModularFramework.dat");
    const auto client = contents(dir / "ExampleClient.dat");
    Transaction tx(dir, current.slot, current.generation, pair_spec);
    REQUIRE(fs::exists(dir / "ModularFramework.pending"));
    REQUIRE_FALSE(fs::exists(dir / "ModularFramework.dat.tmp"));
    REQUIRE_FALSE(fs::exists(dir / "ExampleClient.dat.tmp"));
    REQUIRE_THROWS(load_files(dir, original, pair_spec));
    REQUIRE_THROWS(Transaction(dir, "test", "3", pair_spec));
    REQUIRE_THROWS(tx.finish());
    REQUIRE_THROWS(tx.replace_next());
    tx.native_unchanged();
    REQUIRE_THROWS(tx.native_saved(current.native, data(current)));
    REQUIRE(contents(dir / "ModularFramework.dat") == before);
    REQUIRE(contents(dir / "ExampleClient.dat") == client);
    REQUIRE(load_files(dir, original, pair_spec) == data(original));
}

TEST_CASE("An uncertain native outcome or an interrupted replacement blocks every generation") {
    for (int count = -1; count <= 2; ++count) {
        CAPTURE(count);
        const auto dir = fixture();
        save_pair(dir, original);
        {
            Transaction tx(dir, current.slot, current.generation, pair_spec);
            if (count >= 0) {
                tx.native_saved(current.native, data(current));
                REQUIRE_THROWS(tx.native_unchanged());
                for (int i = 0; i < count; ++i) {
                    REQUIRE_THROWS(tx.finish());
                    tx.replace_next();
                }
            }
        }
        REQUIRE(decode(contents(dir / "ExampleClient.dat")).snapshot == (count >= 1 ? current : original));
        REQUIRE(decode(contents(dir / "ModularFramework.dat")).snapshot == (count >= 2 ? current : original));
        REQUIRE(fs::exists(dir / "ModularFramework.pending"));
        REQUIRE_THROWS(load_files(dir, current, pair_spec));
        REQUIRE_THROWS(load_files(dir, original, pair_spec));
        REQUIRE_THROWS(Transaction(dir, "test", "3", pair_spec));
    }
}

TEST_CASE("Invalid data, a failed write or a changed marker cannot start replacement") {
    const auto dir = fixture();
    save_pair(dir, original);
    Transaction tx(dir, current.slot, current.generation, pair_spec);
    auto payloads = data(current);
    SECTION("Missing owner") {
        payloads.erase("ExampleClient");
    }
    SECTION("Unexpected owner") {
        payloads["Extra"] = "unused";
    }
    SECTION("Wrong participant") {
        payloads.erase("ExampleClient");
        payloads["Other"] = "client:2";
    }
    SECTION("Invalid client data") {
        payloads["ExampleClient"] = "invalid";
    }
    SECTION("Malformed equipment") {
        payloads["ModularFramework"] = "not equipment";
    }
    SECTION("Staging file appeared during native save") {
        write_bytes(dir / "ModularFramework.dat.tmp", "occupied");
    }
    SECTION("Damaged marker") {
        write_bytes(dir / "ModularFramework.pending", "");
    }
    REQUIRE_THROWS(tx.native_saved(current.native, std::move(payloads)));
    REQUIRE_THROWS(tx.native_unchanged());
    REQUIRE_THROWS(tx.replace_next());
    REQUIRE_THROWS(tx.finish());
    REQUIRE(decode(contents(dir / "ExampleClient.dat")).snapshot == original);
    REQUIRE(decode(contents(dir / "ModularFramework.dat")).snapshot == original);
    REQUIRE_THROWS(load_files(dir, original, pair_spec));
}

TEST_CASE("A change to a validated file or a locked destination leaves the marker in place") {
    const auto dir = fixture();
    save_pair(dir, original);
    Transaction tx(dir, current.slot, current.generation, pair_spec);
    tx.native_saved(current.native, data(current));
    tx.replace_next();
    SECTION("Locked second destination") {
        const auto file = CreateFileW((dir / "ModularFramework.dat").c_str(), GENERIC_READ, FILE_SHARE_READ,
                                      nullptr, OPEN_EXISTING, 0, nullptr);
        REQUIRE(file != INVALID_HANDLE_VALUE);
        CHECK_THROWS_AS(tx.replace_next(), std::system_error);
        REQUIRE(CloseHandle(file));
        REQUIRE(decode(contents(dir / "ModularFramework.dat")).snapshot == original);
    }
    SECTION("Changed staged data with a valid checksum") {
        write_bytes(dir / "ModularFramework.dat.tmp",
                    encode({current, "ModularFramework", 1, data(original).at("ModularFramework")}));
        REQUIRE_THROWS(tx.replace_next());
    }
    SECTION("Changed final data with a valid checksum") {
        tx.replace_next();
        write_bytes(dir / "ExampleClient.dat", encode({current, "ExampleClient", 3, "client:other"}));
        REQUIRE_THROWS(tx.finish());
    }
    SECTION("Marker changed after replacement") {
        tx.replace_next();
        write_bytes(dir / "ModularFramework.pending", "different");
        REQUIRE_THROWS(tx.finish());
    }
    REQUIRE_THROWS(tx.native_unchanged());
    REQUIRE_THROWS(tx.finish());
    REQUIRE(fs::exists(dir / "ModularFramework.pending"));
    REQUIRE_THROWS(load_files(dir, current, pair_spec));
    REQUIRE_THROWS(load_files(dir, original, pair_spec));
}

TEST_CASE("Registration rejects invalid or conflicting file stems before creating a marker") {
    const auto dir = fixture();
    for (const auto* name :
         {"", "../sub", "name.dat", "eXaMpLeClient", "COM1", "lpt9", "Aux", "C:unsafe", "x ", "a\\x"}) {
        auto invalid = pair_spec;
        invalid.emplace(name, pair_spec.at("ExampleClient"));
        REQUIRE_THROWS(Transaction(dir, "test", "1", invalid));
    }
    auto invalid = pair_spec;
    invalid.at("ExampleClient").validate = {};
    REQUIRE_THROWS(Transaction(dir, "test", "1", invalid));
    invalid.erase("ModularFramework");
    REQUIRE_THROWS(Transaction(dir, "test", "1", invalid));
    REQUIRE(fs::is_empty(dir));
}

TEST_CASE("A framework-only slot works without a client and fails when the client is required") {
    const auto dir = fixture();
    auto spec = pair_spec;
    spec.erase("ExampleClient");
    auto payloads = data(original);
    payloads.erase("ExampleClient");
    Transaction tx(dir, original.slot, original.generation, spec);
    tx.native_saved(original.native, payloads);
    tx.replace_next();
    tx.finish();
    REQUIRE(load_files(dir, original, spec) == payloads);
    REQUIRE_THROWS(load_files(dir, original, pair_spec));
    REQUIRE_FALSE(fs::exists(dir / "ExampleClient.dat"));
}

TEST_CASE("Reader checks each envelope and payload before it returns any data") {
    const auto dir = fixture();
    save_pair(dir, original);
    SECTION("Mixed pair") {
        write_bytes(dir / "ExampleClient.dat", encode({current, "ExampleClient", 3, "client:2"}));
    }
    SECTION("Invalid payload") {
        write_bytes(dir / "ExampleClient.dat", encode({original, "ExampleClient", 3, "wrong"}));
    }
    SECTION("Wrong owner") {
        write_bytes(dir / "ExampleClient.dat", encode({original, "Other", 3, "client:1"}));
    }
    SECTION("Unknown version") {
        write_bytes(dir / "ExampleClient.dat", encode({original, "ExampleClient", 4, "client:1"}));
    }
    SECTION("Damaged equipment") {
        write_bytes(dir / "ModularFramework.dat", "");
    }
    SECTION("Damaged marker") {
        write_bytes(dir / "ModularFramework.pending", "");
    }
    REQUIRE_THROWS(load_files(dir, original, pair_spec));
}
} // namespace

TEST_CASE("Only the declared optional tail can be recovered after commit") {
    const Record record{current, "ExampleClient", 3, "client:headerABC"};
    const auto bytes = encode_segmented(record, 13);
    const auto boundary = bytes.size() - 3;
    REQUIRE(decode_segmented(bytes).record == record);
    REQUIRE_FALSE(decode_segmented(bytes).damaged);
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        auto bad = bytes;
        bad[i] ^= 1;
        if (i < boundary) {
            REQUIRE_THROWS_AS(decode_segmented(bad), std::invalid_argument);
            REQUIRE_THROWS_AS(decode_segmented(bytes.substr(0, i)), std::invalid_argument);
        } else {
            REQUIRE(decode_segmented(bad).damaged);
            REQUIRE(decode_segmented(bytes.substr(0, i)).damaged);
        }
    }
    REQUIRE_THROWS_AS(decode_segmented(bytes + "X"), std::invalid_argument);
    REQUIRE_THROWS_AS(encode_segmented(record, 0), std::invalid_argument);
    REQUIRE_THROWS_AS(encode_segmented(record, record.payload.size() + 1), std::invalid_argument);
    auto participants = pair_spec;
    auto& client = participants.at("ExampleClient");
    const auto dir = fixture();
    client.required_size = [](std::string_view) { return 13; };
    REQUIRE_THROWS_AS(Transaction(dir, current.slot, current.generation, participants),
                      std::invalid_argument);
    client.accept_damaged = [](std::string_view value) { return value == "client:headerAB"; };
    auto invalid = participants;
    invalid.at("ModularFramework") = client;
    REQUIRE_THROWS_AS(Transaction(dir, current.slot, current.generation, invalid), std::invalid_argument);
    auto inputs = data(current);
    inputs.at("ExampleClient") = record.payload;
    Transaction tx(dir, current.slot, current.generation, participants);
    tx.native_saved(current.native, inputs);
    tx.replace_next();
    tx.replace_next();
    tx.finish();
    REQUIRE(load_files(dir, current, participants) == inputs);
    const auto file = dir / "ExampleClient.dat";
    write_bytes(file, bytes.substr(0, bytes.size() - 1));
    REQUIRE(load_files(dir, current, participants).at("ExampleClient") == "client:headerAB");
    REQUIRE_THROWS_AS(load_files(dir, original, participants), std::invalid_argument);
    REQUIRE_THROWS_AS(load_files(dir, current, pair_spec), std::invalid_argument);
    write_bytes(file, bytes.substr(0, boundary));
    REQUIRE_THROWS_AS(load_files(dir, current, participants), std::invalid_argument);
    client.required_size = [](std::string_view) { return 12; };
    REQUIRE_THROWS_AS(load_files(dir, current, participants), std::invalid_argument);
    client.required_size = [](std::string_view) { return 13; };
    const auto second = fixture();
    Transaction interrupted(second, current.slot, current.generation, participants);
    interrupted.native_saved(current.native, inputs);
    write_bytes(second / "ExampleClient.dat.tmp", bytes.substr(0, bytes.size() - 1));
    REQUIRE_THROWS_AS(interrupted.replace_next(), std::invalid_argument);
    REQUIRE_THROWS_AS(load_files(second, current, participants), std::invalid_argument);
}

TEST_CASE("Inventory follows only one complete native save") {
    using namespace mbf::save;
    CHECK(numbered_autosave(L"autosave12"));
    CHECK_FALSE(numbered_autosave(L"autosave"));
    CHECK_FALSE(numbered_autosave(L"autosave1-copy"));
    const SlotMap before{{"manual", {1, 1, 1, 1}}, {"autosave1", {2, 2, 2, 2}}};
    auto after = before;
    CHECK_FALSE(written_slot(before, after));
    after["autosave1"] = {3, 3, 3, 2};
    CHECK_FALSE(written_slot(before, after));
    after["autosave1"] = {3, 3, 3, 3};
    REQUIRE(written_slot(before, after));
    CHECK(written_slot(before, after)->first == "autosave1");
    after["manual"] = {4, 4, 4, 4};
    CHECK_FALSE(written_slot(before, after));
    after = before;
    after["autosave2"] = {5, 5, 5, 5};
    REQUIRE(written_slot(before, after));
    CHECK(written_slot(before, after)->first == "autosave2");
}

TEST_CASE("Only the blank terrain template starts without a save folder") {
    using mbf::save::blank_template;
    CHECK(blank_template("terrainblank"));
    CHECK(blank_template("terrainblank/"));
    CHECK(blank_template("terrainblank\\"));
    CHECK_FALSE(blank_template("save/terrainblank"));
    CHECK_FALSE(blank_template("saved_last"));
    CHECK_FALSE(blank_template("terrainblank/other"));
    CHECK_FALSE(blank_template(""));
}

TEST_CASE("A map path is not player data") {
    using mbf::save::map_template;
    for (const auto* path : {"campaign_map", "campaign1", "terrain3", "terrain_svk",
                             "dlc2/terrains/terrain_asia", "dlc2\\terrains\\terrain_asia", "tutorial_map7",
                             "terrainblank", "saves/x", "../../workshop/content/784150/1/map", "maps/save"}) {
        CAPTURE(path);
        CHECK(map_template(path));
    }
    for (const auto* path :
         {"", "save", "save/x", "save\\x", "SAVE/x", "save_cloud/1 - a", "save_cloud\\1 - a",
          "save_terraineditor/1 - a", "saved_last", "terrain_reload", "terrain_reload/", "../x/save/y",
          "..\\x\\Save\\y", "media_soviet/save/x", "./media_soviet\\save\\x", "./save/x", "/save/x"}) {
        CAPTURE(path);
        CHECK_FALSE(map_template(path));
    }
}

TEST_CASE("Only the reload folder is recognized as the reload folder") {
    using mbf::save::reload_folder;
    CHECK(reload_folder("terrain_reload"));
    CHECK(reload_folder("terrain_reload/"));
    CHECK(reload_folder("terrain_reload\\"));
    CHECK_FALSE(reload_folder("terrain_reload//"));
    CHECK_FALSE(reload_folder("terrain_reload/other"));
    CHECK_FALSE(reload_folder("save/terrain_reload"));
    CHECK_FALSE(reload_folder("terrainblank"));
    CHECK_FALSE(reload_folder(""));
}

TEST_CASE("The kept inventory serves one load of the same files") {
    using mbf::save::ReloadSnapshot;
    ReloadSnapshot kept;
    CHECK_FALSE(kept.take(original));
    kept.store(original, "payload");
    CHECK(kept.take(original) == "payload");
    CHECK_FALSE(kept.take(original));
    kept.store(original, "payload");
    CHECK_FALSE(kept.take(current));
    CHECK_FALSE(kept.take(original));
    kept.store(original, "payload");
    CHECK_FALSE(kept.take({"other", original.native, original.generation}));
    kept.store(original, "payload");
    CHECK_FALSE(kept.take({original.slot, "other", original.generation}));
    kept.store(original, "payload");
    kept.clear();
    CHECK_FALSE(kept.take(original));
    kept.store(original, "payload");
    kept.store(current, "newer");
    CHECK(kept.take(current) == "newer");
    kept.store(original, "");
    CHECK_FALSE(kept.take(original));
}
