#include "building_identity.hpp"

#include <set>
#include <stdexcept>
#include <utility>

namespace mbf::save {
namespace {
using Site = std::pair<std::string, std::uint64_t>;

void require(bool valid, const char* message) {
    if (!valid) {
        throw std::invalid_argument(message);
    }
}

struct Index {
    std::map<std::string, std::uint64_t, std::less<>> permanent;
    std::map<Site, std::uint64_t> sites;

    void add(const BuildingIdentity& identity, std::uint64_t handle) {
        require(!identity.location.empty() && !identity.type.empty(), "Missing building properties");
        if (!identity.permanent.empty()) {
            require(permanent.emplace(identity.permanent, handle).second, "Ambiguous building identifier");
        }
        if (identity.site_sequence) {
            require(sites.emplace(Site{identity.location, *identity.site_sequence}, handle).second,
                    "Ambiguous construction sequence");
        }
    }

    std::uint64_t resolve(const BuildingIdentity& identity) const {
        if (!identity.permanent.empty()) {
            const auto named = permanent.find(identity.permanent);
            require(named != permanent.end(), "Missing permanent building identifier");
            return named->second;
        }
        if (!identity.site_sequence) {
            throw std::invalid_argument("Insufficient evidence of building identity");
        }
        const auto built = sites.find({identity.location, *identity.site_sequence});
        require(built != sites.end(), "Missing construction sequence");
        return built->second;
    }
};
} // namespace

void validate_saved_identities(const Identities& saved) {
    Index index;
    for (const auto& entry : saved) {
        const auto& key = entry.first;
        const auto& identity = entry.second;
        require(!key.empty(), "Empty building key");
        require(!identity.permanent.empty() || identity.site_sequence,
                "Insufficient evidence of building identity");
        index.add(identity, 0);
    }
}

Matches match_buildings(const Identities& saved, const LiveBuildings& live) {
    Index index;
    for (const auto& [handle, identity] : live) {
        index.add(identity, handle);
    }
    Matches result;
    std::set<std::uint64_t> claimed;
    for (const auto& entry : saved) {
        const auto& key = entry.first;
        const auto& identity = entry.second;
        require(!key.empty(), "Empty building key");
        const auto handle = index.resolve(identity);
        const auto& current = live.at(handle);
        require(identity.location == current.location && identity.type == current.type,
                "Building properties changed");
        require(!identity.day || identity.day == current.day, "Building construction date changed");
        require(!identity.site_sequence || identity.site_sequence == current.site_sequence,
                "Building was replaced");
        require(claimed.insert(handle).second, "Duplicate equipment assignment");
        result.emplace(key, handle);
    }
    return result;
}
} // namespace mbf::save
