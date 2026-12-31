#pragma once
#include "packages.hpp"
#include "profiles.hpp"
#include <filesystem>
#include <mbf/capacity.h>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace mbf {
struct PackageMessage {
    bool rejected{};
    std::string text; // Location, if known, and reason.
};
Designs scan_designs(std::span<const std::filesystem::path> roots, std::vector<PackageMessage>& messages);
struct PreparedResult {
    std::size_t accepted{}, rejected{};
    // An accepted package changes the production rate.
    bool production{}, waste{}, pollution{};
    Names properties, electricity;
    std::vector<PackageMessage> messages;
};
struct LoadedPackage {
    std::string id;
    Version version{};
    std::string path; // Manifest file.
    std::size_t equipment{}, profiles{};
};
struct CommitResult {
    std::size_t rejected{};
    std::vector<LoadedPackage> accepted;
    std::vector<PackageMessage> messages;
};
// True for a valid package ID.
[[nodiscard]] bool package_name(std::string_view id);

// Loads packages in two stages. Use it on the thread that registers equipment.
class PackageLoader {
  public:
    // Read <item>/mbf/manifest.jsonc below the roots. The first root has priority.
    // Nothing is registered. All files stay in memory.
    PreparedResult prepare(std::span<const std::filesystem::path> roots, const Names& disabled);
    // Register the prepared packages one time, after all plugins have started. Empty on the next call.
    // One incorrect package changes no registry.
    using ResolveCapacity = const MbfCapacityApi* (*)(const char* service);
    std::optional<CommitResult> commit(ResolveCapacity resolve = nullptr);

  private:
    struct Package {
        Manifest manifest;
        std::vector<std::pair<std::string, std::string>> files; // Name and bytes.
        std::vector<BuildingProfile> profiles;
        bool declaration() const {
            return manifest.files.empty() && manifest.buildings.empty();
        }
    };
    std::vector<Package> packages_; // Dependency order.
    Designs designs_;
    bool committed_{};
};
} // namespace mbf
