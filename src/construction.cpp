#include "construction.hpp"
#include "inventory_events.hpp"
#include "inventory_service.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace mbf {
namespace {
bool amount(double value) {
    return std::isfinite(value) && value >= 0;
}
Decision invalid() {
    return {Reason::invalid_request, "Check the construction stage and resources."};
}
Decision stale() {
    return {Reason::stale_preview, "Refresh the work order."};
}
// Bound rounding at the quoted amount. Do not forgive small quantities on an absolute scale.
bool matches(double actual, double expected) {
    return amount(actual) && amount(expected) &&
           std::abs(actual - expected) <= 8 * std::numeric_limits<double>::epsilon() * expected;
}
bool credit(double& balance, double increment, double target) {
    const auto next = balance + increment;
    if (!amount(increment) || increment == 0 || balance >= target || next <= balance) {
        return false;
    }
    if (matches(next, target)) {
        balance = target;
        return true;
    }
    if (next > target) {
        return false;
    }
    balance = next;
    return true;
}
bool valid_schedule(const WorkOrder& job) {
    WorkCost sum;
    for (const auto& step : job.policy.stages) {
        if (step.name.empty() || !amount(step.cost.money) || !amount(step.cost.workdays) ||
            step.machines.contains("") ||
            (step.shutdown != Shutdown::none && step.shutdown != Shutdown::building &&
             (step.shutdown != Shutdown::target || !job.serial))) {
            return false;
        }
        sum.money += step.cost.money;
        sum.workdays += step.cost.workdays;
        for (const auto& material : step.cost.materials) {
            if (material.first.empty() || !amount(material.second)) {
                return false;
            }
            sum.materials[material.first] += material.second;
        }
    }
    if (!matches(sum.money, job.quote.money) || !matches(sum.workdays, job.quote.workdays) ||
        sum.materials.size() != job.quote.materials.size()) {
        return false;
    }
    for (const auto& item : sum.materials) {
        if (!job.quote.materials.contains(item.first) ||
            !matches(item.second, job.quote.materials.at(item.first))) {
            return false;
        }
    }
    return true;
}
bool complete(const WorkOrder& job) {
    if (job.paid != job.quote.money) {
        return false;
    }
    for (const auto& entry : job.quote.materials) {
        if (entry.second > 0 &&
            (!job.delivered.contains(entry.first) || job.delivered.at(entry.first) != entry.second)) {
            return false;
        }
    }
    return true;
}
void release(WorkOrder& job) {
    job.phase = job.index == job.policy.stages.size() ? WorkPhase::activation : WorkPhase::execution;
}
void check_delivery(WorkOrder& job) {
    if (!complete(job))
        return;
    if (job.policy.wait_for_approval)
        job.phase = WorkPhase::approval;
    else
        release(job);
}
WorkStatus status(const WorkOrder& job) {
    switch (job.phase) {
    case WorkPhase::delivery: {
        double shares = job.quote.money > 0 ? job.paid / job.quote.money : 0;
        std::size_t count = job.quote.money > 0 ? 1 : 0;
        for (const auto& entry : job.quote.materials) {
            if (entry.second > 0) {
                ++count;
                if (job.delivered.contains(entry.first)) {
                    shares += job.delivered.at(entry.first) / entry.second;
                }
            }
        }
        return {"Delivery", count ? shares / static_cast<double>(count) : 1, job.serial};
    }
    case WorkPhase::approval:
        return {"Awaiting approval", 1, job.serial};
    case WorkPhase::execution: {
        const auto& stage = job.policy.stages.at(job.index);
        return {stage.name, stage.cost.workdays > 0 ? job.days / stage.cost.workdays : 0, job.serial};
    }
    case WorkPhase::activation:
        return {"Activation", 1, job.serial};
    }
    throw std::logic_error("Invalid job phase");
}
const EquipmentInfo& details(const EquipmentLayout& layout, const std::string& id) {
    static const EquipmentInfo empty;
    const auto it = layout.details.find(id);
    return it == layout.details.end() ? empty : it->second;
}
bool current(const EquipmentPanel& panel, PanelKey key) {
    return key == panel.key() && panel.order();
}
} // namespace

