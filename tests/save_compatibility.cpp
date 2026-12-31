#include "effects.hpp"
#include "equipment.hpp"
#include "grid.hpp"
#include "instance_identity.hpp"
#include "inventory_file.hpp"
#include "save_file_io.hpp"
#include "snapshot_files.hpp"
#include <catch2/catch_test_macros.hpp>
#include <charconv>
#include <chrono>
#include <mbf/buildings.h>
#include <mbf/effects.h>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace {
namespace fs = std::filesystem;
using namespace mbf;
using namespace mbf::save;
const Snapshot nativeSave{"first", "digest", "1-2-3-4-"};
const auto inventoryFile = "ModularFramework.inventory";
const auto marker = "ModularFramework.snapshot";
struct Slot {
    fs::path dir;
    Slot() {
        for (unsigned i = 0; i < 1000; ++i) {
            dir = fs::path(MBF_FIXTURE_ROOT) /
                  ("inventory-" + std::to_string(GetCurrentProcessId()) + "-" + std::to_string(i));
            if (fs::create_directory(dir)) {
                for (auto name : additionalFiles)
                    write_new(dir / name, "synthetic");
                return;
            }
        }
        throw std::runtime_error("Cannot make fixture directory");
    }
    ~Slot() {
        std::error_code error;
        fs::remove_all(dir, error);
    }
};
std::string bytes(std::string_view input) {
    std::string data;
    while (!input.empty()) {
        REQUIRE(input.size() >= 2);
        unsigned value{};
        const auto result = std::from_chars(input.data(), input.data() + 2, value, 16);
        REQUIRE(result.ptr == input.data() + 2);
        data.push_back(static_cast<char>(value));
        input.remove_prefix(2);
    }
    return data;
}
// Independent MWF1 fixture with three empty work sections.
std::string development_image() {
    return bytes("4d5746310600000009000000696e7374616e6365730100000001000000290000004d424641312031"
                 "20310a6d696c6c7c33317c347c313036353335333231367c307c307c307c3023310a05000000706f"
                 "7274730100000001000000060000004d424650310a0900000065717569706d656e74010000000100"
                 "00008c000000494e5631010000001e0000006d696c6c7c33317c347c313036353335333231367c30"
                 "7c307c307c3023310c0000000000000001000000070000000000000009000000746573743a6d696c"
                 "6c09000000746573743a6c696e6501000000050000004472697665000000000000e83f0700000073"
                 "6c6f74313a32080000006f6c64206461746101000000f446b1130b000000636f6e6e656374696f6e"
                 "730100000001000000000000000b0000006d61696e74656e616e6365010000000100000000000000"
                 "060000006f726465727301000000010000000000000084f9ab9c");
}
std::string publish(const Slot& slot) {
    return publish_inventory(slot.dir, nativeSave, development_image(), [] { return true; });
}

TEST_CASE("The development inventory matches the fixed image and follows a renumbered building") {
    Slot next;
    const auto data = decode_image(development_image());
    const auto& api = equipment_service();
    constexpr char package[] =
        R"({"version":1,"equipment":[{"id":"test:mill","category":"test:line","slots":1}]})";
    REQUIRE(effect_service().loadEquipment("test", package, sizeof(package) - 1) == MBF_OK);
    const MbfBuildingGroup group{"test:line", "Line", 4, 0, nullptr};
    const MbfBuildingProfile spec{sizeof(spec), 31, "mill", 1, &group};
    const MbfGridPart part{"test:mill", "Drive", "Mill", nullptr, 4};
    REQUIRE(mbfGrid(&api)->configure(&spec, &part, 1, nullptr) == MBF_OK);
    grid::clear();
    const grid::Site site{"mill", 0, 0};
    const std::string key = "mill|31|4|1065353216|0|0|0|0", changed = "mill|31|9|1065353216|0|0|0|0";
    InstanceTable instances;
    const InstanceTable::Live before{{key, 100}};
    const auto mapping = instances.restore(data.instances, before);
    const grid::Anchors first{{site, mapping.at(key + "#1")}};
    grid::restore(data.equipment, first, {}, mapping);
    const auto image = encode_image({instances.capture(before), "MBFP1\n", grid::capture(first)});
    REQUIRE(image == development_image());
    const auto id = publish_inventory(next.dir, nativeSave, image, [] { return true; });
    grid::clear();
    instances.clear();
    const auto restored = read_inventory(next.dir, nativeSave);
    REQUIRE(restored);
    CHECK(restored->id == id);
    const auto remap = instances.restore(restored->image.instances, {{changed, 200}});
    const grid::Anchors second{{site, changed + "#1"}};
    grid::restore(restored->image.equipment, second, {}, remap);
    const auto saved = decode_equipment(grid::capture(second));
    const auto& inventory = saved.at(changed + "#1");
    CHECK(inventory.last_serial() == 12);
    CHECK(inventory.records() ==
          std::vector<Installed>{{7, "test:mill", "test:line", 1, "Drive", .75, "slot1:2", "old data"}});
    grid::clear();
}

