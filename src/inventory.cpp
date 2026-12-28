#include "inventory.hpp"
#include "identifier.hpp"
#include "slot_validation.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace mbf {
namespace {
std::string_view owner(std::string_view key) {
    return key.substr(0, key.find(':'));
}

bool valid_id(const std::string& key) {
    return !key.empty() && identifier(key.c_str()) == key;
}

bool valid_requirements(const std::vector<Requirement>& checks) {
    return std::all_of(checks.begin(), checks.end(),
                       [](const auto& item) { return !item.message.empty() && item.test; });
}

bool compatible(const Installed& item, const Definition& definition) {
    return definition.category == item.category && definition.slots == item.slots;
}

bool accepts(const Category& category, const Definition& definition) {
    const auto mod = owner(definition.id);
    return category.shared || mod == owner(definition.category) || category.allowed_mods.contains(mod);
}

Decision evaluate(const std::vector<Requirement>& checks, const Conditions& context,
                  CheckMode mode = CheckMode::all) {
    for (const auto& check : checks) {
        // A consumer supplies live properties only after it links the inventory.
        if (mode == CheckMode::savedEquipment && check.needsProperty)
            continue;
        try {
            if (!check.test(context)) {
                return {Reason::unmet_requirement, check.message};
            }
        } catch (...) {
            return {Reason::invalid_check, check.message};
        }
    }
    return {};
}

bool conflict(const Definition& candidate, const Installed& other, const Catalog& catalog) {
    if (candidate.rules.excludes.contains(other.id)) {
        return true;
    }
    const auto* definition = catalog.find(other.id);
    if (!definition || !compatible(other, *definition)) {
        return false;
    }
    const auto& group = candidate.rules.exclusive_group;
    return definition->rules.excludes.contains(candidate.id) ||
           (!group.empty() && group == definition->rules.exclusive_group);
}
} // namespace

bool SlotProfile::define(std::string_view mod, std::string id, const Category& category) {
    if (!valid_id(id) || mod != owner(id)) {
        return false;
    }
    return categories_.try_emplace(std::move(id), category).second;
}

bool SlotProfile::extend(std::string_view mod, std::string_view id, std::uint32_t extra) {
    const auto it = categories_.find(id);
    if (it == categories_.end() || extra == 0) {
        return false;
    }
    auto& category = it->second;
    if ((mod != owner(id) && !category.extension_mods.contains(mod)) ||
        extra > std::numeric_limits<std::uint32_t>::max() - category.capacity) {
        return false;
    }
    category.capacity += extra;
    return true;
}

const Category* SlotProfile::find(std::string_view id) const {
    const auto it = categories_.find(id);
    return it == categories_.end() ? nullptr : &it->second;
}

Predicate property_in(std::string key, double low, double high) {
    if (key.empty() || !std::isfinite(low) || !std::isfinite(high) || low > high) {
        throw std::invalid_argument("Invalid property interval");
    }
    return [key = std::move(key), low, high](const Conditions& context) {
        const auto it = context.properties.find(key);
        return it != context.properties.end() && it->second >= low && it->second <= high;
    };
}

Predicate quantity_in(std::string equipment, std::uint32_t low, std::uint32_t high) {
    if (!valid_id(equipment) || low > high) {
        throw std::invalid_argument("Invalid equipment interval");
    }
    return [equipment = std::move(equipment), low, high](const Conditions& context) {
        const auto it = context.installed.find(equipment);
        const auto count = it == context.installed.end() ? 0u : it->second;
        return count >= low && count <= high;
    };
}

Predicate all_of(std::vector<Predicate> tests) {
    return [tests = std::move(tests)](const Conditions& context) {
        return std::all_of(tests.begin(), tests.end(), [&](const auto& check) { return check(context); });
    };
}

Predicate any_of(std::vector<Predicate> tests) {
    return [tests = std::move(tests)](const Conditions& context) {
        return std::any_of(tests.begin(), tests.end(), [&](const auto& check) { return check(context); });
    };
}

Predicate negate(Predicate test) {
    return [test = std::move(test)](const Conditions& context) { return !test(context); };
}

bool Catalog::add(const MbfEquipment& record, Rules rules) {
    if (record.structSize < sizeof(MbfEquipment) || !record.slots || !rules.limit ||
        !valid_requirements(rules.installation) || !valid_requirements(rules.operation) ||
        !std::all_of(rules.excludes.begin(), rules.excludes.end(), valid_id) ||
        (!rules.exclusive_group.empty() && !valid_id(rules.exclusive_group))) {
        return false;
    }
    const auto id = identifier(record.id);
    const auto category = identifier(record.category);
    if (id.empty() || category.empty()) {
        return false;
    }
    return entries_
        .try_emplace(std::string(id),
                     Definition{std::string(id), std::string(category), record.slots, std::move(rules)})
        .second;
}

