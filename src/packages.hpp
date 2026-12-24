#pragma once
#include "definitions.hpp"
#include <array>
#include <map>
#include <optional>
#include <vector>

namespace mbf {
using Version = std::array<std::uint32_t, 3>;
struct Dependency {
    Version minimum{};
    std::optional<Version> before;
    bool optional = false;
};
struct Manifest {
    std::string file;
    std::string id;
    Version version{};
    std::vector<std::string> files;     // Equipment definition files.
    std::vector<std::string> buildings; // Building profile files.
    std::map<std::string, Dependency> dependencies;
    Names conflicts;
    std::string id_location, required_location, optional_location, conflicts_location;
};
struct PackageCheck {
    std::vector<std::string> errors;
    std::vector<std::string> warnings;
    std::vector<std::string> order;
};
[[nodiscard]] Manifest read_manifest(std::string_view file, std::string_view text);
[[nodiscard]] PackageCheck check_packages(const std::vector<Manifest>& packages);
} // namespace mbf
