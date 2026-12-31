#include "wear.hpp"
#include "construction.hpp"
#include "identifier.hpp"
#include "inventory_events.hpp"
#include "inventory_service.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace mbf {
namespace {
void require(bool valid) {
    if (!valid) {
        throw std::invalid_argument("Invalid equipment wear rule, condition or reading");
    }
}
void nonnegative(double value) {
    require(std::isfinite(value) && value >= 0);
}
void fraction(double value) {
    nonnegative(value);
    require(value <= 1);
}
void validate(const WearRule& rule) {
    require(rule.group.empty() || identifier(rule.group.c_str()) == rule.group);
    nonnegative(rule.rate);
    fraction(rule.repair_share);
    switch (rule.source) {
    case WearSource::exempt:
        require(rule.group.empty() && rule.curve.empty() && rule.rate == 0);
        return;
    case WearSource::native:
        require(rule.rate == 0);
        break;
    case WearSource::building:
        require(rule.group.empty() && rule.rate == 0);
        break;
    case WearSource::elapsed:
    case WearSource::use:
        require(rule.rate > 0);
        break;
    default:
        require(false);
    }
    if (rule.curve.empty()) {
        return;
    }
    require(rule.curve.front().wear == 0 && rule.curve.front().factors == Performance{} &&
            rule.curve.back().wear == 1);
    double previous = -1;
    Performance last;
    for (const auto& point : rule.curve) {
        fraction(point.wear);
        require(point.wear > previous);
        const auto& factors = point.factors;
        nonnegative(factors.output);
        nonnegative(factors.efficiency);
        nonnegative(factors.consumption);
        require(factors.output <= last.output && factors.efficiency <= last.efficiency &&
                factors.consumption >= last.consumption);
        previous = point.wear;
        last = factors;
    }
}
bool held(const EquipmentPanel& panel, InstanceId serial) {
    const auto& work = panel.work();
    if (!work) {
        return false;
    }
    if (const auto* order = panel.order()) {
        if (order->kind != ChangeKind::replace && order->kind != ChangeKind::upgrade) {
            return false;
        }
    }
    return work->serial == 0 || work->serial == serial;
}
} // namespace
WearPlan::WearPlan(const Catalog& catalog, WearRules rules) {
    std::map<std::string, std::pair<WearSource, double>> groups;
    for (auto& item : rules) {
        const auto* definition = catalog.find(item.first);
        require(definition != nullptr);
        auto& rule = item.second;
        validate(rule);
        if (rule.source == WearSource::exempt) {
            continue;
        }
        if (!rule.group.empty()) {
            const auto signature = std::pair{rule.source, rule.rate};
            const auto result = groups.emplace(rule.group, signature);
            require(result.first->second == signature);
        }
        entries_.emplace(item.first, Entry{definition->category, definition->slots, std::move(rule)});
    }
}
const WearRule* WearPlan::lookup(const Installed& item) const {
    const auto it = entries_.find(item.id);
    if (it == entries_.end() || it->second.category != item.category || it->second.slots != item.slots) {
        return nullptr;
    }
    return &it->second.rule;
}
Performance WearPlan::performance(const Installed& item) const {
    const auto* rule = lookup(item);
    if (!rule || rule->curve.empty()) {
        return {};
    }
    fraction(item.condition);
    const double wear = 1 - item.condition;
    const auto& curve = rule->curve;
    const auto high =
        std::lower_bound(curve.begin(), curve.end(), wear,
                         [](const WearPoint& point, double value) { return point.wear < value; });
    if (high == curve.begin() || high->wear == wear) {
        return high->factors;
    }
    const auto& low = *(high - 1);
    const double fraction_used = (wear - low.wear) / (high->wear - low.wear);
    const auto interpolate = [&](double a, double b) { return std::lerp(a, b, fraction_used); };
    return {interpolate(low.factors.output, high->factors.output),
            interpolate(low.factors.efficiency, high->factors.efficiency),
            interpolate(low.factors.consumption, high->factors.consumption)};
}

