#pragma once
#include <filesystem>
#include <string>
#include <string_view>

namespace mbf::save {
void write_new(const std::filesystem::path&, std::string_view);
[[nodiscard]] std::string read_file(const std::filesystem::path&);
} // namespace mbf::save
