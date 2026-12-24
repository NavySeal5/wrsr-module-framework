#pragma once

#include <mbf/api.h>
#include <string_view>

namespace mbf {
class Catalog;
Catalog registered_catalog();
// Use on the registration thread before binding inventories. Publish the entire package or none.
void register_definitions(std::string_view file, std::string_view bytes, std::string_view owner);
// Publish the new entries of a catalog that started as registered_catalog(). All or none.
void publish_definitions(const Catalog& combined);
[[nodiscard]] bool add_registered(Catalog& destination, const MbfEquipment& registration);
[[nodiscard]] const MbfApi& equipment_service() noexcept;
} // namespace mbf
