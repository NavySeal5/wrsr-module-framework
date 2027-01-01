#pragma once
#include "inventory_file.hpp"

namespace mbf::save {
// Clear only framework files in the dedicated terrain_reload staging folder.
void clear_zip_staging(const std::filesystem::path& dir);
// The caller must provide a clean, private scratch directory and keep it stable.
[[nodiscard]] std::string stage_zip_inventory(const std::filesystem::path& dir, const std::string& image,
                                              const std::function<bool()>& current);
// Check the archive itself after the native save returns.
void verify_zip_inventory(const std::filesystem::path& archive, const std::string& id);
// The archive supplies the records. The extracted folder supplies native files only.
[[nodiscard]] InventoryLoad read_zip_inventory(const std::filesystem::path& archive,
                                               const std::filesystem::path& extracted);
} // namespace mbf::save
