#pragma once
#include <string_view>

namespace mbf {
// The game makes a mirrored twin of each building definition. The twin has this prefix before the full
// name and the same type. Local Z of its ports is negated.
inline constexpr std::string_view mirrorPrefix = "MIRRORZ_";
constexpr bool is_mirrored(std::string_view name) noexcept {
    return name.size() > mirrorPrefix.size() && name.starts_with(mirrorPrefix);
}
// Removes one prefix. The result is a suffix of 'name'.
constexpr std::string_view base_asset(std::string_view name) noexcept {
    return is_mirrored(name) ? name.substr(mirrorPrefix.size()) : name;
}
} // namespace mbf