TEST_CASE("A healthy overwrite checks only framework files and can retry interrupted writes") {
    Slot slot;
    for (auto file : {"header.bin", "buildings.bin", "buildings_game.bin", "vehicles.bin", "other-mod.dat"})
        write_new(slot.dir / file, "old");
    CHECK_FALSE(inspect_overwrite(slot.dir));
    const auto old =
        publish_inventory(slot.dir, fingerprint(slot.dir), development_image(), [] { return true; });
    CHECK_FALSE(inspect_overwrite(slot.dir));
    auto expected = SaveIssue::damaged;
    SECTION("Older development version") {
        auto record = decode(read_file(slot.dir / inventoryFile));
        record.version = 2;
        fs::remove(slot.dir / inventoryFile);
        write_new(slot.dir / inventoryFile, encode(record));
        expected = SaveIssue::incompatible;
    }
    SECTION("Damaged inventory") {
        fs::remove(slot.dir / inventoryFile);
        write_new(slot.dir / inventoryFile, "bad");
    }
    SECTION("Empty native tail file can be replaced") {
        const auto file = slot.dir / additionalFiles.front();
        fs::remove(file);
        write_new(file, "");
        CHECK_THROWS(additional_times(slot.dir));
        CHECK(additional_times(slot.dir, true).front() != 0);
        const auto before = inspect_overwrite(slot.dir);
        REQUIRE(before);
        const auto started = begin_inventory(slot.dir);
        fs::remove(file);
        write_new(file, "filled");
        const auto token = claim_overwrite(slot.dir, *before, started);
        CHECK_THROWS(publish_inventory(
            slot.dir, fingerprint(slot.dir), development_image(), [] { return false; }, token));
        CHECK_THROWS(read_inventory(slot.dir, fingerprint(slot.dir)));
        expected = SaveIssue::interrupted;
    }
    SECTION("Missing snapshot") {
        fs::remove(slot.dir / marker);
    }
    SECTION("Mismatched native save") {
        fs::remove(slot.dir / "header.bin");
        write_new(slot.dir / "header.bin", "different");
    }
    SECTION("Interrupted before inventory replacement") {
        expected = SaveIssue::interrupted;
        write_new(slot.dir / "ModularFramework.snapshot.tmp", "unfinished");
    }
    SECTION("First save interrupted before either companion existed") {
        expected = SaveIssue::interrupted;
        fs::remove(slot.dir / inventoryFile);
        fs::remove(slot.dir / marker);
        write_new(slot.dir / "ModularFramework.saving", "stale");
    }
    SECTION("Changed evidence prevents takeover") {
        const auto token = begin_inventory(slot.dir);
        const auto before = inspect_overwrite(slot.dir);
        REQUIRE(before);
        fs::remove(slot.dir / "ModularFramework.saving");
        write_new(slot.dir / "ModularFramework.saving", "different");
        CHECK_THROWS(claim_overwrite(slot.dir, *before));
        CHECK(before->files.at("ModularFramework.saving") == token);
        CHECK(read_file(slot.dir / "ModularFramework.saving") == "different");
        return;
    }
    SECTION("An unexpected staged file blocks replacement") {
        const auto token = begin_inventory(slot.dir);
        const auto before = inspect_overwrite(slot.dir);
        REQUIRE(before);
        write_new(slot.dir / "ModularFramework.snapshot.tmp", "changed");
        CHECK_THROWS(claim_overwrite(slot.dir, *before));
        CHECK(read_file(slot.dir / "ModularFramework.saving") == token);
        CHECK(read_file(slot.dir / "ModularFramework.snapshot.tmp") == "changed");
        return;
    }
    SECTION("A directory cannot be a temporary inventory") {
        const auto token = begin_inventory(slot.dir);
        fs::create_directory(slot.dir / "ModularFramework.inventory.tmp");
        CHECK_THROWS(inspect_overwrite(slot.dir));
        CHECK(read_file(slot.dir / "ModularFramework.saving") == token);
        return;
    }
    SECTION("An interruption while changing the token is retryable") {
        expected = SaveIssue::interrupted;
        write_new(slot.dir / "ModularFramework.saving", "");
        write_new(slot.dir / "ModularFramework.snapshot.tmp", "unfinished token");
        write_new(slot.dir / "ModularFramework.inventory.tmp", "unfinished data");
    }
    CHECK_THROWS(read_inventory(slot.dir, fingerprint(slot.dir)));
    const auto before = inspect_overwrite(slot.dir);
    REQUIRE(before);
    CHECK(before->issue == expected);
    CHECK_FALSE(before->files.contains("other-mod.dat"));
    CHECK_FALSE(before->files.contains("header.bin"));
    const auto started = expected == SaveIssue::interrupted ? std::string{} : begin_inventory(slot.dir);
    const auto token = claim_overwrite(slot.dir, *before, started);
    CHECK(token != old);
    CHECK_THROWS(read_inventory(slot.dir, fingerprint(slot.dir)));
    CHECK(publish_inventory(
              slot.dir, fingerprint(slot.dir), development_image(), [] { return true; }, token) == token);
    CHECK(read_inventory(slot.dir, fingerprint(slot.dir))->id == token);
    CHECK(read_file(slot.dir / "other-mod.dat") == "old");
    CHECK_FALSE(fs::exists(slot.dir / "ModularFramework.saving"));
    CHECK_FALSE(fs::exists(slot.dir / "ModularFramework.inventory.tmp"));
    CHECK_FALSE(fs::exists(slot.dir / "ModularFramework.snapshot.tmp"));
}

