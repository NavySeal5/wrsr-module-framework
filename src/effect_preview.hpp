#pragma once
#include "inventory.hpp"
namespace mbf {
// Design values. The grid supplies the category sizes before slot expansion.
std::vector<std::wstring> effect_preview(std::string_view asset, const SlotProfile& slots,
                                         const Catalog& catalog, const Inventory& before,
                                         const Inventory& after, const Properties& conditions,
                                         const Quantities& bases = {});
} // namespace mbf
