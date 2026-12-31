#include "profiles.hpp"
#include "bill_reader.hpp"
#include "identifier.hpp"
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
    if (!vanilla && !ports::workshop_asset(name))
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
            if (reader.at('{')) {
                result.formula = read_formula(reader);
                result.capacity = result.formula->maximum;
            } else
                result.capacity = reader.count();
            if (result.capacity > 128)
                reader.error_at(key, "Capacity exceeds 128");
        } else if (field == "shared")
            result.shared = reader.boolean();
        else if (field == "allowExtensions")
            reader.array([&] { result.extensions.insert(reader.label()); });
        else if (field == "initial")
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
        } else if (field == "requirements") {
            reader.array([&] {
                if (result.requirements.size() == 8)
                    reader.fail("More than eight requirement texts");
                auto line = text(reader, 160);
                if (line.find_first_not_of(' ') == std::string::npos)
                    reader.error_at(key, "Blank requirement text");
                result.requirements.push_back(std::move(line));
            });
            if (result.requirements.empty())
                reader.error_at(key, "Empty requirements");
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
        else if (field == "selector")
            result.selector = read_selector(reader);
        else if (field == "extraSlots")
            reader.object([&](const std::string& category, std::size_t pos) {
                if (identifier(category.c_str()) != category)
                    reader.error_at(pos, "Invalid slot category");
                const auto count = reader.count();
                if (count > 128)
                    reader.error_at(pos, "Extra capacity exceeds 128");
                result.extraSlots.emplace(category, count);
            });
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
    if (result.selector) {
        if (!result.asset.empty() || result.type || !result.capacityProvider.empty() ||
            result.baseProduction != 1 || (result.modules.empty() && result.extraSlots.empty()))
            reader.error_at(start, "A contribution requires a selector and modules or extra slots. Keep base "
                                   "settings on explicit profiles");
    } else {
        if (result.asset.empty() || result.groups.empty() || result.modules.empty())
            reader.error_at(start, "A profile requires asset, groups and modules");
        if (!result.extraSlots.empty() || std::any_of(result.groups.begin(), result.groups.end(),
                                                      [](const auto& g) { return g.formula.has_value(); }))
            reader.error_at(start, "Use a selector for calculated or extra slots");
    }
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
        if (!slots.define(prefix(g.category), g.category, {g.capacity, g.shared, {}, {}}))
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
void contribute(BuildingProfile& base, const BuildingProfile& part, BuildingFacts& facts,
                const Catalog& catalog, const std::string& owner, const ProfileRestrictions& plugin) {
    auto group = [&](const std::string& id) {
        return std::find_if(base.groups.begin(), base.groups.end(),
                            [&](const auto& g) { return g.category == id; });
    };
    if (plugin.locked)
        throw std::invalid_argument("asset has a plugin profile that owns the layout");
    if (!base.capacityProvider.empty())
        throw std::invalid_argument("site capacity provider owns the layout");
    for (auto g : part.groups) {
        if (plugin.categories.contains(g.category))
            throw std::invalid_argument("category " + g.category + " belongs to a plugin profile");
        if (g.formula) {
            g.capacity = g.formula->evaluate(facts);
            if (!g.capacity)
                throw std::invalid_argument("no design value for " + g.formula->basedOn);
        }
        if (g.initial && g.initial->count > g.capacity)
            throw std::invalid_argument("initial modules exceed calculated capacity");
        auto old = group(g.category);
        if (old != base.groups.end()) {
            if (old->capacity != g.capacity || old->shared != g.shared || old->label != g.label ||
                old->extensions != g.extensions || old->initial || g.initial)
                throw std::invalid_argument("conflicting category " + g.category + " in " + old->location);
            continue;
        }
        base.groups.push_back(std::move(g));
    }
    for (const auto& [id, count] : part.extraSlots) {
        const auto g = group(id);
        if (g == base.groups.end() || (!g->extensions.contains(owner) && prefix(id) != owner) ||
            count > 128 - g->capacity)
            throw std::invalid_argument("cannot extend " + id);
        g->capacity += count;
    }
    for (const auto& m : part.modules) {
        if (plugin.equipment.contains(m.equipment))
            throw std::invalid_argument("module " + m.equipment + " belongs to a plugin profile");
        const auto* def = catalog.find(m.equipment);
        if (!def)
            throw std::invalid_argument("missing module " + m.equipment);
        const auto g = group(def->category);
        if (g == base.groups.end() || def->slots > g->capacity ||
            (!g->shared && prefix(m.equipment) != prefix(g->category)))
            throw std::invalid_argument("missing, private or small category " + def->category);
        for (const auto& effect : def->rules.effects) {
            if (effect.property != "mbf:module_slots")
                continue;
            const auto target = group(effect.filter.category);
            if (target == base.groups.end() ||
                (!target->extensions.contains(owner) && prefix(target->category) != owner))
                throw std::invalid_argument("missing or private expansion target " + effect.filter.category);
        }
        const auto earlier =
            std::find_if(base.modules.begin(), base.modules.end(),
                         [&](const auto& existing) { return existing.equipment == m.equipment; });
        if (earlier != base.modules.end())
            throw std::invalid_argument("duplicate module " + m.equipment + " from " + earlier->location);
        base.modules.push_back(m);
    }
    if (base.groups.size() + plugin.categories.size() > 32 ||
        base.modules.size() + plugin.equipment.size() > 128)
        throw std::invalid_argument("combined profile exceeds limits");
    if (base.asset.empty()) {
        base.asset = facts.asset;
        base.location = part.location;
    }
}

// A module or an expansion can require a category without naming it in the selector.
void wait_for_groups(const BuildingProfile& part, const Catalog& catalog, const Names& possible,
                     const Names& present, Names& waiting) {
    auto require = [&](const std::string& id) {
        if (possible.contains(id) && !present.contains(id) &&
            std::none_of(part.groups.begin(), part.groups.end(),
                         [&](const auto& g) { return g.category == id; }))
            waiting.insert(id);
    };
    for (const auto& entry : part.extraSlots)
        require(entry.first);
    for (const auto& module : part.modules) {
        if (const auto* def = catalog.find(module.equipment)) {
            require(def->category);
            for (const auto& effect : def->rules.effects)
                if (effect.property == "mbf:module_slots")
                    require(effect.filter.category);
        }
    }
}
} // namespace