TEST_CASE("Development saves keep maintenance separate from orders and reject unknown sections") {
    Slot slot;
    auto image = decode_image(development_image());
    image.maintenance = "MBFM1 1\ntest:line 0.25 0 0 - mill|31|4|1065353216|0|0|0|0#1\n";
    grid::validate_sections(image);
    auto malformed = image;
    malformed.maintenance += "trailing line\n";
    CHECK_THROWS(grid::validate_sections(malformed));
    malformed = image;
    malformed.orders = "MBFO1 100001\n";
    CHECK_THROWS(grid::validate_sections(malformed));
    malformed = image;
    malformed.connections = "MBFL1 100001\n";
    CHECK_THROWS(grid::validate_sections(malformed));
    const auto encoded = encode_image(image);
    const auto id = publish_inventory(slot.dir, nativeSave, encoded, [] { return true; });
    CHECK(decode(read_file(slot.dir / inventoryFile)).version == 1);
    CHECK(read_inventory(slot.dir, nativeSave)->image == image);
    image.maintenance[4] = '9';
    CHECK_THROWS_AS(publish_inventory(slot.dir, nativeSave, encode_image(image), [] { return true; }),
                    UnsupportedFormat);
    CHECK(read_inventory(slot.dir, nativeSave)->id == id);
    auto downgraded = decode(read_file(slot.dir / marker));
    downgraded.version = 1;
    downgraded.payload.resize(4);
    fs::remove(slot.dir / marker);
    write_new(slot.dir / marker, encode(downgraded));
    CHECK_THROWS(read_inventory(slot.dir, nativeSave));
}

TEST_CASE("Only an unmarked folder permits an explicit first use") {
    Slot slot;
    CHECK_FALSE(has_inventory_files(slot.dir));
    CHECK_FALSE(read_inventory(slot.dir, nativeSave));
    const auto id = publish(slot);
    CHECK(id.size() == 32);
    CHECK(has_inventory_files(slot.dir));
    SECTION("Lost inventory") {
        fs::remove(slot.dir / inventoryFile);
    }
    SECTION("Lost marker") {
        fs::remove(slot.dir / marker);
    }
    SECTION("Interrupted marker") {
        write_new(slot.dir / "ModularFramework.snapshot.tmp", "");
    }
    SECTION("Interrupted inventory") {
        write_new(slot.dir / "ModularFramework.inventory.tmp", "");
    }
    SECTION("Bad checksum") {
        auto changed = read_file(slot.dir / inventoryFile);
        changed.back() ^= 1;
        fs::remove(slot.dir / inventoryFile);
        write_new(slot.dir / inventoryFile, changed);
    }
    SECTION("Recomputed CRC with a different payload") {
        auto changed = decode(read_file(slot.dir / inventoryFile));
        auto image = decode_image(changed.payload);
        image.ports += "changed";
        changed.payload = encode_image(image);
        fs::remove(slot.dir / inventoryFile);
        write_new(slot.dir / inventoryFile, encode(changed));
    }
    REQUIRE_THROWS(read_inventory(slot.dir, nativeSave));
}
TEST_CASE("One ID per save even at a paused clock, including copies and renamed slots") {
    Slot slot, copy;
    const auto a = publish(slot);
    fs::copy_file(slot.dir / marker, copy.dir / marker);
    fs::copy_file(slot.dir / inventoryFile, copy.dir / inventoryFile);
    const auto b = publish(slot);
    REQUIRE(a != b);
    CHECK(read_inventory(slot.dir, nativeSave)->id == b);
    CHECK(read_inventory(copy.dir, {"copy", "digest", "other time"})->id == a);
    CHECK_THROWS_AS(read_inventory(copy.dir, {"copy", "different", "1-2-3-4-"}), SnapshotMismatch);
    fs::copy_file(slot.dir / marker, copy.dir / marker, fs::copy_options::overwrite_existing);
    REQUIRE_THROWS(read_inventory(copy.dir, nativeSave));
}

