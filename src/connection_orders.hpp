#pragma once
#include "connection_spots.hpp"
#include "grid.hpp"
#include <functional>

// Construction cost and construction orders of connection modules. No native or loader code.
namespace mbf::connections {
// A recipe without workdays is free: no materials and immediate installation.
grid::Recipe default_cost(unsigned type);
// A player setting: 'free' or a recipe. Throws std::invalid_argument.
grid::Recipe parse_cost(std::string_view);
// parse_cost for a setting that applies. It requests the materials of the recipe.
grid::Recipe setting_cost(std::string_view);
// Priority: building file type key, building file DEFAULT, player setting, built-in default.
grid::Recipe resolve_cost(unsigned type, const std::optional<grid::Recipe>& fileType,
                          const std::optional<grid::Recipe>& fileDefault,
                          const std::optional<grid::Recipe>& setting);

// The store of connection orders. A connection order has a spot.
// Refused if the inventory is not usable or a queued order of the building has the same spot.
bool add(grid::Installation ticket);
bool add_all(std::vector<grid::Installation> tickets);
// The head of this store.
std::unique_ptr<grid::Installation> order(const grid::Site&);
// All orders of one building in this store, in queue order. It does not call the grid.
std::vector<grid::Installation> queued(const grid::Site&);
std::size_t queue_size(const grid::Site&);
void clear() noexcept;
// Removes a queued order of one of the two stores. A started order stays.
bool cancel(const grid::Site&, uint64_t generation, bool connection);

// The head of a building and the heads of all buildings, of both kinds.
std::unique_ptr<grid::Installation> installation(const grid::Site&);
// One available head per site, in ascending site order.
std::vector<grid::Installation> installations();
bool transition(const grid::Installation&, grid::InstallPhase);
bool abandon(const grid::Installation&, bool writing = false);

// Save data in front of the grid payload. Empty without orders.
std::string encode(const grid::Anchors& live, const grid::Others& others,
                   const std::map<std::string, std::string>& saved = {});
// Removes the connection rows from the start of the payload. Throws std::invalid_argument.
// The rows have no site. restore() finds it from the anchor.
// The rank of a row is the number of grid orders of the building in front of it.
std::vector<grid::Installation> decode(std::string_view& payload);
// Replaces the store. Returns one log line for each dropped row.
std::vector<std::string> restore(std::vector<grid::Installation> rows, const grid::Anchors& live,
                                 const grid::Others& others,
                                 const std::function<bool(const grid::Installation&)>& canStart);
} // namespace mbf::connections
