#pragma once

#include "construction.hpp"
#include "save_codec.hpp"
#include <optional>

namespace mbf::save {
// The adapter must supply a canonical location and an authoritative instance ID
// or a construction sequence which never repeats at that site. A day alone is insufficient.
struct BuildingIdentity {
    std::string location;
    std::string type;
    std::optional<std::uint32_t> day;
    std::string permanent;
    std::optional<std::uint64_t> site_sequence;
    bool operator==(const BuildingIdentity&) const = default;
};

using Identities = std::map<std::string, BuildingIdentity, std::less<>>;
using LiveBuildings = std::map<std::uint64_t, BuildingIdentity>;
using Matches = std::map<std::string, std::uint64_t, std::less<>>;

struct BuildingState {
    Identities identities;
    Inventories equipment;
    std::map<std::string, WorkStatus, std::less<>> work{};
    std::map<std::string, WorkOrder, std::less<>> orders{};
};

void validate_buildings(const BuildingState& state);
void validate_saved_identities(const Identities& saved);

// Session handles occur only in the live input and result. Never serialize them.
[[nodiscard]] Matches match_buildings(const Identities& saved, const LiveBuildings& live);
[[nodiscard]] std::string encode_buildings(const BuildingState& state);
[[nodiscard]] BuildingState decode_buildings(std::string_view bytes);
} // namespace mbf::save
