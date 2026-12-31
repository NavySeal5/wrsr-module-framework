#include "inventory_events.hpp"
#include "identifier.hpp"
#include <algorithm>
#include <atomic>
#include <charconv>
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>
#include <utility>
namespace mbf::signals {
namespace {
struct Listener {
    uint64_t mask, building, first;
    uint32_t type;
    std::string id, prefix, category;
    std::vector<double> levels;
    MbfInventoryListener call;
    void* context;
    bool accepts(const Event& e) const {
        if (e.sequence < first || !(mask & MBF_EVENT_MASK(e.type)) ||
            (building && building != e.buildingId) || (type && type != e.buildingType) ||
            (!category.empty() && category != e.category))
            return false;
        auto matches = [&](std::string_view name) {
            return (id.empty() || id == name) && name.starts_with(prefix);
        };
        return matches(e.moduleId) || matches(e.previousModuleId);
    }
};
std::mutex guard;
std::map<uint64_t, std::shared_ptr<Listener>> listeners;
std::atomic_bool active{};
std::vector<Event> pending;
uint64_t token{}, sequence{}, session = 1;
uint32_t available{};
bool dispatching{};
uint32_t subscribe(const MbfInventoryFilter* f, MbfInventoryListener call, void* context,
                   uint64_t* out) noexcept {
    if (!f || f->structSize < sizeof(*f) || !call || !out || !f->mask || (f->mask & ~MBF_EVENTS_ALL) ||
        (f->moduleId && identifier(f->moduleId).empty()) ||
        (f->category && identifier(f->category).empty()) || f->thresholdCount > 32 ||
        (f->thresholdCount && !f->thresholds))
        return MBF_INVALID;
    try {
        std::string prefix;
        if (f->moduleNamespace) {
            auto n = strnlen(f->moduleNamespace, 128);
            if (!n || n > 125)
                return MBF_INVALID;
            prefix.assign(f->moduleNamespace, n);
            prefix += ':';
            if (identifier((prefix + "a").c_str()).empty())
                return MBF_INVALID;
        }
        std::vector<double> levels{.5};
        if (f->thresholdCount) {
            levels.assign(f->thresholds, f->thresholds + f->thresholdCount);
            if (std::any_of(levels.begin(), levels.end(), [](double x) { return !std::isfinite(x); }))
                return MBF_INVALID;
            std::sort(levels.begin(), levels.end());
            if (std::any_of(levels.begin(), levels.end(), [](double x) { return !(x > 0 && x < 1); }) ||
                std::adjacent_find(levels.begin(), levels.end()) != levels.end())
                return MBF_INVALID;
        }
        std::lock_guard lock(guard);
        auto entry = std::make_shared<Listener>(
            Listener{f->mask, f->buildingId, sequence + 1, f->buildingType, f->moduleId ? f->moduleId : "",
                     prefix, f->category ? f->category : "", std::move(levels), call, context});
        listeners.emplace(++token, std::move(entry));
        active = true;
        *out = token;
        return MBF_OK;
    } catch (...) {
        return MBF_ERROR;
    }
}
uint32_t unsubscribe(uint64_t id) noexcept {
    std::lock_guard lock(guard);
    if (!listeners.erase(id))
        return MBF_NOT_FOUND;
    if (listeners.empty()) {
        active = false;
        pending.clear();
    }
    return MBF_OK;
}
void queue(Event e, uint32_t type) noexcept {
    if (listeners.empty())
        return;
    e.structSize = sizeof(e);
    e.version = MBF_INVENTORY_EVENTS_VERSION;
    e.sequence = ++sequence;
    e.type = type;
    if (!e.sessionId)
        e.sessionId = session;
    // Do not store a sample if no subscriber needs it.
    if (std::none_of(listeners.begin(), listeners.end(), [&](const auto& entry) {
            const auto& listener = *entry.second;
            if (!listener.accepts(e))
                return false;
            if (type != MBF_EVENT_CONDITION_THRESHOLD_CROSSED)
                return true;
            return std::any_of(listener.levels.begin(), listener.levels.end(), [&](double threshold) {
                return (e.oldValue > threshold) != (e.newValue > threshold);
            });
        }))
        return;
    try {
        pending.push_back(e);
    } catch (...) { /* A notification cannot undo a commit. */
    }
}
void deliver(uint64_t id, const Listener& l, Event e) noexcept {
    auto invoke = [&] {
        {
            std::lock_guard lock(guard);
            if (!listeners.contains(id))
                return;
        }
        try {
            l.call(&e, l.context);
        } catch (...) {
            unsubscribe(id);
        }
    };
    if (e.type != MBF_EVENT_CONDITION_THRESHOLD_CROSSED) {
        invoke();
        return;
    }
    for (size_t i = 0; i < l.levels.size(); ++i) {
        e.threshold = l.levels[e.oldValue > e.newValue ? l.levels.size() - 1 - i : i];
        if ((e.oldValue > e.threshold) != (e.newValue > e.threshold))
            invoke();
    }
}
void identify(Event& e, const Installed& item) noexcept {
    e.serial = item.serial;
    copy(e.moduleId, item.id);
    copy(e.category, item.category);
}
uint32_t report(const Event* input) noexcept {
    if (!input || input->structSize < sizeof(Event) || input->version != 1 || !input->buildingId ||
        !input->sessionId || identifier(input->moduleId).empty() || !std::isfinite(input->oldValue) ||
        !std::isfinite(input->newValue) || (input->category[0] && identifier(input->category).empty()))
        return MBF_INVALID;
    auto e = *input;
    e.asset[255] = 0;
    e.propertyId[127] = 0;
    e.portId[127] = 0;
    e.previousModuleId[0] = 0;
    e.previousSerial = 0;
    e.threshold = 0;
    e.reason = MBF_CAUSE_MODULE;
    switch (e.type) {
    case MBF_EVENT_ORDER_PAUSED:
    case MBF_EVENT_ORDER_RESUMED:
        if (!e.orderId || !e.orderType || e.orderType > MBF_ORDER_CONNECTION)
            return MBF_INVALID;
        break;
    case MBF_EVENT_PORT_CONNECTED:
    case MBF_EVENT_PORT_DISCONNECTED:
        if (!e.portId[0])
            return MBF_INVALID;
        break;
    case MBF_EVENT_MODULE_ACTIVATED:
    case MBF_EVENT_MODULE_DEACTIVATED:
    case MBF_EVENT_MODULE_SETTINGS_CHANGED:
    case MBF_EVENT_MODULE_STATE_CHANGED:
    case MBF_EVENT_OPERATING_REQUIREMENTS_CHANGED:
    case MBF_EVENT_EFFECTS_CHANGED:
    case MBF_EVENT_MODULE_FAILED:
    case MBF_EVENT_MODULE_REPAIRED:
        if (!e.serial)
            return MBF_INVALID;
        break;
    default:
        return MBF_INVALID;
    }
    emit(e, e.type);
    changed(e);
    return MBF_OK;
}
} // namespace
const MbfInventoryEventsApi api{sizeof(MbfInventoryEventsApi), MBF_INVENTORY_EVENTS_VERSION, subscribe,
                                unsubscribe, report};
bool listening() noexcept {
    return active.load();
}
void dispatch() noexcept {
    std::vector<Event> batch;
    decltype(listeners) targets;
    {
        std::lock_guard lock(guard);
        if (dispatching || pending.empty())
            return;
        try {
            targets = listeners;
        } catch (...) {
            return;
        }
        dispatching = true;
        batch.swap(pending);
    }
    for (auto& e : batch)
        for (auto& [id, l] : targets)
            if (l->accepts(e))
                deliver(id, *l, e);
    std::lock_guard lock(guard);
    dispatching = false;
}
Event panel(uint64_t id, uint64_t building, uint64_t revision) noexcept {
    Event e{};
    e.sessionId = id;
    e.buildingId = building;
    e.inventoryRevision = revision;
    e.reason = MBF_CAUSE_GAME;
    return e;
}
Event site(const grid::Site& s, std::string_view anchor, uint64_t revision, uint32_t type) noexcept {
    auto e = panel(0, 0, revision);
    copy(e.asset, s.asset);
    e.x = s.x;
    e.z = s.z;
    e.buildingType = type;
    auto pos = anchor.rfind('#');
    if (pos != anchor.npos)
        std::from_chars(anchor.data() + pos + 1, anchor.data() + anchor.size(), e.buildingId, 16);
    return e;
}
void emit(Event e, uint32_t type) noexcept {
    if (!listening())
        return;
    std::lock_guard lock(guard);
    queue(e, type);
}
void changed(Event e) noexcept {
    emit(e, MBF_EVENT_INVENTORY_CHANGED);
}
void reset() noexcept {
    std::lock_guard lock(guard);
    queue(panel(session, 0, 0), MBF_EVENT_INVENTORY_RESET);
    ++session;
}
void availability(uint32_t value, uint32_t reason) noexcept {
    std::lock_guard lock(guard);
    if (available == value)
        return;
    Event e{};
    e.oldValue = available;
    e.newValue = value;
    e.reason = reason;
    available = value;
    queue(e, MBF_EVENT_INVENTORY_AVAILABILITY_CHANGED);
}
void condition(Event e, const Installed& item, double before, double after) noexcept {
    if (before == after || !listening())
        return;
    identify(e, item);
    e.oldValue = before;
    e.newValue = after;
    e.reason = MBF_CAUSE_WEAR;
    emit(e, MBF_EVENT_CONDITION_THRESHOLD_CROSSED);
    if (after > before)
        emit(e, MBF_EVENT_MODULE_REPAIRED);
    if (before > 0 && after <= 0)
        emit(e, MBF_EVENT_MODULE_FAILED);
}
void modules(Event base, const Inventory& before, const Inventory& after, bool layout) noexcept {
    if (!listening() || before.records() == after.records())
        return;
    auto find = [](const Inventory& inv, const Installed& item) -> const Installed* {
        for (auto& r : inv.records())
            if (r.serial == item.serial)
                return &r;
        return nullptr;
    };
    auto replacement = [&](const Installed& a, const Installed& b) {
        return !layout && a.category == b.category && a.settings == b.settings && !find(after, a) &&
               !find(before, b);
    };
    for (auto& a : before.records()) {
        auto e = base;
        identify(e, a);
        if (auto b = find(after, a)) {
            if (a.settings != b->settings)
                emit(e, MBF_EVENT_MODULE_SETTINGS_CHANGED);
            if (a.state != b->state || a.stateVersion != b->stateVersion)
                emit(e, MBF_EVENT_MODULE_STATE_CHANGED);
            condition(e, *b, a.condition, b->condition);
        } else if (std::none_of(after.records().begin(), after.records().end(),
                                [&](auto& b) { return replacement(a, b); }))
            emit(e, layout ? MBF_EVENT_MODULE_DEACTIVATED : MBF_EVENT_MODULE_REMOVED);
    }
    for (auto& b : after.records()) {
        if (find(before, b))
            continue;
        auto e = base;
        identify(e, b);
        for (auto& a : before.records())
            if (replacement(a, b)) {
                copy(e.previousModuleId, a.id);
                e.previousSerial = a.serial;
                break;
            }
        emit(e, e.previousSerial ? MBF_EVENT_MODULE_REPLACED
                                 : (layout ? MBF_EVENT_MODULE_ACTIVATED : MBF_EVENT_MODULE_INSTALLED));
    }
    if (!layout)
        changed(base);
}
void order(const grid::Installation& t, uint32_t type, bool summary) noexcept {
    if (!listening())
        return;
    auto e = site(t.site, t.anchor, 0, t.type);
    e.reason = MBF_CAUSE_ORDER;
    e.orderId = t.generation;
    e.orderType = !t.spot.empty()
                      ? MBF_ORDER_CONNECTION
                      : (!t.service.empty() ? MBF_ORDER_MAINTENANCE
                                            : (!t.replaces.empty() ? MBF_ORDER_REPLACE : MBF_ORDER_INSTALL));
    if (t.service.empty())
        copy(e.moduleId, t.module);
    else
        copy(e.category, t.service);
    copy(e.previousModuleId, t.replaces);
    copy(e.portId, t.spot);
    emit(e, type);
    if (summary)
        changed(e);
}
} // namespace mbf::signals