std::vector<std::string> resolve_contributions(BuildingProfile& base, BuildingFacts& facts,
                                               std::span<const ProfileContribution> contributions,
                                               const Catalog& catalog, const NamedSelectors& selectors,
                                               const ProfileRestrictions& plugin) {
    std::vector<std::string> messages;
    auto& present = facts.values["hasCategory"];
    present.insert(plugin.categories.begin(), plugin.categories.end());
    for (const auto& group : base.groups)
        present.insert(group.category);
    const auto fixedGroups = std::ssize(base.groups);
    const auto fixedModules = std::ssize(base.modules);
    struct Pending {
        const ProfileContribution* contribution;
        Names waiting;
    };
    std::vector<Pending> pending;
    for (const auto& entry : contributions)
        if (entry.part && entry.part->target())
            pending.push_back({&entry, {}});
    const auto report = [&](const ProfileContribution& entry, const std::string& reason) {
        messages.push_back(entry.part->location + ": " + facts.asset +
                           ": skipped contribution: " + entry.owner + ": " + reason);
    };
    while (!pending.empty()) {
        // Only a successful merge creates a fact. Keep exclusions undecided until
        // every remaining source of the excluded category has been considered.
        Names possible;
        for (const auto& item : pending)
            for (const auto& group : item.contribution->part->groups)
                possible.insert(group.category);
        const auto resolved = [&](Pending& item) {
            const auto& entry = *item.contribution;
            const auto& part = *entry.part;
            if (!item.waiting.empty() &&
                std::all_of(item.waiting.begin(), item.waiting.end(),
                            [&](const auto& id) { return possible.contains(id) && !present.contains(id); }))
                return false;
            try {
                auto match = match_pending(*part.target(), facts, selectors, possible);
                if (match.matched)
                    wait_for_groups(part, catalog, possible, present, match.waiting);
                if (!match.waiting.empty()) {
                    item.waiting = std::move(match.waiting);
                    return false;
                }
                if (match.matched) {
                    auto candidate = base;
                    contribute(candidate, part, facts, catalog, entry.owner, plugin);
                    base = std::move(candidate);
                    for (const auto& group : part.groups)
                        present.insert(group.category);
                }
            } catch (const std::exception& e) {
                report(entry, e.what());
            }
            return true;
        };
        std::vector<Pending> waiting;
        for (auto& item : pending)
            if (!resolved(item))
                waiting.push_back(std::move(item));
        if (waiting.size() == pending.size()) {
            // Every remaining condition needs a category from another pending
            // contribution. Reject the cycle and its dependents, including exclusions.
            for (const auto& item : waiting) {
                std::string reason = "circular category dependency";
                for (const auto& group : item.contribution->part->groups)
                    reason += " " + group.category;
                reason += " waits for";
                for (const auto& id : item.waiting)
                    reason += " " + id;
                report(*item.contribution, reason);
            }
            break;
        }
        pending.swap(waiting);
    }
    // Preserve explicit layouts. Give automatic additions stable positions.
    std::sort(base.groups.begin() + fixedGroups, base.groups.end(),
              [](const auto& a, const auto& b) { return a.category < b.category; });
    std::sort(base.modules.begin() + fixedModules, base.modules.end(),
              [](const auto& a, const auto& b) { return a.equipment < b.equipment; });
    return messages;
}

