#include "equipment.hpp"
#include "building_modules.hpp"
#include "building_wear.hpp"
#include "definitions.hpp"
#include "effects.hpp"
#include "grid.hpp"
#include "identifier.hpp"
#include "inventory_service.hpp"
#include "production.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>

namespace {
using mbf::identifier;

struct Entry {
    explicit Entry(std::string_view value) : category(value) {}
    std::string category;
    MbfEquipment record{};
    mbf::Rules rules;
};

// Each map node owns both strings. No entry moves or changes after registration.
auto& registry() {
    static std::map<std::string, Entry, std::less<>> entries;
    return entries;
}

std::uint32_t register_equipment(const MbfEquipment* equipment) noexcept {
    if (!equipment || equipment->structSize < sizeof(MbfEquipment) || equipment->slots == 0) {
        return MBF_INVALID;
    }
    const auto id = identifier(equipment->id);
    const auto category = identifier(equipment->category);
    if (id.empty() || category.empty()) {
        return MBF_INVALID;
    }
    try {
        auto [it, added] = registry().try_emplace(std::string(id), category);
        if (!added) {
            return MBF_DUPLICATE;
        }
        it->second.record = {sizeof(MbfEquipment), it->first.c_str(), it->second.category.c_str(),
                             equipment->slots};
        return MBF_OK;
    } catch (...) {
        return MBF_ERROR;
    }
}

const MbfEquipment* find_equipment(const char* text) noexcept {
    const auto id = identifier(text);
    if (id.empty()) {
        return nullptr;
    }
    try {
        const auto& entries = registry();
        const auto it = entries.find(id);
        return it == entries.end() ? nullptr : &it->second.record;
    } catch (...) {
        return nullptr;
    }
}
} // namespace

mbf::Catalog mbf::registered_catalog() {
    auto& entries = registry();
    Catalog existing;
    for (const auto& pair : entries) {
        if (!existing.add(pair.second.record, pair.second.rules)) {
            throw std::logic_error("Invalid equipment registry");
        }
    }
    return existing;
}
void mbf::register_definitions(std::string_view file, std::string_view bytes, std::string_view owner) {
    publish_definitions(read_definitions(file, bytes, owner, registered_catalog()));
}
void mbf::publish_definitions(const Catalog& combined) {
    auto& entries = registry();
    std::map<std::string, Entry, std::less<>> pending;
    for (const auto& pair : combined.definitions()) {
        if (entries.contains(pair.first)) {
            continue;
        }
        const auto& d = pair.second;
        auto it = pending.try_emplace(d.id, d.category).first;
        auto& entry = it->second;
        entry.record = {sizeof(MbfEquipment), it->first.c_str(), entry.category.c_str(), d.slots};
        entry.rules = d.rules;
    }
    // Node transfer preserves both strings and all previously published C pointers.
    validate_effects(combined);
    // A new ID cannot have an earlier binding of bindBuilding. That call needs a registered ID.
    for (const auto& [id, entry] : pending)
        if (entry.rules.repair.source != WearSource::exempt)
            grid::bind_wear(id, entry.rules.repair.share, entry.rules.repair.source);
    entries.merge(pending);
}

bool mbf::add_registered(Catalog& destination, const MbfEquipment& registration) {
    const auto& records = registry();
    const auto found = records.find(identifier(registration.id));
    return found != records.end() && &found->second.record == &registration &&
           destination.add(registration, found->second.rules);
}

const MbfApi& mbf::equipment_service() noexcept {
    static const MbfWearExtension table{{{{{{sizeof(MbfWearExtension), MBF_API_VERSION, register_equipment,
                                             find_equipment, &inventory_service()},
                                            &building_service()},
                                           &grid::service()},
                                          &effect_service()},
                                         &production::service()},
                                        &building_wear::service()};
    return table.previous.previous.previous.previous.base;
}
