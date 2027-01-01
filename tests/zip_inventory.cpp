#include "zip_inventory.hpp"
#include "save_file_io.hpp"
#include "snapshot_files.hpp"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <fstream>
#include <miniz.h>
#include <vector>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace {
namespace fs = std::filesystem;
using namespace mbf::save;
using Entry = std::pair<std::string, std::string>;

struct Fixture {
    fs::path root, slot, extracted, archive;
    Fixture() {
        for (unsigned i = 0; i < 1000; ++i) {
            root = fs::path(MBF_FIXTURE_ROOT) /
                   ("zip-inventory-" + std::to_string(GetCurrentProcessId()) + "-" + std::to_string(i));
            if (fs::create_directory(root)) {
                slot = root / "slot";
                extracted = root / "extracted";
                archive = root / "save.zip";
                fs::create_directory(slot);
                fs::create_directory(extracted);
                for (auto name : {"header.bin", "buildings.bin", "buildings_game.bin", "vehicles.bin"})
                    write_new(slot / name, std::string("native ") + name);
                for (size_t n = 0; n < requiredAdditional; ++n)
                    write_new(slot / additionalFiles[n], "native additional " + std::to_string(n));
                write_new(slot / L"pipe.bin", "optional network");
                return;
            }
        }
        throw std::runtime_error("Cannot create ZIP fixture");
    }
    ~Fixture() {
        std::error_code error;
        fs::remove_all(root, error);
    }
    void extract_native() const {
        for (const auto& entry : fs::directory_iterator(slot)) {
            const auto name = entry.path().filename().string();
            if (!name.starts_with("ModularFramework."))
                fs::copy_file(entry.path(), extracted / entry.path().filename(),
                              fs::copy_options::overwrite_existing);
        }
    }
    std::vector<Entry> entries() const {
        std::vector<Entry> result;
        for (const auto& entry : fs::directory_iterator(slot))
            result.emplace_back(entry.path().filename().string(), read_file(entry.path()));
        return result;
    }
    void pack(const std::vector<Entry>& entries, int level = MZ_DEFAULT_COMPRESSION) const {
        mz_zip_archive zip{};
        REQUIRE(mz_zip_writer_init_file(&zip, archive.string().c_str(), 0));
        for (const auto& [name, data] : entries)
            REQUIRE(mz_zip_writer_add_mem(&zip, name.c_str(), data.data(), data.size(), level));
        REQUIRE(mz_zip_writer_finalize_archive(&zip));
        REQUIRE(mz_zip_writer_end(&zip));
    }
};

std::string image() {
    return encode_image({"MBFA1 0 0", "MBFP1\n", encode_equipment({})});
}
void omit(std::vector<Entry>& entries, const std::string& name) {
    std::erase_if(entries, [&](const auto& entry) { return entry.first == name; });
}
constexpr auto inventory = "ModularFramework.inventory";
constexpr auto snapshot = "ModularFramework.snapshot";

TEST_CASE("ZIP inventory round trips stored and deflated entries without file time identity") {
    Fixture fixture;
    const auto id = stage_zip_inventory(fixture.slot, image(), [] { return true; });
    fixture.extract_native();
    for (const int level : {0, -1}) {
        fixture.pack(fixture.entries(), level);
        CHECK_NOTHROW(verify_zip_inventory(fixture.archive, id));
        // ZIP extraction can give files different timestamps.
        for (const auto& entry : fs::directory_iterator(fixture.extracted))
            fs::last_write_time(entry.path(), fs::last_write_time(entry.path()) - std::chrono::hours(24));
        const auto loaded = read_zip_inventory(fixture.archive, fixture.extracted);
        CHECK(loaded.id == id);
        CHECK(encode_image(loaded.image) == image());
    }
}

TEST_CASE("Paused ZIP saves use fresh IDs even when native bytes are unchanged") {
    Fixture fixture;
    const auto first = stage_zip_inventory(fixture.slot, image(), [] { return true; });
    fixture.pack(fixture.entries());
    fixture.extract_native();
    const auto oldArchive = fixture.root / "old.zip";
    fs::copy_file(fixture.archive, oldArchive);
    fs::remove(fixture.slot / inventory);
    fs::remove(fixture.slot / snapshot);
    const auto second = stage_zip_inventory(fixture.slot, image(), [] { return true; });
    REQUIRE(first != second);
    fixture.pack(fixture.entries());
    const auto renamed = fixture.root / L"caf\u00e9-\u041c\u0438\u0440.zip";
    fs::rename(oldArchive, renamed);
    CHECK_NOTHROW(verify_zip_inventory(renamed, first));
    CHECK(read_zip_inventory(renamed, fixture.extracted).id == first);
    CHECK_THROWS(verify_zip_inventory(renamed, second));
    CHECK_THROWS(verify_zip_inventory(fixture.archive, first));
    CHECK(read_zip_inventory(fixture.archive, fixture.extracted).id == second);
}

