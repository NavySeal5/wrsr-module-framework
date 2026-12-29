#include "inventory_file.hpp"
#include "save_file_io.hpp"
#include "snapshot_files.hpp"
#include <algorithm>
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
void check_directory(const fs::path& dir, const std::string& token = {}) {
    const auto flags = GetFileAttributesW(dir.c_str());
    check(flags != INVALID_FILE_ATTRIBUTES && (flags & FILE_ATTRIBUTE_DIRECTORY) &&
              !(flags & FILE_ATTRIBUTE_REPARSE_POINT),
          "Invalid save folder");
    if (token.empty())
        check(!present(dir / intent), "Interrupted native save");
    else
        check(read_file(dir / intent) == token, "Changed native save marker");
    check(!present(dir / stagedInventory) && !present(dir / stagedMarker), "Interrupted inventory save");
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
        check(!marked, "Missing inventory for a marked save");
        return std::nullopt;
    }
    const auto bytes = read_file(dir / inventory);
    auto record = decode(bytes);
    check(record.owner == "mbf.grid" && !record.payload.empty(), "Invalid inventory owner or payload");
    switch (record.version) {
    case 1:
        check(!marked, "Version 1 inventory mixed with a newer marker");
        if (record.snapshot != native)
            throw SnapshotMismatch{};
        return InventoryLoad{{{}, {}, std::move(record.payload)}, {}};
    case 2: {
        check(marked, "Missing save ID file");
        const auto reference = decode(read_file(dir / marker));
        const auto& id = record.snapshot.generation;
        check(reference.owner == "mbf.snapshot" && reference.snapshot == record.snapshot && id.size() == 32 &&
                  id.find_first_not_of(hex) == std::string::npos,
              "Inventory pair mismatch");
        if (record.snapshot.native != native.native)
            throw SnapshotMismatch{};
        const auto crc = inventory_crc(bytes);
        if (reference.version == 1) {
            // 0.5.0 has only the original four hashes and the inventory CRC.
            check(reference.payload == crc, "Inventory pair mismatch");
        } else {
            check(reference.version == 2 && reference.payload.starts_with(crc),
                  "Unsupported or mixed save marker");
            const auto proof = decode(std::string_view(reference.payload).substr(crc.size()));
            check(proof.owner == "mbf.native" && proof.version == 1 && proof.payload == id,
                  "Invalid native save evidence");
            const auto current = additional_evidence(dir, native.generation);
            if (proof.snapshot.native != current.native ||
                (proof.snapshot.slot == current.slot && proof.snapshot.generation != current.generation))
                throw SnapshotMismatch{};
        }
        check_directory(dir);
        return InventoryLoad{decode_image(record.payload), id};
    }
    default:
        throw std::invalid_argument("Unsupported inventory version");
    }
}
std::string publish_inventory(const fs::path& dir, Snapshot native, const std::string& image,
                              const std::function<bool()>& current, const std::string& token) {
    check_directory(dir, token);
    present(dir / inventory);
    present(dir / marker);
    const auto evidence = additional_evidence(dir, native.generation);
    native.generation = token.empty() ? new_id() : token;
    const auto bytes = encode({native, "mbf.grid", 2, image});
    const auto proof = encode({evidence, "mbf.native", 1, native.generation});
    const auto stamp = encode({native, "mbf.snapshot", 2, inventory_crc(bytes) + proof});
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
