#include "resource_requests.hpp"
#include <algorithm>
#include <map>
#include <mutex>
#include <set>

namespace mbf::resources {
namespace {
struct Requests {
    std::mutex guard;
    std::set<std::string, std::less<>> known;
    std::vector<std::string> waiting;
    Sink sink{};
} requests;
struct Checks {
    std::mutex guard;
    std::map<std::string, Supply, std::less<>> answers;
    Check check{};
} checks;
} // namespace
void request(const grid::Recipe& recipe) noexcept {
    try {
        std::lock_guard lock(requests.guard);
        for (const auto& item : recipe.materials) {
            if (grid::is_native_material(item.name) || !requests.known.insert(item.name).second)
                continue;
            if (requests.sink)
                requests.sink(item.name.c_str());
            else
                requests.waiting.push_back(item.name);
        }
    } catch (...) { // NOLINT(bugprone-empty-catch): without memory, the request is lost.
    }
}
void set_sink(Sink sink) noexcept {
    std::lock_guard lock(requests.guard);
    requests.sink = sink;
    if (!sink)
        return;
    for (const auto& name : requests.waiting)
        sink(name.c_str());
    requests.waiting.clear();
}
void set_check(Check check) noexcept {
    std::lock_guard lock(checks.guard);
    checks.check = check;
    checks.answers.clear();
}
void forget() noexcept {
    std::lock_guard lock(checks.guard);
    checks.answers.clear();
}
Supply supply(const std::string& name) noexcept {
    try {
        if (grid::is_native_material(name))
            return Supply::delivered;
        std::lock_guard lock(checks.guard);
        if (const auto found = checks.answers.find(name); found != checks.answers.end())
            return found->second;
        const auto answer = checks.check ? checks.check(name) : std::nullopt;
        if (!answer)
            return Supply::delivered;
        checks.answers.emplace(name, *answer);
        return *answer;
    } catch (...) {
        return Supply::delivered;
    }
}
bool has_unknown(const grid::Recipe& recipe) noexcept {
    return std::any_of(recipe.materials.begin(), recipe.materials.end(),
                       [](const grid::Material& m) { return supply(m.name) == Supply::unknown; });
}
std::vector<std::wstring> describe(const grid::Recipe& recipe) {
    auto lines = grid::describe(recipe);
    // The first line has the workdays.
    for (size_t i = 0; i < recipe.materials.size(); ++i) {
        const auto state = supply(recipe.materials[i].name);
        if (state == Supply::unknown)
            lines[i + 1] += L" (unknown)";
        else if (state == Supply::undelivered)
            lines[i + 1] += L" (no delivery)";
    }
    return lines;
}
} // namespace mbf::resources
