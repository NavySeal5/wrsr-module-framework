#pragma once
#include "install_recipe.hpp"
#include <optional>

// Delivery of the materials that the offices do not deliver without another plugin. No native or
// loader code.
namespace mbf::resources {
// Receives each name one time. It must not call this unit.
using Sink = void (*)(const char* name) noexcept;
// Sends the non-native materials of a bill to the sink. Without a sink, they wait for one.
void request(const grid::Recipe&) noexcept;
void set_sink(Sink) noexcept;

// 'undelivered': the game knows the material, but the offices do not deliver it.
enum class Supply { delivered, undelivered, unknown };
// Empty if the game has no world now. It must not call the grid.
using Check = std::optional<Supply> (*)(const std::string& name) noexcept;
void set_check(Check) noexcept;
// A different world can have different materials.
void forget() noexcept;
// Native materials are delivered. Without a check or a world, all materials are.
Supply supply(const std::string& name) noexcept;
bool has_unknown(const grid::Recipe&) noexcept;
// The lines of grid::describe with a note at each material that the offices do not deliver.
std::vector<std::wstring> describe(const grid::Recipe&);
} // namespace mbf::resources