const Definition* Catalog::find(std::string_view id) const {
    const auto it = entries_.find(id);
    return it == entries_.end() ? nullptr : &it->second;
}

Inventory::Inventory(std::vector<Installed> records, InstanceId last_serial)
    : records_(std::move(records)), last_serial_(last_serial) {
    std::set<InstanceId> serials;
    Quantities counts;
    for (const auto& item : records_) {
        auto& used = counts[item.category];
        if (!item.serial || item.serial > last_serial || !serials.insert(item.serial).second ||
            !valid_id(item.id) || !valid_id(item.category) || !item.slots ||
            item.slots > std::numeric_limits<std::uint32_t>::max() - used || !std::isfinite(item.condition) ||
            item.condition < 0 || item.condition > 1) {
            throw std::invalid_argument("Invalid installed equipment record");
        }
        used += item.slots;
    }
}

std::uint32_t Inventory::occupied(std::string_view category) const {
    std::uint32_t count = 0;
    for (const auto& item : records_) {
        if (item.category == category) {
            count += item.slots;
        }
    }
    return count;
}

Quantities Inventory::quantities(const Catalog& catalog, InstanceId skip) const {
    Quantities result;
    for (const auto& item : records_) {
        const auto* found = catalog.find(item.id);
        if (item.serial != skip && found && compatible(item, *found)) {
            ++result[item.id];
        }
    }
    return result;
}

Decision Inventory::preview(const SlotProfile& profile, const Catalog& catalog, const Properties& properties,
                            std::string_view id, InstanceId replace, CheckMode mode) const {
    const auto* definition = catalog.find(id);
    if (!definition) {
        return {Reason::missing_definition, std::string(id)};
    }
    if (last_serial_ == std::numeric_limits<InstanceId>::max()) {
        return {Reason::id_exhausted, {}};
    }
    const auto* category = profile.find(definition->category);
    if (!category || !accepts(*category, *definition)) {
        return {Reason::incompatible, definition->category};
    }
    bool found = replace == 0;
    std::uint32_t count = 0;
    std::uint32_t used = 0;
    for (const auto& item : records_) {
        if (item.serial == replace) {
            found = true;
            continue;
        }
        if (item.category == definition->category) {
            used += item.slots;
        }
        if (item.id == id) {
            ++count;
        }
        if (conflict(*definition, item, catalog)) {
            return {Reason::conflict, item.id};
        }
    }
    if (!found) {
        return {Reason::unknown_instance, {}};
    }
    if (count >= definition->rules.limit) {
        return {Reason::quantity_limit, definition->id};
    }
    if (check_slots(category->capacity, used, definition->slots) != SlotResult::fits) {
        return {Reason::insufficient_space, definition->category};
    }
    return evaluate(definition->rules.installation, {properties, quantities(catalog, replace)}, mode);
}

Decision Inventory::install(const SlotProfile& profile, const Catalog& catalog, const Properties& properties,
                            std::string_view id, InstanceId replace) {
    Decision check = preview(profile, catalog, properties, id, replace);
    if (!check.allowed()) {
        return check;
    }
    const auto& definition = *catalog.find(id);
    Installed item{last_serial_ + 1, definition.id, definition.category, definition.slots,
                   definition.rules.display_name};
    if (replace == 0) {
        records_.push_back(std::move(item));
    } else {
        const auto it = std::find_if(records_.begin(), records_.end(),
                                     [replace](const auto& entry) { return entry.serial == replace; });
        *it = std::move(item);
    }
    ++last_serial_;
    return {Reason::ok, {}, last_serial_};
}

Decision Inventory::operation(const SlotProfile& profile, const Catalog& catalog,
                              const Properties& properties, InstanceId serial) const {
    const auto it = std::find_if(records_.begin(), records_.end(),
                                 [serial](const auto& item) { return item.serial == serial; });
    if (it == records_.end()) {
        return {Reason::unknown_instance, {}};
    }
    const auto* definition = catalog.find(it->id);
    if (!definition) {
        return {Reason::missing_definition, it->id};
    }
    const auto* category = profile.find(it->category);
    if (!compatible(*it, *definition) || !category || !accepts(*category, *definition) ||
        occupied(it->category) > category->capacity) {
        return {Reason::incompatible, it->category};
    }
    for (const auto& other : records_) {
        if (other.serial != serial && conflict(*definition, other, catalog)) {
            return {Reason::conflict, other.id};
        }
    }
    auto counts = quantities(catalog, 0);
    if (counts[it->id] > definition->rules.limit) {
        return {Reason::quantity_limit, it->id};
    }
    return evaluate(definition->rules.operation, {properties, counts});
}

bool Inventory::remove(InstanceId serial) {
    return std::erase_if(records_, [serial](const auto& item) { return item.serial == serial; }) != 0;
}
} // namespace mbf
