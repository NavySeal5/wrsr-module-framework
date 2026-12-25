#include "equipment_panel.hpp"
#include "construction.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace mbf {
namespace {
bool nonnegative(double value) {
    return std::isfinite(value) && value >= 0;
}

void validate_properties(const Properties& values) {
    for (const auto& entry : values) {
        if (entry.first.empty() || !std::isfinite(entry.second)) {
            throw std::invalid_argument("Invalid equipment property");
        }
    }
}

void validate_cost(const WorkCost& cost) {
    if (!nonnegative(cost.money) || !nonnegative(cost.workdays)) {
        throw std::invalid_argument("Invalid cost or workdays");
    }
    for (const auto& entry : cost.materials) {
        if (entry.first.empty() || !nonnegative(entry.second)) {
            throw std::invalid_argument("Invalid material amount");
        }
    }
}

void add_cost(WorkCost& cost, const WorkCost& extra) {
    cost.money += extra.money;
    cost.workdays += extra.workdays;
    for (const auto& entry : extra.materials) {
        cost.materials[entry.first] += entry.second;
    }
    validate_cost(cost);
}

const EquipmentInfo& info(const EquipmentLayout& layout, const std::string& id) {
    static const EquipmentInfo defaults;
    const auto it = layout.details.find(id);
    return it == layout.details.end() ? defaults : it->second;
}

bool placeholder(const Installed& item, const Catalog& catalog) {
    const auto* definition = catalog.find(item.id);
    return !definition || item.category != definition->category || item.slots != definition->slots;
}

std::vector<std::string> messages(const std::vector<Requirement>& requirements) {
    std::vector<std::string> text;
    text.reserve(requirements.size());
    for (const auto& rule : requirements) {
        text.push_back(rule.message);
    }
    return text;
}

bool same_operation(const std::optional<Decision>& left, const std::optional<Decision>& right) {
    if (left.has_value() != right.has_value()) {
        return false;
    }
    if (!left) {
        return true;
    }
    return left->reason == right->reason && left->detail == right->detail && left->serial == right->serial;
}
} // namespace

EquipmentPanel::EquipmentPanel(std::uint64_t session, std::uint64_t building,
                               std::shared_ptr<const EquipmentLayout> layout, Inventory inventory,
                               Properties properties)
    : key_{session, building, 1}, layout_(std::move(layout)), inventory_(std::move(inventory)),
      properties_(std::move(properties)) {
    if (!session || !building || !layout_ || (!layout_->bases.empty() && !layout_->effects)) {
        throw std::invalid_argument("Missing equipment binding");
    }
    validate_properties(properties_);
    if (layout_->wear) {
        wear_ = layout_->wear->bind(layout_->catalog, inventory_);
        wear_.inactive_ = wear_.inactive(inventory_, *layout_, properties_);
    }
    validate_properties(layout_->bases);
    for (const auto& record : layout_->details) {
        const auto* next = layout_->catalog.find(record.first);
        if (!next) {
            throw std::invalid_argument("Unknown equipment details");
        }
        validate_cost(record.second.installation);
        validate_cost(record.second.removal);
        for (const auto& entry : record.second.recoverable) {
            const auto& original = record.second.installation.materials;
            if (!original.contains(entry.first) || !nonnegative(entry.second) ||
                entry.second > original.at(entry.first)) {
                throw std::invalid_argument("Invalid waste quantities");
            }
        }
        for (const auto& previous : record.second.upgrades_from) {
            const auto* prior = layout_->catalog.find(previous);
            if (!prior || prior == next || prior->category != next->category) {
                throw std::invalid_argument("Invalid equipment upgrade path");
            }
        }
    }
}

const Installed* EquipmentPanel::find(InstanceId serial) const {
    const auto& records = inventory_.records();
    const auto it = std::find_if(records.begin(), records.end(),
                                 [serial](const Installed& item) { return item.serial == serial; });
    return it == records.end() ? nullptr : &*it;
}

void EquipmentPanel::invalidate() {
    if (key_.revision == std::numeric_limits<std::uint64_t>::max()) {
        throw std::overflow_error("Reopen the equipment window");
    }
    ++key_.revision;
}

