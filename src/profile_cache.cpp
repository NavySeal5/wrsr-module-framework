#include "profile_cache.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace mbf {
ProfileCache::ProfileCache(Names dependencies, ProfileBuilder build)
    : dependencies_(std::move(dependencies)), build_(std::move(build)) {
    if (!build_ || dependencies_.contains("")) {
        throw std::invalid_argument("Invalid profile builder or dependency");
    }
}

std::shared_ptr<const SlotProfile> ProfileCache::resolve(const BuildingProfile& building) {
    if (building.type.empty() || building.definition.empty()) {
        throw std::invalid_argument("Missing building type or definition");
    }
    BuildingProfile key{building.type, building.definition, {}};
    for (const auto& name : dependencies_) {
        const auto it = building.properties.find(name);
        if (it == building.properties.end()) {
            continue;
        }
        if (!std::isfinite(it->second)) {
            throw std::invalid_argument("Invalid building property");
        }
        key.properties.insert(*it);
    }
    if (const auto existing = cache_.find(key); existing != cache_.end()) {
        return existing->second;
    }
    auto profile = std::make_shared<const SlotProfile>(build_(key));
    cache_.emplace(std::move(key), profile);
    return profile;
}

void ProfileCache::invalidate(std::string_view definition) {
    std::erase_if(cache_, [definition](const auto& entry) { return entry.first.definition == definition; });
}

void ProfileCache::clear() noexcept {
    cache_.clear();
}
} // namespace mbf
