#pragma once

#include "inventory.hpp"
#include <compare>
#include <memory>

namespace mbf {

// Supply one definition ID for each asset. The resolver can read only the declared property dependencies.
struct BuildingProfile {
    std::string type;
    std::string definition;
    Properties properties;
    auto operator<=>(const BuildingProfile&) const = default;
};

using ProfileBuilder = std::function<SlotProfile(const BuildingProfile&)>;

class ProfileCache {
  public:
    ProfileCache(Names dependencies, ProfileBuilder build);
    [[nodiscard]] std::shared_ptr<const SlotProfile> resolve(const BuildingProfile& building);
    void invalidate(std::string_view definition);
    void clear() noexcept;

  private:
    Names dependencies_;
    ProfileBuilder build_;
    std::map<BuildingProfile, std::shared_ptr<const SlotProfile>> cache_;
};
} // namespace mbf