WorkStatus WorkOrder::validated_status() const {
    bool valid =
        !category.empty() && valid_schedule(*this) && amount(paid) && paid <= quote.money && amount(days) &&
        index <= policy.stages.size() &&
        (kind == ChangeKind::install || kind == ChangeKind::replace || kind == ChangeKind::upgrade ||
         kind == ChangeKind::remove) &&
        ((kind == ChangeKind::install) == (serial == 0)) &&
        ((kind == ChangeKind::remove) == equipment.empty()) &&
        (!placeholder || (kind == ChangeKind::remove && quote == WorkCost{} && policy.stages.empty()));
    for (const auto& item : delivered) {
        valid = valid && amount(item.second) && item.second > 0 && quote.materials.contains(item.first) &&
                item.second <= quote.materials.at(item.first);
    }
    const bool ready = complete(*this);
    const auto count = policy.stages.size();
    if (!valid ||
        !((phase == WorkPhase::delivery && !ready && !index && days == 0) ||
          (phase == WorkPhase::approval && ready && policy.wait_for_approval && !index && days == 0) ||
          (phase == WorkPhase::activation && ready && index == count && days == 0) ||
          (phase == WorkPhase::execution && ready && index < count &&
           (days == 0 || days < policy.stages.at(index).cost.workdays)))) {
        throw std::invalid_argument("Invalid construction order");
    }
    return status(*this);
}

void Construction::restore(EquipmentPanel& panel, const WorkOrder& saved, WorkPolicy trusted) {
    if (panel.work_) {
        throw std::invalid_argument("Duplicate work on this building");
    }
    (void)saved.validated_status();
    EquipmentPanel check(panel.key_.session, panel.key_.building, panel.layout_, panel.inventory_,
                         panel.properties_);
    const auto ticket =
        check.preview({check.key(), saved.kind, saved.category, saved.serial, saved.equipment});
    const auto result = plan(check, ticket, std::move(trusted),
                             saved.placeholder ? Confirmation::discard_placeholder : Confirmation::normal);
    if (!result.allowed() || check.order()->policy != saved.policy || check.order()->quote != saved.quote ||
        check.order()->placeholder != saved.placeholder) {
        throw std::invalid_argument("Construction requirements changed");
    }
    publish(panel, std::make_shared<WorkOrder>(saved));
}

bool WorkOrder::stops(InstanceId target) const {
    if (phase != WorkPhase::execution) {
        return false;
    }
    const auto restriction = policy.stages.at(index).shutdown;
    return restriction == Shutdown::building || (restriction == Shutdown::target && target == serial);
}

void Construction::publish(EquipmentPanel& panel, std::shared_ptr<WorkOrder> order, bool completed) {
    std::optional<WorkStatus> next;
    if (order) {
        next = status(*order);
    }
    static_assert(std::is_nothrow_move_assignable_v<decltype(next)>);
    panel.invalidate();
    panel.work_ = std::move(next);
    const auto previous = std::move(panel.order_);
    panel.order_ = std::move(order);
    if (!previous && panel.order_)
        panel.orderRevision_ = panel.key().revision;
    if (signals::listening() && bound_panel(panel.key().session) == &panel) {
        const auto& job = panel.order_ ? *panel.order_ : *previous;
        auto e = signals::binding(panel.key().session);
        e.orderId = panel.orderRevision_;
        e.reason = MBF_CAUSE_ORDER;
        e.orderType = job.kind == ChangeKind::remove    ? MBF_ORDER_REMOVE
                      : job.kind == ChangeKind::install ? MBF_ORDER_INSTALL
                                                        : MBF_ORDER_REPLACE;
        signals::copy(e.category, job.category);
        signals::copy(e.moduleId, job.equipment);
        if (auto item = panel.find(job.serial)) {
            if (job.kind == ChangeKind::remove) {
                signals::copy(e.moduleId, item->id);
                e.serial = item->serial;
            } else {
                signals::copy(e.previousModuleId, item->id);
                e.previousSerial = item->serial;
            }
        }
        if (!previous)
            signals::emit(e, MBF_EVENT_ORDER_QUEUED);
        if (panel.order_ && job.phase >= WorkPhase::execution &&
            (!previous || previous->phase < WorkPhase::execution))
            signals::emit(e, MBF_EVENT_ORDER_STARTED);
        if (!panel.order_)
            signals::emit(e, completed ? MBF_EVENT_ORDER_COMPLETED : MBF_EVENT_ORDER_CANCELLED);
        if (!completed)
            signals::changed(e);
    }
    if (panel.order_)
        notify_effects(panel);
}

