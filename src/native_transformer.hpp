#pragma once
#include "native_section.hpp"
#include "spot_pick.hpp"
namespace mbf::native {
bool supports_transformers(std::string_view) noexcept;
// 'families' has one bit for each connection family that permits installation.
void start_transformers(const TsmHost&, bool, uint32_t families);
void reset_transformers() noexcept;
void service_transformers() noexcept;
std::shared_ptr<const grid::View> transformer_view(const grid::Site&, uint32_t, const Byte*);
bool module_current(const grid::View&);
// Removal uses the spot of the cell. An installation without a spot uses the automatic order.
bool module_change(const grid::View&, unsigned, std::string_view, unsigned spot = transformer::none);
// Copied markers for the game view. 'type' is the chosen type in pick mode, or 'none' to show one cell.
std::vector<transformer::Marker> spot_markers(const grid::View&, unsigned cell, unsigned type);
} // namespace mbf::native
