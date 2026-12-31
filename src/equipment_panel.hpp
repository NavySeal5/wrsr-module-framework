#pragma once
#include <functional>

#include "effects.hpp"
#include "wear.hpp"
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace mbf {

// Offline model for the standard equipment window. None of these types cross the DLL boundary.
struct WorkCost {
    Properties materials;
    double workdays = 0;
    double money = 0;
    bool operator==(const WorkCost&) const = default;
};
struct EquipmentInfo {
    WorkCost installation;
    WorkCost removal;
    Names upgrades_from;
    bool allow_same_type = true;
    Properties recoverable;
};
struct EquipmentLayout {
    SlotProfile slots;
    Catalog catalog;
    std::map<std::string, EquipmentInfo, std::less<>> details;
    std::shared_ptr<const ModifierPlan> effects;
    Properties bases;
    std::shared_ptr<const WearPlan> wear;
};

struct PanelKey {
    std::uint64_t session;
    std::uint64_t building;
    std::uint64_t revision;
    bool operator==(const PanelKey&) const = default;
};

enum class ChangeKind { install, upgrade, replace, remove };
struct EquipmentChange {
    PanelKey key;
    ChangeKind kind;
    std::string category;
    InstanceId serial = 0;
    std::string equipment;
};

struct EquipmentRow {
    InstanceId serial;
    std::string id;
    std::string name;
    std::string source;
    std::uint32_t slots;
    double condition;
    Decision operation;
    bool placeholder;
    EquipmentChange removal;
};
struct SlotGroup {
    std::string category;
    std::uint32_t capacity = 0;
    std::uint32_t used = 0;
    std::uint32_t free = 0;
    bool unavailable = false;
    std::vector<EquipmentRow> items;
};
struct EquipmentView {
    PanelKey key;
    std::vector<SlotGroup> groups;
    std::optional<WorkStatus> work;
};
struct EquipmentChoice {
    EquipmentChange change;
    std::string name;
    std::uint32_t slots;
    Decision installation;
    WorkCost installation_cost;
    std::vector<std::string> installation_requirements;
    std::vector<std::string> operating_requirements;
};
struct PropertyChange {
    std::string id;
    double before;
    double after;
    bool operator==(const PropertyChange&) const = default;
};
class EquipmentPreview {
    friend class EquipmentPanel;
    EquipmentChange command_;
    explicit EquipmentPreview(const EquipmentChange& command) : command_(command) {}

  public:
    [[nodiscard]] const EquipmentChange& change() const noexcept {
        return command_;
    }
    Decision result;
    std::optional<Decision> operation;
    WorkCost cost;
    std::vector<PropertyChange> effects;
    EffectInputs inputs;
    bool permanent_removal = false;
};
enum class Confirmation { normal, discard_placeholder };

// Create one binding per building. Give every new binding a unique session and building pair.
// Freeze registration before constructing the layout. Call refresh after any change of conditions.
struct WorkOrder;
class EquipmentPanel {
    friend class Construction;
    friend class WearBinding;

  public:
    EquipmentPanel(std::uint64_t session, std::uint64_t building,
                   std::shared_ptr<const EquipmentLayout> layout, Inventory inventory = {},
                   Properties properties = {});
    EquipmentPanel(const EquipmentPanel&) = delete;
    EquipmentPanel& operator=(const EquipmentPanel&) = delete;
    [[nodiscard]] const Inventory& inventory() const noexcept {
        return inventory_;
    }
    [[nodiscard]] const WearBinding& wear() const noexcept {
        return wear_;
    }
    [[nodiscard]] PanelKey key() const noexcept {
        return key_;
    }
    [[nodiscard]] const std::optional<WorkStatus>& work() const noexcept {
        return work_;
    }
    [[nodiscard]] const WorkOrder* order() const noexcept {
        return order_.get();
    }
    EffectInputs inputs(const Inventory& source) const;
    const EquipmentLayout& layout() const {
        return *layout_;
    }
    const Properties& conditions() const {
        return properties_;
    }
    bool effects_expired = false;
    std::map<std::string, EffectRoute, std::less<>> routes;
    void changed() {
        invalidate();
    }
    void refresh(Properties properties, std::optional<WorkStatus> work = {});
    [[nodiscard]] EquipmentView view() const;
    [[nodiscard]] std::vector<EquipmentChoice> choices(std::string_view category,
                                                       InstanceId serial = 0) const;
    [[nodiscard]] EquipmentPreview preview(const EquipmentChange& change) const;
    // Immediate completion for offline tests. The native job adapter must own actual resource use.
    [[nodiscard]] Decision apply(const EquipmentPreview& ticket,
                                 Confirmation confirmation = Confirmation::normal,
                                 const std::function<bool(const std::string&)>& onRemove = {});

  private:
    PanelKey key_;
    std::shared_ptr<const EquipmentLayout> layout_;
    Inventory inventory_;
    WearBinding wear_;
    Properties properties_;
    std::optional<WorkStatus> work_;
    std::shared_ptr<const WorkOrder> order_;
    uint64_t orderRevision_{};
    [[nodiscard]] const Installed* find(InstanceId serial) const;
    [[nodiscard]] Decision check(const EquipmentChange& change) const;
    [[nodiscard]] EquipmentPreview evaluate(const EquipmentChange& change, Inventory& proposal) const;
    void invalidate();
};
} // namespace mbf
