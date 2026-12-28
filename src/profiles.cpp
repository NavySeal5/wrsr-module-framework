#include "profiles.hpp"
#include "bill_reader.hpp"
#include "transformer.hpp"
#include <algorithm>
#include <cmath>
#include <map>
#include <stdexcept>
#include <utility>

namespace mbf {
namespace {
using jsonc::bill;
using jsonc::Reader;

// The module window accepts printable ASCII only.
bool printable(std::string_view text, std::size_t limit) {
    return !text.empty() && text.size() <= limit &&
           std::all_of(text.begin(), text.end(), [](char c) { return c >= 32 && c <= 126; });
}

std::string text(Reader& reader, std::size_t limit) {
    const auto at = reader.position();
    auto value = reader.string();
    if (!printable(value, limit))
        reader.error_at(at, "Expected 1 to " + std::to_string(limit) + " bytes of printable ASCII text");
    return value;
}

std::uint32_t unsigned_value(Reader& reader) {
    const auto at = reader.position();
    bool exact = false;
    const auto n = reader.number(&exact);
    if (!exact || n < 0 || n > std::numeric_limits<std::uint32_t>::max())
        reader.error_at(at, "Expected an unsigned 32-bit integer");
    return static_cast<std::uint32_t>(n);
}

std::string asset_name(Reader& reader) {
    const auto at = reader.position();
    auto name = reader.label();
    const bool vanilla =
        name.size() <= 63 && name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ"
                                                    "0123456789._-") == std::string::npos;
    if (!vanilla && !transformer::workshop_asset(name))
        reader.error_at(at, "Expected a game asset name or <item>/<folder> of at most 63 bytes");
    return name;
}

InitialModules initial_modules(Reader& reader) {
    const auto start = reader.position();
    InitialModules result;
    result.location = reader.location(start);
    reader.object([&](const std::string& field, std::size_t key) {
        if (field == "equipment")
            result.equipment = reader.id();
        else if (field == "count")
            result.count = reader.count();
        else
            reader.error_at(key, "Unknown initial property");
    });
    if (result.equipment.empty() || !result.count)
        reader.error_at(start, "Initial modules require equipment and count");
    return result;
}

ProfileGroup group(Reader& reader) {
    const auto start = reader.position();
    ProfileGroup result;
    result.location = reader.location(start);
    reader.object([&](const std::string& field, std::size_t key) {
        if (field == "category")
            result.category = reader.id();
        else if (field == "label")
            result.label = text(reader, 31);
        else if (field == "capacity") {
            result.capacity = reader.count();
            if (result.capacity > 128)
                reader.error_at(key, "Capacity exceeds 128");
        } else if (field == "initial")
            result.initial = initial_modules(reader);
        else
            reader.error_at(key, "Unknown group property");
    });
    if (result.category.empty() || result.label.empty() || !result.capacity)
        reader.error_at(start, "A group requires category, label and capacity");
    if (result.initial && result.initial->count > result.capacity)
        reader.error_at(start, "Initial count exceeds the capacity");
    return result;
}

ProfileReplacement replacement_entry(Reader& reader) {
    const auto start = reader.position();
    ProfileReplacement result;
    result.location = reader.location(start);
    result.position = start;
    reader.object([&](const std::string& field, std::size_t key) {
        if (field == "equipment")
            result.equipment = reader.id();
        else if (field == "bill")
            result.bill = bill(reader);
        else
            reader.error_at(key, "Unknown replacement property");
    });
    if (result.equipment.empty() || !result.bill)
        reader.error_at(start, "A replacement requires equipment and bill");
    return result;
}

ProfileModule module_entry(Reader& reader) {
    const auto start = reader.position();
    ProfileModule result;
    result.location = reader.location(start);
    reader.object([&](const std::string& field, std::size_t key) {
        if (field == "equipment")
            result.equipment = reader.id();
        else if (field == "details")
            result.details = text(reader, 59);
        else if (field == "effects") {
            reader.array([&] {
                if (result.effects.size() == 2)
                    reader.fail("More than two effect texts");
                result.effects.push_back(text(reader, 28));
            });
            if (result.effects.empty())
                reader.error_at(key, "Empty effects");
        } else if (field == "bill")
            result.bill = bill(reader);
        else if (field == "replacements") {
            reader.array([&] {
                if (result.replacements.size() == 127)
                    reader.fail("More than 127 replacements");
                result.replacements.push_back(replacement_entry(reader));
            });
            if (result.replacements.empty())
                reader.error_at(key, "Empty replacements");
        } else
            reader.error_at(key, "Unknown module property");
    });
    if (result.equipment.empty() || result.details.empty())
        reader.error_at(start, "A module requires equipment and details");
    Names old;
    for (const auto& item : result.replacements) {
        if (item.equipment == result.equipment)
            reader.error_at(item.position, "A module cannot replace itself");
        if (!old.insert(item.equipment).second)
            reader.error_at(item.position, "Duplicate replacement");
    }
    return result;
}

BuildingProfile profile(Reader& reader) {
    const auto start = reader.position();
    BuildingProfile result;
    result.location = reader.location(start);
    Names categories, equipment;
    reader.object([&](const std::string& field, std::size_t key) {
        if (field == "asset")
            result.asset = asset_name(reader);
        else if (field == "type")
            result.type = unsigned_value(reader);
        else if (field == "capacityProvider") {
            result.capacityProvider = text(reader, 21);
            if (result.capacityProvider.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789._-") !=
                std::string::npos)
                reader.error_at(key, "Invalid capacity provider name");
        } else if (field == "baseProduction") {
            const auto at = reader.position();
            bool exact = false;
            const auto n = reader.number(&exact);
            if (!std::isfinite(n) || n < 0 || n > 1)
                reader.error_at(at, "Expected a number from 0 to 1");
            result.baseProduction = n;
        } else if (field == "groups") {
            reader.array([&] {
                const auto at = reader.position();
                if (result.groups.size() == 32)
                    reader.fail("More than 32 groups");
                result.groups.push_back(group(reader));
                if (!categories.insert(result.groups.back().category).second)
                    reader.error_at(at, "Duplicate category");
            });
        } else if (field == "modules") {
            reader.array([&] {
                const auto at = reader.position();
                if (result.modules.size() == 128)
                    reader.fail("More than 128 modules");
                result.modules.push_back(module_entry(reader));
                if (!equipment.insert(result.modules.back().equipment).second)
                    reader.error_at(at, "Duplicate module");
            });
        } else
            reader.error_at(key, "Unknown profile property");
    });
    if (result.asset.empty() || result.groups.empty() || result.modules.empty())
        reader.error_at(start, "A profile requires asset, groups and modules");
    if (!result.capacityProvider.empty() && (result.groups.size() != 1 || result.groups[0].initial))
        reader.error_at(start, "A capacity provider requires one empty group");
    for (const auto& m : result.modules)
        for (const auto& item : m.replacements)
            if (!equipment.contains(item.equipment))
                reader.error_at(item.position, "The old module is not in the module list");
    return result;
}

std::string_view prefix(std::string_view id) {
    return id.substr(0, id.find(':'));
}

[[noreturn]] void reject(const std::string& location, const std::string& why) {
    throw std::invalid_argument(location + ": " + why);
}

std::string explain(const Decision& decision) {
    switch (decision.reason) {
    case Reason::conflict:
        return "conflict with " + decision.detail;
    case Reason::quantity_limit:
        return "the equipment limit is exceeded";
    case Reason::insufficient_space:
        return "not sufficient slots";
    case Reason::unmet_requirement:
        return "unmet requirement: " + decision.detail;
    default:
        return "installation refused";
    }
}

// Apply the registered rules in group order, as the module window does at the start.
void check_initial(const BuildingProfile& item, const Catalog& catalog) {
    SlotProfile slots;
    for (const auto& g : item.groups)
        if (!slots.define(prefix(g.category), g.category, {g.capacity}))
            reject(g.location, "invalid category " + g.category);
    Inventory inventory;
    for (const auto& g : item.groups) {
        if (!g.initial)
            continue;
        for (std::uint32_t i = 0; i < g.initial->count; ++i) {
            const auto result = inventory.install(slots, catalog, {}, g.initial->equipment);
            if (!result.allowed())
                reject(g.initial->location,
                       "cannot install " + g.initial->equipment + ", " + explain(result));
        }
    }
}
} // namespace

