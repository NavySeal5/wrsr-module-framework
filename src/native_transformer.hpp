#pragma once
#include "native_section.hpp"
#include "spot_pick.hpp"
namespace mbf::native {
inline constexpr char connectionCategory[] = "mbf.connections";
void cache_buildings(std::map<std::string, transformer::Building>&& buildings);
void append_connections(grid::Library&);
void add_connections(grid::Library&, const std::string& asset, const transformer::Building&,
                     uint32_t families);
bool supports_transformers(std::string_view) noexcept;
// 'families' has one bit for each connection family that permits installation.
void start_transformers(const TsmHost&, bool, uint32_t families);
void reset_transformers() noexcept;
// Restore the orders first. A mismatch blocks the inventory and keeps the native ports intact.
std::string capture_ports(const grid::Anchors&, const grid::Others&);
void restore_ports(std::string_view, const grid::Anchors&, const grid::Others&);
void service_transformers() noexcept;
std::shared_ptr<const grid::View> transformer_view(const grid::Site&, uint32_t, const Byte*);
bool module_current(const grid::View&);
unsigned module_limit(const grid::View&, unsigned, const std::string&);
// Removal uses the spot of the cell. Without selected spots, use the automatic order.
bool module_change(const grid::View&, unsigned, std::string_view, unsigned count = 1,
                   const std::vector<unsigned>& spots = {});
// Replaces the installed module of the cell. The connection view has no replacement.
bool module_replace(const grid::View&, unsigned, std::string_view);
// Adds the port of a complete order. It keeps the order if it must try again.
void activate_connection(const grid::Installation&, Byte* building) noexcept;
// A queued order of a saved file.
bool connection_can_start(const grid::Installation&) noexcept;
// Module construction of the game. Defined in native_installation.cpp.
// True only if the game setting is readable and maintenance is off.
bool maintenance_off() noexcept;
// ModuleConstruction is on. It does not depend on the game setting.
bool construction_enabled() noexcept;
// True if a change needs a construction order.
bool construction_requested() noexcept;
bool construction_available() noexcept;
// Null if a construction office can work on this building.
const wchar_t* construction_refusal(const Byte* building) noexcept;
// Copied markers for the game view. 'type' is the chosen type in pick mode, or 'none' to show one cell.
std::vector<transformer::Marker> spot_markers(const grid::View&, unsigned cell, unsigned type);
} // namespace mbf::native
