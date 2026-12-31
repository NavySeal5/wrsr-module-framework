#pragma once
#include "definitions.hpp"
#include <array>
#include <mbf/selectors.h>
#include <optional>

namespace mbf {
namespace jsonc {
class Reader;
}

struct RecipeCoefficient {
    double amount{}; // Zero if the declaration is missing, invalid or duplicated.
    std::string family;
};
struct BuildingFacts {
    std::string asset;
    std::map<std::string, Names, std::less<>> values;
    Properties numbers;
    // Output, ordinary input, input per second. Keep original file units.
    std::array<std::map<std::string, RecipeCoefficient, std::less<>>, 3> coefficients{};
};
// A row can exist in the design even when its native calculation is coupled.
bool independent_row(const BuildingFacts&, std::string_view resource, bool input) noexcept;
using Designs = std::map<std::string, BuildingFacts, std::less<>>;
struct Selector {
    struct Range {
        double low{}, high = (std::numeric_limits<double>::max)();
    };
    std::map<std::string, Names, std::less<>> values;
    std::map<std::string, Range, std::less<>> limits;
    std::vector<Selector> any, exclude;
    std::string ref;
};
using NamedSelectors = std::map<std::string, Selector, std::less<>>;
struct CapacityFormula {
    std::string basedOn;
    std::uint32_t per{}, minimum = 1, maximum = 128;
    std::uint32_t evaluate(const BuildingFacts& facts) const;
};
Selector read_selector(jsonc::Reader& reader, unsigned depth = 0);
CapacityFormula read_formula(jsonc::Reader& reader);
std::optional<double> design_footprint(std::string_view bounds);
BuildingFacts design_facts(std::string asset, const std::string& source, std::string_view ini);
void validate_selector(const Selector& selector, const NamedSelectors& names, std::string_view owner,
                       const Names& required, const Names& pluginDeclarations = {});
bool matches(const Selector& selector, const BuildingFacts& facts, const NamedSelectors& names);
// A category that a pending contribution can still add is neither present nor absent.
struct SelectorResult {
    bool matched{};
    Names waiting;
};
SelectorResult match_pending(const Selector& selector, const BuildingFacts& facts,
                             const NamedSelectors& names, const Names& possible);
const MbfSelectorApi& selector_service() noexcept;
bool selector_registered(std::string_view owner);
// The returned record is borrowed until the next design publication.
const BuildingFacts* building_facts(std::string_view asset) noexcept;
const RecipeCoefficient* recipe_coefficient(const BuildingFacts* design, std::string_view resource,
                                            std::size_t kind) noexcept;
// Return 1 for recipe input, 2 for per-second input and 0 for missing or ambiguous data.
int recipe_input_kind(const BuildingFacts* design, std::string_view resource) noexcept;
int recipe_input_kind(std::string_view asset, std::string_view resource) noexcept;
bool matches_provider(std::string_view selectorId, std::string_view asset) noexcept;
void publish_selectors(NamedSelectors names, Designs facts);
} // namespace mbf