TEST_CASE("ZIP inventory rejects missing, stale, ambiguous and damaged data") {
    Fixture fixture;
    const auto id = stage_zip_inventory(fixture.slot, image(), [] { return true; });
    fixture.extract_native();
    // Stale extracted companions must never supply missing archive members.
    fs::copy_file(fixture.slot / inventory, fixture.extracted / inventory);
    fs::copy_file(fixture.slot / snapshot, fixture.extracted / snapshot);
    auto entries = fixture.entries();
    SECTION("Missing inventory") {
        omit(entries, inventory);
    }
    SECTION("Missing snapshot") {
        omit(entries, snapshot);
    }
    SECTION("Both companions missing") {
        omit(entries, inventory);
        omit(entries, snapshot);
    }
    SECTION("Snapshot from another save with the same native files") {
        const auto other = stage_zip_inventory(fixture.slot, image(), [] { return true; });
        REQUIRE(other != id);
        omit(entries, snapshot);
        entries.emplace_back(snapshot, read_file(fixture.slot / snapshot));
    }
    SECTION("Duplicate inventory") {
        for (const auto& entry : fixture.entries())
            if (entry.first == inventory)
                entries.push_back(entry);
    }
    SECTION("Case ambiguous inventory") {
        for (const auto& entry : fixture.entries())
            if (entry.first == inventory)
                entries.emplace_back("modularframework.inventory", entry.second);
    }
    SECTION("Nested companion") {
        entries.emplace_back("nested/ModularFramework.inventory", "stale");
    }
    SECTION("Traversal") {
        entries.emplace_back("../ModularFramework.inventory", "stale");
    }
    SECTION("Pending marker") {
        entries.emplace_back("ModularFramework.saving", "pending");
    }
    SECTION("Temporary companion") {
        entries.emplace_back("ModularFramework.inventory.tmp", "partial");
    }
    SECTION("Corrupt inventory") {
        for (auto& entry : entries)
            if (entry.first == inventory)
                entry.second = "corrupt";
    }
    SECTION("Changed native archive member") {
        for (auto& entry : entries)
            if (entry.first == "header.bin")
                entry.second = "changed";
    }
    fixture.pack(entries);
    CHECK_THROWS(verify_zip_inventory(fixture.archive, id));
    CHECK_THROWS(read_zip_inventory(fixture.archive, fixture.extracted));
}

TEST_CASE("ZIP inventory rejects changed extracted native files and optional networks") {
    Fixture fixture;
    const auto id = stage_zip_inventory(fixture.slot, image(), [] { return true; });
    fixture.pack(fixture.entries());
    fixture.extract_native();
    REQUIRE_NOTHROW(verify_zip_inventory(fixture.archive, id));
    SECTION("Changed native file") {
        std::ofstream(fixture.extracted / "header.bin") << "changed";
    }
    SECTION("Changed optional network") {
        std::ofstream(fixture.extracted / "pipe.bin") << "changed";
    }
    SECTION("Missing optional network") {
        fs::remove(fixture.extracted / "pipe.bin");
    }
    SECTION("Unexpected optional network") {
        write_new(fixture.extracted / "conveyor.bin", "stale");
    }
    CHECK_THROWS(read_zip_inventory(fixture.archive, fixture.extracted));
}

TEST_CASE("ZIP staging refuses an invalid or stale capture") {
    Fixture fixture;
    SECTION("Invalid image") {
        CHECK_THROWS(stage_zip_inventory(fixture.slot, "invalid", [] { return true; }));
    }
    SECTION("Current session changed") {
        CHECK_THROWS(stage_zip_inventory(fixture.slot, image(), [] { return false; }));
    }
}
TEST_CASE("ZIP staging cleanup removes only framework files from terrain_reload") {
    Fixture fixture;
    const auto scratch = fixture.root / "terrain_reload";
    fs::create_directory(scratch);
    const std::vector<std::string> files{inventory, snapshot, "ModularFramework.saving",
                                         "ModularFramework.inventory.tmp", "ModularFramework.snapshot.tmp"};
    for (const auto& name : files)
        write_new(scratch / name, "stale");
    write_new(scratch / "header.bin", "native");
    write_new(scratch / "OtherMod.inventory", "other mod");
    write_new(fixture.slot / inventory, "keep");
    CHECK_THROWS(clear_zip_staging(fixture.slot));
    CHECK(read_file(fixture.slot / inventory) == "keep");
    REQUIRE_NOTHROW(clear_zip_staging(scratch));
    for (const auto& name : files)
        CHECK_FALSE(fs::exists(scratch / name));
    CHECK(read_file(scratch / "header.bin") == "native");
    CHECK(read_file(scratch / "OtherMod.inventory") == "other mod");
}

TEST_CASE("Folder and ZIP inventory evidence cannot cross domains") {
    Fixture fixture;
    const auto zipId = stage_zip_inventory(fixture.slot, image(), [] { return true; });
    fixture.pack(fixture.entries());
    fixture.extract_native();
    CHECK_NOTHROW(verify_zip_inventory(fixture.archive, zipId));
    CHECK_THROWS(read_inventory(fixture.slot, fingerprint(fixture.slot)));
    fs::remove(fixture.slot / inventory);
    fs::remove(fixture.slot / snapshot);
    const auto folderId =
        publish_inventory(fixture.slot, fingerprint(fixture.slot), image(), [] { return true; });
    REQUIRE(read_inventory(fixture.slot, fingerprint(fixture.slot)));
    fixture.pack(fixture.entries());
    CHECK_THROWS(verify_zip_inventory(fixture.archive, folderId));
    CHECK_THROWS(read_zip_inventory(fixture.archive, fixture.extracted));
}

TEST_CASE("ZIP staging reports a late session change") {
    Fixture fixture;
    unsigned checks = 0;
    CHECK_THROWS(stage_zip_inventory(fixture.slot, image(), [&] { return ++checks < 3; }));
    CHECK(checks == 3);
}

TEST_CASE("ZIP reader rejects a truncated archive") {
    Fixture fixture;
    const auto id = stage_zip_inventory(fixture.slot, image(), [] { return true; });
    fixture.pack(fixture.entries());
    fixture.extract_native();
    REQUIRE_NOTHROW(verify_zip_inventory(fixture.archive, id));
    fs::resize_file(fixture.archive, fs::file_size(fixture.archive) / 2);
    CHECK_THROWS(verify_zip_inventory(fixture.archive, id));
    CHECK_THROWS(read_zip_inventory(fixture.archive, fixture.extracted));
}
} // namespace
