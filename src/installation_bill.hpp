#pragma once
#include "install_recipe.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>

namespace mbf::native::installation {
struct Item {
    uintptr_t resource;
    float supplied, required;
    bool operator==(const Item&) const = default;
};
static_assert(sizeof(Item) == 16);
using Bill = std::vector<Item>;
enum class Status { other, working, finished };
// The game completes a job at this part of the work. Materials must be complete.
inline constexpr float workThreshold = 0.9999F;
template <class Named>
Status inspect(std::span<const Item> bill, uintptr_t work, const grid::Recipe& recipe, Named named) {
    if (!work || bill.size() != 1 + recipe.materials.size())
        return Status::other;
    bool done = true;
    for (size_t i = 0; i < bill.size(); ++i) {
        const auto& item = bill[i];
        if (!item.resource || !std::isfinite(item.supplied) || item.supplied < 0)
            return Status::other;
        if (i == 0) {
            if (item.resource != work || item.required != recipe.days)
                return Status::other;
        } else {
            const auto& material = recipe.materials[i - 1];
            if (item.resource == work || item.required != material.tonnes ||
                !named(item.resource, material.name))
                return Status::other;
        }
        if (item.supplied < (i == 0 ? item.required * workThreshold : item.required))
            done = false;
    }
    return done ? Status::finished : Status::working;
}

// Add an extra cost to a copy of a native bill. The work item gets the days. A material with the
// same resource gets the tonnes. Empty when an input or a result is not valid.
inline std::optional<Bill> add_cost(std::span<const Item> bill, uintptr_t work, float days,
                                    std::span<const Item> materials) {
    const auto amount = [](float value) { return std::isfinite(value) && value >= 0; };
    const auto isWork = [&](const Item& item) { return item.resource == work; };
    if (!work || !amount(days) || std::count_if(bill.begin(), bill.end(), isWork) != 1 ||
        !std::all_of(bill.begin(), bill.end(), [&](const Item& item) {
            return item.resource && amount(item.supplied) && amount(item.required);
        }))
        return {};
    Bill out(bill.begin(), bill.end());
    auto& labour = *std::find_if(out.begin(), out.end(), isWork);
    labour.required += days;
    if (!amount(labour.required))
        return {};
    for (const auto& extra : materials) {
        if (!extra.resource || extra.resource == work || !amount(extra.required))
            return {};
        auto it = std::find_if(out.begin(), out.end(),
                               [&](const Item& item) { return item.resource == extra.resource; });
        if (it == out.end())
            it = out.insert(it, {extra.resource, 0, 0});
        it->required += extra.required;
        if (!amount(it->required))
            return {};
    }
    return out;
}

// The game clears both funding flags before it calls repair. Carry one exact
// observation from the completion call through native cleanup on this thread.
struct JobKey {
    uintptr_t building{}, stage{};
    uint64_t generation{};
    bool operator==(const JobKey&) const = default;
};
class FundedCompletion {
    JobKey key{};
    std::array<Item, grid::maxMaterials + 1> items{};
    size_t count{};

  public:
    bool record(JobKey job, uint16_t flags, Status state, std::span<const Item> bill) {
        count = 0;
        // The two bytes select the two native currencies. Accept only one.
        if ((flags != 1 && flags != 0x100) || !job.building || !job.stage || !job.generation ||
            state == Status::other || bill.empty() || bill.size() > items.size())
            return false;
        // Native funded work credits the last labour increment after it updates
        // material counters. Apply its own completion threshold to labour only.
        const auto& work = bill.front();
        if (!(work.required > 0) || !(work.supplied >= work.required * workThreshold))
            return false;
        key = job;
        std::copy(bill.begin(), bill.end(), items.begin());
        count = bill.size();
        return true;
    }
    bool take(JobKey job, Status state, std::span<const Item> bill) {
        const auto n = count;
        count = 0;
        return state != Status::other && n && job == key && bill.size() == n &&
               std::equal(bill.begin(), bill.end(), items.begin());
    }
};
} // namespace mbf::native::installation
