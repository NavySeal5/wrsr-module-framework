#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string_view>

namespace mbf::save {
using SlotTimes = std::array<std::uint64_t, 4>;
using SlotMap = std::map<std::filesystem::path, SlotTimes>;

inline bool blank_template(std::string_view path) {
    return path == "terrainblank" || path == "terrainblank/" || path == "terrainblank\\";
}

inline bool numbered_autosave(std::wstring_view name) {
    constexpr std::wstring_view prefix = L"autosave";
    return name.starts_with(prefix) && name.size() > prefix.size() &&
           name.find_first_not_of(L"0123456789", prefix.size()) == name.npos;
}

inline std::optional<SlotMap::value_type> written_slot(const SlotMap& before, const SlotMap& after) {
    std::optional<SlotMap::value_type> result;
    for (const auto& entry : after) {
        const auto old = before.find(entry.first);
        const auto previous = old == before.end() ? SlotTimes{} : old->second;
        if (previous == entry.second)
            continue;
        if (result)
            return {};
        for (size_t i = 0; i < previous.size(); ++i)
            if (!entry.second[i] || entry.second[i] == previous[i])
                return {};
        result.emplace(entry);
    }
    return result;
}
} // namespace mbf::save
