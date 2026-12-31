#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "package_loader.hpp"
#include "building_modules.hpp"
#include "builtin_properties.hpp"
#include "definitions.hpp"
#include "effects.hpp"
#include "equipment.hpp"
#include "grid.hpp"
#include "local_input.hpp"
#include "providers.hpp"
#include "resource_requests.hpp"
#include "transformer.hpp"
#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <map>
#include <mbf/grid.h>
#include <stdexcept>

namespace mbf {
namespace {
namespace fs = std::filesystem;
constexpr auto rate_property = "mbf:production_rate";
constexpr std::uint32_t maximum_limit = 32 * 128; // All slots of the largest profile.

std::string_view prefix(std::string_view id) {
    return id.substr(0, id.find(':'));
}

// Numeric order. The first root wins for the same folder name.
using Items = std::map<std::pair<std::uint64_t, std::wstring>, fs::path>;
Items discover(std::span<const fs::path> roots, std::vector<PackageMessage>& messages) {
    Items items;
    for (const auto& root : roots) {
        std::error_code error;
        if (!fs::exists(root, error) && !error)
            continue;
        for (fs::directory_iterator it(root, error), end; !error && it != end; it.increment(error)) {
            const auto name = it->path().filename().native();
            if (name.empty() || name.size() > 20 ||
                !std::all_of(name.begin(), name.end(), [](wchar_t c) { return c >= L'0' && c <= L'9'; }))
                continue;
            std::string digits;
            for (const auto c : name)
                digits.push_back(static_cast<char>(c));
            std::uint64_t value{};
            const auto parsed = std::from_chars(digits.data(), digits.data() + digits.size(), value);
            std::error_code ignored;
            if (parsed.ec != std::errc{} || !it->is_directory(ignored))
                continue;
            items.try_emplace({value, name}, it->path());
        }
        if (error)
            messages.push_back({false, local::utf8(root) + ": cannot list the items"});
    }
    return items;
}

std::pair<std::string, std::string> read_part(const fs::path& folder, const std::string& name) {
    const auto path = local::local_path(folder / fs::path(std::u8string(name.begin(), name.end())));
    return {local::utf8(path), local::read_input(path)};
}

// The first root is the game's workshop_wip directory. Use the same item
// precedence as package discovery and never traverse linked directories.
Designs read_designs(std::span<const fs::path> roots, std::vector<PackageMessage>& messages) {
    Designs out;
    auto read = [&](const fs::path& file, const std::string& id, const std::string& source) {
        try {
            std::error_code ec;
            if (id.empty() || id.size() > 63 || !fs::exists(file, ec) || out.contains(id))
                return;
            auto facts = design_facts(id, source, local::read_input(local::local_path(file)));
            auto bounds = file;
            bounds.replace_extension(".bbox");
            if (fs::exists(bounds, ec)) {
                try {
                    const auto area = design_footprint(local::read_input(local::local_path(bounds)));
                    if (area)
                        facts.numbers["footprint"] = *area;
                } catch (const std::exception& e) {
                    messages.push_back({false, e.what()});
                }
            }
            if (facts.values.contains("type"))
                out.emplace(id, std::move(facts));
        } catch (const std::exception& e) {
            messages.push_back({false, e.what()});
        }
    };
    auto each = [&](const fs::path& folder, auto visit) {
        std::error_code ec;
        for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
            visit(it->path());
    };
    if (!roots.empty() && roots.front().filename() == "workshop_wip") {
        const auto media = roots.front().parent_path();
        each(media / "buildings_types", [&](const auto& file) {
            if (file.extension() == ".ini")
                read(file, local::utf8(file.stem()), "vanilla");
        });
        // Bundled community buildings use the original folder spelling in the game asset ID.
        each(media / "cwc" / "buildings", [&](const auto& folder) {
            read(folder / "building.ini", "CWC_" + local::utf8(folder.filename()), "vanilla");
        });
        each(media, [&](const auto& dlc) {
            if (!dlc.filename().native().starts_with(L"dlc"))
                return;
            each(dlc / "buildings", [&](const auto& folder) {
                read(folder / "building.ini",
                     "DLC" + local::utf8(dlc.filename()).substr(3) + "_" + local::utf8(folder.filename()),
                     "dlc");
            });
        });
    }
    for (const auto& entry : discover(roots, messages)) {
        const auto& item = entry.second;
        each(item, [&](const auto& folder) {
            const auto asset = local::utf8(item.filename()) + "/" + local::utf8(folder.filename());
            if (ports::workshop_asset(asset))
                read(folder / "building.ini", asset, "workshop");
        });
    }
    return out;
}

using Combined = std::map<std::string, BuildingProfile, std::less<>>;

// Name for equipment without a display name. The module window accepts 35 bytes.
std::string readable(std::string_view id) {
    auto name = std::string(id.substr(id.find_last_of(":.") + 1));
    if (name.empty())
        name = id;
    std::replace(name.begin(), name.end(), '_', ' ');
    if (name.front() >= 'a' && name.front() <= 'z')
        name.front() = static_cast<char>(name.front() - 'a' + 'A');
    name.resize(std::min<std::size_t>(name.size(), 35));
    return name;
}

// The requests close before the commit of the packages.
void request_materials(const BuildingProfile& item) {
    const bool billed = std::any_of(item.modules.begin(), item.modules.end(),
                                    [](const auto& m) { return m.bill.has_value(); });
    for (const auto& m : item.modules) {
        // Without a bill in the profile, the recipe setting of the module applies.
        if (!billed)
            grid::request_setting(m.equipment);
        else if (m.bill)
            resources::request(*m.bill);
        for (const auto& entry : m.replacements)
            if (entry.bill)
                resources::request(*entry.bill);
    }
}

// A DLL and a JSONC file use the same configure functions.
void configure(const BuildingProfile& item, MbfCapacityQuery capacity, MbfEquipmentFit accepts,
               MbfCostPermille costPermille, bool extend) {
    const auto registry = registered_catalog();
    std::vector<MbfBuildingGroup> groups;
    groups.reserve(item.groups.size());
    for (const auto& g : item.groups)
        groups.push_back({g.category.c_str(), g.label.c_str(), g.capacity, g.initial ? g.initial->count : 0,
                          g.initial ? g.initial->equipment.c_str() : nullptr});
    const MbfBuildingProfile spec{sizeof(MbfBuildingProfile), item.type.value_or(grid::anyType),
                                  item.asset.c_str(), static_cast<std::uint32_t>(groups.size()),
                                  groups.data()};
    const bool billed = std::any_of(item.modules.begin(), item.modules.end(),
                                    [](const auto& m) { return m.bill.has_value(); });
    const auto count = item.modules.size();
    std::vector<std::string> names(count);
    std::vector<grid::RequirementNotes> notes(count);
    std::vector<grid::Recipe> recipes(count);
    std::vector<std::vector<MbfConstructionMaterial>> materials(count);
    std::vector<MbfGridPart> parts;
    std::vector<MbfInstallation> info;
    std::vector<MbfConstructionBill> bills;
    for (std::size_t i = 0; i < count; ++i) {
        const auto& m = item.modules[i];
        const auto* definition = registry.find(m.equipment);
        if (!definition)
            throw std::logic_error("missing equipment " + m.equipment);
        const auto& rules = definition->rules;
        names[i] = rules.display_name.empty() ? readable(m.equipment) : rules.display_name;
        for (const auto& line : m.requirements)
            notes[i].emplace_back(line.begin(), line.end());
        parts.push_back({m.equipment.c_str(), names[i].c_str(), m.details.c_str(), nullptr,
                         std::clamp(rules.limit, 1U, maximum_limit)});
        info.push_back({m.equipment.c_str(),
                        {"No cost supplied", nullptr},
                        rules.installation.empty() ? "Free slot" : "Has requirements",
                        nullptr,
                        {m.effects.empty() ? "See module details" : m.effects[0].c_str(),
                         m.effects.size() > 1 ? m.effects[1].c_str() : nullptr}});
        if (!billed)
            continue;
        recipes[i] = m.bill ? *m.bill : grid::parse_recipe(grid::defaultRecipe);
        for (const auto& material : recipes[i].materials)
            materials[i].push_back({material.name.c_str(), material.tonnes});
        bills.push_back({m.equipment.c_str(), recipes[i].days,
                         static_cast<std::uint32_t>(materials[i].size()), materials[i].data()});
    }
    const auto size = static_cast<std::uint32_t>(count);
    std::map<std::string, Names> extensions;
    for (const auto& group : item.groups)
        extensions.emplace(group.category, group.extensions);

    // Separate bills of replacements. A package profile has no linked simulation.
    std::vector<std::vector<MbfConstructionMaterial>> swapMaterials;
    std::vector<MbfReplacementBill> swaps;
    for (const auto& m : item.modules)
        for (const auto& entry : m.replacements) {
            // The reader requires a bill.
            if (!entry.bill)
                throw std::logic_error("missing replacement bill");
            const auto& recipe = *entry.bill;
            auto& list = swapMaterials.emplace_back();
            for (const auto& material : recipe.materials)
                list.push_back({material.name.c_str(), material.tonnes});
            swaps.push_back({entry.equipment.c_str(), m.equipment.c_str(), recipe.days,
                             static_cast<std::uint32_t>(list.size()), list.data()});
        }
    const auto status = grid::configure_package(
        &spec, parts.data(), size, info.data(), billed ? bills.data() : nullptr, item.baseProduction,
        capacity, accepts, costPermille, notes, extensions, extend, swaps);
    if (status != MBF_OK)
        throw std::runtime_error("cannot register the profile of " + item.asset);
}
} // namespace

Designs scan_designs(std::span<const fs::path> roots, std::vector<PackageMessage>& messages) {
    return read_designs(roots, messages);
}

bool package_name(std::string_view id) {
    return !id.empty() && id.size() <= 125 &&
           id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789._-") == std::string_view::npos;
}

PreparedResult PackageLoader::prepare(std::span<const fs::path> roots, const Names& disabled) {
    PreparedResult result;
    if (committed_)
        return result;
    packages_.clear();
    const auto reject = [&](const std::string& text) { result.messages.push_back({true, text}); };

    std::vector<Manifest> manifests;
    std::vector<fs::path> folders;
    std::size_t found = 0;
    for (const auto& [key, item] : discover(roots, result.messages)) {
        const auto path = item / "mbf" / "manifest.jsonc";
        std::error_code error;
        if (!fs::exists(path, error) && !error)
            continue;
        ++found;
        try {
            const auto safe = local::local_path(path);
            manifests.push_back(read_manifest(local::utf8(safe), local::read_input(safe)));
            folders.push_back(safe.parent_path());
        } catch (const std::exception& e) {
            reject(e.what());
        }
    }

    // Remove the disabled packages, then the packages that require them.
    Names removed;
    std::size_t skipped = 0; // Disabled by the player. Not an error.
    for (const auto& manifest : manifests)
        if (disabled.contains(manifest.id)) {
            removed.insert(manifest.id);
            ++skipped;
            result.messages.push_back({false, manifest.file + ": disabled package " + manifest.id});
        }
    for (bool changed = true; changed;) {
        changed = false;
        for (const auto& manifest : manifests) {
            if (removed.contains(manifest.id))
                continue;
            for (const auto& [id, need] : manifest.dependencies)
                if (!need.optional && (disabled.contains(id) || removed.contains(id))) {
                    reject(manifest.required_location + ": " + manifest.id + ": required package " + id +
                           " is disabled or requires a disabled package");
                    removed.insert(manifest.id);
                    changed = true;
                    break;
                }
        }
    }
    std::vector<Manifest> active;
    for (const auto& manifest : manifests)
        if (!removed.contains(manifest.id))
            active.push_back(manifest);

    const auto report = check_packages(active);
    for (const auto& error : report.errors)
        reject(error);
    for (const auto& warning : report.warnings)
        result.messages.push_back({false, warning});

    Names ready;
    for (const auto& id : report.order) {
        // An accepted ID occurs one time only.
        const auto index = static_cast<std::size_t>(
            std::find_if(manifests.begin(), manifests.end(), [&](const auto& m) { return m.id == id; }) -
            manifests.begin());
        Package package{manifests[index], {}, {}};
        const auto& manifest = package.manifest;
        try {
            for (const auto& [need, check] : manifest.dependencies)
                if (!check.optional && !ready.contains(need))
                    throw std::invalid_argument(manifest.required_location + ": rejected required package " +
                                                need);
            if (id == "mbf" && !package.declaration())
                throw std::invalid_argument(manifest.id_location + ": the namespace mbf is reserved");
            bool production = false, waste = false, pollution = false;
            Names properties, electricity;
            for (const auto& name : manifest.files) {
                auto part = read_part(folders[index], name);
                const auto catalog = read_definitions(part.first, part.second, id);
                for (const auto& [equipment, definition] : catalog.definitions())
                    for (const auto& effect : definition.rules.effects) {
                        production = production || effect.property == rate_property ||
                                     recipe_property(effect.property) ||
                                     recipe_power(effect.property, effect.filter);
                        properties.insert(effect.property);
                        if (effect.property == electricity_property &&
                            !recipe_power(effect.property, effect.filter))
                            electricity.insert(effect.filter.component);
                        waste = waste || effect.property == "mbf:waste_production";
                        pollution = pollution || effect.property == "mbf:pollution_production";
                    }
                package.files.push_back(std::move(part));
            }
            for (const auto& name : manifest.buildings) {
                const auto part = read_part(folders[index], name);
                for (auto& item : read_profiles(part.first, part.second)) {
                    // A base other than 1 needs the hooks also without a production effect.
                    production = production || item.baseProduction != 1;
                    package.profiles.push_back(std::move(item));
                }
            }
            check_assets(package.profiles);
            result.production = result.production || production;
            result.properties.merge(properties);
            result.electricity.merge(electricity);
            result.waste = result.waste || waste;
            result.pollution = result.pollution || pollution;
            ready.insert(id);
            for (const auto& item : package.profiles)
                request_materials(item);
            packages_.push_back(std::move(package));
        } catch (const std::exception& e) {
            reject(manifest.file + ": " + id + ": " + e.what());
        }
    }
    designs_.clear();
    if (!packages_.empty())
        designs_ = read_designs(roots, result.messages);
    result.accepted = packages_.size();
    result.rejected = found - packages_.size() - skipped;
    return result;
}

namespace {
ProfileRestrictions extension_rules(const std::string& asset, BuildingProfile& base) {
    ProfileRestrictions rules;
    const auto layout = grid::extension_base(asset);
    if (!layout) {
        rules.locked = true;
        return rules;
    }
    base.type = layout->type;
    for (const auto& category : layout->categories)
        rules.categories.insert(category.first);
    rules.equipment = layout->equipment;
    return rules;
}
} // namespace
std::optional<CommitResult> PackageLoader::commit(ResolveCapacity resolve) {
    if (committed_)
        return std::nullopt;
    committed_ = true;
    CommitResult result;
    std::map<std::string, const Package*, std::less<>> loaded;
    std::map<std::string, std::string, std::less<>> assets;
    Combined combined;
    NamedSelectors selectors;
    std::vector<ProfileContribution> contributions;
    for (const auto& package : packages_) {
        const auto& manifest = package.manifest;
        const auto& id = manifest.id;
        try {
            Names required, external;
            for (const auto& [need, check] : manifest.dependencies) {
                if (check.optional)
                    continue;
                const auto found = loaded.find(need);
                if (found == loaded.end())
                    throw std::invalid_argument("required package " + need + " did not load");
                required.insert(need);
                if (found->second->declaration())
                    external.insert(need);
            }
            LoadedPackage output{id, manifest.version, manifest.file, 0, package.profiles.size()};
            if (package.declaration()) {
                const auto registry = registered_catalog();
                const bool present =
                    property_registered(id) || selector_registered(id) || providers::registered(id) ||
                    std::any_of(registry.definitions().begin(), registry.definitions().end(),
                                [&](const auto& entry) { return prefix(entry.first) == id; });
                if (!present)
                    throw std::invalid_argument("no plugin registered equipment or a property of " + id);
            } else {
                const auto registry = registered_catalog();
                auto catalog = registry;
                for (const auto& [file, bytes] : package.files)
                    catalog = read_definitions(file, bytes, id, catalog);
                for (const auto& [equipment, definition] : catalog.definitions()) {
                    if (registry.find(equipment))
                        continue;
                    ++output.equipment;
                    for (const auto& behaviour : definition.rules.behaviours) {
                        const auto owner = prefix(behaviour.id);
                        if ((owner != id && !required.contains(owner)) || !providers::valid(behaviour))
                            throw std::invalid_argument("missing or incompatible behaviour " + behaviour.id);
                    }
                    for (const auto& effect : definition.rules.effects) {
                        const auto provider = prefix(effect.property);
                        if (provider != "mbf" && provider != id && !required.contains(provider))
                            throw std::invalid_argument("missing required property provider " +
                                                        std::string(provider));
                    }
                }
                validate_effects(catalog);
                // All plugins have registered. Unverified equipment is now unknown equipment.
                const auto unknown = check_profiles(package.profiles, catalog, id, required, external);
                if (!unknown.empty())
                    throw std::invalid_argument(unknown.front());
                auto next = selectors;
                for (const auto& item : package.profiles)
                    for (const auto& [key, selector] : item.selectors)
                        if (!next.emplace(key, selector).second)
                            throw std::invalid_argument("duplicate selector " + key);
                for (const auto& item : package.profiles) {
                    for (const auto& entry : item.selectors)
                        validate_selector(entry.second, next, id, required);
                    if (const auto* target = item.target()) {
                        validate_selector(*target, next, id, required);
                        continue;
                    }
                    const auto earlier = assets.find(item.asset);
                    if (earlier != assets.end())
                        throw std::invalid_argument(item.location + ": asset " + item.asset +
                                                    " already has a profile of package " + earlier->second);
                    if (grid::has_profile(item.asset) || has_building_profile(item.asset))
                        throw std::invalid_argument(item.location + ": asset " + item.asset +
                                                    " already has a profile of a plugin");
                }
                publish_definitions(catalog);
                selectors.swap(next);
                for (const auto& item : package.profiles) {
                    if (item.target())
                        contributions.push_back({id, &item});
                    else {
                        combined.emplace(item.asset, item);
                        assets.emplace(item.asset, id);
                    }
                }
            }
            loaded.emplace(id, &package);
            result.accepted.push_back(std::move(output));
        } catch (const std::exception& e) {
            ++result.rejected;
            result.messages.push_back({true, manifest.file + ": " + id + ": " + e.what()});
        } catch (...) {
            ++result.rejected;
            result.messages.push_back({true, manifest.file + ": " + id + ": unknown error"});
        }
    }
    const auto catalog = registered_catalog();
    for (const auto& [asset, item] : combined) {
        auto& facts = designs_[asset];
        facts.asset = asset;
        facts.values["asset"].insert(asset);
    }
    Names extending;
    for (auto& [asset, facts] : designs_) {
        auto existing = combined.find(asset);
        BuildingProfile automatic;
        ProfileRestrictions plugin;
        if (existing == combined.end() && (grid::has_profile(asset) || has_building_profile(asset))) {
            plugin = extension_rules(asset, automatic);
            if (!plugin.locked)
                extending.insert(asset);
        }
        auto& base = existing == combined.end() ? automatic : existing->second;
        for (auto& message : resolve_contributions(base, facts, contributions, catalog, selectors, plugin))
            result.messages.push_back({false, std::move(message)});
        if (!automatic.asset.empty())
            combined.emplace(asset, std::move(automatic));
    }
    for (const auto& entry : combined) {
        const auto& item = entry.second;
        try {
            MbfCapacityQuery capacity{};
            MbfEquipmentFit accepts{};
            MbfCostPermille costPermille{};
            if (!item.capacityProvider.empty()) {
                const auto service = MBF_CAPACITY_PREFIX + item.capacityProvider;
                const auto* api = resolve ? resolve(service.c_str()) : nullptr;
                if (api && api->structSize >= sizeof(*api)) {
                    if (api->apiVersion == MBF_CAPACITY_VERSION)
                        capacity = api->capacity;
                    else if (api->apiVersion == MBF_CAPACITY_COST_VERSION &&
                             api->structSize >= sizeof(MbfCapacityCostApi)) {
                        const auto* priced = reinterpret_cast<const MbfCapacityCostApi*>(api);
                        if (priced->fit.accepts && priced->costPermille) {
                            capacity = api->capacity;
                            accepts = priced->fit.accepts;
                            costPermille = priced->costPermille;
                        }
                    } else if (api->apiVersion == MBF_CAPACITY_FIT_VERSION &&
                               api->structSize >= sizeof(MbfCapacityFitApi)) {
                        accepts = reinterpret_cast<const MbfCapacityFitApi*>(api)->accepts;
                        if (accepts)
                            capacity = api->capacity;
                    }
                }
                if (!capacity) {
                    result.messages.push_back({false, item.asset + ": no slots. Missing service " + service});
                    capacity = [](const char*, float, float) -> uint32_t { return 0; };
                }
            }
            configure(item, capacity, accepts, costPermille, extending.contains(item.asset));
        } catch (const std::exception& e) {
            result.messages.push_back({true, item.location + ": " + e.what()});
            auto& present = designs_.at(item.asset).values["hasCategory"];
            for (const auto& group : item.groups)
                present.erase(group.category);
        }
    }
    publish_selectors(std::move(selectors), std::move(designs_));
    packages_.clear();
    return result;
}
} // namespace mbf
