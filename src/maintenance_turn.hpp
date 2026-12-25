#pragma once
#include <cstdint>
#include <map>
#include <set>
#include <span>

// Which work gets a free building next. No native or loader code.
namespace mbf::maintenance {
// Unpaused time of one hold before it is released.
inline constexpr uint64_t holdLimit = 240'000;
// The longest time of one sample.
inline constexpr uint64_t longestStep = 1'000;
// One construction office that looks for work.
struct Office {
    uint64_t id{};
    // Unpaused seconds since the last scan. It drops when the office scans.
    float timer{};
    bool reconstruction{}, machines{};
    // False while the game refuses each office, for example at zero wear. A scan is then no answer.
    bool able = true;
};
enum class Turn { module, reconstruction, machines };
// The state of one building. Erase it when a job starts on the building or the queue is gone.
class Hold {
  public:
    // 'elapsed' is the unpaused time since the last call, in milliseconds.
    Turn update(std::span<const Office> offices, uint64_t elapsed) {
        if (released_)
            return Turn::module;
        Turn result = Turn::module;
        for (const auto& office : offices) {
            if (!office.reconstruction && !office.machines) {
                timers_.erase(office.id);
                continue;
            }
            const auto [it, added] = timers_.try_emplace(office.id, office.timer);
            // The office scanned and did not take the building.
            if (!added && office.able && office.timer < it->second)
                declined_.insert(office.id);
            it->second = office.timer;
            if (declined_.contains(office.id))
                continue;
            if (office.reconstruction)
                result = Turn::reconstruction;
            else if (result == Turn::module)
                result = Turn::machines;
        }
        if (result == Turn::module) {
            held_ = 0;
            return result;
        }
        held_ += elapsed < longestStep ? elapsed : longestStep;
        if (held_ < holdLimit)
            return result;
        released_ = true;
        return Turn::module;
    }
    // The time limit ended the hold.
    [[nodiscard]] bool expired() const {
        return released_;
    }

  private:
    std::map<uint64_t, float> timers_;
    std::set<uint64_t> declined_;
    uint64_t held_{};
    bool released_{};
};
} // namespace mbf::maintenance