TEST_CASE("Retired order sections cannot overwrite a current save") {
    Slot slot;
    const auto id = publish(slot);
    for (const auto* tag : {"MBFI1 ", "MBFI2 ", "MBFI3 ", "MBFI4 ", "MBFC1 ", "MBFC2 "}) {
        auto image = decode_image(development_image());
        auto& section = std::string_view(tag).starts_with("MBFC") ? image.connections : image.orders;
        section = tag;
        CHECK_THROWS_AS(publish_inventory(slot.dir, nativeSave, encode_image(image), [] { return true; }),
                        UnsupportedFormat);
        REQUIRE(read_inventory(slot.dir, nativeSave)->id == id);
    }
}

TEST_CASE("Previous development files cannot load as version 1") {
    Slot slot;
    publish(slot);
    for (auto version : {2u, 3u, 99u}) {
        auto record = decode(read_file(slot.dir / inventoryFile));
        record.version = version;
        fs::remove(slot.dir / inventoryFile);
        write_new(slot.dir / inventoryFile, encode(record));
        CHECK_THROWS_AS(read_inventory(slot.dir, nativeSave), UnsupportedFormat);
    }
    // The retired version 1 stored bare equipment without a matching snapshot.
    fs::remove(slot.dir / marker);
    fs::remove(slot.dir / inventoryFile);
    write_new(slot.dir / inventoryFile, encode({nativeSave, "mbf.grid", 1, encode_equipment({})}));
    CHECK_THROWS_AS(read_inventory(slot.dir, nativeSave), UnsupportedFormat);
    CHECK(has_inventory_files(slot.dir));
    CHECK_THROWS(encode_image({"", "MBFP1\n", "equipment"}));
    CHECK_THROWS(encode_image({"MBFA1 0 0\n", "", "equipment"}));
    CHECK_THROWS(decode_image(encode_equipment({})));
    auto damaged = development_image();
    damaged.pop_back();
    CHECK_THROWS(decode_image(damaged));
}
TEST_CASE("An interruption before either replacement prevents a mixed restore") {
    Slot slot;
    publish(slot);
    const auto previous = read_file(slot.dir / inventoryFile);
    int reads{};
    int failAt = 1;
    SECTION("Before the first replacement") {
        failAt = 1;
    }
    SECTION("Between replacements") {
        failAt = 2;
    }
    const auto image = development_image();
    CHECK_THROWS(publish_inventory(slot.dir, nativeSave, image, [&] { return ++reads != failAt; }));
    CHECK(previous == read_file(slot.dir / inventoryFile));
    CHECK_THROWS(read_inventory(slot.dir, nativeSave));
    CHECK_THROWS(publish(slot));
}

TEST_CASE("Every recorded native file contributes to the marker independently of its date") {
    Slot slot;
    const auto id = publish(slot);
    for (auto name : additionalFiles) {
        const auto file = slot.dir / name;
        CAPTURE(file);
        const auto time = fs::last_write_time(file);
        REQUIRE(fs::remove(file));
        CHECK_THROWS(read_inventory(slot.dir, nativeSave));
        write_new(file, "different");
        fs::last_write_time(file, time);
        CHECK_THROWS_AS(read_inventory(slot.dir, nativeSave), SnapshotMismatch);
        fs::remove(file);
        write_new(file, "synthetic");
        fs::last_write_time(file, time);
        CHECK(read_inventory(slot.dir, nativeSave)->id == id);
    }
}

