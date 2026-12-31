#pragma once
#include <string_view>

namespace mbf::utility {
enum class Request : unsigned { water, sewage, heating };
std::string_view property(Request) noexcept;
float scale(float amount, double ratio) noexcept;
struct HeatRequest {
    float target;
    float room;
};
// Target is the game value after source fill and route losses.
HeatRequest heat_request(float target, float capacity, float stock, double ratio) noexcept;
} // namespace mbf::utility
