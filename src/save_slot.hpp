#pragma once
#include "save_codec.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace mbf::save {
using SlotTimes = std::array<std::uint64_t, 4>;
using SlotMap = std::map<std::filesystem::path, SlotTimes>;

inline bool blank_template(std::string_view path) {
    return path == "terrainblank" || path == "terrainblank/" || path == "terrainblank\\";
}

// A new game loads from a map folder, which has no fixed name. Gives false for a path that can hold
// player data.
inline bool map_template(std::string_view path) {
    constexpr std::array<std::string_view, 5> player{"save", "save_cloud", "save_terraineditor", "saved_last",
                                                     "terrain_reload"};
    bool first = true, up = false;
    for (std::size_t start = 0; start < path.size();) {
        const auto end = std::min(path.find_first_of("/\\", start), path.size());
        std::string name(path.substr(start, end - start));
        for (auto& c : name)
            if (c >= 'A' && c <= 'Z')
                c = static_cast<char>(c - 'A' + 'a');
        start = end + 1;
        if (first && (name.empty() || name == "." || name == "media_soviet"))
            continue;
        if ((first || up) && std::ranges::find(player, name) != player.end())
            return false;
        up = up || name == "..";
        first = false;
    }
    return !path.empty();
}

// The game saves a world to this folder and loads it again. It also extracts ZIP saves to it.
inline bool reload_folder(std::string_view path) {
    return path == "terrain_reload" || path == "terrain_reload/" || path == "terrain_reload\\";
}

// One inventory in memory for one load from the reload folder. The folder alone proves nothing.
class ReloadSnapshot {
  public:
    void store(Snapshot fingerprint, std::string payload) {
        kept_.emplace(std::move(fingerprint), std::move(payload));
    }
    void clear() noexcept {
        kept_.reset();
    }
    // Always clears. Gives the payload only for the same files.
    [[nodiscard]] std::optional<std::string> take(const Snapshot& current) {
        std::optional<std::string> result;
        if (kept_ && kept_->first == current && !kept_->second.empty())
            result = std::move(kept_->second);
        clear();
        return result;
    }

  private:
    std::optional<std::pair<Snapshot, std::string>> kept_;
};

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