TEST_CASE("An older complete pair cannot replace a newer save in the same folder with identical bytes") {
    Slot slot;
    const auto originalId = publish(slot);
    const auto bytes = read_file(slot.dir / inventoryFile), stamp = read_file(slot.dir / marker);
    const Snapshot next{"first", "digest", "5-6-7-8-"};
    const auto nextId = publish_inventory(slot.dir, next, development_image(), [] { return true; });
    REQUIRE(nextId != originalId);
    REQUIRE(read_inventory(slot.dir, next)->id == nextId);
    fs::remove(slot.dir / marker);
    fs::remove(slot.dir / inventoryFile);
    write_new(slot.dir / inventoryFile, bytes);
    write_new(slot.dir / marker, stamp);
    CHECK_THROWS_AS(read_inventory(slot.dir, next), SnapshotMismatch);
    const auto file = slot.dir / additionalFiles.front();
    fs::last_write_time(file, fs::last_write_time(file) + std::chrono::seconds(3));
    CHECK_THROWS_AS(read_inventory(slot.dir, nativeSave), SnapshotMismatch);
}

TEST_CASE("The native write must reach the end of the folder save") {
    AdditionalTimes before{}, after{};
    before.fill(5);
    after.fill(6);
    CHECK(complete_write(before, after));
    for (size_t i = 0; i < after.size(); ++i) {
        after[i] = 5;
        CHECK_FALSE(complete_write(before, after));
        after[i] = 0;
        CHECK_FALSE(complete_write(before, after));
        before[i] = 0;
        CHECK(complete_write(before, after) == (i >= requiredAdditional));
        after[i] = 6;
    }
}

TEST_CASE("A new directory needs no advance file. Network evidence records absence as well as presence") {
    Slot slot;
    const auto fresh = slot.dir / "new";
    CHECK(begin_inventory(fresh).empty());
    CHECK_FALSE(fs::exists(fresh));
    for (size_t i = requiredAdditional; i < additionalFiles.size(); ++i)
        fs::remove(slot.dir / additionalFiles[i]);
    const auto id = publish(slot);
    CHECK(read_inventory(slot.dir, nativeSave)->id == id);
    write_new(slot.dir / additionalFiles.back(), "new network");
    CHECK_THROWS_AS(read_inventory(slot.dir, nativeSave), SnapshotMismatch);
}

TEST_CASE("A marker from an unknown version cannot downgrade to the old checks") {
    Slot slot;
    publish(slot);
    auto unknown = decode(read_file(slot.dir / marker));
    REQUIRE(unknown.version == 1);
    unknown.version = 3;
    fs::remove(slot.dir / marker);
    write_new(slot.dir / marker, encode(unknown));
    CHECK_THROWS(read_inventory(slot.dir, nativeSave));
}

TEST_CASE("An interrupted native save blocks a still matching pair until commit") {
    Slot slot;
    const auto oldId = publish(slot);
    const auto token = begin_inventory(slot.dir);
    REQUIRE(!token.empty());
    CHECK_THROWS(read_inventory(slot.dir, nativeSave));
    CHECK_THROWS(begin_inventory(slot.dir));
    CHECK_THROWS(finish_inventory(slot.dir, "wrong token"));
    CHECK_THROWS(publish(slot));
    SECTION("No change to the original folder") {
        finish_inventory(slot.dir, token);
        CHECK(read_inventory(slot.dir, nativeSave)->id == oldId);
    }
    SECTION("Same paused clock, new successful overwrite") {
        CHECK(publish_inventory(
                  slot.dir, nativeSave, development_image(), [] { return true; }, token) == token);
        REQUIRE(read_inventory(slot.dir, nativeSave)->id == token);
        CHECK_FALSE(fs::exists(slot.dir / "ModularFramework.saving"));
    }
    SECTION("A lost marker blocks publication") {
        fs::remove(slot.dir / "ModularFramework.saving");
        CHECK_THROWS(publish_inventory(
            slot.dir, nativeSave, development_image(), [] { return true; }, token));
        CHECK(read_inventory(slot.dir, nativeSave)->id == oldId);
    }
    SECTION("No old files are left after the interruption") {
        fs::remove(slot.dir / marker);
        fs::remove(slot.dir / inventoryFile);
        CHECK_THROWS(read_inventory(slot.dir, nativeSave));
        CHECK_THROWS(has_inventory_files(slot.dir));
    }
    SECTION("An interruption after the last replacement still blocks the load") {
        int calls{};
        CHECK_THROWS(publish_inventory(
            slot.dir, nativeSave, development_image(), [&] { return ++calls != 3; }, token));
        CHECK_THROWS(read_inventory(slot.dir, nativeSave));
    }
}
} // namespace
