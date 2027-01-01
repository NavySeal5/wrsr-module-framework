#pragma once

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <limits>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace mbf::save {
// A serial belongs to one republic. Native indices can change on load. The pointer only
// detects a change in the current world. Never write the pointer to a save.
class InstanceTable {
  public:
    using Live = std::map<std::string, std::uintptr_t>;
    using Remap = std::map<std::string, std::string>;

    using Placement = std::array<std::uint32_t, 5>;
    // A hit requires the current native index, address and the exact site.
    // Compaction or a changed pose goes through lifetime() for reconciliation.
    std::string known_anchor(std::uint32_t index, std::uintptr_t pointer, std::string_view asset,
                             std::uint32_t type, const Placement& placement) const {
        std::lock_guard lock(guard_);
        return std::string(known_locked(index, pointer, asset, type, placement));
    }
    bool matches_anchor(std::uint32_t index, std::uintptr_t pointer, std::string_view asset,
                        std::uint32_t type, const Placement& placement, std::string_view expected) const {
        std::lock_guard lock(guard_);
        const auto key = known_locked(index, pointer, asset, type, placement);
        return !key.empty() && (expected.empty() || key == expected);
    }

    std::string anchor(const std::string& original, std::uintptr_t pointer) {
        std::lock_guard lock(guard_);
        return state_.track(original, pointer);
    }

    // The game compacts the live list before it assigns fresh indices. Keep a
    // stable key for each live object until its destructor or a change of site.
    std::string lifetime(const std::string& original, std::uintptr_t pointer) {
        std::lock_guard lock(guard_);
        const auto key = parse(original);
        const auto known = state_.indices.find(pointer);
        if (known != state_.indices.end()) {
            const auto& row = state_.rows.at(known->second);
            if (parse(row.original).site == key.site)
                return row.anchor;
            state_.forget(pointer);
        }
        if (!state_.rows.contains(key.index))
            return state_.track(original, pointer);
        // A survivor can still own this key. This temporary number never goes to disk.
        while (state_.rows.contains(state_.spare))
            --state_.spare;
        return state_.track(std::string(key.site.first) + std::to_string(state_.spare) + "|" +
                                std::string(key.site.second),
                            pointer);
    }

    [[nodiscard]] std::uint64_t serial(std::string_view original, std::uintptr_t pointer) const {
        std::lock_guard lock(guard_);
        const auto index = state_.indices.find(pointer);
        if (index == state_.indices.end())
            return 0;
        const auto& entry = state_.rows.at(index->second);
        return entry.original == original ? entry.serial : 0;
    }

    [[nodiscard]] bool current(std::string_view anchor) const {
        return pointer_for(anchor) != 0;
    }

    [[nodiscard]] std::uintptr_t pointer_for(std::string_view anchor, std::uint32_t* hint = nullptr) const {
        const auto split = anchor.rfind('#');
        if (split == anchor.npos)
            return 0;
        const auto original = anchor.substr(0, split);
        const auto index = parse(original).index;
        std::lock_guard lock(guard_);
        const auto found = state_.rows.find(index);
        if (found == state_.rows.end() || found->second.anchor != anchor)
            return 0;
        if (hint)
            *hint = found->second.hint;
        return found->second.pointer;
    }

    void clear() {
        std::lock_guard lock(guard_);
        state_ = {};
        ++world_;
    }

    // Use this for a known demolition or an incomplete building.
    bool forget(std::uintptr_t pointer) {
        std::lock_guard lock(guard_);
        const bool tracked = state_.indices.contains(pointer);
        state_.forget(pointer);
        return tracked;
    }

    struct Location {
        std::string asset;
        Placement placement;
    };
    [[nodiscard]] std::optional<Location> location_of(std::uintptr_t pointer) const {
        std::lock_guard lock(guard_);
        const auto index = state_.indices.find(pointer);
        if (index == state_.indices.end())
            return std::nullopt;
        const auto& row = state_.rows.at(index->second);
        return Location{row.original.substr(0, row.assetLength), row.placement};
    }
    struct Retirements {
        std::vector<Location> sites;
        bool all{};
        explicit operator bool() const {
            return all || !sites.empty();
        }
    };
    Retirements take_retirements() {
        std::lock_guard lock(guard_);
        return std::exchange(state_.retired, Retirements{});
    }

    // Visit addresses in order. Never keep an iterator or the lock across native reads.
    // A changed hint only locates a moved object. Its saved identity stays the same.
    // A reader can return nullopt to defer an expensive search until the next call.
    template <class Reader> bool prune(Reader&& still_complete, std::size_t budget = limit) {
        struct Candidate {
            std::uint32_t index, hint;
            std::uintptr_t pointer;
            std::uint64_t serial;
            bool keep{};
        };
        std::uint64_t world;
        std::vector<Candidate> batch;
        bool more;
        {
            std::lock_guard lock(guard_);
            world = world_;
            batch.reserve(std::min(budget, state_.rows.size()));
            auto it = state_.indices.upper_bound(state_.resumeAfter);
            for (; it != state_.indices.end() && batch.size() < budget; ++it) {
                const auto& entry = state_.rows.at(it->second);
                batch.push_back({it->second, entry.hint, it->first, entry.serial});
            }
            more = it != state_.indices.end();
        }
        std::size_t checked{};
        for (auto& item : batch) {
            const std::optional<bool> keep = still_complete(item.hint, item.pointer);
            if (!keep) {
                more = true;
                break;
            }
            item.keep = *keep;
            ++checked;
        }
        std::lock_guard lock(guard_);
        if (world != world_)
            return false;
        for (std::size_t i = 0; i < checked; ++i) {
            const auto& item = batch[i];
            const auto found = state_.rows.find(item.index);
            if (found == state_.rows.end() || found->second.serial != item.serial)
                continue;
            if (item.keep)
                found->second.hint = item.hint;
            else
                state_.forget(item.pointer);
        }
        if (!more)
            state_.resumeAfter = 0;
        else if (checked)
            state_.resumeAfter = batch[checked - 1].pointer;
        return more;
    }

    // Supply a complete, stable scan. This also catches reuse of both the index and
    // address when a scan saw the old building disappear before construction finished.
    void observe(const Live& live) {
        std::lock_guard lock(guard_);
        for (auto it = state_.rows.begin(); it != state_.rows.end();) {
            const auto found = live.find(it->second.original);
            if (found == live.end() || found->second != it->second.pointer) {
                state_.retired.all = true;
                state_.indices.erase(it->second.pointer);
                it = state_.rows.erase(it);
            } else {
                ++it;
            }
        }
    }

    // Saving a subset must not retire an unrelated site. The counter includes retired serials.
    std::string capture(const Live& selected, Remap* saved = nullptr) {
        std::lock_guard lock(guard_);
        check(selected.size() <= limit);
        std::set<std::uint32_t> indices;
        std::set<std::uintptr_t> addresses;
        for (const auto& [original, pointer] : selected) {
            check(pointer && indices.insert(parse(original).index).second &&
                  addresses.insert(pointer).second);
        }
        std::string result;
        for (const auto& [original, pointer] : selected) {
            if (!saved) {
                result += state_.track(original, pointer) + "\n";
                continue;
            }
            // The native save writes each current list position to the object.
            // Translate every reference together, without changing the live queue.
            const auto& row = state_.rows.at(state_.indices.at(pointer));
            check(parse(row.original).site == parse(original).site);
            const auto suffix = "#" + hex(row.serial);
            check(saved->emplace(row.original + suffix, original + suffix).second);
            result += original + suffix + "\n";
        }
        return "MBFA1 " + hex(state_.last) + " " + std::to_string(selected.size()) + "\n" + result;
    }

    static bool empty_manifest(std::string_view input) {
        const auto count = header(input).second;
        check(count || input.empty());
        return count == 0;
    }

    // The caller must verify the native snapshot before invoking restore.
    using Unmatched = std::set<std::string>;
    // Only the native recovery path can opt in. Never infer an identity from proximity.
    Remap restore(std::string_view input, const Live& live, Unmatched* unmatched = nullptr) {
        Unmatched missing;
        std::lock_guard lock(guard_);
        check(live.size() <= limit);
        State staged;
        Remap mapping;
        const auto [last, count] = header(input);
        check(unmatched || count <= live.size());
        staged.last = last;
        std::set<std::uint64_t> serials;
        std::set<std::uint32_t> savedIndices;
        // Build the secondary index only if a native key has changed.
        std::map<Site, Live::const_iterator> bySite;
        const auto savedRows = input;
        std::set<Site> repeated;
        for (std::size_t n = 0; n < count; ++n) {
            const auto row = take(input, '\n');
            const auto split = row.rfind('#');
            check(split != row.npos);
            const auto original = row.substr(0, split);
            const auto serial = number<std::uint64_t>(row.substr(split + 1), 16);
            check(serial && serial <= last && serials.insert(serial).second);
            const auto prior = parse(original);
            check(savedIndices.insert(prior.index).second);
            auto found = live.find(std::string(original));
            if (found == live.end()) {
                if (bySite.empty() && !live.empty()) {
                    // An index change must be unique in both directions. An exact key still wins.
                    auto rest = savedRows;
                    std::set<Site> seen;
                    for (std::size_t i = 0; i < count; ++i) {
                        const auto saved = take(rest, '\n');
                        const auto site = parse(saved.substr(0, saved.rfind('#'))).site;
                        if (!seen.insert(site).second)
                            repeated.insert(site);
                    }
                    for (auto it = live.begin(); it != live.end(); ++it) {
                        auto [index, added] = bySite.emplace(parse(it->first).site, it);
                        if (!added)
                            index->second = live.end();
                    }
                }
                const auto match = bySite.find(prior.site);
                if (repeated.contains(prior.site) || match == bySite.end() || match->second == live.end()) {
                    check(unmatched != nullptr);
                    missing.emplace(row);
                    continue;
                }
                found = match->second;
            }
            const auto& [key, pointer] = *found;
            const auto parsed = parse(key);
            check(pointer && staged.indices.emplace(pointer, parsed.index).second);
            check(staged.rows.try_emplace(parsed.index, key, pointer, serial, parsed).second);
            mapping.emplace(row, key + "#" + hex(serial));
        }
        check(input.empty());
        if (unmatched)
            unmatched->swap(missing);
        state_ = std::move(staged);
        ++world_;
        return mapping;
    }

  private:
    static constexpr std::size_t limit = 1'000'000;
    static void check(bool valid) {
        if (!valid)
            throw std::invalid_argument("Invalid or ambiguous building instance");
    }

    static std::string hex(std::uint64_t value) {
        char text[16];
        const auto result = std::to_chars(text, text + sizeof(text), value, 16);
        check(result.ec == std::errc{});
        return {text, result.ptr};
    }

    static std::string_view take(std::string_view& input, char delimiter) {
        const auto end = input.find(delimiter);
        check(end && end != input.npos);
        const auto result = input.substr(0, end);
        input.remove_prefix(end + 1);
        return result;
    }

    template <class T> static T number(std::string_view token, int base = 10) {
        check(!token.empty() && (token.size() == 1 || token.front() != '0'));
        T value{};
        const auto end = token.data() + token.size();
        const auto result = std::from_chars(token.data(), end, value, base);
        check(result.ec == std::errc{} && result.ptr == end);
        if (base == 16)
            check(token == hex(value));
        return value;
    }

    static std::pair<std::uint64_t, std::size_t> header(std::string_view& input) {
        check(take(input, ' ') == "MBFA1");
        const auto last = number<std::uint64_t>(take(input, ' '), 16);
        const auto count = number<std::size_t>(take(input, '\n'));
        check(count <= limit && count <= last);
        return {last, count};
    }

    // Site contains the asset and building type, then the five placement values.
    // These are exact strings of the original float bits. No distance tolerance.
    using Site = std::pair<std::string_view, std::string_view>;
    struct Parsed {
        std::uint32_t index;
        Site site;
        std::size_t assetLength;
        std::uint32_t type;
        Placement bits;
    };
    static Parsed parse(std::string_view key) {
        auto rest = key;
        const auto asset = take(rest, '|');
        check(asset.size() < 64 && asset.find_first_of("\r\n\0", 0, 3) == asset.npos);
        const auto type = number<std::uint32_t>(take(rest, '|'));
        const auto prefix = key.substr(0, key.size() - rest.size());
        const auto id = number<std::uint32_t>(take(rest, '|'));
        const auto placement = rest;
        Placement bits{};
        for (unsigned i = 0; i < 4; ++i)
            bits[i] = number<std::uint32_t>(take(rest, '|'));
        bits.back() = number<std::uint32_t>(rest);
        return {id, {prefix, placement}, asset.size(), type, bits};
    }

    struct Entry {
        std::string original;
        std::uintptr_t pointer;
        std::uint64_t serial;
        std::size_t assetLength;
        std::uint32_t type;
        Placement placement;
        std::string anchor;
        std::uint32_t hint;
        Entry(const std::string& key, std::uintptr_t address, std::uint64_t id, const Parsed& parsed)
            : original(key), pointer(address), serial(id), assetLength(parsed.assetLength), type(parsed.type),
              placement(parsed.bits), anchor(key + "#" + hex(id)), hint(parsed.index) {}
    };
    struct State {
        std::uint64_t last{};
        std::uint32_t spare{std::numeric_limits<std::uint32_t>::max()};
        std::unordered_map<std::uint32_t, Entry> rows;
        std::map<std::uintptr_t, std::uint32_t> indices;
        Retirements retired;
        std::uintptr_t resumeAfter{};

        void forget(std::uintptr_t pointer) {
            const auto it = indices.find(pointer);
            if (it != indices.end()) {
                auto row = rows.find(it->second);
                auto& entry = row->second;
                // The native destructor must invalidate the serial even if allocation fails.
                if (!retired.all) {
                    try {
                        entry.original.resize(entry.assetLength);
                        retired.sites.push_back({std::move(entry.original), entry.placement});
                    } catch (...) {
                        retired.all = true;
                    }
                }
                rows.erase(row);
                indices.erase(it);
            }
        }

        std::string track(const std::string& original, std::uintptr_t pointer) {
            check(pointer != 0);
            const auto parsed = parse(original);
            const auto index = parsed.index;
            const auto it = rows.find(index);
            if (it != rows.end() && it->second.pointer == pointer && it->second.original == original)
                return it->second.anchor;
            check(last != std::numeric_limits<std::uint64_t>::max());
            if (it != rows.end())
                forget(it->second.pointer);
            forget(pointer);
            check(rows.size() < limit);
            const auto row = rows.try_emplace(index, original, pointer, ++last, parsed).first;
            indices.emplace(pointer, index);
            return row->second.anchor;
        }
    };
    std::string_view known_locked(std::uint32_t index, std::uintptr_t pointer, std::string_view asset,
                                  std::uint32_t type, const Placement& placement) const {
        const auto it = state_.rows.find(index);
        if (it == state_.rows.end())
            return {};
        const auto& row = it->second;
        if (row.pointer != pointer || row.type != type || row.placement != placement ||
            std::string_view(row.original).substr(0, row.assetLength) != asset)
            return {};
        return row.anchor;
    }
    State state_;
    std::uint64_t world_{};
    mutable std::mutex guard_;
};
} // namespace mbf::save
