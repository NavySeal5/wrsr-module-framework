#include "inventory_file.hpp"
#include "save_file_io.hpp"
#include "snapshot_files.hpp"
#include <array>
#include <bit>
#include <system_error>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <objbase.h>
#include <windows.h>

namespace mbf::save {
namespace {
namespace fs = std::filesystem;
constexpr auto intent = L"ModularFramework.saving";
constexpr auto inventory = L"ModularFramework.inventory";
constexpr auto marker = L"ModularFramework.snapshot";
constexpr auto stagedInventory = L"ModularFramework.inventory.tmp";
constexpr auto stagedMarker = L"ModularFramework.snapshot.tmp";

void check(bool valid, const char* message) {
    if (!valid)
        throw std::invalid_argument(message);
}
bool present(const fs::path& path) {
    const auto flags = GetFileAttributesW(path.c_str());
    if (flags != INVALID_FILE_ATTRIBUTES) {
        check(!(flags & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)), "Invalid inventory path");
        return true;
    }
    const auto error = GetLastError();
    if (error != ERROR_FILE_NOT_FOUND)
        throw std::system_error(static_cast<int>(error), std::system_category(), "Check inventory path");
    return false;
}
void check_folder(const fs::path& dir) {
    const auto flags = GetFileAttributesW(dir.c_str());
    check(flags != INVALID_FILE_ATTRIBUTES && (flags & FILE_ATTRIBUTE_DIRECTORY) &&
              !(flags & FILE_ATTRIBUTE_REPARSE_POINT),
          "Invalid save folder");
}
void check_directory(const fs::path& dir, const std::string& token = {}) {
    check_folder(dir);
    if (token.empty()) {
        if (present(dir / intent))
            throw InterruptedSave("Interrupted native save");
    } else
        check(read_file(dir / intent) == token, "Changed native save marker");
    if (present(dir / stagedInventory) || present(dir / stagedMarker))
        throw InterruptedSave("Interrupted inventory save");
}
constexpr std::string_view hex = "0123456789abcdef";
std::string new_id() {
    GUID id{};
    check(SUCCEEDED(CoCreateGuid(&id)), "Cannot create save ID");
    std::string result;
    for (const auto b : std::bit_cast<std::array<unsigned char, 16>>(id)) {
        result += hex[b >> 4];
        result += hex[b & 15];
    }
    return result;
}
// The outer record ends with the CRC of all its preceding bytes.
std::string inventory_crc(const std::string& bytes) {
    return bytes.substr(bytes.size() - 4);
}
void replace(const fs::path& from, const fs::path& to) {
    if (!MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        throw std::system_error(static_cast<int>(GetLastError()), std::system_category(),
                                "Replace inventory file");
}
} // namespace

std::optional<Overwrite> inspect_overwrite(const fs::path& dir) {
    if (!fs::exists(dir))
        return std::nullopt;
    check_folder(dir);
    Overwrite before;
    before.path = dir;
    try {
        if (!has_inventory_files(dir))
            return std::nullopt;
        check(read_inventory(dir, fingerprint(dir)).has_value(), "Inventory disappeared");
        return std::nullopt;
    } catch (const std::system_error&) {
        throw;
    } catch (const InterruptedSave&) {
        before.issue = SaveIssue::interrupted;
    } catch (const UnsupportedFormat&) {
        before.issue = SaveIssue::incompatible;
    } catch (const std::invalid_argument&) {
        before.issue = SaveIssue::damaged;
    } catch (const std::runtime_error&) {
        before.issue = SaveIssue::damaged;
    }
    for (const auto* name : {intent, stagedInventory, stagedMarker, inventory, marker})
        if (present(dir / name))
            before.files.emplace(name, read_file(dir / name));
    check(!before.files.empty(), "Missing overwrite evidence");
    return before;
}

std::string claim_overwrite(const fs::path& dir, const Overwrite& before, const std::string& started) {
    check_folder(dir);
    check(dir == before.path && !before.files.empty(), "Wrong overwrite destination");
    for (const auto* name : {intent, stagedInventory, stagedMarker, inventory, marker}) {
        if (name == intent && !started.empty())
            continue;
        const auto old = before.files.find(name);
        const bool exists = present(dir / name);
        check(exists == (old != before.files.end()) && (!exists || read_file(dir / name) == old->second),
              "Inventory changed during save overwrite");
    }
    if (!started.empty()) {
        check_directory(dir, started);
        return started;
    }
    check(before.issue == SaveIssue::interrupted, "Missing overwrite token");
    auto token = new_id();
    // Always keep a blocking marker while retiring stale temporary files.
    const bool interrupted = before.files.contains(intent);
    if (!interrupted)
        write_new(dir / intent, token);
    for (const auto* name : {stagedInventory, stagedMarker})
        if (before.files.contains(name))
            check(fs::remove(dir / name), "Cannot retire interrupted inventory file");
    if (interrupted) {
        // Reuse a known staging name so even an interrupted token change is retryable.
        write_new(dir / stagedMarker, token);
        replace(dir / stagedMarker, dir / intent);
    }
    check_directory(dir, token);
    return token;
}

std::string begin_inventory(const fs::path& dir) {
    // Let the game create new directories. Only an existing folder can have stale data.
    const auto flags = GetFileAttributesW(dir.c_str());
    if (flags == INVALID_FILE_ATTRIBUTES) {
        const auto error = GetLastError();
        check(error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND, "Cannot check save folder");
        return {};
    }
    check_directory(dir);
    auto token = new_id();
    write_new(dir / intent, token);
    check_directory(dir, token);
    return token;
}

void finish_inventory(const fs::path& dir, const std::string& token) {
    if (token.empty())
        return;
    check_directory(dir, token);
    check(DeleteFileW((dir / intent).c_str()) != 0, "Cannot clear native save marker");
}

bool has_inventory_files(const fs::path& dir) {
    check_directory(dir);
    return present(dir / inventory) || present(dir / marker);
}
std::optional<InventoryLoad> read_inventory(const fs::path& dir, const Snapshot& native) {
    check_directory(dir);
    const bool marked = present(dir / marker);
    if (!present(dir / inventory)) {
        check(!marked, "ModularFramework.inventory is missing.");
        return std::nullopt;
    }
    const auto bytes = read_file(dir / inventory);
    auto record = decode(bytes);
    check(record.owner == "mbf.grid" && !record.payload.empty(), "Invalid inventory owner or payload");
    // The retired development format had no marker. Recognize it without loading it.
    if (!marked && record.payload.starts_with("INV1"))
        throw UnsupportedFormat{};
    check(marked, "ModularFramework.snapshot is missing.");
    const auto reference = decode(read_file(dir / marker));
    const auto& id = record.snapshot.generation;
    check(reference.owner == "mbf.snapshot" && reference.snapshot == record.snapshot && id.size() == 32 &&
              id.find_first_not_of(hex) == std::string::npos,
          "Inventory pair mismatch");
    if (record.snapshot.native != native.native)
        throw SnapshotMismatch{};
    const auto crc = inventory_crc(bytes);
    if (record.version != inventory_version || reference.version != inventory_version)
        throw UnsupportedFormat{};
    if (!record.payload.starts_with("MWF1")) {
        check(record.payload.starts_with("MWF") || record.payload.starts_with("INV1"),
              "Invalid inventory frame");
        throw UnsupportedFormat{};
    }
    check(reference.payload.starts_with(crc), "Inventory pair mismatch");
    const auto proof = decode(std::string_view(reference.payload).substr(crc.size()));
    check(proof.owner == "mbf.native" && proof.version == 1 && proof.payload == id,
          "Invalid native save evidence");
    const auto current = additional_evidence(dir, native.generation);
    if (proof.snapshot.native != current.native ||
        (proof.snapshot.slot == current.slot && proof.snapshot.generation != current.generation))
        throw SnapshotMismatch{};
    check_directory(dir);
    return InventoryLoad{decode_image(record.payload), id};
}
std::string publish_inventory(const fs::path& dir, Snapshot native, const std::string& image,
                              const std::function<bool()>& current, const std::string& token) {
    check_directory(dir, token);
    present(dir / inventory);
    present(dir / marker);
    const auto evidence = additional_evidence(dir, native.generation);
    native.generation = token.empty() ? new_id() : token;
    (void)decode_image(image);
    const auto bytes = encode({native, "mbf.grid", inventory_version, image});
    const auto proof = encode({evidence, "mbf.native", 1, native.generation});
    const auto stamp = encode({native, "mbf.snapshot", inventory_version, inventory_crc(bytes) + proof});
    // The staged marker also records an interrupted write. Keep that evidence on error.
    write_new(dir / stagedMarker, stamp);
    write_new(dir / stagedInventory, bytes);
    check(read_file(dir / stagedMarker) == stamp && read_file(dir / stagedInventory) == bytes && current(),
          "Changed save during inventory write");
    // Commit the inventory last. A failed replacement leaves its previous bytes intact.
    replace(dir / stagedMarker, dir / marker);
    check(current(), "Changed save during inventory replacement");
    replace(dir / stagedInventory, dir / inventory);
    check(current(), "Changed native save");
    finish_inventory(dir, token);
    return native.generation;
}
} // namespace mbf::save
