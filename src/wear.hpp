#pragma once
#include "inventory.hpp"
#include <optional>

namespace mbf {
enum class WearSource {
    exempt,
    native,
    elapsed,
    use,
    building
}; // native: machine wear; building: structure.
struct Performance {
    double output = 1;
    double efficiency = 1;
    double consumption = 1;
    bool operator==(const Performance&) const = default;
};
struct WearPoint {
    double wear;
    Performance factors;
};
struct WearRule {
    WearSource source = WearSource::exempt;
    std::string group; // Empty selects a separate condition for each instance.
    double rate = 0;
    std::vector<WearPoint> curve;
    double repair_share = .25; // Part of the installation cost that a worn module adds to a repair.
};
using WearRules = std::map<std::string, WearRule, std::less<>>;
struct WearStep {
    double days = 0;
    std::optional<double> native_condition; // Remaining condition in [0,1]. No reading keeps the last value.
    std::map<InstanceId, double> usage;     // Actual quantity used during this interval.
    std::optional<double> building_condition; // As native_condition, for the building structure.
};
class EquipmentPanel;
struct PanelKey;
struct EquipmentLayout;
class WearPlan;

// Index only installed equipment with active rules. Rebuild on inventory changes.
class WearBinding {
    friend class WearPlan;
    friend class EquipmentPanel;
    std::set<InstanceId> inactive_;
    std::vector<double> scratch_;
    [[nodiscard]] std::set<InstanceId> inactive(const Inventory& inventory, const EquipmentLayout& layout,
                                                const Properties& properties) const;
    struct Unit {
        WearSource source;
        double rate;
        std::vector<std::size_t> members;
    };
    std::vector<Unit> units_;
    std::map<InstanceId, std::size_t> meters_;

  public:
    [[nodiscard]] std::size_t size() const noexcept {
        return units_.size();
    }
    // A changed condition invalidates existing previews. No inventory replacement or allocation on commit.
    [[nodiscard]] static std::size_t advance(EquipmentPanel& panel, const PanelKey& key,
                                             const WearStep& step);
};

class WearPlan {
    friend class EquipmentPanel;

  public:
    WearPlan(const Catalog& catalog, WearRules rules);
    [[nodiscard]] Performance performance(const Installed& item) const;
    // No rule for exempt, unknown or incompatible equipment.
    [[nodiscard]] const WearRule* lookup(const Installed& item) const;

  private:
    struct Entry {
        std::string category;
        std::uint32_t slots;
        WearRule rule;
    };
    std::map<std::string, Entry, std::less<>> entries_;
    [[nodiscard]] WearBinding bind(const Catalog& catalog, Inventory& inventory,
                                   InstanceId incoming = 0) const;
};
} // namespace mbf
