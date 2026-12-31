#include "inventory_service.hpp"
#include "building_modules.hpp"
#include "equipment.hpp"
#include "equipment_panel.hpp"
#include "grid.hpp"
#include "identifier.hpp"
#include "inventory_events.hpp"
#include "inventory_restore.hpp"
#include <stdexcept>
#include <type_traits>

#include <algorithm>
#include <cstring>
#include <limits>
#include <map>
#include <memory>

#include <utility>

namespace mbf {
namespace {
struct Binding {
    std::pair<uint64_t, uint64_t> key;
    std::unique_ptr<EquipmentPanel> panel;
    std::unique_ptr<EquipmentPreview> pending;
    uint64_t token = 0;
};
struct ServiceState {
    std::map<uint64_t, Binding> bindings;
    std::map<std::pair<uint64_t, uint64_t>, uint64_t> buildings;
    uint64_t last_handle = 0;
    uint64_t last_token = 0;
};
ServiceState& storage() {
    static ServiceState value;
    return value;
}
Binding* lookup(uint64_t handle) {
    auto& entries = storage().bindings;
    const auto it = entries.find(handle);
    return it == entries.end() ? nullptr : &it->second;
}
template <class T> bool full(const T* value) {
    return value && value->structSize >= sizeof(T);
}
uint32_t status(const Decision& result) {
    switch (result.reason) {
    case Reason::ok:
        return MBF_OK;
    case Reason::unknown_instance:
    case Reason::missing_definition:
        return MBF_NOT_FOUND;
    case Reason::insufficient_space:
        return MBF_NO_SPACE;
    case Reason::stale_preview:
        return MBF_STALE;
    case Reason::invalid_request:
        return MBF_INVALID;
    default:
        return MBF_DENIED;
    }
}

uint32_t create(const MbfInventorySpec* spec, uint64_t* handle) noexcept {
    if (!full(spec) || !handle || !spec->session || !spec->building || !spec->groupCount || !spec->groups ||
        (spec->equipmentCount && !spec->equipmentIds)) {
        return MBF_INVALID;
    }
    try {
        auto& store = storage();
        const auto key = std::make_pair(spec->session, spec->building);
        if (store.buildings.contains(key)) {
            return MBF_DUPLICATE;
        }
        if (store.last_handle == std::numeric_limits<uint64_t>::max()) {
            return MBF_ERROR;
        }
        auto layout = std::make_shared<EquipmentLayout>();
        for (uint32_t i = 0; i < spec->groupCount; ++i) {
            const auto& g = spec->groups[i];
            if (g.structSize != sizeof(MbfSlotGroup)) {
                return MBF_INVALID;
            }
            const auto category = identifier(g.category);
            if (category.empty()) {
                return MBF_INVALID;
            }
            if (!layout->slots.define(category.substr(0, category.find(':')), std::string(category),
                                      {g.capacity})) {
                return MBF_DUPLICATE;
            }
        }
        for (uint32_t i = 0; i < spec->equipmentCount; ++i) {
            const auto* id = spec->equipmentIds[i];
            if (identifier(id).empty()) {
                return MBF_INVALID;
            }
            const auto* equipment = equipment_service().findEquipment(id);
            if (!equipment) {
                return MBF_NOT_FOUND;
            }
            if (!layout->slots.find(equipment->category)) {
                return MBF_DENIED;
            }
            if (!add_registered(layout->catalog, *equipment)) {
                return MBF_DUPLICATE;
            }
        }
        const auto next = store.last_handle + 1;
        // A fresh panel session also rejects old dialog actions after close and re-open.
        auto panel = std::make_unique<EquipmentPanel>(next, spec->building, layout);
        store.buildings.emplace(key, next);
        try {
            store.bindings.emplace(next, Binding{key, std::move(panel)});
        } catch (...) {
            store.buildings.erase(key);
            throw;
        }
        store.last_handle = next;
        *handle = next;
        signals::emit(signals::panel(spec->session, spec->building, 0), MBF_EVENT_INVENTORY_CREATED);
        return MBF_OK;
    } catch (...) {
        return MBF_ERROR;
    }
}

uint32_t state(uint64_t handle, MbfInventoryState* result) noexcept {
    if (!full(result)) {
        return MBF_INVALID;
    }
    try {
        const auto* panel = bound_panel(handle);
        if (!panel) {
            return MBF_NOT_FOUND;
        }
        const auto count = panel->inventory().records().size();
        if (count > std::numeric_limits<uint32_t>::max()) {
            return MBF_ERROR;
        }
        *result = {sizeof(MbfInventoryState), static_cast<uint32_t>(count), panel->key().revision};
        return MBF_OK;
    } catch (...) {
        return MBF_ERROR;
    }
}

uint32_t item(uint64_t handle, uint64_t revision, uint32_t index, MbfInventoryItem* result) noexcept {
    if (!full(result)) {
        return MBF_INVALID;
    }
    try {
        const auto* panel = bound_panel(handle);
        if (!panel) {
            return MBF_NOT_FOUND;
        }
        if (panel->key().revision != revision) {
            return MBF_STALE;
        }
        const auto& records = panel->inventory().records();
        if (index >= records.size()) {
            return MBF_NOT_FOUND;
        }
        const auto& record = records[index];
        MbfInventoryItem copy{sizeof(MbfInventoryItem), record.slots, record.serial, record.condition};
        if (record.id.size() >= sizeof(copy.id) || record.category.size() >= sizeof(copy.category)) {
            return MBF_ERROR;
        }
        std::memcpy(copy.id, record.id.c_str(), record.id.size() + 1);
        std::memcpy(copy.category, record.category.c_str(), record.category.size() + 1);
        *result = copy;
        return MBF_OK;
    } catch (...) {
        return MBF_ERROR;
    }
}

uint32_t preview(const MbfInventoryChange* command, MbfInventoryTicket* result) noexcept {
    if (!full(command) || !full(result)) {
        return MBF_INVALID;
    }
    try {
        auto* binding = lookup(command->handle);
        if (!binding) {
            return MBF_NOT_FOUND;
        }
        binding->pending.reset();
        auto& panel = *binding->panel;
        if (command->revision != panel.key().revision) {
            return MBF_STALE;
        }
        EquipmentChange change{panel.key(), ChangeKind::remove, {}, command->serial, {}};
        if (command->equipmentId) {
            if (identifier(command->equipmentId).empty()) {
                return MBF_INVALID;
            }
            const auto* equipment = equipment_service().findEquipment(command->equipmentId);
            if (!equipment) {
                return MBF_NOT_FOUND;
            }
            change.kind = command->serial ? ChangeKind::replace : ChangeKind::install;
            change.category = equipment->category;
            change.equipment = equipment->id;
        } else {
            if (!command->serial) {
                return MBF_INVALID;
            }
            const auto& records = panel.inventory().records();
            const auto found = std::find_if(records.begin(), records.end(), [command](const auto& entry) {
                return entry.serial == command->serial;
            });
            if (found == records.end()) {
                return MBF_NOT_FOUND;
            }
            change.category = found->category;
        }
        auto proposed = panel.preview(change);
        if (!proposed.result.allowed()) {
            return status(proposed.result);
        }
        if (proposed.permanent_removal) {
            return MBF_DENIED;
        }
        auto& counter = storage().last_token;
        if (counter == std::numeric_limits<uint64_t>::max()) {
            return MBF_ERROR;
        }
        binding->pending = std::make_unique<EquipmentPreview>(std::move(proposed));
        binding->token = ++counter;
        *result = {sizeof(MbfInventoryTicket), binding->token, binding->pending->result.serial};
        return MBF_OK;
    } catch (...) {
        return MBF_ERROR;
    }
}

uint32_t apply(uint64_t handle, uint64_t token) noexcept {
    try {
        auto* binding = lookup(handle);
        if (!binding) {
            return MBF_NOT_FOUND;
        }
        if (!binding->pending || token != binding->token) {
            return MBF_STALE;
        }
        Inventory before;
        if (signals::listening())
            before = binding->panel->inventory();
        const auto ticket = std::move(binding->pending);
        const bool replacement = ticket->change().kind != ChangeKind::remove;
        const auto result = status(binding->panel->apply(
            *ticket, Confirmation::normal, [handle, replacement](const std::string& id) {
                return grid::deposit_bound(handle, id, replacement);
            }));
        if (result == MBF_OK &&
            !grid::sync(handle, binding->panel->inventory(), binding->panel->conditions()))
            signals::modules(
                signals::panel(binding->key.first, binding->key.second, binding->panel->key().revision),
                before, binding->panel->inventory());
        return result;
    } catch (...) {
        return MBF_ERROR;
    }
}
uint32_t close(uint64_t handle) noexcept {
    try {
        auto& store = storage();
        const auto it = store.bindings.find(handle);
        if (it == store.bindings.end()) {
            return MBF_NOT_FOUND;
        }
        release_effects(*it->second.panel);
        unlink_building(handle);
        signals::emit(
            signals::panel(it->second.key.first, it->second.key.second, it->second.panel->key().revision),
            MBF_EVENT_INVENTORY_DESTROYED);
        store.buildings.erase(it->second.key);
        store.bindings.erase(it);
        return MBF_OK;
    } catch (...) {
        return MBF_ERROR;
    }
}
} // namespace

void reset_effect_bindings() noexcept {
    for (auto& [handle, b] : storage().bindings) {
        release_effects(*b.panel);
        b.panel->routes.clear();
        b.pending.reset();
        b.panel->effects_expired = true;
    }
}
const EquipmentPreview* pending_effects(uint64_t handle, uint64_t token) noexcept {
    auto* b = lookup(handle);
    return b && b->token == token && b->pending && b->pending->change().key == b->panel->key()
               ? b->pending.get()
               : nullptr;
}
signals::Event signals::binding(uint64_t handle) noexcept {
    auto* b = lookup(handle);
    return b ? panel(b->key.first, b->key.second, b->panel->key().revision) : Event{};
}
EquipmentPanel* bound_panel(uint64_t handle) noexcept {
    auto* entry = lookup(handle);
    return entry ? entry->panel.get() : nullptr;
}
const MbfInventoryApi& inventory_service() noexcept {
    static constexpr MbfInventoryApi table{
        sizeof(MbfInventoryApi), MBF_INVENTORY_VERSION, create, state, item, preview, apply, close};
    return table;
}
namespace {
void require_restore(bool valid, const char* message) {
    if (!valid) {
        throw std::invalid_argument(message);
    }
}
struct PanelStamp {
    PanelKey key;
    std::uint64_t token;
    bool pending;
    bool operator==(const PanelStamp&) const = default;
};
using SessionStamp = std::map<std::uint64_t, PanelStamp>;
SessionStamp stamp(std::uint64_t session) {
    SessionStamp result;
    for (const auto& item : storage().bindings) {
        const auto& binding = item.second;
        if (binding.key.first == session) {
            result.emplace(item.first,
                           PanelStamp{binding.panel->key(), binding.token, binding.pending != nullptr});
        }
    }
    return result;
}
} // namespace

save::BuildingState capture_inventories(std::uint64_t session, const save::Identities& identities,
                                        const save::LiveBuildings& buildings) {
    require_restore(session && identities.size() == buildings.size() &&
                        identities.size() == stamp(session).size(),
                    "Incomplete inventory snapshot");
    save::validate_saved_identities(identities);
    const auto matches = save::match_buildings(identities, buildings);
    const auto& store = storage();
    save::BuildingState result{identities, {}, {}};
    for (const auto& entry : matches) {
        const auto& id = entry.first;
        const auto building = entry.second;
        const auto it = store.buildings.find({session, building});
        require_restore(it != store.buildings.end(), "Unbound inventory");
        const auto& panel = *store.bindings.at(it->second).panel;
        result.equipment.emplace(id, panel.inventory());
        if (const auto* order = panel.order()) {
            result.orders.emplace(id, *order);
        }
        const auto& progress = panel.work();
        if (progress) {
            result.work.emplace(id, *progress);
        }
    }
    return result;
}

struct InventoryRestore::Plan {
    std::uint64_t source = 0, destination = 0, initial_handle = 0;
    SessionStamp original;
    ServiceState replacement;
    std::unique_ptr<InventoryHandles> handles = std::make_unique<InventoryHandles>();
};

InventoryRestore::InventoryRestore(std::uint64_t previous, std::uint64_t next, save::BuildingState saved,
                                   const save::LiveBuildings& buildings, const RebuiltPanels& panels)
    : plan_(std::make_unique<Plan>()) {
    require_restore(previous && next && (previous == next || stamp(next).empty()),
                    "Invalid inventory session");
    require_restore(buildings.size() == saved.identities.size() && buildings.size() == panels.size(),
                    "Incomplete building list");
    save::validate_buildings(saved);
    const auto matches = save::match_buildings(saved.identities, buildings);
    auto& plan = *plan_;
    plan.source = previous;
    plan.destination = next;
    plan.initial_handle = storage().last_handle;
    plan.original = stamp(previous);
    auto& staged = plan.replacement;
    staged.last_handle = plan.initial_handle;
    for (const auto& match : matches) {
        const auto& id = match.first;
        const auto building = match.second;
        const auto input = panels.find(building);
        require_restore(building && input != panels.end(), "Missing building layout");
        require_restore(staged.last_handle < std::numeric_limits<std::uint64_t>::max(),
                        "Inventory handle exhausted");
        const auto handle = ++staged.last_handle;
        auto panel =
            std::make_unique<EquipmentPanel>(handle, building, input->second.layout,
                                             std::move(saved.equipment.at(id)), input->second.properties);
        if (const auto order = saved.orders.find(id); order != saved.orders.end()) {
            Construction::restore(*panel, order->second, input->second.construction);
        } else if (const auto job = saved.work.find(id); job != saved.work.end()) {
            panel->refresh(input->second.properties, job->second);
        }
        const auto key = std::make_pair(next, building);
        staged.buildings.emplace(key, handle);
        staged.bindings.emplace(handle, Binding{key, std::move(panel)});
        plan.handles->emplace(id, handle);
    }
}
InventoryRestore::~InventoryRestore() = default;

std::unique_ptr<InventoryHandles> InventoryRestore::commit() {
    auto plan = std::move(plan_);
    require_restore(plan != nullptr, "Inventory load already consumed");
    auto& store = storage();
    require_restore(store.last_handle == plan->initial_handle && stamp(plan->source) == plan->original &&
                        (plan->source == plan->destination || stamp(plan->destination).empty()),
                    "Inventory changed during load");
    auto& staged = plan->replacement;
    // Finish all allocations before transferring unaffected panel ownership.
    for (const auto& item : store.bindings) {
        const auto& key = item.second.key;
        if (key.first == plan->source) {
            continue;
        }
        staged.bindings.try_emplace(item.first);
        staged.buildings.emplace(key, item.first);
    }
    static_assert(std::is_nothrow_move_assignable_v<Binding>);
    static_assert(std::is_nothrow_swappable_v<decltype(store.bindings)>);
    static_assert(std::is_nothrow_swappable_v<decltype(store.buildings)>);
    static_assert(std::is_nothrow_move_constructible_v<decltype(plan->handles)>);
    for (auto& item : store.bindings) {
        if (item.second.key.first != plan->source) {
            staged.bindings.find(item.first)->second = std::move(item.second);
        }
    }
    for (const auto& item : store.bindings)
        if (item.second.key.first == plan->source) {
            release_effects(*item.second.panel);
            unlink_building(item.first);
        }
    store.bindings.swap(staged.bindings);
    store.buildings.swap(staged.buildings);
    store.last_handle = staged.last_handle;
    if (signals::listening()) {
        signals::emit(signals::panel(plan->source, 0, 0), MBF_EVENT_INVENTORY_RESET);
        for (auto& [key, b] : store.bindings)
            if (b.key.first == plan->destination) {
                auto e = signals::panel(b.key.first, b.key.second, b.panel->key().revision);
                e.reason = MBF_CAUSE_RESTORE;
                signals::emit(e, MBF_EVENT_INVENTORY_RESTORED);
            }
        signals::emit(signals::panel(plan->destination, 0, 0), MBF_EVENT_INVENTORY_READY);
    }
    return std::move(plan->handles);
}
} // namespace mbf