WearBinding WearPlan::bind(const Catalog& catalog, Inventory& inventory, InstanceId incoming) const {
    WearBinding result;
    std::map<std::string, std::size_t> groups;
    auto& records = inventory.records_;
    for (std::size_t i = 0; i < records.size(); ++i) {
        const auto& item = records[i];
        const auto* rule = lookup(item);
        if (!rule) {
            continue;
        }
        const auto* active = catalog.find(item.id);
        if (!active || active->category != item.category || active->slots != item.slots) {
            continue;
        }
        std::size_t index = result.units_.size();
        // One structure, thus one unit. A building rule has no group, so the empty key is its unit.
        if (!rule->group.empty() || rule->source == WearSource::building) {
            index = groups.try_emplace(rule->group, index).first->second;
        }
        if (index == result.units_.size()) {
            result.units_.push_back({rule->source, rule->rate, {}});
        }
        result.units_[index].members.push_back(i);
        if (rule->source == WearSource::use) {
            result.meters_.emplace(item.serial, index);
        }
    }
    result.scratch_.resize(result.units_.size());
    for (const auto& unit : result.units_) {
        if (unit.members.size() < 2) {
            continue;
        }
        // A newly installed member joins the surviving group's current condition.
        const auto first = unit.members.front();
        const auto prior = records[first].serial == incoming ? unit.members[1] : first;
        for (auto index : unit.members) {
            auto& item = records[index];
            if (item.serial == incoming) {
                item.condition = records[prior].condition;
            }
            // Saved building conditions can differ after a rule change. The next reading corrects them.
            if (unit.source == WearSource::building) {
                item.condition = records[prior].condition;
            }
            require(item.condition == records[prior].condition);
        }
    }
    return result;
}
std::set<InstanceId> WearBinding::inactive(const Inventory& inventory, const EquipmentLayout& layout,
                                           const Properties& properties) const {
    std::set<InstanceId> result;
    std::map<std::string, bool, std::less<>> allowed;
    for (const auto& unit : units_) {
        for (const auto index : unit.members) {
            const auto& item = inventory.records()[index];
            auto status = allowed.try_emplace(item.id, false);
            if (status.second) {
                status.first->second =
                    inventory.operation(layout.slots, layout.catalog, properties, item.serial).allowed();
            }
            if (!status.first->second) {
                result.emplace(item.serial);
            }
        }
    }
    return result;
}
std::size_t WearBinding::advance(EquipmentPanel& panel, const PanelKey& key, const WearStep& step) {
    require(key == panel.key_);
    nonnegative(step.days);
    if (step.native_condition) {
        fraction(*step.native_condition);
    }
    if (step.building_condition) {
        fraction(*step.building_condition);
    }
    const auto& binding = panel.wear_;
    if (binding.units_.empty()) {
        require(step.usage.empty());
        return 0;
    }
    const auto active = [&](InstanceId serial) {
        return !binding.inactive_.contains(serial) && (!panel.order() || !panel.order()->stops(serial));
    };
    auto& readings = panel.wear_.scratch_;
    std::fill(readings.begin(), readings.end(), 0.);
    for (const auto& meter : step.usage) {
        const auto group = binding.meters_.find(meter.first);
        require(group != binding.meters_.end());
        nonnegative(meter.second);
        require(meter.second == 0 || (step.days > 0 && active(meter.first)));
        auto& total = readings[group->second];
        total += meter.second;
        nonnegative(total);
    }
    auto& records = panel.inventory_.records_;
    std::size_t changed = 0;
    for (std::size_t i = 0; i < binding.units_.size(); ++i) {
        const auto& unit = binding.units_[i];
        const auto& members = unit.members;
        const double current = records[members.front()].condition;
        double next = current;
        const auto running = std::any_of(members.begin(), members.end(),
                                         [&](std::size_t index) { return active(records[index].serial); });
        if (unit.source == WearSource::building) {
            next = step.building_condition.value_or(current); // The structure wears in all module states.
        } else if (running && !std::any_of(members.begin(), members.end(), [&](std::size_t index) {
                       return held(panel, records[index].serial);
                   })) {
            if (unit.source == WearSource::native) {
                next = step.native_condition.value_or(current);
            } else {
                const double amount = unit.source == WearSource::elapsed ? step.days : readings[i];
                const double loss = amount * unit.rate;
                nonnegative(loss);
                next = std::max(0., current - loss);
            }
        }
        readings[i] = next;
        if (next != current) {
            changed += members.size();
        }
    }
    if (changed) {
        panel.invalidate();
        const bool observed = signals::listening() && bound_panel(panel.key().session) == &panel;
        for (std::size_t i = 0; i < binding.units_.size(); ++i) {
            for (auto index : binding.units_[i].members) {
                if (observed)
                    signals::condition(signals::binding(panel.key().session), records[index],
                                       records[index].condition, readings[i]);
                records[index].condition = readings[i];
            }
        }
        if (observed)
            signals::changed(signals::binding(panel.key().session));
    }
    if (changed)
        notify_effects(panel);
    return changed;
}
WorkCost repair_surcharge(const EquipmentPanel& panel, WearSource source) {
    require(source == WearSource::building || source == WearSource::native);
    WorkCost result;
    const auto& layout = panel.layout();
    if (!layout.wear) {
        return result;
    }
    for (const auto& item : panel.inventory().records()) {
        const auto* rule = layout.wear->lookup(item);
        const auto* definition = layout.catalog.find(item.id);
        const auto details = layout.details.find(item.id);
        if (!rule || rule->source != source || !definition || definition->category != item.category ||
            definition->slots != item.slots || details == layout.details.end()) {
            continue;
        }
        fraction(item.condition);
        const double part = (1 - item.condition) * rule->repair_share;
        const auto add = [part](double& total, double amount) {
            total += amount * part;
            nonnegative(total);
        };
        const auto& cost = details->second.installation;
        add(result.workdays, cost.workdays);
        add(result.money, cost.money);
        for (const auto& [material, amount] : cost.materials) {
            if (amount * part > 0) {
                add(result.materials[material], amount);
            }
        }
    }
    return result;
}
} // namespace mbf
