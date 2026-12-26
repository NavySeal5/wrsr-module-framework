#include "effects.hpp"
#include "local_input.hpp"
#include "packages.hpp"
#include "profiles.hpp"
#include "transformer.hpp"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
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
int validate(int argc, wchar_t** argv) {
    if (argc < 2 || std::wstring_view(argv[1]) == L"--help") {
        std::cout << "Usage: mbf_validate manifest.jsonc [other-manifest.jsonc ...]\n"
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
            auto b = mbf::transformer::read_building(utf8(path), read_input(path));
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
        for (int i = 1; i < argc; ++i) {
            const auto file = local_path(argv[i]);
            auto manifest = mbf::read_manifest(utf8(file), read_input(file));
            roots.push_back(file.parent_path());
            manifests.push_back(std::move(manifest));
        }
        const auto report = mbf::check_packages(manifests);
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
        profiles.insert(profiles.end(), own.begin(), own.end());
    }
    mbf::check_assets(profiles);
    check_names(profiles);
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
