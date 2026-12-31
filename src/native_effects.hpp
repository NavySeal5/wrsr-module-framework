#pragma once
#include "builtin_properties.hpp"
#include <utility>

struct TsmHost;
namespace mbf {
struct EffectDefinitions {
    Catalog catalog;
    std::vector<Modifier> modifiers;
};
struct SiteEffects {
    Catalog catalog;
    std::vector<Modifier> modifiers;
    Quantities active;
    Weights weights;
    SiteEffects() = default;
    SiteEffects(std::shared_ptr<const EffectDefinitions> definitions, Quantities quantities)
        : active(std::move(quantities)), shared(std::move(definitions)) {}
    const Catalog& definitions() const noexcept {
        return shared ? shared->catalog : catalog;
    }
    const std::vector<Modifier>& rules() const noexcept {
        return shared ? shared->modifiers : modifiers;
    }
    SiteEffects(const Catalog& definitions, std::vector<Modifier> effects, Quantities quantities,
                Weights wear)
        : catalog(definitions), modifiers(std::move(effects)), active(std::move(quantities)),
          weights(std::move(wear)) {}
    // A copy can be edited. Never reuse an index built for the original snapshot.
    SiteEffects(const SiteEffects& other)
        : SiteEffects(other.definitions(), other.rules(), other.active, other.weights) {}
    SiteEffects& operator=(const SiteEffects& other) {
        if (this != &other)
            *this = SiteEffects(other);
        return *this;
    }
    SiteEffects(SiteEffects&&) = default;
    SiteEffects& operator=(SiteEffects&&) = default;
    // Freeze once per inventory revision. Readers share immutable data across native hooks.
    [[nodiscard]] std::shared_ptr<const SiteEffects> freeze() &&;
    [[nodiscard]] bool has_active(PropertyKey property) const noexcept;
    [[nodiscard]] bool has_active(std::string_view property) const noexcept;
    [[nodiscard]] double resolve(std::string_view property, const PropertyTarget& target) const;
    [[nodiscard]] double resolve_base(PropertyKey property, double base) const;
    [[nodiscard]] double resolve_base(std::string_view property, double base) const;
    [[nodiscard]] double cargo_ratio(PropertyKey key, std::string_view resource,
                                     std::string_view family) const;
    [[nodiscard]] float electricity(std::string_view component, float request) const noexcept;

  private:
    [[nodiscard]] std::optional<double> cached_value(PropertyKey property, double base,
                                                     std::string_view component) const;
    std::shared_ptr<const EffectDefinitions> shared;
    struct Index;
    std::shared_ptr<const Index> index{};
};
// One bit per simulation request. A combined request uses one inventory snapshot.
namespace queries {
using Mask = uint32_t;
inline constexpr Mask inventory = 1u, production = 1u << 1, workers = 1u << 2, educated = 1u << 3,
                      residents = 1u << 4, services = 1u << 5, passengers = 1u << 6, quality = 1u << 7,
                      water = 1u << 8, sewage = 1u << 9, heat = 1u << 10, waste = 1u << 11, air = 1u << 12,
                      load = 1u << 13, unload = 1u << 14, lighting = 1u << 15, living = 1u << 16,
                      powerLoad = 1u << 17, powerUnload = 1u << 18, repair = 1u << 19, machines = 1u << 20,
                      initial = 1u << 21;
} // namespace queries
namespace grid {
struct Site;
bool may_have_effects(queries::Mask requested) noexcept;
void modifiers_changed();
// Copy only immutable data while the grid is locked. The native caller must
// verify the lifetime before it uses the snapshot.
struct ReadyEffects {
    std::shared_ptr<const SiteEffects> effects;
    std::shared_ptr<const std::string> anchor;
};
bool may_have_effects(std::string_view asset, uint32_t type, float x, float z,
                      queries::Mask requested = queries::inventory, ReadyEffects* ready = nullptr);
std::shared_ptr<const SiteEffects> site_effects(const Site&, uint32_t type, std::string_view anchor) noexcept;
} // namespace grid
namespace native {
struct Identity;
std::shared_ptr<const SiteEffects> site_effects(const void* building,
                                                queries::Mask requested = queries::inventory,
                                                Identity* identity = nullptr) noexcept;
void start_electricity(const TsmHost&, const Names& components) noexcept;
} // namespace native
} // namespace mbf