std::vector<BuildingProfile> read_profiles(std::string_view file, std::string_view utf8) {
    Reader reader(file, utf8);
    reader.skip();
    const auto start = reader.position();
    std::vector<BuildingProfile> result;
    Names assets;
    NamedSelectors selectors;
    bool version = false;
    reader.object([&](const std::string& field, std::size_t key) {
        if (field == "$schema") {
            (void)reader.label();
        } else if (field == "version") {
            if (reader.count() != 1)
                reader.error_at(key, "Unsupported profile version");
            version = true;
        } else if (field == "selectors") {
            reader.object([&](const std::string& id, std::size_t pos) {
                if (identifier(id.c_str()) != id)
                    reader.error_at(pos, "Invalid selector ID");
                selectors.emplace(id, read_selector(reader));
            });
        } else if (field == "profiles") {
            reader.array([&] {
                const auto at = reader.position();
                result.push_back(profile(reader));
                if (!result.back().selector && !assets.insert(result.back().asset).second)
                    reader.error_at(at, "Duplicate asset");
            });
        } else
            reader.error_at(key, "Unknown profile file property");
    });
    reader.end();
    if (!version || result.empty())
        reader.error_at(start, "Supply version 1 and at least one building profile");
    result.front().selectors = std::move(selectors);
    return result;
}

void check_assets(const std::vector<BuildingProfile>& profiles) {
    std::map<std::string_view, const BuildingProfile*> assets;
    for (const auto& item : profiles) {
        if (item.selector)
            continue;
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
        for (const auto& [id, selector] : item.selectors)
            if (prefix(id) != owner)
                reject(item.location, "selector belongs to another namespace " + id);
        for (const auto& [category, extra] : item.extraSlots)
            if (prefix(category) != owner && !required.contains(prefix(category)))
                reject(item.location, "missing slot dependency " + category);
        std::map<std::string_view, const ProfileGroup*> groups;
        Names namespaces, modules;
        for (const auto& g : item.groups) {
            const auto space = prefix(g.category);
            if (item.selector && space != owner)
                reject(g.location, "only the owner can contribute a category");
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
            const auto& displayName = definition->rules.display_name;
            if (!displayName.empty() && !printable(displayName, 35))
                reject(m.location,
                       "the name of " + m.equipment + " must have at most 35 bytes of printable ASCII text");
            const auto group = groups.find(definition->category);
            if (group == groups.end()) {
                const auto categoryOwner = prefix(definition->category);
                if (item.selector && space == owner &&
                    (categoryOwner == owner || required.contains(categoryOwner)))
                    continue;
                reject(m.location, "no group has the category " + definition->category);
            }
            if (space != prefix(definition->category) &&
                !(group->second->shared && (space == owner || required.contains(space))))
                reject(m.location, "equipment and category namespaces differ: " + m.equipment);
            if (!item.capacityProvider.empty() && definition->slots != 1)
                reject(m.location, "A capacity provider requires one slot per module");
            if (definition->slots > group->second->capacity)
                reject(m.location, m.equipment + " does not fit in its group");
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