void EquipmentPanel::refresh(Properties properties, std::optional<WorkStatus> work) {
    validate_properties(properties);
    if (order_ && work) {
        throw std::invalid_argument("A work order already exists");
    }
    if (work && (work->stage.empty() || !nonnegative(work->fraction) || work->fraction > 1 ||
                 (work->serial && !find(work->serial)))) {
        throw std::invalid_argument("Invalid equipment work progress");
    }
    auto inactive = wear_.inactive(inventory_, *layout_, properties);
    invalidate();
    wear_.inactive_.swap(inactive);
    properties_ = std::move(properties);
    if (!order_) {
        work_ = std::move(work);
    }
    notify_effects(*this);
}

EquipmentView EquipmentPanel::view() const {
    EquipmentView result{key_, {}, work_};
    Names categories;
    for (const auto& entry : layout_->slots.categories()) {
        categories.insert(entry.first);
    }
    for (const auto& item : inventory_.records()) {
        categories.insert(item.category);
    }
    for (const auto& id : categories) {
        const auto* group = layout_->slots.find(id);
        const auto capacity = group ? group->capacity : 0;
        const auto used = inventory_.occupied(id);
        SlotGroup display{
            id, capacity, used, used >= capacity ? 0 : capacity - used, !group || used > capacity, {}};
        for (const auto& item : inventory_.records()) {
            if (item.category != id) {
                continue;
            }
            const auto status =
                work_ && order_ && order_->stops(item.serial)
                    ? Decision{Reason::busy, work_->stage}
                    : inventory_.operation(layout_->slots, layout_->catalog, properties_, item.serial);
            const auto missing = placeholder(item, layout_->catalog);
            const auto* definition = layout_->catalog.find(item.id);
            const auto& name = !missing && !definition->rules.display_name.empty()
                                   ? definition->rules.display_name
                                   : item.display_name;
            display.items.push_back({item.serial,
                                     item.id,
                                     name.empty() ? item.id : name,
                                     item.id.substr(0, item.id.find(':')),
                                     item.slots,
                                     item.condition,
                                     status,
                                     missing,
                                     {key_, ChangeKind::remove, id, item.serial, {}}});
        }
        result.groups.push_back(std::move(display));
    }
    return result;
}

Decision EquipmentPanel::check(const EquipmentChange& change) const {
    if (change.key != key_) {
        return {Reason::stale_preview, "Refresh the equipment list."};
    }
    if (work_ && (order_ || !work_->serial || work_->serial == change.serial)) {
        return {Reason::busy, work_->stage};
    }
    const auto* previous = find(change.serial);
    if (change.serial && !previous) {
        return {Reason::unknown_instance, {}};
    }
    if (previous && previous->category != change.category) {
        return {Reason::incompatible, change.category};
    }
    if (change.kind == ChangeKind::remove) {
        if (!previous || !change.equipment.empty()) {
            return {Reason::invalid_request, "Select installed equipment."};
        }
        return {};
    }
    const auto* incoming = layout_->catalog.find(change.equipment);
    if (!incoming) {
        return {Reason::missing_definition, change.equipment};
    }
    if (incoming->category != change.category) {
        return {Reason::incompatible, change.category};
    }
    auto expected = ChangeKind::install;
    if (previous) {
        if (placeholder(*previous, layout_->catalog)) {
            return {Reason::missing_definition, "Remove the missing equipment before installation."};
        }
        const auto& details = info(*layout_, incoming->id);
        if (previous->id == incoming->id && !details.allow_same_type) {
            return {Reason::incompatible, "Same-type replacement is unavailable."};
        }
        expected = details.upgrades_from.contains(previous->id) ? ChangeKind::upgrade : ChangeKind::replace;
    }
    if (change.kind != expected) {
        return {Reason::invalid_request, "Select the applicable action."};
    }
    return inventory_.preview(layout_->slots, layout_->catalog, properties_, change.equipment, change.serial);
}

std::vector<EquipmentChoice> EquipmentPanel::choices(std::string_view category, InstanceId serial) const {
    std::vector<EquipmentChoice> choices;
    const auto* previous = find(serial);
    for (const auto& entry : layout_->catalog.definitions()) {
        const auto& definition = entry.second;
        if (definition.category != category) {
            continue;
        }
        ChangeKind kind = ChangeKind::install;
        if (serial) {
            const auto& details = info(*layout_, definition.id);
            kind = previous && details.upgrades_from.contains(previous->id) ? ChangeKind::upgrade
                                                                            : ChangeKind::replace;
        }
        const auto& rules = definition.rules;
        EquipmentChange change{key_, kind, definition.category, serial, definition.id};
        choices.push_back({change, rules.display_name.empty() ? definition.id : rules.display_name,
                           definition.slots, check(change), info(*layout_, definition.id).installation,
                           messages(rules.installation), messages(rules.operation)});
    }
    return choices;
}

