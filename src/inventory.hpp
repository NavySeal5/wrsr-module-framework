#pragma once

#include <mbf/api.h>
#include <mbf/providers.h>
#include <optional>

#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace mbf {

using Names = std::set<std::string, std::less<>>;
using Properties = std::map<std::string, double, std::less<>>;
using Quantities = std::map<std::string, std::uint32_t, std::less<>>;

struct Category {
    std::uint32_t capacity;
    bool shared = false;
    Names allowed_mods;
    Names extension_mods;
};

class SlotProfile {
  public:
    [[nodiscard]] bool define(std::string_view owner, std::string id, const Category& category);
    [[nodiscard]] bool extend(std::string_view mod, std::string_view id, std::uint32_t extra);
    [[nodiscard]] const Category* find(std::string_view id) const;
    [[nodiscard]] const auto& categories() const noexcept {
        return categories_;
    }

  private:
    std::map<std::string, Category, std::less<>> categories_;
};

struct Conditions {
    const Properties& properties;
    const Quantities& installed;
};

using Predicate = std::function<bool(const Conditions&)>;

struct Requirement {
    std::string message;
    Predicate test;
    bool needsProperty{};
};
enum class CheckMode { all, savedEquipment };

[[nodiscard]] Predicate property_in(std::string key, double low, double high);
[[nodiscard]] Predicate quantity_in(std::string equipment, std::uint32_t low, std::uint32_t high);
[[nodiscard]] Predicate all_of(std::vector<Predicate> tests);
[[nodiscard]] Predicate any_of(std::vector<Predicate> tests);
[[nodiscard]] Predicate negate(Predicate test);

struct EffectFilter {
    std::string resource, family, component, category;
    bool empty() const noexcept {
        return resource.empty() && family.empty() && component.empty() && category.empty();
    }
};
struct DataEffect {
    std::string id, property, group;
    double value = 0;
    bool scales_electricity = false;
    EffectFilter filter;
};
enum class WearSource {
    exempt,
    native,
    elapsed,
    use,
    building
}; // native: machine wear; building: structure.
// Binds a module to native wear for the repair cost. native or building. exempt binds nothing.
struct RepairRule {
    WearSource source = WearSource::exempt;
    double share = .25; // Part of the installation cost that full wear adds to the native bill.
    bool operator==(const RepairRule&) const = default;
};
struct BehaviourBinding {
    std::string id, binding;
    std::map<std::string, std::variant<double, bool, std::string>, std::less<>> parameters;
    std::optional<MbfUpdateSchedule> schedule;
};
struct Rules {
    std::uint32_t limit = std::numeric_limits<std::uint32_t>::max();
    std::string exclusive_group;
    Names excludes;
    std::vector<Requirement> installation;
    std::vector<Requirement> operation;
    std::string display_name;
    std::vector<DataEffect> effects;
    RepairRule repair;
    std::string subgroup;
    std::string removal_waste;
    std::vector<BehaviourBinding> behaviours;
};

struct Definition {
    std::string id;
    std::string category;
    std::uint32_t slots;
    Rules rules;
};

class Catalog {
  public:
    [[nodiscard]] bool add(const MbfEquipment& record, Rules rules = {});
    [[nodiscard]] const Definition* find(std::string_view id) const;
    [[nodiscard]] const auto& definitions() const noexcept {
        return entries_;
    }

  private:
    std::map<std::string, Definition, std::less<>> entries_;
};

using InstanceId = std::uint64_t;
struct WorkStatus {
    std::string stage;
    double fraction;
    InstanceId serial = 0; // Zero reserves the entire building.
    bool operator==(const WorkStatus&) const = default;
};
struct Installed {
    InstanceId serial;
    std::string id;
    std::string category;
    std::uint32_t slots;
    std::string display_name;
    double condition = 1;
    std::string settings;
    std::string state;
    std::uint32_t stateVersion = 1;
    bool operator==(const Installed&) const = default;
};

enum class Reason {
    ok,
    unknown_instance,
    missing_definition,
    incompatible,
    insufficient_space,
    quantity_limit,
    conflict,
    unmet_requirement,
    invalid_check,
    id_exhausted,
    invalid_request,
    stale_preview,
    busy,
    confirmation_required
};

struct Decision {
    Reason reason = Reason::ok;
    std::string detail;
    InstanceId serial = 0;
    [[nodiscard]] bool allowed() const noexcept {
        return reason == Reason::ok;
    }
};

// Each inventory belongs to one building. The caller supplies a validated catalog for this session.
namespace providers {
class Runtime;
}
class Inventory {
    friend class providers::Runtime;
    friend class WearBinding;
    friend class WearPlan;

  public:
    Inventory() = default;
    Inventory(std::vector<Installed> records, InstanceId last_serial);
    [[nodiscard]] const std::vector<Installed>& records() const noexcept {
        return records_;
    }
    [[nodiscard]] InstanceId last_serial() const noexcept {
        return last_serial_;
    }
    [[nodiscard]] std::uint32_t occupied(std::string_view category) const;
    [[nodiscard]] Decision preview(const SlotProfile& profile, const Catalog& catalog,
                                   const Properties& properties, std::string_view id, InstanceId replace = 0,
                                   CheckMode mode = CheckMode::all) const;
    [[nodiscard]] Decision install(const SlotProfile& profile, const Catalog& catalog,
                                   const Properties& properties, std::string_view id, InstanceId replace = 0);
    [[nodiscard]] Decision operation(const SlotProfile& profile, const Catalog& catalog,
                                     const Properties& properties, InstanceId serial) const;
    [[nodiscard]] bool remove(InstanceId serial);

  private:
    std::vector<Installed> records_;
    InstanceId last_serial_ = 0;
    [[nodiscard]] Quantities quantities(const Catalog& catalog, InstanceId skip) const;
};
} // namespace mbf
