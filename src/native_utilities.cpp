#include "native_utilities.hpp"
#include <cmath>
#include <limits>
namespace mbf::utility {
std::string_view property(Request request) noexcept {
    switch (request) {
    case Request::water:
        return "mbf:water_consumption";
    case Request::sewage:
        return "mbf:sewage_production";
    case Request::heating:
        return "mbf:heating_consumption";
    }
    return {};
}

float scale(float amount, double ratio) noexcept {
    if (!(amount > 0) || !std::isfinite(amount) || !std::isfinite(ratio) || ratio < 0 || ratio == 1)
        return amount;
    const auto result = amount * ratio;
    if (result > (std::numeric_limits<float>::max)())
        return amount;
    return static_cast<float>(result);
}
HeatRequest heat_request(float target, float capacity, float stock, double ratio) noexcept {
    if (ratio == 1 || !(ratio >= 0 && capacity > 0 && stock >= 0 && target >= 0) || !std::isfinite(ratio) ||
        !std::isfinite(capacity) || !std::isfinite(stock) || !std::isfinite(target))
        return {target, std::numeric_limits<float>::infinity()};

    const double scaled = target * ratio;
    // The game divides the flow by the total request. A small request can
    // receive the entire flow, even when the tank is almost full.
    float room = stock < capacity ? capacity - stock : 0.F;
    if (room > 0 && stock + room > capacity)
        room = std::nextafter(room, 0.F);
    return {scaled < capacity ? static_cast<float>(scaled) : capacity, room};
}
} // namespace mbf::utility
