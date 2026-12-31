#include "effects.hpp"
#include "local_input.hpp"
#include "package_loader.hpp"
#include "packages.hpp"
#include "profiles.hpp"
#include "transformer.hpp"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
#include <windows.h>

namespace {
using namespace mbf::local;
// A name of another mod is valid. A warning helps to find a typing error.
void check_names(const mbf::grid::Recipe& recipe, std::string_view where) {
    for (const auto& item : recipe.materials)
        if (!mbf::grid::is_vanilla_material(item.name))
            std::cerr << "Warning: " << where << ": unknown material name '" << item.name
                      << "'. Check the spelling, unless a mod supplies it.\n";
}
void check_names(const std::optional<mbf::grid::Recipe>& recipe, std::string_view where) {
    if (recipe)
        check_names(*recipe, where);
}
void check_names(const std::vector<mbf::BuildingProfile>& profiles) {
    for (const auto& profile : profiles)
        for (const auto& m : profile.modules) {
            check_names(m.bill, m.location);
            for (const auto& entry : m.replacements)
                check_names(entry.bill, entry.location);
        }
}
void equipment(const fs::path& file, std::string_view owner, mbf::Catalog& catalog) {
    catalog = mbf::read_definitions(utf8(file), read_input(file), owner, catalog);
}
void buildings(const fs::path& file, std::vector<mbf::BuildingProfile>& profiles) {
    for (auto& item : mbf::read_profiles(utf8(file), read_input(file)))
        profiles.push_back(std::move(item));
}
fs::path child(const fs::path& root, const std::string& name) {
    return local_path(root / fs::path(std::u8string(name.begin(), name.end())));
}
// A required package with no files declares a plugin. The DLL supplies its equipment and properties.
mbf::Names plugins(const mbf::Manifest& manifest, const std::vector<mbf::Manifest>& manifests) {
    mbf::Names result;
    for (const auto& other : manifests) {
        const auto need = manifest.dependencies.find(other.id);
        if (need != manifest.dependencies.end() && !need->second.optional && other.files.empty() &&
            other.buildings.empty())
            result.insert(other.id);
    }
    return result;
}
// Remove the effects on plugin properties from the copy. The validator cannot check them.
mbf::Catalog verifiable(const mbf::Catalog& catalog, const std::vector<mbf::Manifest>& manifests) {
    mbf::Catalog result;
    for (const auto& [id, d] : catalog.definitions()) {
        auto rules = d.rules;
        for (const auto& manifest : manifests) {
            if (manifest.id != id.substr(0, id.find(':')))
                continue;
            const auto external = plugins(manifest, manifests);
            std::erase_if(rules.effects, [&](const mbf::DataEffect& e) {
                if (!external.contains(e.property.substr(0, e.property.find(':'))))
                    return false;
                std::cerr << "Warning: unverified property from a plugin: " << e.property << " in " << e.id
                          << '\n';
                return true;
            });
        }
        if (!result.add({sizeof(MbfEquipment), d.id.c_str(), d.category.c_str(), d.slots}, std::move(rules)))
            throw std::invalid_argument("Cannot check the equipment " + id);
    }
    return result;
}
using Checks = std::vector<std::pair<std::string, mbf::Names>>;
std::string rejection(const mbf::Selector& rule, const mbf::BuildingFacts& facts,
                      const mbf::NamedSelectors& names, unsigned depth = 0) {
    if (depth > 32)
        return "selector depth exceeded";
    if (!rule.ref.empty()) {
        const auto ref = names.find(rule.ref);
        if (ref == names.end())
            return "DLL selector " + rule.ref + " unavailable";
        return rule.ref + " / " + rejection(ref->second, facts, names, depth + 1);
    }
    std::ostringstream result;
    if (!rule.any.empty() && std::none_of(rule.any.begin(), rule.any.end(), [&](const auto& option) {
            return mbf::matches(option, facts, names);
        })) {
        result << "no alternative matched";
        for (const auto& child : rule.any)
            result << " [" << rejection(child, facts, names, depth + 1) << "]";
        return result.str();
    }
    for (const auto& [key, allowed] : rule.values) {
        const auto actual = facts.values.find(key);
        if (actual != facts.values.end() && std::any_of(allowed.begin(), allowed.end(), [&](const auto& v) {
                return actual->second.contains(v);
            }))
            continue;
        result << key << " requires";
        for (const auto& value : allowed)
            result << " " << value;
        result << ", found";
        if (actual == facts.values.end() || actual->second.empty())
            result << " no value";
        else
            for (const auto& value : actual->second)
                result << " " << value;
        return result.str();
    }
    for (const auto& [key, bounds] : rule.limits) {
        const auto value = facts.numbers.find(key);
        if (value == facts.numbers.end())
            return key + " is missing";
        if (value->second < bounds.low || value->second > bounds.high) {
            result << key << " is " << value->second;
            if (value->second < bounds.low)
                result << ", minimum " << bounds.low;
            else
                result << ", maximum " << bounds.high;
            return result.str();
        }
    }
    for (size_t i = 0; i < rule.exclude.size(); ++i)
        if (mbf::matches(rule.exclude[i], facts, names))
            return "excluded by rule " + std::to_string(i + 1);
    return "no eligible match";
}
void check_effects(const mbf::BuildingFacts& facts, const mbf::Catalog& catalog, const std::string& id) {
    const auto* part = catalog.find(id);
    if (!part)
        return;
    const auto props = facts.values.find("hasProperty");
    for (const auto& e : part->rules.effects) {
        if (!e.property.starts_with("mbf:") || e.property == "mbf:module_slots")
            continue;
        std::string reason;
        if (e.property == "mbf:electricity_consumption" && e.filter.component == "heating")
            reason = "heat transfer electricity has no adapter";
        else if (props == facts.values.end() || !props->second.contains(e.property))
            reason = "design support unconfirmed";
        else if (e.property == "mbf:consumption" || e.property == "mbf:consumption_per_second" ||
                 e.property == "mbf:production") {
            const auto& resource = e.filter.resource;
            const size_t kind = e.property == "mbf:production" ? 0 : e.property == "mbf:consumption" ? 1 : 2;
            if (!mbf::independent_row(facts, resource, kind != 0))
                reason = "unsupported recipe row";
            else if (!resource.empty() && !facts.coefficients[kind].contains(resource))
                reason = "resource missing in this direction";
            else if (kind && !resource.empty() && facts.coefficients[3 - kind].contains(resource))
                reason = "ordinary and timed inputs overlap";
        }
        if (!reason.empty())
            std::cout << "Warning: " << facts.asset << " " << id << " " << e.id << " " << e.property << " - "
                      << reason << '\n';
    }
}
bool inspect_design(mbf::BuildingFacts facts, const mbf::Catalog& catalog,
                    const std::vector<mbf::BuildingProfile>& profiles, const Checks& checks,
                    const mbf::NamedSelectors& selectors, const std::vector<std::string>& order,
                    size_t* matches = nullptr) {
    mbf::BuildingProfile base;
    std::vector<mbf::ProfileContribution> contributions;
    for (const auto& owner : order) {
        for (std::size_t i = 0; i < profiles.size(); ++i) {
            if (checks[i].first != owner)
                continue;
            const auto& p = profiles[i];
            if (p.target())
                contributions.push_back({owner, &p});
            else if (p.asset == facts.asset)
                base = p;
        }
    }
    const auto errors = mbf::resolve_contributions(base, facts, contributions, catalog, selectors);
    if (matches && base.asset.empty() && errors.empty())
        return true;
    if (matches && !base.asset.empty())
        ++*matches;
    std::cout << "Design " << facts.asset << '\n';
    // A selector match and permission to add a module are separate questions.
    for (const auto& item : contributions) {
        const auto& rule = *item.part->target();
        std::cout << "Selector " << (rule.ref.empty() ? item.owner : rule.ref) << " at "
                  << item.part->location;
        try {
            const bool matched = mbf::matches(rule, facts, selectors);
            std::cout << (matched ? " matched" : " did not match") << " the final design.\n";
            if (!matched && !matches)
                std::cout << "  Reason: " << rejection(rule, facts, selectors) << '\n';
        } catch (const std::exception& e) {
            std::cout << " unavailable. " << e.what() << '\n';
        }
    }
    for (const auto& error : errors)
        std::cerr << "Error: " << error << '\n';
    if (base.asset.empty())
        std::cout << "No matching profile.\n";
    for (const auto& group : base.groups) {
        std::cout << "Category " << group.category << " slots " << group.capacity;
        for (const auto& owner : group.extensions)
            std::cout << " permits " << owner;
        std::cout << '\n';
    }
    for (const auto& part : base.modules) {
        std::cout << "Module " << part.equipment << '\n';
        check_effects(facts, catalog, part.equipment);
    }
    return errors.empty();
}
void read_footprint(fs::path file, mbf::BuildingFacts& design) {
    file.replace_extension(".bbox");
    if (fs::exists(file)) {
        const auto area = mbf::design_footprint(read_input(local_path(file)));
        if (area)
            design.numbers["footprint"] = *area;
    }
}
int validate(int argc, wchar_t** argv) {
    if (argc < 2 || std::wstring_view(argv[1]) == L"--help") {
        std::cout
            << "Usage: mbf_validate manifest.jsonc [other-manifest.jsonc ...]\n"
               "       mbf_validate --scan GAME_FOLDER manifest.jsonc [...]\n"
               "       mbf_validate --design ASSET INI [--source vanilla|workshop|dlc] manifest.jsonc [...]\n"
               "       mbf_validate --building file.jsonc [file.jsonc ...]\n"
               "       mbf_validate --profiles file.jsonc [file.jsonc ...]\n"
               "       mbf_validate --equipment namespace file.jsonc [file.jsonc ...]\n";
        return argc < 2 ? 2 : 0;
    }
    if (std::wstring_view(argv[1]) == L"--building") {
        if (argc < 3)
            return 2;
        for (int i = 2; i < argc; ++i) {
            auto path = local_path(argv[i]);
            auto b = mbf::ports::read_building(utf8(path), read_input(path));
            for (const auto& cost : b.typeCosts)
                check_names(cost, utf8(path));
            check_names(b.defaultCost, utf8(path));
            std::cout << utf8(path) << "  " << b.spots.size() << " spots, " << b.moduleSlots
                      << " module slots\n";
        }
        return 0;
    }
    if (std::wstring_view(argv[1]) == L"--profiles") {
        if (argc < 3) {
            std::cerr << "Supply at least one building profile file.\n";
            return 2;
        }
        std::vector<mbf::BuildingProfile> profiles;
        for (int i = 2; i < argc; ++i)
            buildings(local_path(argv[i]), profiles);
        mbf::check_assets(profiles);
        check_names(profiles);
        std::cout << "Checked " << profiles.size() << " building profiles.\n";
        std::cout << "Unverified: equipment IDs, categories, capacity and installation rules, package "
                     "dependencies, asset existence and native building types.\n";
        return 0;
    }
    mbf::BuildingFacts design;
    const bool scan = std::wstring_view(argv[1]) == L"--scan";
    int first = 1;
    std::vector<std::string> order;
    if (scan) {
        if (argc < 4)
            throw std::invalid_argument("Supply a game folder and at least one manifest.");
        first = 3;
    }
    if (std::wstring_view(argv[1]) == L"--design") {
        if (argc < 5)
            throw std::invalid_argument("Supply an asset ID, a design file and at least one manifest.");
        const auto asset = utf8(argv[2]);
        if (asset.empty() || asset.size() > 63)
            throw std::invalid_argument("Invalid asset ID.");
        auto file = local_path(argv[3]);
        first = 4;
        std::string source = "vanilla";
        if (std::wstring_view(argv[first]) == L"--source") {
            if (argc < 7)
                throw std::invalid_argument("Supply a source and at least one manifest.");
            source = utf8(argv[first + 1]);
            if (source != "vanilla" && source != "dlc" && source != "workshop")
                throw std::invalid_argument("Unknown design source.");
            first += 2;
        }
        design = mbf::design_facts(asset, source, read_input(file));
        read_footprint(file, design);
    }
    mbf::Catalog catalog;
    std::vector<mbf::Manifest> manifests;
    std::vector<fs::path> roots;
    const bool packages = std::wstring_view(argv[1]) != L"--equipment";
    if (!packages) {
        if (argc < 4) {
            std::cerr << "Supply a namespace and at least one equipment file.\n";
            return 2;
        }
        const auto owner = utf8(argv[2]);
        for (int i = 3; i < argc; ++i)
            equipment(local_path(argv[i]), owner, catalog);
        std::cout << "Unverified: package dependencies and conflicts (equipment files only).\n";
    } else {
        for (int i = first; i < argc; ++i) {
            const auto file = local_path(argv[i]);
            auto manifest = mbf::read_manifest(utf8(file), read_input(file));
            roots.push_back(file.parent_path());
            manifests.push_back(std::move(manifest));
        }
        const auto report = mbf::check_packages(manifests);
        order = report.order;
        for (const auto& warning : report.warnings)
            std::cerr << "Warning: " << warning << '\n';
        for (const auto& error : report.errors)
            std::cerr << "Error: " << error << '\n';
        if (!report.errors.empty())
            return 1;
        for (std::size_t i = 0; i < manifests.size(); ++i) {
            for (const auto& name : manifests[i].files)
                equipment(child(roots[i], name), manifests[i].id, catalog);
        }
        std::cout << "Required dependency order:";
        for (const auto& id : report.order)
            std::cout << ' ' << id;
        std::cout << '\n';
    }
    for (const auto& [id, d] : catalog.definitions()) {
        auto owner = id.substr(0, id.find(':'));
        for (const auto& behaviour : d.rules.behaviours) {
            const auto provider = behaviour.id.substr(0, behaviour.id.find(':'));
            for (const auto& manifest : manifests)
                if (manifest.id == owner && owner != provider &&
                    (!manifest.dependencies.contains(provider) ||
                     manifest.dependencies.at(provider).optional))
                    throw std::invalid_argument("Missing required behaviour provider " + provider);
            std::cerr << "Unverified behaviour and parameters: " << behaviour.id << '\n';
        }
        for (const auto& e : d.rules.effects) {
            auto provider = e.property.substr(0, e.property.find(':'));
            if (provider == "mbf" || provider == owner)
                continue;
            for (const auto& manifest : manifests)
                if (manifest.id == owner && (!manifest.dependencies.contains(provider) ||
                                             manifest.dependencies.at(provider).optional))
                    throw std::invalid_argument("Missing required property provider " + provider);
        }
    }
    mbf::validate_effects(verifiable(catalog, manifests));
    std::vector<mbf::BuildingProfile> profiles;
    mbf::NamedSelectors selectors;
    mbf::Names declarations;
    Checks checks;
    for (std::size_t i = 0; i < manifests.size(); ++i) {
        const auto& manifest = manifests[i];
        std::vector<mbf::BuildingProfile> own;
        for (const auto& name : manifest.buildings)
            buildings(child(roots[i], name), own);
        mbf::Names required;
        for (const auto& [id, need] : manifest.dependencies)
            if (!need.optional)
                required.insert(id);
        for (const auto& warning :
             mbf::check_profiles(own, catalog, manifest.id, required, plugins(manifest, manifests)))
            std::cerr << "Warning: " << warning << '\n';
        if (manifest.files.empty() && manifest.buildings.empty())
            declarations.insert(manifest.id);
        for (const auto& profile : own) {
            checks.emplace_back(manifest.id, required);
            for (const auto& [id, rule] : profile.selectors)
                if (!selectors.emplace(id, rule).second)
                    throw std::invalid_argument("Duplicate selector " + id);
        }
        profiles.insert(profiles.end(), own.begin(), own.end());
    }
    for (std::size_t i = 0; i < profiles.size(); ++i) {
        const auto& p = profiles[i];
        const auto& [owner, deps] = checks[i];
        for (const auto& entry : p.selectors)
            mbf::validate_selector(entry.second, selectors, owner, deps, declarations);
        if (const auto* target = p.target()) {
            mbf::validate_selector(*target, selectors, owner, deps, declarations);
            if (!scan && design.asset.empty())
                std::cerr << p.location
                          << ": Unverified selector matches, category permissions and calculated capacity.\n";
        }
    }
    mbf::check_assets(profiles);
    check_names(profiles);
    if (scan) {
        const auto game = local_path(fs::path(argv[2]) / "SOVIET64.exe").parent_path();
        const auto locations = item_roots(game);
        std::vector<mbf::PackageMessage> messages;
        auto designs = mbf::scan_designs(locations, messages);
        for (const auto& message : messages)
            std::cerr << "Warning: " << message.text << '\n';
        if (designs.empty())
            throw std::invalid_argument("No readable game designs.");
        size_t matched = 0;
        bool valid = true;
        for (auto& row : designs)
            if (!inspect_design(std::move(row.second), catalog, profiles, checks, selectors, order, &matched))
                valid = false;
        std::cout << "Matched " << matched << " of " << designs.size() << " designs.\n";
        if (!valid)
            return 1;
    }
    if (!design.asset.empty() &&
        !inspect_design(std::move(design), catalog, profiles, checks, selectors, order))
        return 1;
    std::cout << "Checked " << catalog.definitions().size() << " equipment definitions.\n";
    if (packages)
        std::cout << "Checked " << profiles.size() << " building profiles.\n";
    else
        std::cout << "Unverified: building profiles.\n";
    std::cout
        << "Unverified: asset existence, native building types, external IDs, game properties, plugins, "
           "translations and assets.\n";
    return 0;
}
} // namespace
int wmain(int argc, wchar_t** argv) {
    try {
        return validate(argc, argv);
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << '\n';
        return 1;
    }
}
