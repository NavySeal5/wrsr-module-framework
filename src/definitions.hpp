#pragma once
#include "inventory.hpp"
#include <stdexcept>
#include <string>
#include <string_view>

namespace mbf {
struct DefinitionError : std::invalid_argument {
    DefinitionError(std::string_view file, std::size_t line, std::size_t column, std::string_view reason);
    std::string file;
    std::size_t line;
    std::size_t column;
};
// The caller supplies the authorized namespace. Keep the existing catalog until validation succeeds.
[[nodiscard]] Catalog read_definitions(std::string_view file, std::string_view utf8, std::string_view owner,
                                       const Catalog& existing = {});
} // namespace mbf
