#include "slot_validation.hpp"

namespace mbf {
SlotResult check_slots(std::uint32_t capacity, std::uint32_t occupied, std::uint32_t requested) noexcept {
    if (occupied > capacity) {
        return SlotResult::invalid_occupancy;
    }
    if (requested == 0) {
        return SlotResult::invalid_request;
    }
    return requested <= capacity - occupied ? SlotResult::fits : SlotResult::insufficient_space;
}
} // namespace mbf
