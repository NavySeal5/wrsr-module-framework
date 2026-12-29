#pragma once
#include "save_codec.hpp"
#include <filesystem>
#include <functional>
#include <optional>
#include <stdexcept>

namespace mbf::save {
struct InventoryLoad {
    GridImage image;
    std::string id; // Empty only for a verified version 1 file.
};
struct SnapshotMismatch : std::invalid_argument {
    SnapshotMismatch() : std::invalid_argument("Inventory does not match the native save") {}
};
// Start before a native overwrite. An empty token means the directory did not exist.
[[nodiscard]] std::string begin_inventory(const std::filesystem::path& directory);
void finish_inventory(const std::filesystem::path& directory, const std::string& token);
[[nodiscard]] bool has_inventory_files(const std::filesystem::path& directory);
// nullopt means no evidence. Only the player can authorize an empty inventory in that case.
[[nodiscard]] std::optional<InventoryLoad> read_inventory(const std::filesystem::path& directory,
                                                          const Snapshot& native);
// A successful call returns a new independent ID even for identical native files.
[[nodiscard]] std::string publish_inventory(const std::filesystem::path& directory, Snapshot native,
                                            const std::string& image, const std::function<bool()>& current,
                                            const std::string& token = {});
} // namespace mbf::save
