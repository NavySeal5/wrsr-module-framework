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
// Fixed vectors, independent of the current writer. One drive at cell 2 with serial 7.
// The native file digest and time string are synthetic.
std::string old_file() {
    return bytes("4d4246310500000066697273740600000064696765737408000000312d322d332d342d080000006d62"
                 "662e677269640100000080000000494e5631010000001c0000006d696c6c7c33317c347c3130363533"
                 "35333231367c307c307c307c300c000000000000000100000007000000000000000900000074657374"
                 "3a6d696c6c09000000746573743a6c696e6501000000050000004472697665000000000000e83f0100"
                 "000032080000006f6c6420646174612b6f4ea31345c58a");
}
std::string upgraded_image() {
    return bytes("4d574632290000004d42464131203120310a6d696c6c7c33317c347c313036353335333231367c307c"
                 "307c307c3023310a060000004d424650310a88000000494e5631010000001e0000006d696c6c7c3331"
                 "7c347c313036353335333231367c307c307c307c3023310c0000000000000001000000070000000000"
                 "000009000000746573743a6d696c6c09000000746573743a6c696e6501000000050000004472697665"
                 "000000000000e83f07000000736c6f74313a32080000006f6c642064617461d1407025d07b40eb");
}
std::string publish(const Slot& slot) {
    return publish_inventory(slot.dir, nativeSave, upgraded_image(), [] { return true; });
}

TEST_CASE("A 0.4.1 inventory upgrades on the next save and follows a renumbered building") {
    Slot old, next;
    write_new(old.dir / inventoryFile, old_file());
    const auto legacy = read_inventory(old.dir, nativeSave);
    REQUIRE(legacy);
    CHECK(legacy->id.empty());
    CHECK(legacy->image.ports.empty());
    CHECK(legacy->image.instances.empty());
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
    const auto mapping = instances.restore(legacy->image.instances, before);
    const grid::Anchors first{{site, mapping.at(key)}};
    grid::restore(legacy->image.equipment, first, {}, mapping);
    const auto image = encode_image({instances.capture(before), "MBFP1\n", grid::capture(first)});
    REQUIRE(image == upgraded_image());
    const auto id = publish_inventory(next.dir, nativeSave, image, [] { return true; });
    CHECK(read_file(old.dir / inventoryFile) == old_file());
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
    SECTION("Old inventory with current marker") {
        fs::remove(slot.dir / inventoryFile);
        write_new(slot.dir / inventoryFile, old_file());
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

TEST_CASE("Unknown versions, incomplete sections and altered legacy snapshots are refused") {
    Slot slot;
    write_new(slot.dir / inventoryFile, old_file());
    CHECK_THROWS_AS(read_inventory(slot.dir, {"copy", "digest", "1-2-3-4-"}), SnapshotMismatch);
    CHECK_THROWS_AS(read_inventory(slot.dir, {"first", "digest", "2-2-3-4-"}), SnapshotMismatch);
    auto record = decode(old_file());
    record.version = 3;
    fs::remove(slot.dir / inventoryFile);
    write_new(slot.dir / inventoryFile, encode(record));
    CHECK_THROWS(read_inventory(slot.dir, nativeSave));
    CHECK_THROWS(encode_image({"", "MBFP1\n", "equipment"}));
    CHECK_THROWS(encode_image({"MBFA1 0 0\n", "", "equipment"}));
    CHECK_THROWS(decode_image(record.payload));
    auto damaged = upgraded_image();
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
    const auto image = upgraded_image();
    CHECK_THROWS(publish_inventory(slot.dir, nativeSave, image, [&] { return ++reads != failAt; }));
    CHECK(previous == read_file(slot.dir / inventoryFile));
    CHECK_THROWS(read_inventory(slot.dir, nativeSave));
    CHECK_THROWS(publish(slot));
}

TEST_CASE("A 0.5.0 pair has a version 1 marker and needs no extended data") {
    Slot slot;
    const auto image = upgraded_image();
    const Snapshot old{"first", "digest", "11111111111111111111111111111111"};
    const auto bytes050 = encode({old, "mbf.grid", 2, image});
    write_new(slot.dir / inventoryFile, bytes050);
    write_new(slot.dir / marker, encode({old, "mbf.snapshot", 1, bytes050.substr(bytes050.size() - 4)}));
    for (auto name : additionalFiles)
        fs::remove(slot.dir / name);
    const auto data = read_inventory(slot.dir, {"renamed", "digest", "changed"});
    REQUIRE(data);
    CHECK(data->id == old.generation);
    CHECK(data->image == decode_image(image));
    CHECK_THROWS_AS(read_inventory(slot.dir, {"renamed", "other", "changed"}), SnapshotMismatch);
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
    const auto nextId = publish_inventory(slot.dir, next, upgraded_image(), [] { return true; });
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
    REQUIRE(unknown.version == 2);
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
                  slot.dir, nativeSave, upgraded_image(), [] { return true; }, token) == token);
        REQUIRE(read_inventory(slot.dir, nativeSave)->id == token);
        CHECK_FALSE(fs::exists(slot.dir / "ModularFramework.saving"));
    }
    SECTION("A lost marker blocks publication") {
        fs::remove(slot.dir / "ModularFramework.saving");
        CHECK_THROWS(publish_inventory(
            slot.dir, nativeSave, upgraded_image(), [] { return true; }, token));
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
            slot.dir, nativeSave, upgraded_image(), [&] { return ++calls != 3; }, token));
        CHECK_THROWS(read_inventory(slot.dir, nativeSave));
    }
}
} // namespace