std::vector<BuildingProfile> read_profiles(std::string_view file, std::string_view utf8) {
    Reader reader(file, utf8);
    reader.skip();
    const auto start = reader.position();
    std::vector<BuildingProfile> result;
    Names assets;
    bool version = false;
    reader.object([&](const std::string& field, std::size_t key) {
        if (field == "$schema") {
            (void)reader.label();
        } else if (field == "version") {
            if (reader.count() != 1)
                reader.error_at(key, "Unsupported profile version");
            version = true;
        } else if (field == "profiles") {
            reader.array([&] {
                const auto at = reader.position();
                result.push_back(profile(reader));
                if (!assets.insert(result.back().asset).second)
                    reader.error_at(at, "Duplicate asset");
            });
        } else
            reader.error_at(key, "Unknown profile file property");
    });
    reader.end();
    if (!version || result.empty())
        reader.error_at(start, "Supply version 1 and at least one building profile");
    return result;
}

void check_assets(const std::vector<BuildingProfile>& profiles) {
    std::map<std::string_view, const BuildingProfile*> assets;
    for (const auto& item : profiles) {
        const auto [first, added] = assets.emplace(item.asset, &item);
        if (!added)
            reject(item.location, "duplicate asset " + item.asset + " in " + first->second->location);
    }
}

