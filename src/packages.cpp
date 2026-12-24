#include "packages.hpp"
#include "jsonc_reader.hpp"
#include <algorithm>
#include <charconv>
#include <utility>

namespace mbf {
namespace {
using jsonc::Reader;
std::string package_id(Reader& reader) {
    const auto at = reader.position();
    auto name = reader.label();
    if (name.size() > 125 ||
        name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789._-") != std::string::npos)
        reader.error_at(at, "Expected a package namespace");
    return name;
}

Version version(Reader& reader) {
    const auto at = reader.position();
    const auto name = reader.label();
    std::string_view rest = name;
    Version value{};
    for (std::size_t i = 0; i < value.size(); ++i) {
        const auto dot = rest.find('.');
        const auto part = rest.substr(0, dot);
        if (part.empty() || (part.size() > 1 && part.front() == '0') ||
            ((dot == std::string_view::npos) != (i == value.size() - 1)))
            reader.error_at(at, "Expected a version with three numeric components");
        const auto end = part.data() + part.size();
        const auto result = std::from_chars(part.data(), end, value[i]);
        if (result.ec != std::errc{} || result.ptr != end)
            reader.error_at(at, "Invalid version component");
        if (dot != std::string_view::npos)
            rest.remove_prefix(dot + 1);
    }
    return value;
}

void dependency(Reader& reader, Manifest& manifest, bool optional) {
    const auto at = reader.position();
    std::string name;
    Dependency value;
    value.optional = optional;
    reader.object([&](const std::string& field, std::size_t key) {
        if (field == "id")
            name = package_id(reader);
        else if (field == "min")
            value.minimum = version(reader);
        else if (field == "before")
            value.before = version(reader);
        else
            reader.error_at(key, "Unknown dependency property");
    });
    if (name.empty())
        reader.error_at(at, "Dependency requires an id");
    if (value.before && *value.before <= value.minimum)
        reader.error_at(at, "Empty dependency version interval");
    if (!manifest.dependencies.emplace(name, value).second)
        reader.error_at(at, "Duplicate dependency");
}

std::string relative_name(Reader& reader) {
    const auto at = reader.position();
    auto name = reader.label();
    std::string_view rest(name);
    if (!(rest.ends_with(".json") || rest.ends_with(".jsonc")))
        reader.error_at(at, "Expected a .json or .jsonc file");
    for (;;) {
        const auto slash = rest.find('/');
        const auto part = rest.substr(0, slash);
        if (part.empty() || part.back() == '.' || part.back() == ' ' ||
            part.find_first_of("\\:*?\"<>|") != std::string_view::npos ||
            std::any_of(part.begin(), part.end(), [](unsigned char c) { return c < 32; }))
            reader.error_at(at, "Use a relative path inside the package with forward slashes");
        if (slash == std::string_view::npos)
            break;
        rest.remove_prefix(slash + 1);
    }
    return name;
}
bool compatible(const Dependency& d, Version supplied) {
    return supplied >= d.minimum && (!d.before || supplied < *d.before);
}
} // namespace

Manifest read_manifest(std::string_view file, std::string_view text) {
    Reader reader(file, text);
    reader.skip();
    const auto start = reader.position();
    Manifest result;
    result.file = file;
    result.required_location = result.optional_location = result.conflicts_location = result.id_location =
        file;
    Names files;
    bool format = false, has_version = false, has_definitions = false;
    reader.object([&](const std::string& key, std::size_t at) {
        if (key == "$schema") {
            (void)reader.label();
        } else if (key == "format") {
            if (reader.count() != 1)
                reader.error_at(at, "Unsupported manifest format");
            format = true;
        } else if (key == "id") {
            result.id = package_id(reader);
            result.id_location = reader.location(at);
        } else if (key == "version") {
            result.version = version(reader);
            has_version = true;
        } else if (key == "definitions" || key == "buildings") {
            // One set for both lists. A file has one format only.
            auto& list = key == "definitions" ? result.files : result.buildings;
            has_definitions = has_definitions || key == "definitions";
            reader.array([&] {
                const auto pos = reader.position();
                const auto part = relative_name(reader);
                if (!files.insert(part).second)
                    reader.error_at(pos, "Duplicate definition path");
                list.push_back(part);
            });
        } else if (key == "requires" || key == "optional") {
            (key == "requires" ? result.required_location : result.optional_location) = reader.location(at);
            reader.array([&] { dependency(reader, result, key == "optional"); });
        } else if (key == "conflicts") {
            result.conflicts_location = reader.location(at);
            reader.array([&] {
                const auto pos = reader.position();
                if (!result.conflicts.insert(package_id(reader)).second)
                    reader.error_at(pos, "Duplicate conflict");
            });
        } else
            reader.error_at(at, "Unknown manifest property");
    });
    reader.end();
    if (!format || result.id.empty() || !has_version || !has_definitions)
        reader.error_at(start, "Supply format, id, version and a definitions list");
    if (result.conflicts.contains(result.id) || result.dependencies.contains(result.id))
        reader.error_at(start, "A package cannot depend on or conflict with itself");
    for (const auto& id : result.conflicts)
        if (result.dependencies.contains(id))
            reader.error_at(start, "A dependency is also a conflict");
    return result;
}

PackageCheck check_packages(const std::vector<Manifest>& packages) {
    PackageCheck result;
    std::map<std::string, const Manifest*> by_name;
    Names blocked;
    for (const auto& item : packages) {
        const auto prior = by_name.find(item.id);
        if (prior != by_name.end()) {
            result.errors.push_back(item.id_location + ": duplicate package " + item.id + " in " +
                                    prior->second->id_location);
            blocked.insert(item.id);
        } else
            by_name.emplace(item.id, &item);
    }
    // Ignore all declarations with an ambiguous owner. No duplicate gets to
    // block an otherwise unrelated package through its own conflict list.
    for (const auto& id : blocked)
        by_name.erase(id);
    std::map<std::string, std::size_t> pending;
    std::map<std::string, Names> users;
    for (const auto& pair : by_name) {
        const auto& item = *pair.second;
        auto& remaining = pending[item.id];
        for (const auto& id : item.conflicts) {
            if (by_name.contains(id)) {
                blocked.insert(item.id);
                blocked.insert(id);
                result.errors.push_back(item.conflicts_location + ": " + item.id + " conflicts with " + id);
            }
        }
        for (const auto& dependency : item.dependencies) {
            const auto& id = dependency.first;
            const auto& check = dependency.second;
            if (check.optional)
                continue;
            const auto target = by_name.find(id);
            if (target == by_name.end() || !compatible(check, target->second->version)) {
                blocked.insert(item.id);
                result.errors.push_back(item.required_location + ": " +
                                        (target == by_name.end() ? "missing" : "incompatible") +
                                        " required package " + id);
            } else {
                ++remaining;
                users[id].insert(item.id);
            }
        }
    }
    std::vector<std::string> unavailable(blocked.begin(), blocked.end());
    for (std::size_t next = 0; next < unavailable.size(); ++next) {
        const auto id = unavailable[next];
        for (const auto& user : users[id]) {
            if (blocked.insert(user).second) {
                result.errors.push_back(by_name.at(user)->required_location + ": blocked required package " +
                                        id);
                unavailable.push_back(user);
            }
        }
    }
    Names ready, accepted;
    for (const auto& pair : pending)
        if (!pair.second && !blocked.contains(pair.first))
            ready.insert(pair.first);
    while (!ready.empty()) {
        const auto id = *ready.begin();
        ready.erase(ready.begin());
        accepted.insert(id);
        result.order.push_back(id);
        for (const auto& user : users[id])
            if (--pending.at(user) == 0 && !blocked.contains(user))
                ready.insert(user);
    }
    for (const auto& pair : by_name) {
        const auto& item = *pair.second;
        if (!accepted.contains(item.id)) {
            if (!blocked.contains(item.id))
                result.errors.push_back(item.required_location + ": required dependency cycle affects " +
                                        item.id);
            continue;
        }
        for (const auto& dependency : item.dependencies) {
            if (dependency.second.optional &&
                (!accepted.contains(dependency.first) ||
                 !compatible(dependency.second, by_name.at(dependency.first)->version)))
                result.warnings.push_back(
                    item.optional_location +
                    ": optional package unavailable or incompatible: " + dependency.first);
        }
    }
    return result;
}
} // namespace mbf
