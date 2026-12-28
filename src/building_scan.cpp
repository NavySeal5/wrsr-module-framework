#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "building_scan.hpp"
#include "local_input.hpp"
#include "resource_requests.hpp"
#include "transformer.hpp"
#include <set>

namespace mbf {
namespace {
namespace fs = std::filesystem;
std::string name_of(const fs::path& path) {
    return local::utf8(path.filename());
}
// Calls 'visit' for each folder. An error stops this list only.
template <class Visit> void folders(const fs::path& root, Visit visit) {
    std::error_code error;
    for (fs::directory_iterator it(root, error), end; !error && it != end; it.increment(error)) {
        std::error_code ignored;
        if (it->is_directory(ignored))
            visit(it->path());
    }
}
void read(const fs::path& folder, const std::string& asset, BuildingScan& result) {
    const auto file = folder / "mbf.building.jsonc";
    std::error_code error;
    if (!fs::exists(file, error))
        return;
    try {
        local::local_path(folder / "building.ini");
        const auto safe = local::local_path(file);
        auto building = transformer::read_building(local::utf8(safe), local::read_input(safe));
        for (const auto& cost : building.typeCosts)
            if (cost)
                resources::request(*cost);
        if (building.defaultCost)
            resources::request(*building.defaultCost);
        result.buildings.emplace(asset, std::move(building));
        ++result.files;
    } catch (...) {
        ++result.rejected;
    }
}
} // namespace
BuildingScan scan_building_costs(std::span<const fs::path> roots) noexcept {
    BuildingScan result;
    try {
        std::set<std::string> seen;
        for (const auto& root : roots)
            folders(root, [&](const fs::path& item) {
                folders(item, [&](const fs::path& folder) {
                    try {
                        const auto asset = name_of(item) + "/" + name_of(folder);
                        std::error_code error;
                        if (transformer::workshop_asset(asset) &&
                            fs::exists(folder / "building.ini", error) && seen.insert(asset).second)
                            read(folder, asset, result);
                    } catch (...) {
                        ++result.rejected;
                    }
                });
            });
    } catch (...) {
        ++result.rejected;
    }
    return result;
}
} // namespace mbf