std::vector<std::string> check_profiles(const std::vector<BuildingProfile>& profiles, const Catalog& catalog,
                                        std::string_view owner, const Names& required,
                                        const Names& external) {
    std::vector<std::string> warnings;
    for (const auto& item : profiles) {
        std::map<std::string_view, const ProfileGroup*> groups;
        Names namespaces, modules;
        for (const auto& g : item.groups) {
            const auto space = prefix(g.category);
            if (space != owner && !required.contains(space))
                reject(g.location, "category " + g.category + " needs a required dependency");
            groups.emplace(g.category, &g);
            namespaces.emplace(space);
        }
        for (const auto& m : item.modules) {
            modules.insert(m.equipment);
            const auto space = prefix(m.equipment);
            const auto* definition = catalog.find(m.equipment);
            if (!definition) {
                if (!external.contains(space) || !namespaces.contains(space))
                    reject(m.location, "unknown equipment " + m.equipment);
                warnings.push_back(m.location + ": unverified equipment from a plugin: " + m.equipment);
                continue;
            }
            const auto group = groups.find(definition->category);
            if (group == groups.end())
                reject(m.location, "no group has the category " + definition->category);
            if (space != prefix(definition->category))
                reject(m.location, "equipment and category namespaces differ: " + m.equipment);
            if (!item.capacityProvider.empty() && definition->slots != 1)
                reject(m.location, "A capacity provider requires one slot per module");
            if (definition->slots > group->second->capacity)
                reject(m.location, m.equipment + " does not fit in its group");
            const auto& name = definition->rules.display_name;
            if (!name.empty() && !printable(name, 35))
                reject(m.location,
                       "the name of " + m.equipment + " must have at most 35 bytes of printable ASCII text");
        }
        // Plugin equipment has no category here. The check occurs when the plugin has registered.
        for (const auto& m : item.modules) {
            const auto* definition = catalog.find(m.equipment);
            for (const auto& entry : m.replacements) {
                const auto* old = catalog.find(entry.equipment);
                if (definition && old && definition->category != old->category)
                    reject(entry.location,
                           entry.equipment + " belongs to a different category than " + m.equipment);
            }
        }
        bool complete = true;
        for (const auto& g : item.groups) {
            if (!g.initial)
                continue;
            const auto& start = *g.initial;
            if (!modules.contains(start.equipment))
                reject(start.location, start.equipment + " is not in the module list");
            const auto* definition = catalog.find(start.equipment);
            if (!definition) {
                // The module check above accepted this plugin equipment.
                complete = false;
                continue;
            }
            if (definition->category != g.category)
                reject(start.location, start.equipment + " belongs to the category " + definition->category);
            if (std::uint64_t{definition->slots} * start.count > g.capacity)
                reject(start.location, "initial modules exceed the capacity");
        }
        if (complete)
            check_initial(item, catalog);
        else
            warnings.push_back(item.location + ": unverified initial modules of " + item.asset);
    }
    return warnings;
}
} // namespace mbf
