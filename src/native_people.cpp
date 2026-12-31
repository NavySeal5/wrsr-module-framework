#include "native_people.hpp"
#include "native_people_hooks.hpp"
#include <cmath>
#include <cstring>
#include <limits>

namespace mbf::native_people {
namespace {
template <class T> T field(std::span<const std::byte> bytes, std::size_t offset) noexcept {
    T value;
    std::memcpy(&value, bytes.data() + offset, sizeof value);
    return value;
}
bool valid(const Original& original) noexcept {
    return original.workers >= 0 && original.educated >= 0 && original.customers_per_staff >= 0 &&
           (!original.residential_quality ||
            (std::isfinite(*original.residential_quality) && *original.residential_quality >= 0));
}
} // namespace
std::optional<Original> read(std::span<const std::byte> definition,
                             std::span<const std::byte> building) noexcept {
    if (definition.size() < 0xA28)
        return std::nullopt;
    Original original{field<std::int32_t>(definition, 0xA1C), field<std::int32_t>(definition, 0xA20),
                      field<std::int32_t>(definition, 0xA24), std::nullopt};
    // The game applies wear and other adjustments to this site before consumers read quality.
    if (field<std::int32_t>(definition, 0x368) == 2) {
        if (building.size() < 0xEB8)
            return std::nullopt;
        original.residential_quality = field<float>(building, 0xEB4);
    }
    if (!valid(original))
        return std::nullopt;
    return original;
}
std::optional<Projection> project(const Original& original, const Catalog& catalog,
                                  std::span<const Modifier> effects, const Quantities& active,
                                  const Weights& weights) {
    if (!valid(original))
        return std::nullopt;
    const auto evaluate = [&](std::string_view id, double base) {
        const PropertyTarget target{base};
        return evaluate_targets(catalog, id, std::span(&target, 1), effects, active, weights).front().value;
    };
    // An absent staff category must stay absent. Some game paths divide by these inputs.
    const auto capacity = [&](std::string_view id, std::int32_t& value) {
        if (!value)
            return true;
        const double result = evaluate(id, value);
        if (!(result >= 1 && result <= std::numeric_limits<std::int32_t>::max()))
            return false;
        value = static_cast<std::int32_t>(result);
        return true;
    };
    Projection result{original.workers, original.educated, static_cast<double>(original.customers_per_staff),
                      std::nullopt};
    if (!capacity("mbf:worker_slots", result.workers) ||
        !capacity("mbf:educated_worker_slots", result.educated))
        return std::nullopt;
    if (original.customers_per_staff) {
        result.customers_per_staff = evaluate("mbf:service_slots", original.customers_per_staff);
        if (!(result.customers_per_staff > 0 &&
              result.customers_per_staff <= std::numeric_limits<std::int32_t>::max()))
            return std::nullopt;
    }
    if (original.residential_quality) {
        const double quality = evaluate("mbf:living_quality", *original.residential_quality);
        if (!(quality >= 0 && quality <= std::numeric_limits<float>::max()))
            return std::nullopt;
        result.residential_quality = quality;
    }
    return result;
}
} // namespace mbf::native_people

namespace mbf::native {
namespace people {
std::optional<Kind> caption_role(std::uintptr_t return_rva, bool worker, bool educated) noexcept {
    // These callers pass the ordinary (+A1C) or educated (+A20) design limit.
    // Other callers can use a vehicle count. Never guess when the pairs match.
    switch (return_rva) {
    case 0x75ADF7 + 5:
    case 0x75CDED + 5:
    case 0x75E68B + 5:
    case 0x75FBAB + 5:
    case 0x760DDB + 5:
    case 0x7622DB + 5:
    case 0x765010 + 5:
    case 0x7668B1 + 5:
    case 0x7680D5 + 5:
    case 0x769DDA + 5:
    case 0x76BC5F + 5:
    case 0x76DB0A + 5:
    case 0x76F1DE + 5:
    case 0x770C11 + 5:
    case 0x7742ED + 5:
    case 0x7771EF + 5:
    case 0x77877E + 5:
    case 0x789176 + 5:
    case 0x79BD3F + 5:
    case 0x7BFCEE + 5:
    case 0x7C588C + 5:
    case 0x7D1CA2 + 5:
    case 0x7D45C3 + 5:
    case 0x7DA2C5 + 5:
    case 0x7DC58F + 5:
    case 0x80B9E4 + 5:
        if (worker)
            return Kind::worker;
        break;
    case 0x772550 + 5:
    case 0x77891B + 5:
    case 0x78BFC3 + 5:
    case 0x78E7C3 + 5:
        if (educated)
            return Kind::educated;
        break;
    default:
        if (worker != educated)
            return worker ? Kind::worker : Kind::educated;
    }
    return std::nullopt;
}
int project_staff(int selected, int design, int maximum) noexcept {
    if (selected <= 0 || selected > design || maximum <= 0)
        return selected;
    if (maximum <= design)
        return selected < maximum ? selected : maximum;
    return static_cast<int>(static_cast<std::int64_t>(selected) * maximum / design);
}
int limit(const SiteEffects& effects, Kind kind, int original, int maximum, int staff) noexcept {
    try {
        if (original <= 0)
            return original;
        PropertyKey property;
        switch (kind) {
        case Kind::worker:
            property = property_keys::worker_slots;
            break;
        case Kind::educated:
            property = property_keys::educated_worker_slots;
            break;
        case Kind::residence:
            property = property_keys::resident_capacity;
            break;
        case Kind::passenger:
            property = property_keys::passenger_capacity;
            break;
        case Kind::service:
            property = property_keys::service_slots;
            break;
        default:
            return original;
        }
        // Store the original setting. Expanded rosters retain its fraction.
        const bool roster = kind == Kind::worker || kind == Kind::educated;
        if (roster && (maximum <= 0 || original > maximum))
            return original;
        const double value = effects.resolve_base(property, static_cast<double>(roster ? maximum : original));
        if (!(value >= 1 && value <= std::numeric_limits<int>::max()))
            return original;
        const auto count = static_cast<int>(value);
        if (kind == Kind::service && (staff <= 0 || count > std::numeric_limits<int>::max() / staff))
            return original;
        return roster ? project_staff(original, maximum, count) : count;
    } catch (...) {
        return original;
    }
}
double mixed_places(int workers, int specialists, int ordinary, int educated, int places) noexcept {
    if (workers <= 0 || specialists <= 0 || ordinary <= 0 || educated <= 0 || places <= 0)
        return 0;
    const auto supported = static_cast<double>(workers) * educated;
    const auto available = static_cast<double>(specialists) * ordinary;
    return std::floor((supported < available ? supported : available) * places / ordinary);
}
float quality(const SiteEffects& effects, float original) noexcept {
    if (!(original >= 0 && std::isfinite(original)))
        return original;
    try {
        const double value = effects.resolve_base(property_keys::living_quality, original);
        // The panel multiplies by 100 and converts to a signed integer.
        if (value >= 0 && value <= (std::numeric_limits<int>::max() / 101.0))
            return static_cast<float>(value);
    } catch (...) {
    }
    return original;
}
} // namespace people
} // namespace mbf::native
