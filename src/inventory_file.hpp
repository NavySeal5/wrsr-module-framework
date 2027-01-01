#pragma once
#include "save_codec.hpp"
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <stdexcept>

namespace mbf::save {
struct InventoryLoad {
    GridImage image;
    std::string id;
};
struct InterruptedSave : std::invalid_argument {
    using std::invalid_argument::invalid_argument;
};
enum class SaveIssue { damaged, incompatible, interrupted };
// Only for an invalid destination. Drop this evidence when the save call returns.
struct Overwrite {
    std::filesystem::path path;
    std::map<std::filesystem::path, std::string> files;
    SaveIssue issue = SaveIssue::damaged;
    [[nodiscard]] const char* label() const noexcept {
        switch (issue) {
        case SaveIssue::incompatible:
            return "incompatible";
        case SaveIssue::interrupted:
            return "interrupted";
        default:
            return "damaged";
        }
    }
};
struct SnapshotMismatch : std::invalid_argument {
    SnapshotMismatch() : std::invalid_argument("Inventory does not match the native save") {}
};
// Validate the common record pair before checking its native evidence.
inline constexpr std::string_view zip_evidence_slot = "mbf.zip.native.v1";
struct InventoryPair {
    Record record;
    Record proof;
};
[[nodiscard]] InventoryPair validate_inventory_pair(std::string_view inventory, std::string_view marker,
                                                    bool zip);
// A healthy source may replace an invalid slot only after a complete native write.
[[nodiscard]] std::optional<Overwrite> inspect_overwrite(const std::filesystem::path& directory);
[[nodiscard]] std::string claim_overwrite(const std::filesystem::path& directory, const Overwrite& before,
                                          const std::string& token = {});
// A new folder defers the token until the game creates it.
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