Decision Construction::plan(EquipmentPanel& panel, const EquipmentPreview& ticket, WorkPolicy policy,
                            Confirmation confirmation) {
    if (panel.work_) {
        return {Reason::busy, panel.work_->stage};
    }
    // Check an untrusted preview against an isolated copy. No inventory change before activation.
    EquipmentPanel check(panel.key_.session, panel.key_.building, panel.layout_, panel.inventory_,
                         panel.properties_);
    check.key_ = panel.key_;
    auto result = check.apply(ticket, confirmation);
    if (!result.allowed()) {
        return result;
    }
    const auto& edit = ticket.change();
    if (policy.stages.empty()) {
        if (edit.serial && !ticket.permanent_removal) {
            policy.stages.push_back(
                {"Dismantling", details(*panel.layout_, panel.find(edit.serial)->id).removal});
        }
        if (!edit.equipment.empty()) {
            policy.stages.push_back({"Installation", details(*panel.layout_, edit.equipment).installation});
        }
    }
    auto job =
        std::make_shared<WorkOrder>(WorkOrder{edit.kind, edit.category, edit.serial, edit.equipment,
                                              ticket.permanent_removal, ticket.cost, std::move(policy)});
    if (!valid_schedule(*job) || (job->placeholder && !job->policy.stages.empty())) {
        return invalid();
    }
    check_delivery(*job);
    publish(panel, std::move(job));
    return {};
}

Decision Construction::deliver(EquipmentPanel& panel, PanelKey key, const Properties& materials, double money,
                               bool automatic_purchase) {
    if (!current(panel, key)) {
        return stale();
    }
    const auto& old = *panel.order();
    if (old.phase != WorkPhase::delivery || !amount(money) ||
        (automatic_purchase && !old.policy.paid_construction_allowed)) {
        return invalid();
    }
    auto job = std::make_shared<WorkOrder>(old);
    if (money > 0 && !credit(job->paid, money, job->quote.money)) {
        return invalid();
    }
    bool changed = job->paid > old.paid;
    for (const auto& entry : materials) {
        const auto quoted = job->quote.materials.find(entry.first);
        if (!amount(entry.second) || entry.second == 0 || quoted == job->quote.materials.end()) {
            return invalid();
        }
        auto& total = job->delivered[entry.first];
        if (!credit(total, entry.second, quoted->second)) {
            return invalid();
        }

        changed = true;
    }
    if (!changed) {
        return invalid();
    }
    check_delivery(*job);
    publish(panel, std::move(job));
    return {};
}

Decision Construction::approve(EquipmentPanel& panel, PanelKey key) {
    if (!current(panel, key)) {
        return stale();
    }
    if (panel.order()->phase != WorkPhase::approval) {
        return invalid();
    }
    auto job = std::make_shared<WorkOrder>(*panel.order());
    release(*job);
    publish(panel, std::move(job));
    return {};
}

