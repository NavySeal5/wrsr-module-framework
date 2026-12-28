#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>
namespace mbf::transformer {
enum class Family { power, heating, steam, water, sewage, bulk, conveyor, pipe };
struct Type {
    std::string_view name; // Name in the building file.
    const char* id;        // Module ID.
    unsigned kind;         // Native port kind.
    bool input, output;    // Native flags at +4 and +5.
    bool keepsHeight;      // The game does not move the port to the terrain.
    Family family;
    const wchar_t *label, *brief;
};
// The index in this table is the type number.
inline constexpr std::array<Type, 16> types{{
    {"MV", "mbf.test_mv", 8, true, true, false, Family::power, L"MV transformer", L"MV"},
    {"HV", "mbf.test_hv", 7, true, true, false, Family::power, L"HV transformer", L"HV"},
    {"HEATING_SMALL", "mbf.connection.heating_small", 11, true, true, true, Family::heating,
     L"Small heating connection", L"Heating S"},
    {"HEATING_BIG", "mbf.connection.heating_big", 12, true, true, true, Family::heating,
     L"Big heating connection", L"Heating B"},
    {"STEAM_INPUT", "mbf.connection.steam_input", 15, true, false, true, Family::steam, L"Steam input",
     L"Steam in"},
    {"STEAM_OUTPUT", "mbf.connection.steam_output", 15, false, true, true, Family::steam, L"Steam output",
     L"Steam out"},
    {"WATERPIPE_INPUT", "mbf.connection.waterpipe_input", 19, true, false, true, Family::water,
     L"Water input", L"Water in"},
    {"WATERPIPE_OUTPUT", "mbf.connection.waterpipe_output", 19, false, true, true, Family::water,
     L"Water output", L"Water out"},
    {"SEWAGE_INPUT", "mbf.connection.sewage_input", 20, true, false, true, Family::sewage, L"Sewage input",
     L"Sewage in"},
    {"SEWAGE_OUTPUT", "mbf.connection.sewage_output", 20, false, true, true, Family::sewage, L"Sewage output",
     L"Sewage out"},
    {"BULK_INPUT", "mbf.connection.bulk_input", 16, true, false, true, Family::bulk, L"Dry bulk input",
     L"Bulk in"},
    {"BULK_OUTPUT", "mbf.connection.bulk_output", 16, false, true, true, Family::bulk, L"Dry bulk output",
     L"Bulk out"},
    {"CONVEYOR_INPUT", "mbf.connection.conveyor_input", 6, true, false, true, Family::conveyor,
     L"Conveyor input", L"Conveyor in"},
    {"CONVEYOR_OUTPUT", "mbf.connection.conveyor_output", 6, false, true, true, Family::conveyor,
     L"Conveyor output", L"Conveyor out"},
    {"PIPE_INPUT", "mbf.connection.pipe_input", 4, true, false, true, Family::pipe, L"Fluid input",
     L"Pipe in"},
    {"PIPE_OUTPUT", "mbf.connection.pipe_output", 4, false, true, true, Family::pipe, L"Fluid output",
     L"Pipe out"},
}};
inline constexpr unsigned typeCount = static_cast<unsigned>(types.size());
// Default construction cost: workdays and tonnes. 0 means that the type does not use the material.
struct DefaultCost {
    float days, steel, concrete, mcomponents, ecomponents;
};
// Same order as 'types'.
inline constexpr std::array<DefaultCost, typeCount> defaultCosts{{
    {6, 0.5F, 0, 0, 0.2F},
    {12, 1.5F, 0, 0, 0.5F},
    {4, 0.5F, 0, 0, 0},
    {8, 1.5F, 0, 0, 0},
    {8, 1.2F, 0, 0.1F, 0},
    {8, 1.2F, 0, 0.1F, 0},
    {4, 0.4F, 0.5F, 0, 0},
    {4, 0.4F, 0.5F, 0, 0},
    {5, 0.3F, 1, 0, 0},
    {5, 0.3F, 1, 0, 0},
    {10, 2, 0, 0.3F, 0},
    {10, 2, 0, 0.3F, 0},
    {10, 2, 0, 0.3F, 0},
    {10, 2, 0, 0.3F, 0},
    {6, 0.8F, 0, 0.1F, 0},
    {6, 0.8F, 0, 0.1F, 0},
}};
inline constexpr unsigned none = std::numeric_limits<unsigned>::max();
// The cableway build tool uses a port index on the definition list without a count check.
// An added port is past the end of that list. Do not add ports to these buildings.
constexpr bool forbids_added_ports(unsigned permanentKind) {
    return permanentKind == 9;
}
// One bit for each type that a spot accepts.
enum class Access : std::uint32_t { mv = 1, hv = 2, shared = 3 };
constexpr bool has(Access access, unsigned type) {
    return type < typeCount && (static_cast<std::uint32_t>(access) >> type & 1);
}
constexpr Access only(unsigned type) {
    return static_cast<Access>(std::uint32_t{1} << type);
}
constexpr bool keeps_height(Access access) {
    for (unsigned t = 0; t < typeCount; ++t)
        if (has(access, t) && !types[t].keepsHeight)
            return false;
    return true;
}
// Kind and flags identify one type. Kind alone does not give the direction.
constexpr unsigned find_type(unsigned kind, bool input, bool output) {
    for (unsigned t = 0; t < typeCount; ++t)
        if (types[t].kind == kind && types[t].input == input && types[t].output == output)
            return t;
    return none;
}
using Profile = std::vector<Access>;
// Result of the check to move the last port record to another index.
enum class Move : unsigned {
    movable,
    tool_busy,
    special_building,
    unknown_kind,
    flagged,
    internal,
    unlinked,
    bad_node,
    no_entry,
    paired,
    gap_used
};
// One entry of the parallel vectors of a network node.
struct NodeLink {
    std::uint64_t building;
    std::int32_t index, paired;
};
// Plain copy of the network fields of one port record. 'links' is empty if the node cannot be read.
struct PortLink {
    unsigned kind{};
    unsigned flag{};
    std::uint64_t internal{}, segment{}, node{};
    bool segmentReadable{};
    std::optional<std::vector<NodeLink>> links;
    bool wired() const {
        return segment || node;
    }
};
struct MovePlan {
    Move why{Move::movable};
    unsigned entry{none}; // Position in the node vectors to patch. 'none' if no patch is necessary.
    bool operator==(const MovePlan&) const = default;
};
inline constexpr std::size_t nodeLimit = 100;
inline constexpr unsigned lockedBuildingType = 0x12C;
// Each wired port must have an entry with its current index in its node.
inline bool linked(const std::vector<PortLink>& ports, std::uint64_t building) {
    for (std::size_t i = 0; i < ports.size(); ++i) {
        const auto& port = ports[i];
        if (!port.wired())
            continue;
        if (!port.links || port.links->size() > nodeLimit)
            return false;
        bool found = false;
        for (const auto& link : *port.links)
            found |= link.building == building && link.index == static_cast<std::int32_t>(i);
        if (!found)
            return false;
    }
    return true;
}
// The plan to move the last record into 'gap'. A free last record needs no patch.
inline MovePlan plan_move(const std::vector<PortLink>& ports, std::uint64_t building, unsigned gap,
                          unsigned buildingType, bool toolBusy) {
    if (ports.empty() || gap + 1 >= ports.size() || !ports.back().wired())
        return {};
    const auto last = static_cast<std::int32_t>(ports.size() - 1);
    const auto target = static_cast<std::int32_t>(gap);
    const auto& moved = ports.back();
    if (toolBusy)
        return {Move::tool_busy};
    if (buildingType == lockedBuildingType)
        return {Move::special_building};
    bool known = false;
    for (const auto& type : types)
        known |= type.kind == moved.kind;
    if (!known)
        return {Move::unknown_kind};
    if (moved.flag)
        return {Move::flagged};
    if (moved.internal)
        return {Move::internal};
    if (!moved.segment || !moved.node || !moved.segmentReadable)
        return {Move::unlinked};
    for (const auto& port : ports)
        if (port.wired() && (!port.links || port.links->size() > nodeLimit))
            return {Move::bad_node};
    if (!linked(ports, building))
        return {Move::no_entry};
    for (const auto& port : ports)
        if (port.wired())
            for (const auto& link : *port.links) {
                if (link.building != building)
                    continue;
                if (link.paired == last || link.paired == target)
                    return {Move::paired};
                // A second node must not refer to the moved record.
                if (link.index == last && port.node != moved.node)
                    return {Move::no_entry};
            }
    MovePlan plan;
    unsigned matches = 0;
    for (std::size_t k = 0; k < moved.links->size(); ++k) {
        const auto& link = (*moved.links)[k];
        if (link.building != building)
            continue;
        if (link.index == target)
            return {Move::gap_used};
        if (link.index == last) {
            ++matches;
            plan.entry = static_cast<unsigned>(k);
            if (link.paired != -1)
                return {Move::paired};
        }
    }
    return matches == 1 ? plan : MovePlan{Move::no_entry};
}
enum class Block { none, absent, wired, stuck, tool };
struct Removal {
    Block block{Block::none};
    unsigned spot{none}; // The spot to disconnect.
};
// Native records before 'base' belong to the game. A grid slot can use any compatible spot.
struct Slots {
    Profile profile;
    unsigned base{}, limit{};
    std::vector<unsigned> typeCode, index;
    std::vector<bool> occupied;
    bool sealed{};   // Blocks installation. Removal stays possible.
    bool toolBusy{}; // The open line tool holds pointers into the port list.
    Slots() = default;
    Slots(Profile rules, unsigned permanent, unsigned moduleSlots)
        : profile(std::move(rules)), base(permanent), limit(moduleSlots), typeCode(profile.size()),
          index(profile.size(), none), occupied(profile.size()) {}
    bool operator==(const Slots&) const = default;
    unsigned size() const {
        unsigned n = base;
        for (auto i : index)
            if (i != none)
                ++n;
        return n;
    }
    bool valid() const {
        if (profile.empty() || !limit || index.size() != profile.size() ||
            occupied.size() != profile.size() || typeCode.size() != profile.size() ||
            base >= none - profile.size())
            return false;
        const auto count = size() - base;
        if (count > limit)
            return false;
        std::vector<bool> used(count);
        for (size_t p = 0; p < profile.size(); ++p) {
            const auto i = index[p], v = typeCode[p];
            const auto mask = static_cast<std::uint32_t>(profile[p]);
            if (!mask || mask >> typeCount)
                return false;
            if (i == none) {
                if (occupied[p] || v)
                    return false;
                continue;
            }
            if (!v || !has(profile[p], v - 1) || i < base || i - base >= count || used[i - base])
                return false;
            used[i - base] = true;
        }
        return true;
    }
    unsigned tail() const {
        const auto n = size();
        if (n > base)
            for (unsigned p = 0; p < index.size(); ++p)
                if (index[p] == n - 1)
                    return p;
        return none;
    }
    bool can_add(unsigned spot, unsigned type) const {
        return !toolBusy && valid() && !sealed && size() - base < limit && spot < profile.size() &&
               index[spot] == none && has(profile[spot], type);
    }
    // Automatic order: dedicated spots first, then shared spots. Used only without the game view overlay.
    unsigned target(unsigned type) const {
        for (const bool dedicated : {true, false})
            for (unsigned p = 0; p < profile.size(); ++p)
                if (can_add(p, type) && (profile[p] == only(type)) == dedicated)
                    return p;
        return none;
    }
    Slots added(unsigned spot, unsigned type) const {
        auto after = *this;
        if (!can_add(spot, type))
            return after;
        after.typeCode[spot] = type + 1;
        after.index[spot] = size();
        return after;
    }
    // 'last' tells if the last record can move into the index of this spot.
    Removal removal(unsigned spot, Move last) const {
        if (!valid() || spot >= profile.size() || index[spot] == none)
            return {Block::absent};
        if (toolBusy)
            return {Block::tool, spot};
        if (occupied[spot])
            return {Block::wired, spot};
        const auto end = tail();
        if (end != spot && occupied[end] && last != Move::movable)
            return {last == Move::tool_busy ? Block::tool : Block::stuck, end};
        return {};
    }
    Slots removed(unsigned spot, Move last) const {
        auto after = *this;
        if (removal(spot, last).block != Block::none)
            return after;
        after.typeCode[spot] = 0;
        after.index[tail()] = index[spot];
        after.index[spot] = none;
        return after;
    }
};
// A module cell refers to one spot.
struct Layout {
    std::vector<unsigned> cells;
    static Layout restore(const Slots& ports) {
        Layout out{};
        if (ports.valid()) {
            out.cells.assign(ports.limit, none);
            for (unsigned p = 0; p < ports.index.size(); ++p)
                if (ports.index[p] != none)
                    out.cells[ports.index[p] - ports.base] = p;
        }
        return out;
    }
    bool accepts_add(const Slots& ports, unsigned cell, unsigned spot, unsigned type) const {
        return cell < cells.size() && cells[cell] == none && ports.can_add(spot, type);
    }
    bool accepts_removal(const Slots& ports, unsigned cell, Move last) const {
        return cell < cells.size() && cells[cell] != none &&
               ports.removal(cells[cell], last).block == Block::none;
    }
};
// The cell of a new port. A free saved cell has priority. A reserved cell is the last choice.
inline unsigned free_cell(const std::vector<unsigned>& cells, unsigned saved,
                          const std::vector<unsigned>& reserved) {
    if (saved < cells.size() && cells[saved] == none)
        return saved;
    for (const bool avoid : {true, false})
        for (unsigned c = 0; c < cells.size(); ++c)
            if (cells[c] == none &&
                !(avoid && std::find(reserved.begin(), reserved.end(), c) != reserved.end()))
                return c;
    return none;
}
// One order that waits for its port.
struct Waiting {
    unsigned cell{}, spot{none}, type{};
};
// The spots and cells as they are after the orders. 'cells' has the cell of each order, or 'none'.
struct Projection {
    Slots slots;
    Layout layout;
    std::vector<unsigned> cells;
};
// Start at the selected cell. Each copy needs its own compatible spot.
inline std::vector<Waiting> placements(const Projection& after, unsigned first, unsigned type, unsigned count,
                                       const std::vector<unsigned>& spots = {}) {
    if (!spots.empty() && spots.size() != count)
        return {};
    auto slots = after.slots;
    auto layout = after.layout;
    std::vector<Waiting> result;
    for (unsigned i = 0; i < count; ++i) {
        const auto cell = i ? free_cell(layout.cells, none, {}) : first;
        const auto spot = spots.empty() ? slots.target(type) : spots.at(i);
        if (!layout.accepts_add(slots, cell, spot, type))
            break;
        result.push_back({cell, spot, type});
        layout.cells[cell] = spot;
        slots = slots.added(spot, type);
    }
    return result;
}
inline Projection project(const Slots& slots, const Layout& layout, const std::vector<Waiting>& orders) {
    Projection out{slots, layout, {}};
    // Existing orders keep their reservations while the tool is open.
    out.slots.toolBusy = false;
    for (size_t i = 0; i < orders.size(); ++i) {
        const auto& order = orders[i];
        std::vector<unsigned> later;
        for (size_t j = i + 1; j < orders.size(); ++j)
            later.push_back(orders[j].cell);
        unsigned cell = none;
        if (out.slots.can_add(order.spot, order.type))
            cell = free_cell(out.layout.cells, order.cell, later);
        if (cell != none) {
            out.slots = out.slots.added(order.spot, order.type);
            out.layout.cells[cell] = order.spot;
        }
        out.cells.push_back(cell);
    }
    out.slots.toolBusy = slots.toolBusy;
    return out;
}
} // namespace mbf::transformer
