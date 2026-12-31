#include "native_storage.hpp"
#include <cmath>
#include <iterator>
#include <limits>

namespace mbf::native::storage {
namespace {
constexpr double maxFloat = (std::numeric_limits<float>::max)();
// Vehicle transport classes at definition +8650. A resource can use more than one class.
std::string_view transport_family(std::uint32_t kind) noexcept {
    static constexpr std::string_view families[]{
        "covered", "open",     "aggregate", "oil",      "cement",  "cooler",    "livestock",
        "",        "concrete", "",          "vehicles", "general", "nuclear1",  "nuclear2",
        "",        "water",    "sewage",    "waste",    "cryo",    "hypergolic"};
    return kind < std::size(families) ? families[kind] : std::string_view{};
}
bool goods(std::string_view resource) {
    if (resource.empty() || resource == "eletric" || resource == "workers" || resource == "heat" ||
        resource == "passanger" || resource == "trains" || resource == "vehicles")
        return false;
    return valid_filter("mbf:loading_speed", EffectFilter{std::string(resource), {}, {}, {}});
}
} // namespace
float transfer_step(float budget, Direction direction, std::string_view resource, const SiteEffects& effects,
                    std::uint32_t kind, Cargo cargo) noexcept {
    try {
        if (!(budget > 0) || !std::isfinite(budget) ||
            (direction != Direction::load && direction != Direction::unload))
            return budget;
        auto family = transport_family(kind);
        if (cargo == Cargo::object) {
            if (!resource.empty())
                return budget;
            family = "vehicles";
        } else if (cargo == Cargo::item) {
            if (!goods(resource))
                return budget;
        } else if (!resource.empty() ||
                   !((cargo == Cargo::water && (family == "water" || family == "sewage")) ||
                     (cargo == Cargo::waste && family == "waste"))) {
            return budget;
        }
        const auto property =
            direction == Direction::load ? property_keys::loading_speed : property_keys::unloading_speed;
        const double value = budget * effects.cargo_ratio(property, resource, family);
        if (!(value >= 0 && value <= maxFloat))
            return budget;
        const auto scaled = static_cast<float>(value);
        return (scaled == 0 && value != 0) ? budget : scaled;
    } catch (...) {
        return budget;
    }
}
} // namespace mbf::native::storage