Decision Construction::advance(EquipmentPanel& panel, PanelKey key, double days, std::uint32_t workers,
                               const Names& machines) {
    if (!current(panel, key)) {
        return stale();
    }
    const auto& old = *panel.order();
    if (old.phase != WorkPhase::execution || !amount(days)) {
        return invalid();
    }
    const auto& stage = old.policy.stages.at(old.index);
    double progress = old.days;
    if (stage.cost.workdays == 0 ? days != 0 : !credit(progress, days, stage.cost.workdays)) {
        return invalid();
    }
    if (workers < stage.workers ||
        !std::includes(machines.begin(), machines.end(), stage.machines.begin(), stage.machines.end())) {
        return {Reason::unmet_requirement, stage.name};
    }
    auto job = std::make_shared<WorkOrder>(old);
    if (progress == stage.cost.workdays) {
        ++job->index;
        job->days = 0;
        release(*job);
    } else {
        job->days = progress;
    }
    publish(panel, std::move(job));
    return {};
}

Settlement Construction::activate(EquipmentPanel& panel, PanelKey key) {
    if (!current(panel, key)) {
        return {stale()};
    }
    const auto& job = *panel.order();
    if (job.phase != WorkPhase::activation) {
        return {invalid()};
    }
    EquipmentPanel next(key.session, key.building, panel.layout_, panel.inventory_, panel.properties_);
    const auto now = next.preview({next.key(), job.kind, job.category, job.serial, job.equipment});
    if (!now.result.allowed()) {
        return {now.result};
    }
    if (now.cost != job.quote || job.placeholder != now.permanent_removal) {
        return {stale()};
    }
    Settlement outcome;
    if (job.policy.waste_enabled && job.serial && !job.placeholder) {
        const auto& removed = details(*panel.layout_, panel.find(job.serial)->id);
        outcome.waste = removed.recoverable;
    }
    outcome.result =
        next.apply(now, job.placeholder ? Confirmation::discard_placeholder : Confirmation::normal);
    if (!outcome.result.allowed()) {
        return {outcome.result};
    }
    publish(panel, nullptr, true);
    static_assert(std::is_nothrow_move_assignable_v<Inventory>);
    static_assert(std::is_nothrow_move_assignable_v<WearBinding>);
    auto previous = std::move(panel.inventory_);
    panel.inventory_ = std::move(next.inventory_);
    if (signals::listening() && bound_panel(panel.key().session) == &panel) {
        auto e = signals::binding(panel.key().session);
        e.reason = MBF_CAUSE_ORDER;
        signals::modules(e, previous, panel.inventory_);
    }
    panel.wear_ = std::move(next.wear_);
    notify_effects(panel);
    return outcome;
}

Settlement Construction::cancel(EquipmentPanel& panel, PanelKey key) {
    if (!current(panel, key)) {
        return {stale()};
    }
    const auto& job = *panel.order();
    // Only completed stages consume their reserved supplies. Never dismantle the original on cancellation.
    WorkCost spent;
    for (std::size_t i = 0; i < job.index; ++i) {
        const auto& cost = job.policy.stages.at(i).cost;
        spent.money += cost.money;
        for (const auto& entry : cost.materials) {
            spent.materials[entry.first] += entry.second;
        }
    }
    Settlement outcome;
    outcome.unspent = matches(spent.money, job.paid) ? 0 : job.paid - spent.money;
    for (const auto& entry : job.delivered) {
        const auto amount_used = spent.materials[entry.first];
        const auto used = matches(amount_used, entry.second) ? entry.second : amount_used;
        if (entry.second > used) {
            outcome.unused[entry.first] = entry.second - used;
        }
        if (job.policy.waste_enabled && used > 0) {
            outcome.waste[entry.first] = used;
        }
    }
    publish(panel, nullptr);
    notify_effects(panel);
    return outcome;
}
} // namespace mbf
