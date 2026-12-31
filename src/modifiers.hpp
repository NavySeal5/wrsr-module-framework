#pragma once

#include "inventory.hpp"
#include <memory>
#include <optional>
#include <span>

namespace mbf {

enum class Stacking {
    flat,
    additive_percentage,
    multiplicative_percentage,
    strongest,
    diminishing,
    minimum,
    maximum,
    override_value,
    custom
};

// Custom functions must depend only on the supplied value and the ordered contributions.
using GroupFunction = std::function<double(double, std::span<const double>)>;

struct ModifierGroup {
    std::string id;
    Stacking method;
    double retention = .5;
    Names allowed_mods;
    GroupFunction calculate;
};

struct PropertyDefinition {
    std::string owner;
    std::string id;
    std::vector<ModifierGroup> groups;
    std::optional<double> minimum;
    std::optional<double> maximum;
};

struct Modifier {
    std::string owner;
    std::string id;
    std::string equipment;
    std::string property;
    std::string group;
    double value;
    bool scales_electricity = false;
    EffectFilter filter;
};

// Compile after all equipment and property registration. Preserve the property owner's group order.
class ModifierPlan {
  public:
    ModifierPlan(const Catalog& catalog, const std::vector<PropertyDefinition>& properties,
                 const std::vector<Modifier>& modifiers);

  private:
    struct Group {
        ModifierGroup rule;
        std::vector<Modifier> effects;
    };
    struct Property {
        std::vector<Group> groups;
        Names dependencies;
        std::optional<double> minimum;
        std::optional<double> maximum;
    };
    std::map<std::string, Property, std::less<>> properties_;
    friend class PropertyCache;
    friend class PreparedProperty;
};

struct GroupResult {
    std::string id;
    std::size_t contributions;
    double before;
    double after;
    bool operator==(const GroupResult&) const = default;
};

struct PropertyResult {
    double value;
    std::vector<GroupResult> groups;
    bool limited;
    bool operator==(const PropertyResult&) const = default;
};

// Resolve once for all properties when the inventory or an operating requirement changes.
[[nodiscard]] Quantities active_equipment(const Inventory& inventory, const SlotProfile& profile,
                                          const Catalog& catalog, const Properties& conditions);

using Weights = std::map<std::string, std::vector<double>, std::less<>>;
// The inventory and weights stay fixed for one snapshot. The game supplies a new base on each read.
class PreparedProperty {
  public:
    PreparedProperty(ModifierPlan plan, std::string_view property, const Quantities& active,
                     const Weights& weights);
    [[nodiscard]] double resolve(double base) const;

  private:
    struct Step {
        ModifierGroup rule;
        std::vector<double> contributions;
    };
    std::vector<Step> steps_;
    std::optional<double> minimum_, maximum_;
};

// Keep one cache per building. All buildings can use the same immutable plan.
class PropertyCache {
  public:
    explicit PropertyCache(std::shared_ptr<const ModifierPlan> plan);
    [[nodiscard]] const PropertyResult& resolve(std::string_view property, double base,
                                                const Quantities& active, const Weights& weights = {});
    void clear() noexcept;

  private:
    struct Entry {
        double base;
        Quantities inputs;
        Weights weights;
        PropertyResult result;
    };
    std::shared_ptr<const ModifierPlan> plan_;
    std::map<std::string, Entry, std::less<>> values_;
};
} // namespace mbf
