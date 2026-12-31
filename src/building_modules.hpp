#pragma once
#include <functional>
#include <mbf/buildings.h>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace mbf {
struct ModuleRows {
    bool live{};
    std::vector<std::wstring> lines;
};
const MbfBuildingApi& building_service() noexcept;
uint32_t extend_building_profile(const MbfBuildingProfile* additions,
                                 const std::function<uint32_t()>& commit = {}) noexcept;
std::shared_ptr<const ModuleRows> building_rows(std::string_view asset, uint32_t type, double x,
                                                double z) noexcept;
// Exact name. The duplicate check of packages uses it.
[[nodiscard]] bool has_building_profile(std::string_view asset);
void refresh_building(uint64_t handle) noexcept;
void unlink_building(uint64_t handle) noexcept;
} // namespace mbf