EffectInputs EquipmentPanel::inputs(const Inventory& source) const {
    EffectInputs out;
    for (const auto& item : source.records()) {
        if ((order_ && order_->stops(item.serial)) ||
            !source.operation(layout_->slots, layout_->catalog, properties_, item.serial).allowed())
            continue;
        double factor = layout_->wear ? layout_->wear->performance(item).output : 1;
        if (factor == 0)
            continue;
        ++out.active[item.id];
        if (layout_->wear)
            out.weights[item.id].push_back(factor);
    }
    return out;
}
EquipmentPreview EquipmentPanel::evaluate(const EquipmentChange& change, Inventory& proposal) const {
    EquipmentPreview result(change);
    result.result = check(change);
    if (!result.result.allowed()) {
        return result;
    }
    try {
        if (const auto* previous = find(change.serial)) {
            result.permanent_removal = placeholder(*previous, layout_->catalog);
            if (!result.permanent_removal) {
                add_cost(result.cost, info(*layout_, previous->id).removal);
            }
        }
        if (change.kind == ChangeKind::remove) {
            if (!proposal.remove(change.serial)) {
                result.result = {Reason::unknown_instance, {}};
                return result;
            }
        } else {
            add_cost(result.cost, info(*layout_, change.equipment).installation);
            result.result = proposal.install(layout_->slots, layout_->catalog, properties_, change.equipment,
                                             change.serial);
            if (!result.result.allowed()) {
                return result;
            }
            result.operation =
                proposal.operation(layout_->slots, layout_->catalog, properties_, result.result.serial);
        }
        if (layout_->wear)
            (void)layout_->wear->bind(layout_->catalog, proposal,
                                      change.kind == ChangeKind::remove ? 0 : result.result.serial);
        result.inputs = inputs(proposal);
        if (!layout_->bases.empty()) {
            const auto before = inputs(inventory_);
            const auto& after = result.inputs;
            PropertyCache preview_cache(layout_->effects);
            for (const auto& property : layout_->bases) {
                const double original =
                    preview_cache.resolve(property.first, property.second, before.active, before.weights)
                        .value;
                const double updated =
                    preview_cache.resolve(property.first, property.second, after.active, after.weights).value;
                if (original != updated) {
                    result.effects.push_back({property.first, original, updated});
                }
            }
        }
    } catch (...) {
        result.result = {Reason::invalid_check, "Cannot calculate the cost or effect."};
        result.effects.clear();
        result.cost = {};
    }
    return result;
}

EquipmentPreview EquipmentPanel::preview(const EquipmentChange& change) const {
    Inventory proposal = inventory_;
    return evaluate(change, proposal);
}

Decision EquipmentPanel::apply(const EquipmentPreview& ticket, Confirmation confirmation,
                               const std::function<bool(const std::string&)>& onRemove) {
    if (!ticket.result.allowed()) {
        return ticket.result;
    }
    Inventory proposal = inventory_;
    auto current = evaluate(ticket.change(), proposal);
    if (!current.result.allowed()) {
        return current.result;
    }
    if (current.cost != ticket.cost || current.effects != ticket.effects ||
        current.permanent_removal != ticket.permanent_removal ||
        !same_operation(current.operation, ticket.operation)) {
        return {Reason::stale_preview, "Review the changed cost or effect."};
    }
    if (current.permanent_removal && confirmation != Confirmation::discard_placeholder) {
        return {
            Reason::confirmation_required,
            "Removal frees the slots permanently. Automatic restoration will stop. No refund is available."};
    }
    WearBinding binding;
    if (layout_->wear) {
        binding = layout_->wear->bind(layout_->catalog, proposal,
                                      ticket.change().kind == ChangeKind::remove ? 0 : current.result.serial);
        binding.inactive_ = binding.inactive(proposal, *layout_, properties_);
    }
    // A removal and a replacement put the old item in the bin.
    const bool leaves = ticket.change().kind == ChangeKind::remove ||
                        (ticket.change().serial && !ticket.change().equipment.empty());
    if (leaves && onRemove) {
        const auto* removed = find(ticket.change().serial);
        if (!removed || key_.revision == std::numeric_limits<std::uint64_t>::max() || !onRemove(removed->id))
            return {Reason::insufficient_space, "Cannot deposit removal waste."};
    }
    invalidate();
    inventory_ = std::move(proposal);
    wear_ = std::move(binding);
    notify_effects(*this);
    return std::move(current.result);
}
} // namespace mbf
