#pragma once
#include "grid.hpp"
#include <mbf/inventory_events.h>
namespace mbf::signals {
using Event = MbfInventoryEvent;
extern const MbfInventoryEventsApi api;
bool listening() noexcept;
Event binding(uint64_t handle) noexcept;
void dispatch() noexcept;
void copy(auto& target, std::string_view value) noexcept {
    auto length = value.copy(target, sizeof(target) - 1);
    target[length] = 0;
}
Event site(const grid::Site&, std::string_view anchor, uint64_t revision = 0, uint32_t type = 0) noexcept;
Event panel(uint64_t session, uint64_t building, uint64_t revision) noexcept;
void emit(Event event, uint32_t type) noexcept;
void changed(Event event) noexcept;
void availability(uint32_t value, uint32_t reason = MBF_CAUSE_GAME) noexcept;
void reset() noexcept;
void modules(Event event, const Inventory& before, const Inventory& after, bool layout = false) noexcept;
void condition(Event event, const Installed& item, double before, double after) noexcept;
void order(const grid::Installation&, uint32_t type, bool summary = true) noexcept;
} // namespace mbf::signals
