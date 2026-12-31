#pragma once
#include "equipment_panel.hpp"

namespace mbf {
enum class Shutdown { none, target, building };
enum class WorkPhase { delivery, approval, execution, activation };
struct WorkStage {
    std::string name;
    WorkCost cost;
    std::uint32_t workers = 0;
    Names machines;
    Shutdown shutdown = Shutdown::none;
    bool operator==(const WorkStage&) const = default;
};
struct WorkPolicy {
    bool wait_for_approval = false;
    bool paid_construction_allowed = false;
    bool waste_enabled = false;
    // The adapter provides validated stages from the module definition, never from a UI event.
    std::vector<WorkStage> stages;
    bool operator==(const WorkPolicy&) const = default;
};
struct WorkOrder {
    ChangeKind kind;
    std::string category;
    InstanceId serial;
    std::string equipment;
    bool placeholder;
    WorkCost quote;
    WorkPolicy policy;
    WorkPhase phase = WorkPhase::delivery;
    Properties delivered;
    double paid = 0;
    std::size_t index = 0;
    double days = 0;
    [[nodiscard]] bool stops(InstanceId target) const;
    [[nodiscard]] WorkStatus validated_status() const;
    bool operator==(const WorkOrder&) const = default;
};
struct Settlement {
    Decision result;
    Properties unused;
    Properties waste;
    double unspent = 0;
};

// Extra cost of a building (structure) or native (machine) repair for the worn modules bound to it.
[[nodiscard]] WorkCost repair_surcharge(const EquipmentPanel& panel, WearSource source);

// One immutable snapshot per panel revision. All mutations require the current revision.
class Construction {
  public:
    [[nodiscard]] static Decision plan(EquipmentPanel& panel, const EquipmentPreview& ticket,
                                       WorkPolicy policy = {},
                                       Confirmation confirmation = Confirmation::normal);
    [[nodiscard]] static Decision deliver(EquipmentPanel& panel, PanelKey key, const Properties& materials,
                                          double money = 0, bool automatic_purchase = false);
    [[nodiscard]] static Decision approve(EquipmentPanel& panel, PanelKey key);
    [[nodiscard]] static Decision advance(EquipmentPanel& panel, PanelKey key, double days,
                                          std::uint32_t workers = 0, const Names& machines = {});
    [[nodiscard]] static Settlement activate(EquipmentPanel& panel, PanelKey key);
    [[nodiscard]] static Settlement cancel(EquipmentPanel& panel, PanelKey key);

    static void restore(EquipmentPanel& panel, const WorkOrder& saved, WorkPolicy trusted);

  private:
    static void publish(EquipmentPanel& panel, std::shared_ptr<WorkOrder> order, bool completed = false);
};
} // namespace mbf
