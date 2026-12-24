#pragma once
#include "building_identity.hpp"
#include "equipment_panel.hpp"
#include <memory>

namespace mbf {
// The adapter supplies the verified buildings for this session and frozen layouts for the new load.
struct RebuiltPanel {
    std::shared_ptr<const EquipmentLayout> layout;
    Properties properties;
    WorkPolicy construction;
};
using RebuiltPanels = std::map<std::uint64_t, RebuiltPanel>;
using InventoryHandles = std::map<std::string, std::uint64_t, std::less<>>;

// No session handles, open dialogs or outstanding tickets enter the payload.
[[nodiscard]] save::BuildingState capture_inventories(std::uint64_t session,
                                                      const save::Identities& identities,
                                                      const save::LiveBuildings& buildings);

// Run on the simulation thread. Discard the object if any other participant fails.
// A successful commit invalidates all prior panel pointers for the replaced session.
class InventoryRestore {
  public:
    InventoryRestore(std::uint64_t previous, std::uint64_t next, save::BuildingState saved,
                     const save::LiveBuildings& buildings, const RebuiltPanels& panels);
    ~InventoryRestore();
    InventoryRestore(const InventoryRestore&) = delete;
    InventoryRestore& operator=(const InventoryRestore&) = delete;
    [[nodiscard]] std::unique_ptr<InventoryHandles> commit();

  private:
    struct Plan;
    std::unique_ptr<Plan> plan_;
};
} // namespace mbf
