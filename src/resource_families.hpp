#pragma once
#include <span>
#include <string_view>

namespace mbf {
// Use lowercase game IDs. A resource can have several transport classes.
std::span<const std::string_view> family_resources(std::string_view family) noexcept;
bool resource_in_family(std::string_view resource, std::string_view family) noexcept;
// Return the specific class when it is unique. Ignore the general cargo alternative.
std::string_view resource_family(std::string_view resource) noexcept;
bool goods_family(std::string_view family) noexcept;
} // namespace mbf
