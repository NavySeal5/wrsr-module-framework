#include "grid.hpp"
#include "building_modules.hpp"
#include "builtin_properties.hpp"
#include "connection_orders.hpp"
#include "effect_preview.hpp"
#include "effects.hpp"
#include "equipment.hpp"
#include "identifier.hpp"
#include "inventory_events.hpp"
#include "mirrored_asset.hpp"
#include "native_effects.hpp"
#include "native_status.hpp"
#include "production.hpp"
#include "providers.hpp"
#include "resource_requests.hpp"
#include "save_codec.hpp"
#include "selectors.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <bitset>
#include <charconv>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <iomanip>
#include <memory>
#include <mutex>
#include <set>
#include <sstream>
#include <stdexcept>
#include <tuple>

namespace mbf::grid {
namespace {
constexpr char fallback[] = "....0000...."
                            "..00033000.."
                            ".0033333330."
                            "00333..33300"
                            "0333....3330"
                            "0333....3330"
                            "00333..33300"
                            ".0033333330."
                            "..00033000.."
                            "....0000....";
struct Range {
    std::string id;
    std::wstring name;
    unsigned first, size;
    unsigned lifetime{};
    // Reserve fixed offsets. Only expose the cells with installed supports.
    unsigned base{};
    Quantities grants;
    unsigned capacity(const Inventory& inv) const {
        if (grants.empty())
            return size;
        auto count = base;
        for (const auto& item : inv.records()) {
            const auto grant = grants.find(item.id);
            if (grant != grants.end())
                count = std::min(size, count + grant->second);
        }
        return count;
    }
};
struct Profile {
    uint32_t type{};
    SlotProfile slots;
    bool expandable{};
    // Placement rules. Saved, linked and paid modules use only these.
    Catalog catalog;
    // All registered rules. A new choice of the player must pass them.
    Catalog choices;
    // Start value of the production factors. Only a package profile can change it.
    double baseProduction = 1;
    MbfCapacityQuery capacity{};
    MbfEquipmentFit accepts{};
    MbfCostPermille costPermille{};
    std::vector<Range> groups;
    std::vector<Part> parts;
    MbfGridRequest request{};
    Inventory initial;
    // The DLL continues to read the original count array in its registration order.
    uint32_t ownerCount{};
    // Data of configureReplacement. A bill is for one pair of old and new module.
    bool replacementConfigured{};
    MbfGridReplace replace{};
    std::map<std::pair<std::string, std::string>, Recipe> bills{};
    // Cache of the value for the initial inventory.
    bool initialKnown{};
    std::optional<Production> initialProduction{};
    std::shared_ptr<const SiteEffects> initialEffects;
    queries::Mask initialRequests{};
    std::shared_ptr<const EffectDefinitions> definitions;
    std::map<Quantities, std::weak_ptr<const SiteEffects>> snapshots;
    void reset_effects() {
        initialEffects.reset();
        definitions.reset();
        snapshots.clear();
    }
};
struct Repeat {
    std::string id;
    unsigned slot, count;
};
struct ProviderSlots {
    static constexpr size_t none = std::numeric_limits<size_t>::max();
    size_t ready = none, tick = none, date = none;
};
struct Store {
    Inventory inventory;
    uint64_t revision{}, handle{};
    std::unique_ptr<Inventory> pending;
    std::string anchor;
    std::shared_ptr<const View> cache;
    // Set value of a linked inventory and the cache for a stored inventory.
    std::optional<Production> linked{};
    uint64_t computedRevision{};
    std::optional<Production> computed{};
    uint64_t effectsRevision{};
    std::shared_ptr<const std::string> effectAnchor;
    std::shared_ptr<const SiteEffects> effects;
    // Conditions of the linked inventory. An unlinked store has none.
    Properties properties{};
    // Saved records that cannot be active. Only the view and the save data use them.
    std::vector<Installed> dormant{};
    // A saved building without a profile. Its inventory stays empty.
    bool foreign{};
    unsigned available = std::numeric_limits<unsigned>::max();
    // Keep saved modules outside the current layout. A later update can restore them.
    std::vector<Installed> outside{};
    std::bitset<128> excluded{};
    uint32_t permille = 1000;
    std::unique_ptr<Repeat> repeat;
    std::map<std::string, double> wear{};
    std::optional<double> sampled{};
    std::unique_ptr<Installation> service{};
    double retryAfter{};
    bool destructionReported{};
    providers::Runtime providers{};
    ProviderSlots slots;
    queries::Mask requests{};
};
std::mutex guard;
std::vector<std::pair<View, Repeat>> confirmed;
std::map<std::string, Profile, std::less<>> profiles;
// A mirrored building uses the profile of its base asset. An explicit mirrored profile has priority.
// Registration and duplicate checks use the exact name.
auto lookup(std::string_view asset) {
    const auto it = profiles.find(asset);
    return it != profiles.end() || !is_mirrored(asset) ? it : profiles.find(base_asset(asset));
}
Profile& profile_of(std::string_view asset) {
    const auto it = lookup(asset);
    if (it == profiles.end())
        throw std::out_of_range("No module profile");
    return it->second;
}
// Match Site's field order. A native query can use the name in the current call without copying it.
struct SiteRef {
    std::string_view asset;
    float x, z;
};
struct StoreOrder {
    using is_transparent = void;
    bool operator()(const auto& a, const auto& b) const noexcept {
        return std::tie(a.asset, a.x, a.z) < std::tie(b.asset, b.x, b.z);
    }
};
using Stores = std::map<Site, Store, StoreOrder>;
Stores stores;
// Native queries often request the same site twice (eligibility, then the
// effect). Cache only map nodes under guard. Always check the full key and
// recheck the store's revision, anchor and capacity in the caller.
struct SiteLookup {
    std::array<Stores::value_type*, 65536> slots{};
    // A clear bit rules out every site in the bucket. A collision or deletion can
    // cause an extra search, but cannot hide an inventory.
    std::bitset<65536> occupied;
    void remember(Stores::value_type& entry) noexcept {
        const auto i = slot(entry.first.x, entry.first.z);
        occupied[i] = true;
        slots[i] = &entry;
    }
    static size_t slot(float x, float z) noexcept {
        const auto bits = [](float f) { return std::bit_cast<uint32_t>(f == 0 ? 0.f : f); };
        return (bits(x) * 0x9e3779b9u + bits(z) * 0x85ebca6bu) >> 16;
    }
    Stores::value_type* find(SiteRef site) {
        const auto i = slot(site.x, site.z);
        if (!occupied[i])
            return nullptr;
        auto& hit = slots[i];
        if (hit && hit->first.x == site.x && hit->first.z == site.z && hit->first.asset == site.asset)
            return hit;
        const auto it = stores.find(site);
        if (it == stores.end())
            return nullptr;
        hit = &*it;
        return hit;
    }
    void forget(const Site& site) {
        slots[slot(site.x, site.z)] = nullptr;
    }
    void clear() {
        slots.fill(nullptr);
        occupied.reset();
    }
} siteLookup;
// Destroy this guard before the store map. Ordinary world changes release bindings
// while plugins are live. Static destruction must never call back into another DLL.
struct FinalProviderCleanup {
    ~FinalProviderCleanup() {
        for (auto& entry : stores)
            entry.second.providers.abandon();
    }
} finalProviderCleanup;
uint64_t clockId{};
Block failure{};
bool (*currentAnchor)(std::string_view){};
Deposit deposit{};
Deposit depositCheck{};
WasteOff wasteOff{};
PrepareRemoval prepareRemoval{};
bool construction{}, canInstall{};
// The game has no maintenance. Each change has no cost.
bool freeChanges{};
// True if a change needs materials, work and a construction office.
bool paid() {
    return construction && !freeChanges;
}
// The cost lines of a part without cost. The cost text of a module does not apply.
void free_cost(Part& part) {
    part.requirements.clear();
    if (construction && freeChanges)
        part.cost = {L"No materials needed.", L"Immediate installation."};
}
ReadRecipe readRecipe{};
std::map<std::string, std::string, std::less<>> recipeDefaults;
uint32_t set_default(const char* id, const char* value) noexcept {
    try {
        if (identifier(id).empty() || !value || strnlen(value, 512) >= 512)
            return MBF_INVALID;
        if (!registered_catalog().find(id))
            return MBF_NOT_FOUND;
        (void)parse_recipe(value);
        std::lock_guard lock(guard);
        const auto [it, inserted] = recipeDefaults.try_emplace(id, value);
        return inserted || it->second == value ? MBF_OK : MBF_DUPLICATE;
    } catch (const std::invalid_argument&) {
        return MBF_INVALID;
    } catch (...) {
        return MBF_ERROR;
    }
}
ServiceDays serviceDays{};
// Keep only changed sites and sites due now on the work list. A building
// with several behaviours can have a deadline on each clock. Queue it once.
// Pointers refer to stable map nodes. Unlink before replacement or erasure.
struct ProviderIndex {
    using Entry = Stores::value_type;
    using Batch = std::vector<Entry*>;
    using Slot = size_t ProviderSlots::*;
    Batch work;
    std::map<uint64_t, Batch> ticks;
    std::map<double, Batch> dates;
    uint64_t tick{}, sequence{};
    double date{};
    bool hasDate{};
    bool rebuild = true, pending = false;

    static void append(Batch& batch, Entry& entry, Slot slot) {
        batch.push_back(&entry);
        entry.second.slots.*slot = batch.size() - 1;
    }
    static void unlink(Batch& batch, Store& store, Slot slot) noexcept {
        auto& i = store.slots.*slot;
        if (i == ProviderSlots::none)
            return;
        batch[i] = batch.back();
        batch[i]->second.slots.*slot = i;
        batch.pop_back();
        i = ProviderSlots::none;
    }
    static void cancel(auto& queue, auto key, Store& store, Slot slot) {
        if (store.slots.*slot == ProviderSlots::none)
            return;
        const auto it = queue.find(key);
        unlink(it->second, store, slot);
        if (it->second.empty())
            queue.erase(it);
    }
    void unschedule(Store& store) {
        const auto next = store.providers.next_update();
        cancel(ticks, next.tick, store, &ProviderSlots::tick);
        cancel(dates, next.date, store, &ProviderSlots::date);
    }
    void enqueue(Entry& entry) {
        auto& store = entry.second;
        if (store.slots.ready != ProviderSlots::none)
            return;
        append(work, entry, &ProviderSlots::ready);
        unschedule(store);
    }
    void dirty(const Site& site, Store& store) noexcept {
        if (rebuild || store.handle || store.foreign || store.anchor.empty() ||
            (store.inventory.records().empty() && !store.providers.bound()))
            return;
        try {
            const auto it = stores.find(site);
            if (it != stores.end() && &it->second == &store) {
                pending = true;
                enqueue(*it);
            }
        } catch (...) {
            rebuild = true;
        }
    }
    void forget(Store& store) {
        unlink(work, store, &ProviderSlots::ready);
        unschedule(store);
    }
    void clear_queues() noexcept {
        work.clear();
        ticks.clear();
        dates.clear();
        for (auto& entry : stores)
            entry.second.slots = {};
    }
    void reset() noexcept {
        clear_queues();
        for (auto& entry : stores)
            entry.second.providers.reset();
        hasDate = pending = false;
        tick = sequence = 0;
        rebuild = true;
    }
    void collect(auto& queue, auto now) {
        while (!queue.empty() && queue.begin()->first <= now)
            enqueue(*queue.begin()->second.back());
    }
    void begin(double now) {
        if (hasDate && now > date)
            ++tick;
        date = now;
        hasDate = true;
        if (rebuild) {
            clear_queues();
            for (auto& entry : stores) {
                auto& store = entry.second;
                if (!store.handle && !store.foreign && !store.anchor.empty() &&
                    (!store.inventory.records().empty() || store.providers.bound()))
                    enqueue(entry);
            }
            rebuild = false;
        }
        pending = false;
        collect(ticks, tick);
        collect(dates, date);
    }
    bool reschedule(Entry& entry) {
        auto& store = entry.second;
        const auto next = store.providers.next_update();
        // Keep per-tick sites in place without moving them between queues.
        if (next.tick == tick + 1)
            return true;
        if (next.tick != std::numeric_limits<uint64_t>::max())
            append(ticks[next.tick], entry, &ProviderSlots::tick);
        if (std::isfinite(next.date))
            append(dates[next.date], entry, &ProviderSlots::date);
        unlink(work, store, &ProviderSlots::ready);
        return false;
    }
} providerIndex;

std::map<std::string, RepairRule, std::less<>> wearRules;
// Count properties when the inventory changes. A negative answer must also cover
// modules that can return when a capacity provider makes a slot available.
using Mask = queries::Mask;
Mask query_for(std::string_view property, const EffectFilter& filter) noexcept {
    if (recipe_property(property) || recipe_power(property, filter) || property == "mbf:production_rate")
        return queries::production;
    if (property == electricity_property) {
        if (filter.component == "lighting")
            return queries::lighting;
        if (filter.component == "living")
            return queries::living;
        if (filter.component == "loading")
            return queries::powerLoad;
        if (filter.component == "unloading")
            return queries::powerUnload;
        return 0;
    }
    static constexpr std::pair<std::string_view, Mask> properties[]{
        {"mbf:worker_slots", queries::workers},          {"mbf:educated_worker_slots", queries::educated},
        {"mbf:resident_capacity", queries::residents},   {"mbf:service_slots", queries::services},
        {"mbf:passenger_capacity", queries::passengers}, {"mbf:living_quality", queries::quality},
        {"mbf:water_consumption", queries::water},       {"mbf:sewage_production", queries::sewage},
        {"mbf:heating_consumption", queries::heat},      {"mbf:waste_production", queries::waste},
        {"mbf:pollution_production", queries::air},      {"mbf:loading_speed", queries::load},
        {"mbf:unloading_speed", queries::unload}};
    for (const auto& [id, bit] : properties)
        if (property == id)
            return bit;
    return 0;
}
Mask requests(const Profile& p, std::span<const Installed> records) noexcept {
    Mask result{};
    for (const auto& item : records) {
        const auto* part = p.choices.find(item.id);
        if (!part)
            continue;
        result |= queries::inventory;
        for (const auto& e : part->rules.effects)
            result |= query_for(e.property, e.filter);
        for (const auto& m : registered_modifiers())
            if (m.equipment == item.id)
                result |= query_for(m.property, m.filter);
        if (const auto it = wearRules.find(item.id); it != wearRules.end() && it->second.share > 0) {
            if (it->second.source == WearSource::native)
                result |= queries::machines;
            if (it->second.source == WearSource::building)
                result |= queries::repair;
        }
    }
    return result;
}
Mask store_requests(const Site& site, const Store& store) noexcept {
    const auto it = lookup(site.asset);
    if (store.foreign || store.destructionReported || it == profiles.end())
        return 0;
    const auto& p = it->second;
    auto mask = requests(p, store.inventory.records());
    if (p.capacity)
        mask |= requests(p, store.outside) | requests(p, store.dormant);
    if (store.handle || p.request)
        return (mask & (queries::repair | queries::machines)) | (store.linked ? queries::production : 0u);
    return mask;
}
// Writers hold guard. Publish only a complete set, including after a world change.
std::atomic<Mask> possible{};
struct QueryIndex {
    std::array<size_t, std::numeric_limits<Mask>::digits> counts{};
    Mask mask{};
    void replace(Mask before, Mask after) noexcept {
        for (auto changed = before ^ after; changed; changed &= changed - 1) {
            const auto index = std::countr_zero(changed);
            const auto bit = Mask{1} << index;
            if (after & bit) {
                ++counts[index];
                mask |= bit;
            } else if (!--counts[index]) {
                mask &= ~bit;
            }
        }
    }
    void update(Store& store, Mask next) noexcept {
        if (store.requests == next)
            return;
        replace(store.requests, next);
        store.requests = next;
        possible.store(mask);
    }
    void profile(Profile& p) noexcept {
        // New buildings can start with modules before the grid has a store for them.
        const auto before = p.initialRequests;
        p.initialRequests = requests(p, p.initial.records());
        if (p.baseProduction != 1)
            p.initialRequests |= queries::production;
        if (p.request)
            p.initialRequests &= queries::repair | queries::machines;
        else if (!p.initial.records().empty())
            p.initialRequests |= queries::initial;
        replace(before, p.initialRequests);
    }
    void rebuild() noexcept {
        *this = {};
        for (auto& [asset, p] : profiles) {
            p.initialRequests = 0;
            profile(p);
        }
        for (auto& [site, store] : stores) {
            store.requests = store_requests(site, store);
            replace(0, store.requests);
        }
        possible.store(mask);
    }
} queryIndex;

void revise(const Site& site, Store& store) noexcept {
    store.revision = ++clockId;
    queryIndex.update(store, store_requests(site, store));
    providerIndex.dirty(site, store);
}
void bind_anchor(const Site& site, Store& store, std::string_view anchor) {
    if (store.anchor == anchor)
        return;
    store.anchor = anchor;
    providerIndex.dirty(site, store);
}

// The queue of each building, in queue order. A started order is first. A list is never empty.
std::map<Site, std::vector<Installation>> orders;
// Keep queue polling independent of the number of inventories.
std::set<Site> serviceSites;
std::vector<Installation> dropped;
size_t reactivated{};
bool historyInvalid{}, updateFailed{};
constexpr auto inactiveKey = "mbf.inactive";
std::atomic<uint64_t> ranks{};
// Saved orders that cannot run now.
std::vector<Installation> parked;
// Startup bindings. A world change keeps them.
ReportType reportType{};
std::set<std::string, std::less<>> reportedTypes;
// Call with the lock. A profile without a type takes the first native type.
bool accepts(Profile& p, std::string_view asset, uint32_t type) {
    if (p.type == anyType)
        p.type = type;
    else if (p.type != type && reportType) {
        if (const auto [it, added] = reportedTypes.emplace(asset); added)
            reportType(it->c_str(), p.type, type);
    }
    return type != anyType && p.type == type;
}
bool reserved(const Site& site) {
    return orders.contains(site);
}
// Cells of waiting orders, as first cell and size.
using Taken = std::vector<std::pair<unsigned, unsigned>>;
bool overlaps(const Taken& taken, unsigned cell, unsigned slots) {
    return std::any_of(taken.begin(), taken.end(), [&](const auto& entry) {
        return entry.first < cell + slots && entry.first + entry.second > cell;
    });
}
bool blocked() {
    return failure != Block::none;
}
void check(bool valid) {
    if (!valid)
        throw std::invalid_argument("Invalid module grid");
}
// Only the live grid uses absolute cells. Files store offsets within a category.
constexpr std::string_view slotPrefix = "slot1:";
std::optional<unsigned> saved_cell(std::string_view text) {
    unsigned n{};
    const auto* end = text.data() + text.size();
    auto r = std::from_chars(text.data(), end, n);
    if (r.ec != std::errc{} || r.ptr != end)
        return std::nullopt;
    return n;
}
unsigned position(const Installed& item) {
    const auto n = saved_cell(item.settings);
    check(n.has_value());
    return *n;
}
const Range* find_range(const Profile& p, const std::string& category) {
    for (const auto& g : p.groups)
        if (g.id == category)
            return &g;
    return nullptr;
}
std::optional<unsigned> resolve_cell(const Profile& p, const Installed& item, bool required = true) {
    const std::string_view text(item.settings);
    if (!text.starts_with(slotPrefix))
        return required ? std::optional{position(item)} : saved_cell(text);
    const auto offset = saved_cell(text.substr(slotPrefix.size()));
    if (!offset || *offset >= 128 || item.slots > 128 - *offset) {
        check(!required);
        return std::nullopt;
    }
    const auto* group = find_range(p, item.category);
    if (!group || *offset >= group->size || item.slots > group->size - *offset)
        return std::nullopt;
    return group->first + *offset;
}
unsigned capacity_at(const Profile& p, const Site& site) {
    if (!p.capacity)
        return std::numeric_limits<unsigned>::max();
    const auto count = p.capacity(site.asset.c_str(), site.x, site.z);
    return count <= p.groups.front().size ? count : 0;
}
bool add(const Profile& p, Inventory& inv, const std::string& id, unsigned cell);
// A provider controls one group of single-slot modules. The saved slot numbers
// stay fixed even if the provider has no data yet during a load.
void select_capacity(const Profile& p, Store& store, unsigned count) {
    if (count == store.available)
        return;
    auto records = store.inventory.records();
    records.insert(records.end(), store.outside.begin(), store.outside.end());
    records.insert(records.end(), store.dormant.begin(), store.dormant.end());
    std::sort(records.begin(), records.end(),
              [](const auto& a, const auto& b) { return a.serial < b.serial; });
    Inventory validation;
    std::vector<Installed> active, outside, dormant;
    for (auto& item : records) {
        const auto* def = p.catalog.find(item.id);
        if (!def || def->category != item.category || def->slots != item.slots) {
            dormant.push_back(std::move(item));
            continue;
        }
        const auto cell = resolve_cell(p, item);
        if (cell && *cell >= count && *cell < p.groups.front().size)
            outside.push_back(std::move(item));
        else if (cell && *cell < count && add(p, validation, item.id, *cell)) {
            item.settings = std::to_string(*cell);
            active.push_back(std::move(item));
        } else
            dormant.push_back(std::move(item));
    }
    store.inventory = Inventory(std::move(active), store.inventory.last_serial());
    store.outside = std::move(outside);
    store.dormant = std::move(dormant);
    store.available = count;
    store.revision = ++clockId;
}
void refresh_capacity(const Profile& p, const Site& site, Store& store) {
    if (!p.capacity)
        return;
    const auto count = capacity_at(p, site);
    const auto old = store.available;
    if (old == count)
        return;
    if (!signals::listening() || old == std::numeric_limits<unsigned>::max()) {
        select_capacity(p, store, count);
        queryIndex.update(store, store_requests(site, store));
        providerIndex.dirty(site, store);
        return;
    }
    const auto before = store.inventory;
    select_capacity(p, store, count);
    queryIndex.update(store, store_requests(site, store));
    providerIndex.dirty(site, store);
    auto e = signals::site(site, store.anchor, store.revision, p.type);
    e.oldValue = old;
    e.newValue = count;
    signals::copy(e.category, p.groups.front().id);
    signals::emit(e, MBF_EVENT_SLOT_CAPACITY_CHANGED);
    signals::emit(e, MBF_EVENT_INVENTORY_LAYOUT_CHANGED);
    signals::modules(e, before, store.inventory, true);
    signals::changed(e);
}
bool accepted_at(const Profile& p, const Site& site, const std::string& id) {
    return !p.accepts || p.accepts(site.asset.c_str(), site.x, site.z, id.c_str()) == 1;
}
bool order_fits(const Installation& ticket) {
    // Let the game finish an active order even if its slot has gone.
    if (ticket.unavailable)
        return true;
    const auto& p = profile_of(ticket.site.asset);
    return ticket.slot < capacity_at(p, ticket.site) && accepted_at(p, ticket.site, ticket.module);
}
uint32_t bill_scale(const Profile& p, const Site& site) {
    return p.costPermille ? p.costPermille(site.asset.c_str(), site.x, site.z) : 1000u;
}
void refresh_choices(const Profile& p, const Site& site, Store& store) {
    refresh_capacity(p, site, store);
    if (!p.accepts || !store.available)
        return;
    // The equipment can change even if the site keeps the same slot count.
    std::bitset<128> excluded;
    for (size_t i = 0; i < p.parts.size(); ++i)
        excluded[i] = !accepted_at(p, site, p.parts[i].id);
    const auto scale = bill_scale(p, site);
    if (store.excluded != excluded || store.permille != scale) {
        store.permille = scale;
        store.excluded = excluded;
        revise(site, store);
    }
}
bool fits(const Inventory& inv, const Range& g, unsigned cell, unsigned slots) {
    const auto end = g.first + g.capacity(inv);
    if (cell < g.first || cell >= end || slots > end - cell)
        return false;
    for (const auto& item : inv.records()) {
        const auto start = position(item);
        if (start < cell + slots && start + item.slots > cell)
            return false;
    }
    return true;
}
const Range& range(const Profile& p, const std::string& category) {
    if (const auto* group = find_range(p, category))
        return *group;
    throw std::invalid_argument("Unknown module category");
}
bool add(const Profile& p, Inventory& inv, const std::string& id, unsigned cell) {
    const auto* def = p.catalog.find(id);
    if (!def || !fits(inv, range(p, def->category), cell, def->slots))
        return false;
    if (!inv.install(p.slots, p.catalog, {}, id).allowed())
        return false;
    auto items = inv.records();
    items.back().settings = std::to_string(cell);
    inv = Inventory(std::move(items), inv.last_serial());
    return true;
}
// The record of this module that starts at this cell, or null.
const Installed* record_at(const Inventory& inv, unsigned cell, std::string_view id) {
    for (const auto& item : inv.records())
        if (item.id == id && position(item) == cell)
            return &item;
    return nullptr;
}
// The active record that covers this cell, or null.
const Installed* covering(const Inventory& inv, unsigned cell) {
    for (const auto& item : inv.records())
        if (const auto first = position(item); cell >= first && cell - first < item.slots)
            return &item;
    return nullptr;
}
const Installed* outside_expansion(const Profile& p, const Inventory& inv) {
    if (p.expandable)
        for (const auto& group : p.groups) {
            if (group.grants.empty())
                continue;
            const auto end = group.first + group.capacity(inv);
            for (const auto& item : inv.records())
                if (item.category == group.id && position(item) + item.slots > end)
                    return &item;
        }
    return nullptr;
}
// Puts 'id' in the place of 'old', which starts at this cell. The first cell does not change.
bool exchange(const Profile& p, Inventory& inv, std::string_view old, const std::string& id, unsigned cell) {
    const auto* item = record_at(inv, cell, old);
    const auto* def = p.catalog.find(id);
    if (!item || !def || item->id == id || def->category != item->category)
        return false;
    const auto serial = item->serial;
    auto next = inv;
    if (!next.remove(serial) || !fits(next, range(p, def->category), cell, def->slots))
        return false;
    next = inv;
    if (!next.install(p.slots, p.catalog, {}, id, serial).allowed())
        return false;
    auto items = next.records();
    for (auto& record : items)
        if (record.serial == next.last_serial())
            record.settings = std::to_string(cell);
    Inventory result(std::move(items), next.last_serial());
    if (outside_expansion(p, result))
        return false;
    inv = std::move(result);
    return true;
}
// The dormant records that have a place in the view. An active record wins.
using Shown = std::vector<std::pair<const Installed*, unsigned>>;
bool covers(const Shown& shown, unsigned cell, unsigned slots) {
    return std::any_of(shown.begin(), shown.end(), [&](const auto& entry) {
        return entry.second < cell + slots && entry.second + entry.first->slots > cell;
    });
}
Shown placeholders(const Profile& p, const Inventory& inv, const std::vector<Installed>& dormant) {
    Shown result;
    for (const auto& item : dormant) {
        const auto cell = resolve_cell(p, item, false);
        const auto* group = find_range(p, item.category);
        if (cell && group && fits(inv, *group, *cell, item.slots) && !covers(result, *cell, item.slots))
            result.emplace_back(&item, *cell);
    }
    return result;
}
// Adds the module at the preferred cell. Then it tries the other cells of the group. It uses
// the cells of placeholders and then the cells of waiting orders last.
std::optional<unsigned> place(const Profile& p, Inventory& inv, const std::vector<Installed>& dormant,
                              const std::string& id, std::optional<unsigned> preferred = std::nullopt,
                              const Taken& taken = {}) {
    const auto* def = p.catalog.find(id);
    if (!def)
        return std::nullopt;
    if (preferred && add(p, inv, id, *preferred))
        return preferred;
    const auto shown = placeholders(p, inv, dormant);
    const auto& g = range(p, def->category);
    for (const int pass : {0, 1, 2})
        for (unsigned cell = g.first; cell < g.first + g.size; ++cell)
            if (!(pass < 1 && covers(shown, cell, def->slots)) &&
                !(pass < 2 && overlaps(taken, cell, def->slots)) && add(p, inv, id, cell))
                return cell;
    return std::nullopt;
}
std::wstring label(const char* s, size_t limit) {
    check(s && *s && strnlen(s, limit) < limit);
    const auto* end = s + std::strlen(s);
    check(std::all_of(s, end, [](char c) { return c >= 32 && c <= 126; }));
    return {s, end};
}
std::wstring display_number(double value) {
    std::wostringstream out;
    out << std::setprecision(5) << value;
    return out.str();
}
std::wstring summary(const DataEffect& effect) {
    const auto* meta = builtin_property(effect.property);
    const std::string name = meta ? meta->label : effect.property;
    std::wstring text(name.begin(), name.end());
    const auto& f = effect.filter;
    for (const auto* field : {&f.resource, &f.family, &f.component, &f.category})
        if (!field->empty())
            text += L" (" + std::wstring(field->begin(), field->end()) + L")";
    const bool percent = effect.group == "mbf:additive" || effect.group == "mbf:multiplicative";
    const bool plus = percent || effect.group == "mbf:flat";
    if (!plus || effect.group == "mbf:multiplicative")
        text += L" [" + std::wstring(effect.group.begin(), effect.group.end()) + L"]";
    text += plus && effect.value > 0 ? L" +" : L" ";
    text += display_number(effect.value * (percent ? 100 : 1));
    if (percent)
        text += L"%";
    else if (meta)
        text += L" " + std::wstring(meta->unit, meta->unit + std::strlen(meta->unit));
    if (effect.property == "mbf:waste_production" || effect.property == "mbf:pollution_production")
        text += L" (new emissions only)";
    else if (recipe_property(effect.property) && (percent || effect.group == "mbf:flat"))
        text += L" (recipe adjustments)";
    else if (recipe_property(effect.property) ||
             (effect.property == electricity_property && f.component == "heating"))
        text += L" (calculation only)";

    return text;
}
void load_recipe(Part& item) {
    item.reason.clear();
    item.requirements.clear();
    item.recipe = {};
    try {
        const auto defaultEntry = recipeDefaults.find(item.id);
        auto text = readRecipe ? readRecipe(item.id.c_str()) : std::string{};
        if (text.empty())
            text = defaultEntry != recipeDefaults.end() ? defaultEntry->second : std::string(defaultRecipe);
        item.recipe = parse_recipe(text);
        item.requirements = describe(item.recipe);
    } catch (const std::invalid_argument&) {
        item.reason = L"Invalid installation recipe";
    }
}
// Modify only a copy. Both the quote and a new order start from the profile.
bool price_recipe(Recipe& recipe, uint32_t permille) {
    if (!permille || recipe.days <= 0)
        return false;
    if (permille == 1000)
        return true;
    const double factor = permille / 1000.;
    recipe.days = static_cast<float>(recipe.days * factor);
    for (auto& material : recipe.materials)
        material.tonnes = static_cast<float>(material.tonnes * factor);
    try {
        check_recipe(recipe);
        return true;
    } catch (const std::invalid_argument&) {
        return false;
    }
}
void show_supply(Part& part, uint32_t permille = 1000) {
    if (!paid() || part.recipe.days <= 0)
        return;
    if (!price_recipe(part.recipe, permille)) {
        part.recipe = {};
        part.requirements.clear();
        part.reason = L"Installation cost unavailable";
        return;
    }
    part.requirements = resources::describe(part.recipe);
    if (resources::has_unknown(part.recipe))
        part.reason = L"Unknown material";
}
// The building service takes its lock before the grid. Check the exact profile again
// inside the commit so an existing site or a new callback cannot lose ownership.
bool extensible(const Profile& p) {
    return !p.capacity && !p.accepts && !p.costPermille && !p.request && !p.replace &&
           std::none_of(stores.begin(), stores.end(), [&](const auto& entry) {
               const auto found = lookup(entry.first.asset);
               return found != profiles.end() && &found->second == &p;
           });
}
void stage_replacements(Profile& p, std::span<const MbfReplacementBill> bills, unsigned firstCell = 0) {
    check(bills.size() <= std::size_t{128} * 127);
    auto staged = p.bills;
    for (const auto& bill : bills) {
        const std::string old(identifier(bill.oldId)), id(identifier(bill.newId));
        const auto* from = p.catalog.find(old);
        const auto* to = p.catalog.find(id);
        check(from && to && from != to && from->category == to->category &&
              range(p, from->category).first >= firstCell);
        const MbfConstructionBill values{bill.newId, bill.workdays, bill.materialCount, bill.materials};
        check(staged.emplace(std::pair{old, id}, recipe_from_api(values)).second);
    }
    p.bills.swap(staged);
}
uint32_t configureParts(const MbfBuildingProfile* spec, const MbfGridPart* opts, uint32_t count,
                        MbfGridRequest request, const MbfInstallation* info, const MbfConstructionBill* bills,
                        double baseProduction = 1, MbfCapacityQuery capacity = nullptr,
                        MbfEquipmentFit accepts = nullptr, MbfCostPermille costPermille = nullptr,
                        std::span<const RequirementNotes> notes = {},
                        const std::map<std::string, Names>& extensions = {}, bool extend = false,
                        std::span<const MbfReplacementBill> swaps = {}) noexcept {
    try {
        if (!spec || spec->structSize < sizeof(*spec) || !spec->asset || !*spec->asset || !spec->groups ||
            !opts || !count || count > 128 || !spec->groupCount || spec->groupCount > 32)
            return MBF_INVALID;
        if ((!notes.empty() && notes.size() != count) || !std::isfinite(baseProduction) ||
            baseProduction < 0 || baseProduction > 1)
            return MBF_INVALID;
        if (extend && (request || capacity || accepts || costPermille))
            return MBF_DENIED;
        check(!costPermille || (capacity && accepts));
        if (capacity)
            check(spec->groupCount == 1 && !spec->groups[0].initialCount);
        const auto registry = registered_catalog();
        // Build a new profile or extend a copy. Nothing is visible until all choices,
        // starting modules, installation bills and replacement bills pass validation.
        const auto prepare = [&](Profile& p) {
            const auto priorGroups = p.groups.size();
            check(priorGroups + spec->groupCount <= 32 && p.parts.size() + count <= 128);
            const unsigned firstCell = priorGroups ? p.groups.back().first + p.groups.back().size : 0;
            std::map<std::string, Quantities> grants;
            for (uint32_t i = 0; i < count; ++i) {
                const auto* part = registry.find(identifier(opts[i].id));
                check(part != nullptr);
                for (const auto& effect : part->rules.effects) {
                    if (effect.property != "mbf:module_slots")
                        continue;
                    // Linked inventories and capacity callbacks own their layouts.
                    check(!request && !capacity && part->rules.operation.empty());
                    const auto& target = effect.filter.category;
                    const auto owner = part->id.substr(0, part->id.find(':'));
                    const auto permission = extensions.find(target);
                    check(target.substr(0, target.find(':')) == owner ||
                          (permission != extensions.end() && permission->second.contains(owner)));
                    auto& amount = grants[target][part->id];
                    amount = std::min(128u, amount + static_cast<unsigned>(effect.value));
                }
            }
            p.expandable = p.expandable || !grants.empty();
            unsigned offset = firstCell;
            for (uint32_t i = 0; i < spec->groupCount; ++i) {
                const auto& g = spec->groups[i];
                const std::string category(identifier(g.category));
                const auto reservedSlots = grants.contains(category) ? 128u : g.capacity;
                check(!category.empty() && g.capacity <= 128 && g.initialCount <= g.capacity &&
                      p.slots.define(category.substr(0, category.find(':')), category,
                                     {reservedSlots, !notes.empty(), {}, {}}));
                p.groups.push_back({category, label(g.label, 32), offset, reservedSlots, 0, g.capacity,
                                    std::move(grants[category])});
                grants.erase(category);
                if (serviceDays)
                    p.groups.back().lifetime = serviceDays(category.c_str());
                offset += reservedSlots;
            }
            check(grants.empty());
            for (uint32_t i = 0; i < count; ++i) {
                const auto& opt = opts[i];
                check(!identifier(opt.id).empty());
                const auto* part = equipment_service().findEquipment(opt.id);
                check(part && opt.limit && p.slots.find(part->category) && (!capacity || part->slots == 1));
                // No package may use a pre-existing owner's private category.
                check(range(p, part->category).first >= firstCell);
                auto registered = registry.find(part->id)->rules;
                registered.limit = std::min(registered.limit, opt.limit);
                Rules rules;
                rules.limit = opt.limit;
                if (capacity) {
                    rules.limit = registered.limit;
                    rules.exclusive_group = registered.exclusive_group;
                    rules.excludes = registered.excludes;
                }
                check(p.catalog.add(*part, std::move(rules)));
                check(p.choices.add(*part, std::move(registered)));
                const auto* pixels = opt.pixels;
                if (!pixels || strnlen(pixels, 121) != 120 || !std::all_of(pixels, pixels + 120, [](char c) {
                        return c == '.' || (c >= '0' && c <= '9');
                    }))
                    pixels = fallback;
                Part item{opt.id, label(opt.name, 36), label(opt.details, 60), pixels};
                item.slots = part->slots;
                for (const auto& effect : p.choices.find(part->id)->rules.effects)
                    item.effectSummary.push_back(summary(effect));
                item.packageWaste = p.choices.find(part->id)->rules.removal_waste;
                if (!notes.empty())
                    item.requirementNotes = notes[i];
                if (info) {
                    const auto& meta = info[i];
                    check(identifier(meta.id) == item.id);
                    item.dependency = label(meta.dependency, 29);
                    if (meta.requiredCategory) {
                        item.requiredCategory = identifier(meta.requiredCategory);
                        check(!item.requiredCategory.empty() && p.slots.find(item.requiredCategory));
                    }
                    for (size_t j = 0; j < 2; ++j) {
                        item.cost[j] = meta.cost[j] ? label(meta.cost[j], 29) : L"";
                        item.effects[j] = meta.effects[j] ? label(meta.effects[j], 29) : L"";
                    }
                    check(!item.cost[0].empty() && !item.effects[0].empty());
                }
                if (bills) {
                    check(identifier(bills[i].id) == item.id);
                    item.fixedBill = true;
                    item.recipe = recipe_from_api(bills[i]);
                    item.requirements = describe(item.recipe);
                }
                p.parts.push_back(std::move(item));
            }
            for (uint32_t i = 0; i < spec->groupCount; ++i) {
                const auto& g = spec->groups[i];
                for (uint32_t j = 0; j < g.initialCount; ++j) {
                    check(g.initialEquipment &&
                          add(p, p.initial, g.initialEquipment,
                              p.groups[priorGroups + i].first + p.initial.occupied(g.category)));
                }
            }
            if (p.expandable)
                validate_expansions(p.choices);
            if (!swaps.empty()) {
                stage_replacements(p, swaps, firstCell);
                if (!extend)
                    p.replacementConfigured = true;
            }
            p.initialKnown = false;
            p.initialProduction.reset();
            p.reset_effects();
            for (auto& part : std::span(p.parts).last(count)) {
                if (!part.fixedBill)
                    load_recipe(part);
                if (prepareRemoval)
                    prepareRemoval(part);
            }
        };
        const auto request_resources = [&](const Profile& p) {
            for (const auto& part : std::span(p.parts).last(count))
                resources::request(part.recipe);
            for (const auto& entry : p.bills)
                resources::request(entry.second);
        };
        if (extend) {
            return extend_building_profile(spec, [&]() -> uint32_t {
                std::lock_guard lock(guard);
                const auto found = profiles.find(std::string_view(spec->asset));
                if (found == profiles.end())
                    return MBF_NOT_FOUND;
                const auto& base = found->second;
                if (!extensible(base) || (spec->type != anyType && base.type != spec->type))
                    return MBF_DENIED;
                auto staged = base;
                prepare(staged);
                found->second = std::move(staged);
                queryIndex.profile(found->second);
                possible.store(queryIndex.mask);
                request_resources(found->second);
                return MBF_OK;
            });
        }
        Profile p;
        p.type = spec->type;
        p.baseProduction = baseProduction;
        p.capacity = capacity;
        p.accepts = accepts;
        p.costPermille = costPermille;
        p.request = request;
        p.ownerCount = count;
        {
            std::lock_guard lock(guard);
            prepare(p);
        }
        const auto status = building_service().registerProfile(spec);
        if (status != MBF_OK)
            return status;
        std::lock_guard lock(guard);
        const auto profile = profiles.emplace(spec->asset, std::move(p)).first;
        queryIndex.profile(profile->second);
        possible.store(queryIndex.mask);
        request_resources(profile->second);
        return MBF_OK;
    } catch (...) {
        return MBF_INVALID;
    }
}
uint32_t configureImpl(const MbfBuildingProfile* spec, const MbfGridPart* opts, uint32_t count,
                       MbfGridRequest request, const MbfInstallation* info) noexcept {
    return configureParts(spec, opts, count, request, info, nullptr);
}
uint32_t configureConstruction(const MbfBuildingProfile* spec, const MbfGridPart* opts, uint32_t count,
                               MbfGridRequest request, const MbfInstallation* info,
                               const MbfConstructionBill* bills) noexcept {
    if (!bills)
        return MBF_INVALID;
    return configureParts(spec, opts, count, request, info, bills);
}
uint32_t configure(const MbfBuildingProfile* spec, const MbfGridPart* opts, uint32_t count,
                   MbfGridRequest request) noexcept {
    return configureImpl(spec, opts, count, request, nullptr);
}
uint32_t counts(const char* asset, double x, double z, uint32_t* output, uint32_t count) noexcept {
    try {
        if (!asset || !output || !std::isfinite(x) || !std::isfinite(z))
            return MBF_INVALID;
        std::lock_guard lock(guard);
        if (blocked() && failure != Block::recovery)
            return MBF_STALE;
        const auto found = lookup(asset);
        if (found == profiles.end())
            return MBF_NOT_FOUND;
        const auto& p = found->second;
        if (p.parts.size() != count && p.ownerCount != count)
            return MBF_INVALID;
        const auto it = stores.find({asset, static_cast<float>(x), static_cast<float>(z)});
        if (it == stores.end() || it->second.foreign)
            return MBF_NOT_FOUND;
        if (currentAnchor && !it->second.anchor.empty() && !currentAnchor(it->second.anchor))
            return MBF_STALE;
        refresh_capacity(p, it->first, it->second);
        const auto& inv = it->second.inventory;
        for (uint32_t i = 0; i < count; ++i)
            output[i] = static_cast<uint32_t>(
                std::count_if(inv.records().begin(), inv.records().end(),
                              [&](const auto& item) { return item.id == p.parts[i].id; }));
        return MBF_OK;
    } catch (...) {
        return MBF_ERROR;
    }
}
uint32_t configureReplacement(const char* asset, MbfGridReplace request, uint32_t billCount,
                              const MbfReplacementBill* bills) noexcept {
    try {
        if (!asset || !*asset)
            return MBF_INVALID;
        std::lock_guard lock(guard);
        // The exact name, as at the registration of the profile.
        const auto found = profiles.find(std::string_view(asset));
        if (found == profiles.end())
            return MBF_NOT_FOUND;
        auto& p = found->second;
        if (p.replacementConfigured)
            return MBF_DUPLICATE;
        if (billCount > 128 * 127 || (billCount && !bills))
            return MBF_INVALID;
        stage_replacements(p, {bills, billCount});
        for (const auto& entry : p.bills)
            resources::request(entry.second);
        p.replace = request;
        p.replacementConfigured = true;
        for (auto& entry : stores)
            entry.second.cache.reset();
        return MBF_OK;
    } catch (...) {
        return MBF_INVALID;
    }
}
void assign(Store& store, const Properties& properties) {
    if (store.properties == properties)
        return;
    store.properties = properties;
    store.effects.reset();
    store.cache.reset();
}
Decision choose(const Profile& p, const Store& store, const std::string& id) {
    return store.inventory.preview(p.slots, p.choices, store.properties, id);
}
// The message is valid UTF-8. The path type does the conversion without a platform call.
std::wstring wide(const std::string& text) {
    return std::filesystem::path(std::u8string(text.begin(), text.end())).wstring();
}
// Name for a module that has no part.
std::wstring readable(std::string id) {
    id.erase(0, id.find_last_of(":.") + 1);
    std::replace(id.begin(), id.end(), '_', ' ');
    if (!id.empty() && id.front() >= 'a' && id.front() <= 'z')
        id.front() = static_cast<char>(id.front() - 'a' + 'A');
    return wide(id);
}
std::shared_ptr<const Part> placeholder(const Profile& p, const Installed& item) {
    Part part{item.id};
    try {
        part.name = wide(item.display_name);
    } catch (const std::exception&) {
        // The saved name is not valid UTF-8.
        part.name.clear();
    }
    if (part.name.empty())
        part.name = readable(item.id);
    if (part.name.size() > 35)
        part.name.resize(35);
    if (part.name.back() >= 0xd800 && part.name.back() <= 0xdbff)
        part.name.pop_back();
    part.details =
        p.catalog.find(item.id)
            ? std::wstring(L"Changed module or no free room. No effect.")
            : L"Missing mod: " + wide(item.id.substr(0, item.id.find(':')).substr(0, 34)) + L". No effect.";
    part.pixels = fallback;
    part.available = true;
    part.placeholder = true;
    return std::make_shared<Part>(std::move(part));
}
std::wstring refusal(const Profile& p, const Decision& decision) {
    switch (decision.reason) {
    case Reason::quantity_limit:
        return L"Module limit reached";
    case Reason::conflict:
        for (const auto& part : p.parts)
            if (part.id == decision.detail)
                return L"Conflicts with " + part.name;
        return L"Conflicts with " + wide(decision.detail);
    case Reason::unmet_requirement:
    case Reason::invalid_check:
        return wide(decision.detail);
    default:
        return L"Not available";
    }
}
const Part* find_part(const Profile& p, const std::string& id) {
    for (const auto& part : p.parts)
        if (part.id == id)
            return &part;
    return nullptr;
}
// The number of cells that an order holds. A replacement holds the cells of the larger module.
unsigned reach(const Profile& p, const Installation& t) {
    const auto* def = p.catalog.find(t.module);
    const auto* old = p.catalog.find(t.replaces);
    return std::max(def ? def->slots : 1u, old ? old->slots : 1u);
}
// The cells of all orders, started orders included. 'swaps' selects the replacement orders only.
Taken order_cells(const Site& site, const Profile& p, bool swaps = false) {
    Taken result;
    const auto it = orders.find(site);
    if (it != orders.end())
        for (const auto& t : it->second)
            if (!t.unavailable && (!swaps || !t.replaces.empty()))
                result.emplace_back(t.slot, reach(p, t));
    return result;
}
// The cells of the waiting orders. 'from' skips the first entries of the queue.
Taken waiting_cells(const Site& site, const Profile& p, size_t from = 0) {
    Taken result;
    const auto it = orders.find(site);
    if (it != orders.end())
        for (size_t i = from; i < it->second.size(); ++i)
            if (p.catalog.find(it->second[i].module) && it->second[i].phase == InstallPhase::queued)
                result.emplace_back(it->second[i].slot, reach(p, it->second[i]));
    return result;
}
// Adds one order to a projected inventory. A queued replacement is only an exchange.
// A paid replacement also has the fallback of a paid order.
void forecast(const Profile& p, Inventory& inv, const std::vector<Installed>& dormant, const Installation& t,
              const Taken& taken = {}) {
    if (t.unavailable)
        return;
    if (t.replaces.empty() ||
        (!exchange(p, inv, t.replaces, t.module, t.slot) && t.phase != InstallPhase::queued))
        place(p, inv, dormant, t.module, t.slot, taken);
}
// The inventory as it is after all orders of the building.
Inventory project(const Site& site, const Profile& p, const Store& store) {
    auto result = store.inventory;
    const auto it = orders.find(site);
    if (it != orders.end())
        for (const auto& t : it->second)
            forecast(p, result, store.dormant, t);
    return result;
}
// The waiting orders that pass the rules for a new choice.
std::set<uint64_t> lawful(const Site& site, const Profile& p, const Store& store) {
    std::set<uint64_t> result;
    auto projected = store.inventory;
    const auto it = orders.find(site);
    if (it != orders.end())
        for (const auto& t : it->second) {
            const auto* old = t.replaces.empty() ? nullptr : record_at(projected, t.slot, t.replaces);
            if (projected.preview(p.slots, p.choices, store.properties, t.module, old ? old->serial : 0)
                    .allowed())
                result.insert(t.generation);
            forecast(p, projected, store.dormant, t);
        }
    return result;
}
bool missing(const Inventory& inv, const Part& part) {
    return !part.requiredCategory.empty() && !inv.occupied(part.requiredCategory);
}
// The first other active module that loses a dependency if 'from' changes to 'to'. Null if none.
// The check compares each dependency separately. Thus a dependency that is broken now does not count.
// Placeholders are not in the inventory. They depend on nothing.
const Part* dependent(const Profile& p, const Properties& properties, const Inventory& from,
                      const Inventory& to) {
    if (const auto* outside = outside_expansion(p, to))
        return find_part(p, outside->id);
    for (const auto& other : from.records()) {
        const auto* part = find_part(p, other.id);
        const auto stays = std::any_of(to.records().begin(), to.records().end(),
                                       [&](const Installed& item) { return item.serial == other.serial; });
        if (!stays || !part)
            continue;
        // A module does not count for its own dependencies, the same as at its installation.
        Quantities before, after;
        bool categoryBefore{}, categoryAfter{};
        const auto add_counts = [&](const Inventory& inv, Quantities& counts, bool& category) {
            for (const auto& item : inv.records()) {
                if (item.serial == other.serial)
                    continue;
                ++counts[item.id];
                category = category || item.category == part->requiredCategory;
            }
        };
        add_counts(from, before, categoryBefore);
        add_counts(to, after, categoryAfter);
        if (categoryBefore && !categoryAfter)
            return part;
        const auto* definition = p.choices.find(other.id);
        if (!definition)
            continue;
        for (const auto& requirement : definition->rules.installation) {
            const auto holds = [&](const Quantities& counts) {
                try {
                    return requirement.test({properties, counts});
                } catch (...) {
                    return false;
                }
            };
            if (holds(before) && !holds(after))
                return part;
        }
    }
    return nullptr;
}
// The inventory after a queued replacement. Empty if the order cannot stay.
std::optional<Inventory> exchanged(const Profile& p, const Properties& properties, const Inventory& inv,
                                   const Installation& t) {
    const auto* part = find_part(p, t.module);
    const auto* item = record_at(inv, t.slot, t.replaces);
    if (!part || !item)
        return std::nullopt;
    auto rest = inv;
    auto next = inv;
    if (!rest.remove(item->serial) || missing(rest, *part) ||
        !exchange(p, next, t.replaces, t.module, t.slot) || dependent(p, properties, inv, next))
        return std::nullopt;
    return next;
}
// Why the player cannot replace the module at this cell with 'part'. Empty if the player can.
// 'inv' is the inventory after all orders. 'shown' has the visible placeholders.
std::wstring replace_refusal(const Profile& p, const Properties& properties, const Inventory& inv,
                             const Shown& shown, const Taken& taken, const Part& part, unsigned cell,
                             const std::string& old) {
    const auto* item = record_at(inv, cell, old);
    const auto* def = p.catalog.find(part.id);
    if (!item || !def)
        return L"Not available";
    auto rest = inv;
    if (!rest.remove(item->serial) || !fits(rest, range(p, def->category), cell, def->slots) ||
        covers(shown, cell, def->slots) || overlaps(taken, cell, def->slots))
        return L"Needs adjacent slots";
    const auto decision = inv.preview(p.slots, p.choices, properties, part.id, item->serial);
    if (!decision.allowed())
        return refusal(p, decision);
    if (missing(rest, part))
        return L"Missing dependency";
    auto next = inv;
    if (!exchange(p, next, old, part.id, cell))
        return L"Not available";
    if (const auto* other = dependent(p, properties, inv, next))
        return L"Required by " + other->name;
    return {};
}
// The bill of the pair, else the usual bill of the new module.
const Recipe& recipe_of(const Profile& p, const std::string& old, const Part& part) {
    const auto it = p.bills.find({old, part.id});
    return it == p.bills.end() ? part.recipe : it->second;
}
// The choices of an installed module. 'first' is its first cell.
std::vector<Part> replacements(const Profile& p, const Store& store, const Inventory& after,
                               const Shown& shown, const Taken& taken, const Installed& old, unsigned first) {
    std::vector<Part> result;
    for (size_t i = 0; i < p.parts.size(); ++i) {
        if (store.excluded[i])
            continue;
        auto part = p.parts[i];
        const auto* def = p.catalog.find(part.id);
        if (part.id == old.id || def->category != old.category)
            continue;
        if (p.bills.contains({old.id, part.id})) {
            part.recipe = recipe_of(p, old.id, part);
            part.requirements = describe(part.recipe);
            part.reason.clear();
        }
        // Without construction an invalid installation recipe does not block.
        if (!paid() && part.recipe.days <= 0)
            part.reason.clear();
        if (auto why = replace_refusal(p, store.properties, after, shown, taken, part, first, old.id);
            !why.empty())
            part.reason = std::move(why);
        show_supply(part, store.permille);
        if (paid() && !canInstall)
            part.reason = L"Construction unavailable";
        if (!paid())
            free_cost(part);
        part.available = part.reason.empty();
        result.push_back(std::move(part));
    }
    return result;
}
// Drops the waiting orders that have no room or miss a dependency. A registered requirement counts if
// the order passed the rules before the change. A started order always stays.
void prune(const Site& site, const Store& store, const std::set<uint64_t>& passed) {
    const auto it = orders.find(site);
    const auto found = lookup(site.asset);
    if (it == orders.end() || store.foreign || found == profiles.end())
        return;
    const auto& p = found->second;
    auto projected = store.inventory;
    auto& list = it->second;
    for (size_t i = 0; i < list.size();) {
        auto& t = list[i];
        const auto* part = find_part(p, t.module);
        if (t.phase != InstallPhase::queued) {
            forecast(p, projected, store.dormant, t, waiting_cells(site, p, i + 1));
            ++i;
            continue;
        }
        std::optional<unsigned> cell;
        const auto stillAllowed = [&](InstanceId replaced = 0) {
            return !passed.contains(t.generation) ||
                   projected.preview(p.slots, p.choices, store.properties, t.module, replaced).allowed();
        };
        // A replacement never moves to a different cell.
        if (!t.replaces.empty()) {
            auto next = exchanged(p, store.properties, projected, t);
            if (next && stillAllowed(record_at(projected, t.slot, t.replaces)->serial)) {
                projected = std::move(*next);
                ++i;
            } else {
                dropped.push_back(t);
                signals::order(t, MBF_EVENT_ORDER_FAILED, false);
                list.erase(list.begin() + static_cast<ptrdiff_t>(i));
            }
            continue;
        }
        if (part && !missing(projected, *part) && stillAllowed())
            cell = place(p, projected, store.dormant, t.module, t.slot, waiting_cells(site, p, i + 1));
        if (cell) {
            t.slot = *cell;
            ++i;
        } else {
            dropped.push_back(t);
            signals::order(t, MBF_EVENT_ORDER_FAILED, false);
            list.erase(list.begin() + static_cast<ptrdiff_t>(i));
        }
    }
    if (list.empty())
        orders.erase(it);
}
// Removes one order from the queue of its building.
void erase_order(const Site& site, uint64_t generation) {
    const auto it = orders.find(site);
    if (it == orders.end())
        return;
    std::erase_if(it->second, [&](const Installation& t) { return t.generation == generation; });
    if (it->second.empty())
        orders.erase(it);
}
std::vector<Queued> queue_of(const Site& site, std::vector<Installation>* connectionOrders = nullptr);
Store& ensure(const Site& site, const Profile& p, std::string_view anchor = {}) {
    auto [it, created] = stores.try_emplace(site);
    if (created)
        siteLookup.remember(*it);
    // A supported building at the site of a building without a profile is a different building.
    if (created || it->second.foreign) {
        if (!created) {
            orders.erase(site);
            serviceSites.erase(site);
            providerIndex.forget(it->second);
            it->second = {};
        }
        it->second.inventory = p.initial;
        signals::emit(signals::site(site, anchor, clockId + 1, p.type), MBF_EVENT_INVENTORY_CREATED);
        revise(site, it->second);
    }
    return it->second;
}
Quantities quantities(const Inventory& inventory) {
    Quantities result;
    for (const auto& item : inventory.records())
        ++result[item.id];
    return result;
}
bool reconcile(const Site& site, Store& store, const Profile& p, const Inventory& actual) {
    auto wanted = quantities(actual);
    const bool accepted = store.pending && quantities(*store.pending) == wanted;
    const auto passed = lawful(site, p, store);
    const auto taken = waiting_cells(site, p);
    auto next = accepted ? *store.pending : store.inventory;
    const auto items = next.records();
    // First cell and category of each module that went away.
    std::vector<std::pair<unsigned, std::string>> freed;
    for (const auto& item : items) {
        if (wanted[item.id])
            --wanted[item.id];
        else {
            freed.emplace_back(position(item), item.category);
            check(next.remove(item.serial));
        }
    }
    for (auto& [id, count] : wanted) {
        if (!count)
            continue;
        const auto* def = p.catalog.find(id);
        check(def != nullptr);
        // A new module takes the cell of a module of its group that went away, if it fits.
        const auto freed_cell = [&]() -> std::optional<unsigned> {
            for (auto it = freed.begin(); it != freed.end(); ++it) {
                const auto cell = it->first;
                // The order for the module that went away does not hold the cell.
                auto others = taken;
                std::erase_if(others, [cell](const auto& entry) { return entry.first == cell; });
                if (it->second != def->category || overlaps(others, cell, def->slots) ||
                    covers(placeholders(p, next, store.dormant), cell, def->slots))
                    continue;
                freed.erase(it);
                return cell;
            }
            return std::nullopt;
        };
        while (count && place(p, next, store.dormant, id, freed_cell(), taken))
            --count;
        check(!count);
    }
    auto previous = std::move(store.inventory);
    store.inventory = std::move(next);
    std::erase_if(store.wear, [&](const auto& entry) {
        return !store.inventory.occupied(entry.first) &&
               (!store.service || store.service->service != entry.first);
    });
    store.pending.reset();
    if (accepted && reserved(site) && orders.at(site).front().phase == InstallPhase::complete) {
        signals::order(orders.at(site).front(), MBF_EVENT_ORDER_COMPLETED, false);
        erase_order(site, orders.at(site).front().generation);
    }
    prune(site, store, passed);
    revise(site, store);
    signals::modules(signals::site(site, store.anchor, store.revision, p.type), previous, store.inventory);
    return accepted;
}
std::optional<Production> calculate(const Profile& p, const Inventory& inventory) {
    const auto registry = registered_catalog();
    Catalog catalog;
    for (const auto& part : p.parts) {
        const auto* def = registry.find(part.id);
        check(def != nullptr);
        auto rules = def->rules;
        rules.limit = p.catalog.find(part.id)->rules.limit;
        check(catalog.add({sizeof(MbfEquipment), def->id.c_str(), def->category.c_str(), def->slots},
                          std::move(rules)));
    }
    // No component supplies properties here. A module that requires one stays inactive.
    const EffectInputs inputs{active_equipment(inventory, p.slots, catalog, {}), {}};
    const auto factors = production_factors(catalog, inputs, p.baseProduction);
    auto recipe = recipe_effects(catalog, inputs.active);
    const auto emissions = factory_emissions(catalog, inputs);
    if (!factors && !recipe && emissions.waste == 1 && emissions.air == 1)
        return std::nullopt;
    Production result;
    if (factors) {
        result.amount = factors->amount;
        result.electricity = factors->electricity;
    }
    result.recipe = std::move(recipe);
    result.waste = emissions.waste;
    result.air = emissions.air;
    return result;
}
// A specialist can own all production. Avoid simulating every possible swap
// when the framework has no other value to show.
bool can_preview(const Profile& p, const std::string& asset, uint32_t type) {
    if (p.request)
        return false;
    const bool ownProduction = production::supports(type) && !production::sources().find(asset.c_str());
    for (const auto& entry : p.choices.definitions())
        for (const auto& effect : entry.second.rules.effects)
            if (ownProduction ||
                (effect.property != "mbf:production_rate" && !recipe_power(effect.property, effect.filter)))
                return true;
    return false;
}
std::vector<std::wstring> changes(const Profile& p, const std::string& asset, const Inventory& before,
                                  const Inventory& after, const Properties& conditions, uint32_t type,
                                  const providers::DeliveryState* delivery = nullptr) {
    try {
        Quantities bases;
        for (const auto& g : p.groups)
            bases.emplace(g.id, g.grants.empty() ? g.size : g.base);
        auto rows = effect_preview(asset, p.slots, p.choices, before, after, conditions, bases);
        const auto old = active_equipment(before, p.slots, p.choices, conditions);
        const auto now = active_equipment(after, p.slots, p.choices, conditions);
        if (production::supports(type) && !production::sources().find(asset.c_str())) {
            const auto factors = [&](const Quantities& active) {
                return production_factors(p.choices, EffectInputs{active, {}}, p.baseProduction)
                    .value_or(ProductionFactors{});
            };
            const auto a = factors(old), b = factors(now);
            const auto line = [&](const wchar_t* name, double from, double to) {
                if (from != to)
                    rows.push_back(std::wstring(name) + L" " + display_number(from * 100) + L"% to " +
                                   display_number(to * 100) + L"%");
            };
            line(L"Production", a.amount, b.amount);
            line(L"Recipe power", a.electricity, b.electricity);
        }
        const auto custom = providers::preview(p.choices, old, now, asset, delivery);
        rows.insert(rows.end(), custom.begin(), custom.end());
        return rows;
    } catch (...) {
        return {L"Preview unavailable"};
    }
}
// Runtime bindings can change after the package definitions are built.
// Add their status to view copies only. Never change the descriptive source.
void describe_routes(Part& part, const Catalog& catalog, const std::string& asset, uint32_t type) {
    const auto* def = catalog.find(part.id);
    if (!def)
        return;
    const auto* design = building_facts(asset);
    for (const auto& effect : def->rules.effects) {
        const auto& id = effect.property;
        const auto* meta = builtin_property(id);
        if (!meta || id == "mbf:module_slots")
            continue;
        auto state = native::availability(id, effect.filter.component, effect.filter.family, type);
        if ((id == "mbf:worker_slots" || id == "mbf:educated_worker_slots") && design &&
            design->numbers.contains("serviceSlots") &&
            native::status(native::Route::services) != native::Availability::ready)
            state = native::status(native::Route::services);
        if ((type == 0x61 || type == 0x62) && recipe_property(id) &&
            (effect.filter.resource == "water" || effect.filter.resource == "usagewater"))
            state = native::Availability::unsupported;
        if (design && recipe_property(id) &&
            !independent_row(*design, effect.filter.resource, id != "mbf:production"))
            state = native::Availability::unsupported;
        const bool dedicated =
            (id == "mbf:production_rate" || recipe_property(id) || recipe_power(id, effect.filter) ||
             id == "mbf:waste_production" || id == "mbf:pollution_production") &&
            production::sources().find(asset.c_str());
        auto label = wide(meta->label);
        if (!effect.filter.resource.empty())
            label += L" (" + wide(effect.filter.resource) + L")";
        if (!effect.filter.component.empty())
            label += L" (" + wide(effect.filter.component) + L")";
        if (!effect.filter.family.empty())
            label += L" (" + wide(effect.filter.family) + L")";
        label += L" — ";
        label += dedicated ? std::wstring_view(L"External simulation") : native::status_text(state);
        if (std::ranges::find(part.effectSummary, label) == part.effectSummary.end())
            part.effectSummary.push_back(std::move(label));
    }
}
void append_changes(Part& part, const wchar_t* title, const std::vector<std::wstring>& rows) {
    if (rows.empty())
        return;
    part.effectSummary.emplace_back(title);
    part.effectSummary.emplace_back(L"Design estimate");
    part.effectSummary.insert(part.effectSummary.end(), rows.begin(), rows.end());
}
} // namespace
uint32_t configure_package(const MbfBuildingProfile* spec, const MbfGridPart* parts, uint32_t count,
                           const MbfInstallation* info, const MbfConstructionBill* bills,
                           double baseProduction, MbfCapacityQuery capacity, MbfEquipmentFit accepts,
                           MbfCostPermille costPermille, std::span<const RequirementNotes> notes,
                           const std::map<std::string, Names>& extensions, bool extend,
                           std::span<const MbfReplacementBill> swaps) noexcept {
    return configureParts(spec, parts, count, nullptr, info, bills, baseProduction, capacity, accepts,
                          costPermille, notes, extensions, extend, swaps);
}
const MbfGridApi& service() noexcept {
    static constexpr MbfRecipeDefaultsApi api{
        {{{{sizeof(MbfRecipeDefaultsApi), MBF_GRID_VERSION, configure, counts},
           MBF_INSTALLER_VERSION,
           configureImpl},
          MBF_CONSTRUCTION_VERSION,
          configureConstruction},
         MBF_REPLACEMENT_VERSION,
         configureReplacement},
        MBF_RECIPE_DEFAULTS_VERSION,
        set_default};
    return api.replacement.construction.installer.grid;
}
std::optional<Production> production(const Site& site, uint32_t type, std::string_view anchor) noexcept {
    try {
        std::lock_guard lock(guard);
        const auto found = lookup(site.asset);
        const bool unavailable = blocked() && failure != Block::recovery;
        if (found == profiles.end() || (unavailable && found->second.baseProduction == 1) ||
            !accepts(found->second, site.asset, type))
            return std::nullopt;
        auto& p = found->second;
        // Without module data, a building must not get more than its base.
        if (unavailable)
            return Production{p.baseProduction, p.baseProduction};
        // The same choice as capture(). A store of another building does not count.
        auto* it = siteLookup.find({site.asset, site.x, site.z});
        auto* store =
            it && (it->second.anchor.empty() || it->second.anchor == anchor) ? &it->second : nullptr;
        // A consumer simulation owns a linked inventory. Use only its set value.
        if (store && store->handle)
            return store->linked;
        if (p.request)
            return std::nullopt;
        if (!store) {
            if (failure == Block::recovery)
                return Production{p.baseProduction, p.baseProduction};
            if (!p.initialKnown) {
                p.initialProduction = calculate(p, p.initial);
                p.initialKnown = true;
            }
            return p.initialProduction;
        }
        refresh_capacity(p, site, *store);
        if (store->computedRevision != store->revision) {
            store->computed = calculate(p, store->inventory);
            store->computedRevision = store->revision;
        }
        return store->computed;
    } catch (...) {
        return std::nullopt;
    }
}
void modifiers_changed() {
    std::lock_guard lock(guard);
    for (auto& [asset, p] : profiles) {
        p.initialKnown = false;
        p.reset_effects();
    }
    for (auto& [site, store] : stores) {
        store.effects.reset();
        store.computedRevision = 0;
    }
    queryIndex.rebuild();
}
bool may_have_effects(Mask requested) noexcept {
    return (possible.load() & requested) != 0;
}
bool may_have_effects(std::string_view asset, uint32_t type, float x, float z, Mask requested,
                      ReadyEffects* ready) {
    if (ready && ready->effects)
        *ready = {};
    if (!std::isfinite(x) || !std::isfinite(z))
        return false;
    std::lock_guard lock(guard);
    const auto found = lookup(asset);
    if (found == profiles.end() || !accepts(found->second, asset, type))
        return false;
    const auto& profile = found->second;
    const auto* it = siteLookup.find({asset, x, z});
    // Production and repair use the initial inventory if the building at this site changed.
    // Production must also preserve nonstandard base values during load and recovery.
    if (requested & (queries::production | queries::repair | queries::machines))
        return (requested & (profile.initialRequests | (it ? it->second.requests : 0u))) != 0;
    if (blocked() || profile.request)
        return false;
    if (!it)
        return (profile.initialRequests & requested) != 0;
    const auto& store = it->second;
    if (!(store.requests & requested))
        return false;
    if (profile.capacity || !store.effects || store.effectsRevision != store.revision)
        return true;
    if (store.effects->active.empty())
        return false;
    if (ready && !store.foreign && !store.handle && !store.destructionReported && store.effectAnchor &&
        *store.effectAnchor == store.anchor) {
        ready->effects = store.effects;
        ready->anchor = store.effectAnchor;
    }
    return true;
}
std::shared_ptr<const SiteEffects> site_effects(const Site& site, uint32_t type,
                                                std::string_view anchor) noexcept {
    try {
        if (anchor.empty() || !std::isfinite(site.x) || !std::isfinite(site.z))
            return {};
        std::lock_guard lock(guard);
        const auto found = lookup(site.asset);
        if (blocked() || found == profiles.end() || found->second.request ||
            !accepts(found->second, site.asset, type))
            return {};
        auto& p = found->second;
        const auto snapshot = [&](const Inventory& inventory, const Properties& conditions) {
            // Conditions and slot constraints apply before sharing. Only active counts
            // enter these static calculations. Live behaviour state stays in the store.
            auto active = active_equipment(inventory, p.slots, p.choices, conditions);
            if (const auto it = p.snapshots.find(active); it != p.snapshots.end())
                if (auto existing = it->second.lock())
                    return existing;
            if (!p.definitions && !active.empty())
                p.definitions = std::make_shared<const EffectDefinitions>(
                    EffectDefinitions{p.choices, site_modifiers(p.choices)});
            auto result = SiteEffects(p.definitions, std::move(active)).freeze();
            // Bound the keys retained after a long series of changes.
            if (p.snapshots.size() >= 512)
                p.snapshots.erase(p.snapshots.begin());
            p.snapshots[result->active] = result;
            return result;
        };
        auto* it = siteLookup.find({site.asset, site.x, site.z});
        if (!it) {
            if (p.initial.records().empty())
                return {};
            if (!p.initialEffects)
                p.initialEffects = snapshot(p.initial, {});
            return p.initialEffects->active.empty() ? nullptr : p.initialEffects;
        }
        auto& store = it->second;
        if (store.foreign || store.handle || store.destructionReported ||
            (!store.anchor.empty() && store.anchor != anchor))
            return {};
        refresh_capacity(p, site, store);
        // Binding an existing inventory can set its anchor without a revision change.
        if (!store.effectAnchor || *store.effectAnchor != store.anchor)
            store.effectAnchor = std::make_shared<const std::string>(store.anchor);
        if (!store.effects || store.effectsRevision != store.revision) {
            store.effects = snapshot(store.inventory, store.properties);
            store.effectsRevision = store.revision;
        }
        return store.effects->active.empty() ? nullptr : store.effects;
    } catch (...) {
        return {};
    }
}
void set_production(uint64_t handle, const Production* value) noexcept {
    // clang-tidy 16 stops on an optional that depends on a pointer test.
    const Production next = value ? *value : Production{};
    const bool present = value != nullptr;
    std::lock_guard lock(guard);
    for (auto& entry : stores) {
        auto& store = entry.second;
        if (handle && store.handle == handle) {
            store.linked = present ? std::optional(next) : std::nullopt;
            queryIndex.update(store, store_requests(entry.first, store));
        }
    }
}
bool supports(std::string_view asset, uint32_t type) {
    std::lock_guard lock(guard);
    const auto it = lookup(asset);
    return it != profiles.end() && accepts(it->second, asset, type);
}
void set_type_report(ReportType report) {
    std::lock_guard lock(guard);
    reportType = report;
}
Part unassigned_part(const std::string& id) {
    Part part;
    part.id = id;
    part.pixels = fallback;
    return part;
}
Library library() {
    Library result;
    const auto catalog = registered_catalog();
    std::map<std::string, std::wstring> labels;
    for (const auto& [id, definition] : catalog.definitions()) {
        auto& module = result[id];
        module.category = definition.category;
        module.slots = definition.slots;
        const auto& rules = definition.rules;
        module.subgroup = wide(rules.subgroup);
        module.name = rules.display_name.empty() ? readable(id) : wide(rules.display_name);
        for (const auto& need : rules.installation)
            module.conditions.push_back(wide(need.message));
        for (const auto& need : rules.operation)
            module.conditions.push_back(L"Operation: " + wide(need.message));
    }
    std::lock_guard lock(guard);
    for (const auto& [asset, profile] : profiles) {
        for (const auto& group : profile.groups)
            labels.try_emplace(group.id, group.name);
        const bool previewLayout = can_preview(profile, asset, profile.type);
        for (const auto& part : profile.parts) {
            auto& module = result.at(part.id);
            if (module.buildings.empty())
                module.name = part.name;
            const auto& def = *profile.choices.find(part.id);
            const auto& group = range(profile, def.category);
            auto& use = module.buildings[asset];
            const auto available = group.capacity(profile.initial);
            use = {group.name, available, std::min(def.rules.limit, available / def.slots), part};
            describe_routes(use.part, profile.choices, asset, profile.type);
            if (previewLayout && available >= def.slots) {
                auto next = profile.initial;
                if (next.install(profile.slots, profile.choices, {}, part.id).allowed() &&
                    group.capacity(next) >= def.slots)
                    append_changes(use.part, L"Default layout",
                                   changes(profile, asset, profile.initial, next, {}, profile.type));
            }
            if (paid()) {
                show_supply(use.part);
                if (!canInstall)
                    use.part.reason = L"Construction unavailable";
            } else {
                use.part.reason.clear();
                use.part.requirements.clear();
                use.part.cost = {L"Immediate installation. No cost.", L""};
            }
        }
    }
    for (auto& [id, module] : result) {
        const auto label = labels.find(module.category);
        module.categoryName = label == labels.end() ? readable(module.category) : label->second;
    }
    return result;
}
bool supports_profile(std::string_view asset) {
    std::lock_guard lock(guard);
    return lookup(asset) != profiles.end();
}
std::optional<ExtensionBase> extension_base(std::string_view asset) {
    std::lock_guard lock(guard);
    const auto found = profiles.find(asset);
    if (found == profiles.end() || !extensible(found->second))
        return {};
    const auto& p = found->second;
    ExtensionBase result{p.type, {}, {}};
    for (const auto& group : p.groups)
        result.categories.emplace(group.id, group.base);
    for (const auto& part : p.parts)
        result.equipment.insert(part.id);
    return result;
}
bool has_profile(std::string_view asset) {
    std::lock_guard lock(guard);
    return profiles.contains(asset);
}
uint32_t bound_type(std::string_view asset) {
    std::lock_guard lock(guard);
    const auto it = lookup(asset);
    return it == profiles.end() ? anyType : it->second.type;
}
uint64_t next_rank() {
    return ++ranks;
}
std::shared_ptr<const View> view(const Site& site, uint32_t type, std::string_view anchor) {
    std::lock_guard lock(guard);
    const auto it = lookup(site.asset);
    if (it == profiles.end() || !std::isfinite(site.x) || !std::isfinite(site.z) ||
        !accepts(it->second, site.asset, type))
        return {};
    const auto& p = it->second;
    if (failure == Block::recovery) {
        const auto existing = stores.find(site);
        if (existing == stores.end() || existing->second.foreign ||
            (!anchor.empty() && anchor != existing->second.anchor))
            return std::make_shared<View>(View{site, 0, {}, true, false, failure});
    }
    auto& store = ensure(site, p, anchor);
    if (!anchor.empty()) {
        if (!store.anchor.empty() && store.anchor != anchor) {
            if (store.handle)
                return {};
            orders.erase(site);
            serviceSites.erase(site);
            if (!store.destructionReported)
                signals::emit(signals::site(site, store.anchor, store.revision, p.type),
                              MBF_EVENT_INVENTORY_DESTROYED);
            queryIndex.update(store, 0);
            providerIndex.forget(store);
            store = Store{p.initial, ++clockId};
            queryIndex.update(store, store_requests(site, store));
            signals::emit(signals::site(site, anchor, store.revision, p.type), MBF_EVENT_INVENTORY_CREATED);
        }
        bind_anchor(site, store, anchor);
    }
    refresh_choices(p, site, store);
    const bool waiting = store.pending != nullptr;
    auto queue = queue_of(site);
    if (store.cache && store.cache->revision == store.revision && store.cache->reason == failure &&
        store.cache->pending == waiting && store.cache->queue == queue)
        return store.cache;
    auto snapshot = std::make_shared<View>(View{site, store.revision, {}, blocked(), waiting, failure});
    snapshot->queue = std::move(queue);
    auto& result = *snapshot;
    if (blocked() && failure != Block::recovery)
        return snapshot;
    const auto& inv = store.inventory;
    const auto shown = placeholders(p, inv, store.dormant);
    // New choices use the inventory after all orders.
    Store projected{project(site, p, store)};
    projected.properties = store.properties;
    const auto& after = projected.inventory;
    Taken ordered;
    for (const auto& entry : result.queue)
        if (!entry.connection && entry.slot >= 0)
            ordered.emplace_back(static_cast<unsigned>(entry.slot), entry.slots);
    const auto held = order_cells(site, p);
    const auto swaps = order_cells(site, p, true);
    // All cells of a large module have the same choices. A linked inventory needs the replacement callback.
    std::map<InstanceId, std::vector<Part>> replaceable;
    for (const auto& g : p.groups) {
        Group group{g.name, {}, g.id};
        const auto visible = std::min(g.capacity(inv), store.available);
        for (unsigned i = g.first; i < g.first + visible; ++i) {
            Cell cell{i, 0, {}, {}};
            for (const auto& item : inv.records()) {
                const auto n = position(item);
                if (i < n || i >= n + item.slots)
                    continue;
                cell.serial = item.serial;
                for (const auto& part : p.parts)
                    if (part.id == item.id) {
                        auto installed = std::make_shared<Part>(part);
                        describe_routes(*installed, p.choices, site.asset, type);
                        if (const auto* values = store.providers.delivery(store.revision)) {
                            if (const auto* def = p.choices.find(part.id))
                                for (const auto& e : def->rules.effects) {
                                    if (values->failed.contains(e.property))
                                        installed->effectSummary.push_back(
                                            wide(e.property) + L" — provider failed or conflicted");
                                    else if (values->delivered.contains(e.property))
                                        installed->effectSummary.push_back(wide(e.property) +
                                                                           L" — delivered to provider");
                                }
                        }
                        if (!installed->effectSummary.empty()) {
                            const bool operational =
                                inv.operation(p.slots, p.choices, store.properties, item.serial).allowed();
                            installed->effectSummary.emplace_back(
                                store.handle  ? L"Installed — external inventory"
                                : operational ? L"Installed — operating conditions met"
                                              : L"Installed — inactive");
                        }
                        cell.installed = std::move(installed);
                    }
                auto rest = inv;
                if (rest.remove(item.serial))
                    if (const auto* other = dependent(p, store.properties, inv, rest))
                        cell.keep = other->name;
                if ((store.handle && !p.replace) || overlaps(held, n, item.slots))
                    continue;
                auto [entry, added] = replaceable.try_emplace(item.serial);
                if (added)
                    entry->second = replacements(p, store, after, shown, held, item, n);
                cell.choices = entry->second;
            }
            for (const auto& [item, n] : shown)
                if (i >= n && i < n + item->slots) {
                    cell.serial = item->serial;
                    cell.installed = placeholder(p, *item);
                }
            if (!cell.serial && !overlaps(ordered, i, 1)) {
                for (size_t j = 0; j < p.parts.size(); ++j) {
                    if (store.excluded[j])
                        continue;
                    auto part = p.parts[j];
                    const auto* def = p.catalog.find(part.id);
                    if (def->category != g.id)
                        continue;
                    // Without construction an invalid installation recipe does not block.
                    if (!paid() && part.recipe.days <= 0)
                        part.reason.clear();
                    const auto decision = choose(p, projected, part.id);
                    if (!fits(after, g, i, def->slots) || covers(shown, i, def->slots) ||
                        overlaps(swaps, i, def->slots))
                        part.reason = L"Needs adjacent slots";
                    else if (!decision.allowed())
                        part.reason = refusal(p, decision);
                    else if (missing(after, part))
                        part.reason = L"Missing dependency";
                    show_supply(part, store.permille);
                    if (paid() && !canInstall)
                        part.reason = L"Construction unavailable";
                    if (!paid()) {
                        free_cost(part);
                        if (!result.queue.empty() && part.reason.empty())
                            part.reason = L"Wait for the queue";
                    }
                    part.available = part.reason.empty();
                    cell.choices.push_back(std::move(part));
                }
            }
            for (auto& choice : cell.choices)
                describe_routes(choice, p.choices, site.asset, type);
            group.cells.push_back(std::move(cell));
        }
        result.groups.push_back(std::move(group));
    }
    // Compare copies of the inventory after queued work. Reuse equal choices across slots.
    if (!store.handle && can_preview(p, site.asset, type)) {
        std::map<std::pair<InstanceId, std::string>, std::vector<std::wstring>> previews;
        for (auto& group : result.groups)
            for (auto& cell : group.cells) {
                const auto preview = [&](Part& part, bool remove) {
                    const auto [row, fresh] =
                        previews.try_emplace({cell.serial, remove ? std::string{} : part.id});
                    if (fresh) {
                        auto next = after;
                        if (remove ? next.remove(cell.serial)
                                   : next.install(p.slots, p.choices, store.properties, part.id, cell.serial)
                                         .allowed())
                            row->second = changes(p, site.asset, after, next, store.properties, type,
                                                  store.providers.delivery(store.revision));
                    }
                    append_changes(part, remove ? L"On removal" : L"After installation", row->second);
                };
                if (cell.installed && !cell.installed->placeholder && cell.keep.empty() &&
                    !overlaps(held, cell.index, cell.installed->slots)) {
                    auto part = std::make_shared<Part>(*cell.installed);
                    preview(*part, true);
                    cell.installed = std::move(part);
                }
                for (auto& part : cell.choices)
                    if (part.available)
                        preview(part, false);
            }
    }
    store.cache = snapshot;
    return snapshot;
}
bool current(const View& v) {
    std::lock_guard lock(guard);
    const auto it = stores.find(v.site);
    if (blocked() || it == stores.end() || it->second.foreign || it->second.pending)
        return false;
    refresh_choices(profile_of(v.site.asset), v.site, it->second);
    return it->second.revision == v.revision;
}
void set_deposit(Deposit callback, PrepareRemoval prepare, Deposit check, WasteOff off) {
    std::lock_guard lock(guard);
    deposit = callback;
    depositCheck = check;
    wasteOff = off;
    prepareRemoval = prepare;
    if (prepare) {
        for (auto& entry : profiles)
            for (auto& part : entry.second.parts)
                prepare(part);
        for (auto& entry : stores)
            entry.second.cache.reset();
    }
}
namespace {
// Check a linked request first. Only the inventory change submits waste.
bool settle_removal(const Site& site, const Profile& profile, const Store& store, const std::string& id,
                    bool replacement, bool commit) {
    const auto callback = commit ? deposit : depositCheck;
    const auto* part = find_part(profile, id);
    if (!callback || (replacement && !part))
        return true;
    // The building type is unknown until the game uses the profile. The callback needs the type and the
    // module. Without them, a removal is possible only if the game has no waste.
    if (profile.type == anyType || !part)
        return wasteOff && wasteOff();
    return callback(site, profile.type, store.anchor, *part);
}
} // namespace
bool deposit_bound(uint64_t handle, const std::string& id, bool replacement) {
    std::lock_guard lock(guard);
    if (!deposit || !handle)
        return true;
    for (auto& [site, store] : stores) {
        if (store.handle != handle)
            continue;
        if (!blocked() && settle_removal(site, profile_of(site.asset), store, id, replacement, true))
            return true;
        store.pending.reset();
        revise(site, store);
        return false;
    }
    return true;
}
// The recipe reader runs under the grid lock.
bool has_recipe_default(const char* id) {
    return recipeDefaults.contains(id);
}
void set_recipe_reader(ReadRecipe reader) {
    std::lock_guard lock(guard);
    readRecipe = reader;
    for (auto& entry : profiles)
        for (auto& part : entry.second.parts) {
            if (part.fixedBill)
                continue;
            load_recipe(part);
            resources::request(part.recipe);
        }
    for (auto& entry : stores)
        entry.second.cache.reset();
}
void request_setting(const std::string& id) noexcept {
    try {
        std::lock_guard lock(guard);
        if (readRecipe)
            resources::request(parse_recipe(readRecipe(id.c_str())));
    } catch (...) { // NOLINT(bugprone-empty-catch): the registration shows an invalid recipe.
    }
}
void enable_installation(bool enabled, bool available) {
    std::lock_guard lock(guard);
    construction = enabled;
    canInstall = available;
    for (auto& entry : stores)
        entry.second.cache.reset();
}
void set_free(bool value) {
    std::lock_guard lock(guard);
    if (freeChanges == value)
        return;
    freeChanges = value;
    confirmed.clear();
    // An open dialog can show the old cost. Make all views stale.
    for (auto& entry : stores) {
        entry.second.sampled.reset();
        entry.second.repeat.reset();
        entry.second.cache.reset();
        revise(entry.first, entry.second);
    }
}
void set_service_days(ServiceDays days) {
    std::lock_guard lock(guard);
    serviceDays = days;
    for (auto& [asset, p] : profiles)
        for (auto& g : p.groups)
            g.lifetime = days ? days(g.id.c_str()) : 0;
}
bool servicing(const Site& site) {
    std::lock_guard lock(guard);
    auto it = stores.find(site);
    return it != stores.end() && it->second.service != nullptr;
}
bool service_due(float wear, bool enabled, float threshold) {
    return enabled && wear > 0 && wear <= 1 && threshold >= 0 && wear >= threshold;
}
namespace {
Recipe service_cost(const Profile& p, const Site& site, const Store& store, const std::string& category,
                    double wear) {
    const auto factor = wear * bill_scale(p, site) / 1000.;
    std::map<std::string, double> totals;
    double days{};
    for (const auto& item : store.inventory.records()) {
        if (item.category != category)
            continue;
        const auto* part = find_part(p, item.id);
        if (!part || !(part->recipe.days > 0))
            return {};
        days += part->recipe.days;
        for (const auto& material : part->recipe.materials)
            totals[material.name] += material.tonnes;
    }
    Recipe recipe{static_cast<float>(days * factor), {}};
    for (const auto& [id, amount] : totals)
        recipe.materials.push_back({id, static_cast<float>(amount * factor)});
    try {
        check_recipe(recipe);
    } catch (const std::invalid_argument&) {
        return {};
    }
    return recipe;
}
bool busy(const Site& site, const Store& store) {
    return store.pending || store.service || reserved(site) || connections::queue_size(site);
}
} // namespace
std::vector<ServiceRow> maintenance(const Site& site, uint32_t type, std::string_view anchor,
                                    std::optional<double> date) {
    std::lock_guard lock(guard);
    std::vector<ServiceRow> rows;
    auto it = lookup(site.asset);
    if (!serviceDays || !paid() || !canInstall || blocked() || it == profiles.end() || anchor.empty() ||
        !std::isfinite(site.x) || !std::isfinite(site.z) || (date && !std::isfinite(*date)) ||
        !accepts(it->second, site.asset, type))
        return {};
    auto& p = it->second;
    if (p.groups.empty())
        return {};
    auto& store = ensure(site, p, anchor);
    if (!store.anchor.empty() && store.anchor != anchor)
        return {};
    bind_anchor(site, store, anchor);
    refresh_capacity(p, site, store);
    double elapsed{};
    if (date) {
        elapsed = std::max(0., *date - store.sampled.value_or(*date));
        store.sampled = date;
    }
    const bool waiting = busy(site, store);
    bool wearChanged = false;
    for (const auto& g : p.groups) {
        const auto days = g.lifetime;
        const bool ordered = store.service && store.service->service == g.id;
        if (!store.inventory.occupied(g.id) && !ordered) {
            store.wear.erase(g.id);
            continue;
        }
        if (!days && !ordered)
            continue;
        auto& wear = store.wear[g.id];
        const auto oldWear = wear;
        if (days && !ordered)
            wear = std::min(1., wear + elapsed / days);
        if (signals::listening() && wear != oldWear) {
            wearChanged = true;
            auto e = signals::site(site, anchor, store.revision, type);
            for (auto& item : store.inventory.records())
                if (item.category == g.id)
                    signals::condition(e, item, 1 - oldWear, 1 - wear);
        }
        ServiceRow row{g.id, g.name, wear, {}, waiting, ordered};
        if (!waiting && wear > 0)
            row.cost = service_cost(p, site, store, g.id, wear);
        if (ordered && store.service->phase == InstallPhase::queued)
            row.cancel = store.service->generation;
        if (date && *date < store.retryAfter)
            row.busy = true;
        rows.push_back(std::move(row));
    }
    if (wearChanged) {
        auto event = signals::site(site, anchor, store.revision, type);
        event.reason = MBF_CAUSE_WEAR;
        signals::changed(event);
    }
    return rows;
}
bool order_service(const Site& site, uint32_t type, std::string_view anchor, const ServiceRow& row) {
    std::lock_guard lock(guard);
    auto it = stores.find(site);
    if (blocked() || !paid() || !canInstall || !serviceDays || it == stores.end() || it->second.foreign ||
        anchor.empty() || it->second.anchor != anchor || busy(site, it->second))
        return false;
    auto& store = it->second;
    const auto& p = profile_of(site.asset);
    if (type != p.type || !store.wear.contains(row.category) || store.wear.at(row.category) != row.wear ||
        !find_range(p, row.category) || !find_range(p, row.category)->lifetime || !(row.cost.days > 0) ||
        service_cost(p, site, store, row.category, row.wear) != row.cost || resources::has_unknown(row.cost))
        return false;
    Installation ticket{site,         store.anchor, 0,  InstallPhase::queued, ++clockId, type,
                        row.category, row.cost,     {}, next_rank()};
    ticket.service = row.category;
    ticket.serviceWear = static_cast<float>(row.wear);
    auto service = std::make_unique<Installation>(std::move(ticket));
    serviceSites.insert(site);
    store.service = std::move(service);
    signals::order(*store.service, MBF_EVENT_ORDER_QUEUED);
    revise(site, store);
    return true;
}
uint32_t bind_wear(std::string_view id, double share, WearSource source) {
    std::lock_guard lock(guard);
    const RepairRule rule{source, share};
    const auto [it, added] = wearRules.try_emplace(std::string(id), rule);
    if (added)
        queryIndex.rebuild();
    return added || it->second == rule ? MBF_OK : MBF_DUPLICATE;
}
RepairCost repair_cost(const Site& site, uint32_t type, std::string_view anchor, double wear,
                       WearSource source) {
    if (!(wear > 0 && wear <= 1) || !std::isfinite(site.x) || !std::isfinite(site.z))
        return {};
    std::lock_guard lock(guard);
    const auto found = lookup(site.asset);
    if (blocked() || found == profiles.end() || !accepts(found->second, site.asset, type) ||
        wearRules.empty())
        return {};
    const auto& p = found->second;
    // The same choice as capture(). A store of another building does not count.
    const auto it = stores.find(site);
    const bool current = it != stores.end() && (it->second.anchor.empty() || it->second.anchor == anchor);
    if (current)
        refresh_capacity(p, site, it->second);
    const auto scale = bill_scale(p, site);
    if (!scale)
        return {};
    double days{};
    std::vector<std::pair<std::string, double>> materials;
    unsigned modules{};
    for (const auto& item : (current ? it->second.inventory : p.initial).records()) {
        const auto rule = wearRules.find(item.id);
        if (rule == wearRules.end() || rule->second.source != source || rule->second.share == 0)
            continue;
        const auto part = std::find_if(p.parts.begin(), p.parts.end(),
                                       [&](const Part& option) { return option.id == item.id; });
        if (part == p.parts.end() || !(part->recipe.days > 0))
            return {};
        const double factor = wear * rule->second.share * (scale / 1000.);
        days += part->recipe.days * factor;
        for (const auto& material : part->recipe.materials) {
            auto sum = std::find_if(materials.begin(), materials.end(),
                                    [&](const auto& entry) { return entry.first == material.name; });
            if (sum == materials.end())
                sum = materials.insert(sum, {material.name, 0.0});
            sum->second += material.tonnes * factor;
        }
        ++modules;
    }
    RepairCost result{{static_cast<float>(days), {}}, modules};
    for (const auto& [name, tonnes] : materials)
        result.recipe.materials.push_back({name, static_cast<float>(tonnes)});
    return result;
}
namespace {
std::vector<Queued> queue_of(const Site& site, std::vector<Installation>* connectionOrders) {
    std::vector<Installation> local;
    auto& ports = connectionOrders ? *connectionOrders : local;
    if (blocked()) {
        ports.clear();
        return {};
    }
    ports = connections::queued(site);
    const auto modules = orders.find(site);
    if (ports.empty() && modules == orders.end())
        return {};
    // The grid lock keeps module orders stable. Sort references without copying their recipes.
    std::vector<const Installation*> all;
    all.reserve(ports.size() + (modules == orders.end() ? 0 : modules->second.size()));
    for (const auto& port : ports)
        all.push_back(&port);
    if (modules != orders.end())
        for (const auto& module : modules->second)
            all.push_back(&module);
    std::stable_sort(all.begin(), all.end(), [](const auto* a, const auto* b) { return before(*a, *b); });
    std::vector<Queued> result;
    result.reserve(all.size());
    const auto found = lookup(site.asset);
    for (const auto* ticket : all) {
        const auto& t = *ticket;
        Queued entry;
        entry.module = t.module;
        entry.generation = t.generation;
        entry.connection = !t.spot.empty();
        entry.queued = t.phase == InstallPhase::queued;
        entry.place = static_cast<unsigned>(result.size() + 1);
        if (entry.connection) {
            for (const auto& type : ports::types)
                if (t.module == type.id)
                    entry.name = type.label;
        } else {
            // The order slot is a cell index. A large module covers the cells that follow.
            if (!t.unavailable)
                entry.slot = static_cast<int>(t.slot);
            if (found != profiles.end()) {
                if (const auto* def = found->second.catalog.find(t.module))
                    entry.slots = def->slots;
                if (const auto* part = find_part(found->second, t.module)) {
                    entry.name = part->name;
                    entry.pixels = part->pixels;
                }
            }
            if (!t.replaces.empty()) {
                const Part* old{};
                if (found != profiles.end()) {
                    entry.slots = reach(found->second, t);
                    old = find_part(found->second, t.replaces);
                }
                entry.previous = old ? old->name : readable(t.replaces);
            }
        }
        if (entry.name.empty())
            entry.name = readable(t.module);
        result.push_back(std::move(entry));
    }
    return result;
}
} // namespace
std::vector<Queued> queue(const Site& site, std::vector<Installation>* connectionOrders) {
    std::lock_guard lock(guard);
    return queue_of(site, connectionOrders);
}
std::size_t queue_size(const Site& site) {
    std::lock_guard lock(guard);
    if (blocked())
        return 0;
    const auto it = orders.find(site);
    return (it == orders.end() ? 0 : it->second.size()) + connections::queue_size(site);
}
std::vector<std::pair<Installation, bool>> heads() {
    std::lock_guard lock(guard);
    std::vector<std::pair<Installation, bool>> result;
    if (!blocked())
        for (const auto& site : serviceSites) {
            const auto& store = stores.at(site);
            result.emplace_back(*store.service,
                                store.foreign && store.service->phase == InstallPhase::queued);
        }
    if (!blocked())
        for (const auto& [site, list] : orders) {
            const auto& store = stores.at(site);
            result.emplace_back(list.front(),
                                store.pending != nullptr || (!store.foreign && !order_fits(list.front())));
        }
    return result;
}
std::vector<Installation> orders_of_all() {
    std::lock_guard lock(guard);
    std::vector<Installation> result;
    for (const auto& entry : orders)
        result.insert(result.end(), entry.second.begin(), entry.second.end());
    return result;
}
std::unique_ptr<Installation> installation(const Site& site) {
    std::lock_guard lock(guard);
    if (!blocked()) {
        auto it = stores.find(site);
        if (it != stores.end() && it->second.service)
            return std::make_unique<Installation>(*it->second.service);
    }
    if (blocked() || !reserved(site))
        return {};
    return std::make_unique<Installation>(orders.at(site).front());
}
static const Installation* find_order(const Installation& ticket) {
    const auto it = orders.find(ticket.site);
    if (it == orders.end())
        return nullptr;
    const auto found = std::find(it->second.begin(), it->second.end(), ticket);
    return found == it->second.end() ? nullptr : &*found;
}
static bool matches(const Installation& ticket) {
    return find_order(ticket) && orders.at(ticket.site).front() == ticket;
}
bool transition(const Installation& ticket, InstallPhase phase) {
    std::lock_guard lock(guard);
    if (blocked() ||
        (ticket.service.empty() ? !matches(ticket)
                                : (!stores.contains(ticket.site) || !stores.at(ticket.site).service ||
                                   *stores.at(ticket.site).service != ticket)))
        return false;
    if (!(ticket.phase == InstallPhase::queued && phase == InstallPhase::active) &&
        !(ticket.phase == InstallPhase::active && phase == InstallPhase::complete))
        return false;
    if (!ticket.service.empty()) {
        auto& store = stores.at(ticket.site);
        if (phase == InstallPhase::active &&
            (store.foreign || store.pending || !store.inventory.occupied(ticket.service)))
            return false;
        store.service->phase = phase;
        if (phase == InstallPhase::active)
            signals::order(ticket, MBF_EVENT_ORDER_STARTED);
        return true;
    }
    if (phase == InstallPhase::active && !stores.at(ticket.site).foreign && !order_fits(ticket))
        return false;
    // Only the head of the two stores can start.
    if (phase == InstallPhase::active)
        for (const auto& other : connections::queued(ticket.site))
            if (before(other, ticket))
                return false;
    orders.at(ticket.site).front().phase = phase;
    if (phase == InstallPhase::active)
        signals::order(ticket, MBF_EVENT_ORDER_STARTED);
    stores.at(ticket.site).cache.reset();
    return true;
}
static bool discard(const Installation& ticket, uint32_t event) {
    std::lock_guard lock(guard);
    if (blocked())
        return false;
    if (!ticket.service.empty()) {
        auto it = stores.find(ticket.site);
        if (it == stores.end() || !it->second.service || *it->second.service != ticket)
            return false;
        it->second.retryAfter = it->second.sampled.value_or(0) + 1;
        signals::order(ticket, event);
        serviceSites.erase(it->first);
        it->second.service.reset();
        revise(it->first, it->second);
        return true;
    }
    if (!find_order(ticket))
        return false;
    auto& store = stores.at(ticket.site);
    revise(ticket.site, store);
    const auto found = lookup(ticket.site.asset);
    const auto passed = found == profiles.end() || store.foreign ? std::set<uint64_t>{}
                                                                 : lawful(ticket.site, found->second, store);
    // The ticket can be a reference into the queue.
    const auto site = ticket.site;
    signals::order(ticket, event);
    erase_order(site, ticket.generation);
    prune(site, store, passed);
    return true;
}
bool abandon(const Installation& ticket) {
    return discard(ticket, MBF_EVENT_ORDER_FAILED);
}
bool cancel(const Site& site, uint64_t generation) {
    std::unique_ptr<Installation> found;
    {
        std::lock_guard lock(guard);
        const auto it = orders.find(site);
        if (!blocked() && stores.contains(site)) {
            auto& store = stores.at(site);
            if (store.service && store.service->phase == InstallPhase::queued &&
                store.service->generation == generation) {
                store.retryAfter = store.sampled.value_or(0) + 1;
                signals::order(*store.service, MBF_EVENT_ORDER_CANCELLED);
                serviceSites.erase(site);
                store.service.reset();
                revise(site, store);
                return true;
            }
        }
        if (blocked() || it == orders.end())
            return false;
        for (const auto& t : it->second)
            if (t.generation == generation && t.phase == InstallPhase::queued)
                found = std::make_unique<Installation>(t);
    }
    return found && discard(*found, MBF_EVENT_ORDER_CANCELLED);
}
std::vector<Installation> take_dropped() {
    std::lock_guard lock(guard);
    return std::exchange(dropped, {});
}
std::vector<uint64_t> merge_ranks(const Site& site, const std::vector<uint64_t>& earlier) {
    std::lock_guard lock(guard);
    const auto it = orders.find(site);
    const size_t count = it == orders.end() ? 0 : it->second.size();
    std::vector<uint64_t> result(earlier.size());
    size_t next = 0;
    for (size_t i = 0; i <= count; ++i) {
        // The connection order counts grid rows before load validation.
        while (next < earlier.size() && (i == count || earlier[next] <= it->second[i].savedEarlier))
            result[next++] = next_rank();
        if (i < count)
            it->second[i].rank = next_rank();
    }
    return result;
}
// Preview and commit use the same projected inventory. Only the first copy can use the selected cell.
static std::vector<unsigned> fill(const Profile& p, const Store& store, const Site& site, Inventory& next,
                                  const Part& part, unsigned first, unsigned count) {
    const auto& group = range(p, p.catalog.find(part.id)->category);
    const auto held = order_cells(site, p);
    const auto shown = placeholders(p, next, store.dormant);
    const auto allowed = [&] {
        return !missing(next, part) && next.preview(p.slots, p.choices, store.properties, part.id).allowed();
    };
    const auto place_at = [&](unsigned cell) {
        return cell < store.available && !covers(shown, cell, part.slots) &&
               !overlaps(held, cell, part.slots) && add(p, next, part.id, cell);
    };
    if (!count || !allowed() || !place_at(first))
        return {};
    std::vector<unsigned> cells{first};
    unsigned cell = group.first;
    const auto end = std::min(store.available, group.first + group.capacity(next));
    while (cells.size() < count && cell < end && allowed()) {
        while (cell < end && !place_at(cell))
            ++cell;
        if (cell < end) {
            cells.push_back(cell);
            cell += part.slots;
        }
    }
    return cells;
}
unsigned install_limit(const View& v, unsigned index, const std::string& id) {
    std::lock_guard lock(guard);
    const auto it = stores.find(v.site);
    if (blocked() || it == stores.end() || it->second.foreign || it->second.pending)
        return 0;
    const auto& p = profile_of(v.site.asset);
    auto& store = it->second;
    refresh_choices(p, v.site, store);
    const auto* part = find_part(p, id);
    if (store.service || store.revision != v.revision || !part || !accepted_at(p, v.site, id) ||
        (!paid() && (reserved(v.site) || connections::queue_size(v.site))))
        return 0;
    auto next = project(v.site, p, store);
    return static_cast<unsigned>(
        fill(p, store, v.site, next, *part, index, std::numeric_limits<unsigned>::max()).size());
}
static bool enqueue(const Site& site, const Profile& profile, Store& store, const Part& part,
                    const std::string& previous, const std::vector<unsigned>& cells) {
    const bool linkable = previous.empty() ? profile.request != nullptr : profile.replace != nullptr;
    auto recipe = recipe_of(profile, previous, part);
    if ((store.handle && !linkable) || !canInstall || store.anchor.empty() ||
        !price_recipe(recipe, store.permille) || profile.type == anyType || resources::has_unknown(recipe))
        return false;
    size_t used = parked.size();
    for (const auto& entry : orders)
        used += entry.second.size();
    if (!room_for_orders(used, cells.size()))
        return false;
    std::vector<Installation> batch;
    batch.reserve(cells.size());
    for (const auto cell : cells)
        batch.push_back({site,
                         store.anchor,
                         cell,
                         InstallPhase::queued,
                         ++clockId,
                         profile.type,
                         part.id,
                         recipe,
                         {},
                         next_rank(),
                         previous});
    auto& queue = orders[site];
    const auto start = queue.size();
    queue.insert(queue.end(), std::make_move_iterator(batch.begin()), std::make_move_iterator(batch.end()));
    for (auto i = start; i < queue.size(); ++i)
        signals::order(queue[i], MBF_EVENT_ORDER_QUEUED, i + 1 == queue.size());
    revise(site, store);
    return true;
}
static bool apply(const View& v, unsigned index, std::string_view install, const Installation* ticket,
                  bool replacing = false, unsigned count = 1) {
    std::unique_lock lock(guard);
    auto it = stores.find(v.site);
    if (blocked() || it == stores.end() || it->second.foreign || it->second.revision != v.revision ||
        it->second.pending)
        return false;
    auto& store = it->second;
    if (store.service)
        return false;
    const auto& profile = profile_of(v.site.asset);
    refresh_choices(profile, v.site, store);
    if (index >= store.available || (!ticket && store.revision != v.revision))
        return false;
    if (ticket) {
        if (!matches(*ticket) || ticket->site != v.site || ticket->module != install ||
            ticket->slot != index || ticket->phase != InstallPhase::complete ||
            ticket->anchor != store.anchor)
            return false;
    }
    // Only a construction order can join a queue.
    else if ((install.empty() || !paid()) && (reserved(v.site) || connections::queue_size(v.site) != 0))
        return false;
    // The rules of a new order use the inventory after all orders.
    auto next = ticket || install.empty() ? store.inventory : project(v.site, profile, store);
    std::string id(install);
    // The old module of an exchange. 'moved' marks a replacement order that cannot exchange.
    std::string previous;
    std::vector<unsigned> cells;
    bool moved = false;
    if (id.empty()) {
        for (const auto& item : store.inventory.records()) {
            const auto n = position(item);
            if (index >= n && index < n + item.slots) {
                id = item.id;
                if (!next.remove(item.serial) || dependent(profile, store.properties, store.inventory, next))
                    return false;
                break;
            }
        }
        if (id.empty()) {
            // A placeholder goes without a consumer call, a deposit or a refund.
            for (const auto& [item, n] : placeholders(profile, store.inventory, store.dormant))
                if (index >= n && index < n + item->slots) {
                    const auto serial = item->serial;
                    auto e = signals::site(v.site, store.anchor, clockId + 1, profile.type);
                    signals::copy(e.moduleId, item->id);
                    signals::copy(e.category, item->category);
                    e.serial = serial;
                    signals::emit(e, MBF_EVENT_MODULE_REMOVED);
                    signals::changed(e);
                    std::erase_if(store.dormant,
                                  [&](const Installed& saved) { return saved.serial == serial; });
                    revise(v.site, store);
                    return true;
                }
            return false;
        }
    } else {
        const auto part = std::find_if(profile.parts.begin(), profile.parts.end(),
                                       [&](const Part& p) { return p.id == id; });
        if (part == profile.parts.end() || !accepted_at(profile, v.site, id))
            return false;
        if (ticket) {
            // A paid order uses the placement rules only.
            bool exchangedHere = false, unmet = false;
            if (!ticket->replaces.empty()) {
                // Only the recorded old module can go.
                if (const auto* old = record_at(next, index, ticket->replaces)) {
                    auto rest = next;
                    unmet = rest.remove(old->serial) && missing(rest, *part);
                    exchangedHere = !unmet && exchange(profile, next, ticket->replaces, id, index);
                }
                if (exchangedHere)
                    previous = ticket->replaces;
                else
                    moved = true;
            }
            if (!exchangedHere &&
                (unmet || missing(next, *part) ||
                 !place(profile, next, store.dormant, id, index, waiting_cells(v.site, profile)))) {
                // A consumer can change a linked inventory. Nothing else can change an unlinked one.
                if (store.handle)
                    return false;
                const auto passed = lawful(v.site, profile, store);
                parked.push_back(*ticket);
                signals::order(parked.back(), MBF_EVENT_ORDER_PAUSED);
                erase_order(v.site, parked.back().generation);
                prune(v.site, store, passed);
                revise(v.site, store);
                return true;
            }
        } else if (replacing) {
            const auto* old = covering(store.inventory, index);
            const auto* def = profile.catalog.find(id);
            if (!old || !def || old->id == id || (store.handle && !profile.replace))
                return false;
            previous = old->id;
            index = position(*old);
            const auto held = order_cells(v.site, profile);
            if (overlaps(held, index, old->slots) ||
                !replace_refusal(profile, store.properties, next,
                                 placeholders(profile, store.inventory, store.dormant), held, *part, index,
                                 previous)
                     .empty() ||
                !exchange(profile, next, previous, id, index))
                return false;
            cells.push_back(index);
        } else {
            cells = fill(profile, store, v.site, next, *part, index, count);
            if (cells.size() != count)
                return false;
        }
        if (!ticket && paid())
            return enqueue(v.site, profile, store, *part, previous, cells);
    }
    // A linked inventory submits waste only when it commits the change.
    const bool swap = !previous.empty();
    if (store.handle && (swap ? !profile.replace : !profile.request))
        return false;
    if ((swap || install.empty()) &&
        !settle_removal(v.site, profile, store, swap ? previous : id, swap, !store.handle))
        return false;
    if (store.handle) {
        const auto request = profile.request;
        const auto replacement = profile.replace;
        const auto handle = store.handle;
        if (cells.size() > 1) {
            // The consumer accepts one request at a time.
            next = store.inventory;
            if (!add(profile, next, id, index))
                return false;
            store.repeat = std::make_unique<Repeat>(id, cells[1], count - 1);
        }
        store.pending = std::make_unique<Inventory>(std::move(next));
        // Keep the paid order until the consumer confirms the requested inventory.
        lock.unlock();
        const auto status = swap ? replacement(handle, previous.c_str(), id.c_str())
                                 : request(handle, id.c_str(), install.empty() ? 0u : 1u);
        if (status == MBF_OK)
            return true;
        lock.lock();
        it = stores.find(v.site);
        if (it != stores.end() && it->second.revision == v.revision) {
            it->second.pending.reset();
            it->second.repeat.reset();
        }
        return false;
    }
    // A replacement order that did not exchange can change the room of the later orders.
    const auto passed = moved ? lawful(v.site, profile, store) : std::set<uint64_t>{};
    auto before = std::move(store.inventory);
    store.inventory = std::move(next);
    std::erase_if(store.wear, [&](const auto& entry) {
        return !store.inventory.occupied(entry.first) &&
               (!store.service || store.service->service != entry.first);
    });
    if (ticket) {
        signals::order(*ticket, MBF_EVENT_ORDER_COMPLETED, false);
        erase_order(v.site, ticket->generation);
    }
    if (moved)
        prune(v.site, store, passed);
    revise(v.site, store);
    auto e = signals::site(v.site, store.anchor, store.revision, profile.type);
    if (ticket)
        e.reason = MBF_CAUSE_ORDER;
    signals::modules(e, before, store.inventory);
    return true;
}
bool change(const View& v, unsigned index, std::string_view install, unsigned count) {
    return count && (count == 1 || !install.empty()) && apply(v, index, install, nullptr, false, count);
}
bool continue_installations() {
    std::vector<std::pair<View, Repeat>> ready;
    {
        std::lock_guard lock(guard);
        ready.swap(confirmed);
    }
    bool ok = true;
    for (const auto& [v, r] : ready)
        if (!change(v, r.slot, r.id, r.count))
            ok = false;
    return ok;
}
bool replace(const View& v, unsigned index, std::string_view id) {
    return !id.empty() && apply(v, index, id, nullptr, true);
}
bool activate(const Installation& ticket) {
    if (!ticket.service.empty()) {
        std::lock_guard lock(guard);
        auto it = stores.find(ticket.site);
        if (blocked() || it == stores.end() || !it->second.service || *it->second.service != ticket ||
            ticket.phase != InstallPhase::complete)
            return false;
        auto& store = it->second;
        auto e = signals::site(ticket.site, ticket.anchor, clockId + 1, ticket.type);
        for (auto& item : store.inventory.records())
            if (item.category == ticket.service)
                signals::condition(e, item, 1 - ticket.serviceWear, 1);
        signals::order(ticket, MBF_EVENT_ORDER_COMPLETED);
        store.wear.erase(ticket.service);
        serviceSites.erase(it->first);
        store.service.reset();
        revise(it->first, store);
        return true;
    }
    View v{};
    v.site = ticket.site;
    {
        std::lock_guard lock(guard);
        if (!matches(ticket) || ticket.phase != InstallPhase::complete)
            return false;
        auto& store = stores.at(ticket.site);
        // Keep a paid order until both its module and its original slot return.
        if (!blocked() && (ticket.unavailable || store.foreign ||
                           !profile_of(ticket.site.asset).catalog.find(ticket.module))) {
            parked.push_back(ticket);
            signals::order(parked.back(), MBF_EVENT_ORDER_PAUSED);
            const auto site = parked.back().site;
            const auto generation = parked.back().generation;
            const auto passed = store.foreign || blocked() ? std::set<uint64_t>{}
                                                           : lawful(site, profile_of(site.asset), store);
            erase_order(site, generation);
            prune(site, store, passed);
            revise(site, store);
            return true;
        }
        v.revision = store.revision;
    }
    return apply(v, ticket.slot, ticket.module, &ticket);
}

uint32_t link(const Site& site, uint64_t handle, const Inventory& actual, const Properties& properties) {
    std::lock_guard lock(guard);
    const auto it = lookup(site.asset);
    if (it == profiles.end())
        return MBF_OK; // Display profile only.
    if (blocked())
        return MBF_STALE;
    if (it->second.expandable)
        return MBF_DENIED;
    auto& store = ensure(site, it->second);
    store.repeat.reset();
    providerIndex.forget(store);
    store.providers.reset();
    reconcile(site, store, it->second, actual);
    if (store.handle != handle)
        store.linked.reset();
    store.handle = handle;
    queryIndex.update(store, store_requests(site, store));
    assign(store, properties);
    return MBF_OK;
}
bool sync(uint64_t handle, const Inventory& actual, const Properties& properties) noexcept {
    std::lock_guard lock(guard);
    bool linked = false;
    try {
        for (auto& [key, store] : stores)
            if (store.handle == handle && !store.foreign) {
                linked = true;
                auto repeat = std::move(store.repeat);
                const bool accepted = reconcile(key, store, profile_of(key.asset), actual);
                assign(store, properties);
                if (repeat && accepted && !paid())
                    confirmed.emplace_back(View{key, store.revision}, std::move(*repeat));
            }
    } catch (...) {
        providerIndex.reset();
        failure = Block::unavailable;
        updateFailed = true;
        signals::availability(MBF_AVAILABILITY_UNAVAILABLE);
    }
    return linked;
}
void unlink(uint64_t handle) noexcept {
    std::lock_guard lock(guard);
    for (auto& [key, store] : stores)
        if (store.handle == handle) {
            store.handle = 0;
            store.linked.reset();
            store.properties.clear();
            store.cache.reset();
            store.pending.reset();
            store.repeat.reset();
            revise(key, store);
        }
}
void set_properties(uint64_t handle, const Properties& properties) noexcept {
    std::lock_guard lock(guard);
    for (auto& entry : stores) {
        auto& store = entry.second;
        if (!handle || store.handle != handle)
            continue;
        try {
            assign(store, properties);
        } catch (...) {
            // Without properties a requirement fails.
            store.properties.clear();
            store.cache.reset();
        }
    }
}
namespace {
// One saved inventory from the active and the dormant records of a building.
Inventory merged(const Inventory& active, const std::vector<Installed>& dormant, const Profile* p) {
    auto records = active.records();
    auto last = active.last_serial();
    for (auto& item : records) {
        if (!p || !item.display_name.empty())
            continue;
        // A later placeholder needs a name. The part names are printable ASCII.
        for (const auto& part : p->parts)
            if (part.id == item.id)
                for (const auto c : part.name)
                    item.display_name.push_back(static_cast<char>(c));
    }
    for (const auto& item : dormant) {
        records.push_back(item);
        last = std::max(last, item.serial);
    }
    // Keep an unknown record intact if its original group or cell cannot be identified.
    if (p)
        for (auto& item : records) {
            const auto* group = find_range(*p, item.category);
            const auto cell = saved_cell(item.settings);
            if (group && cell && *cell >= group->first && *cell < group->first + group->size &&
                item.slots <= group->first + group->size - *cell)
                item.settings = std::string(slotPrefix) + std::to_string(*cell - group->first);
        }
    // Serials give the order of installation.
    if (!dormant.empty())
        std::sort(records.begin(), records.end(),
                  [](const Installed& a, const Installed& b) { return a.serial < b.serial; });
    return Inventory(std::move(records), last);
}
Installation::SavedSlot target(const Installation& t) {
    if (t.unavailable)
        return *t.unavailable;
    const auto found = lookup(t.site.asset);
    if (found != profiles.end()) {
        const auto& p = found->second;
        if (const auto* def = p.catalog.find(t.module)) {
            const auto& group = range(p, def->category);
            if (t.slot >= group.first && t.slot < group.first + group.size &&
                def->slots <= group.first + group.size - t.slot)
                return {group.id, t.slot - group.first, def->slots};
        }
    }
    throw std::invalid_argument("Cannot save an order without a verified category and slot");
}
} // namespace
std::string capture(const Anchors& live, const Others& others,
                    const std::map<std::string, std::string>& saved, save::GridImage* sections) {
    std::lock_guard lock(guard);
    check(!blocked());
    save::Inventories output;
    for (const auto& [key, anchor] : live) {
        const auto it = stores.find(key);
        const bool current = it != stores.end() && (it->second.anchor.empty() || it->second.anchor == anchor);
        const auto& p = profile_of(key.asset);
        auto inventory =
            current ? merged(it->second.inventory, it->second.dormant, &p) : merged(p.initial, {}, &p);
        if (current && !it->second.outside.empty())
            inventory = merged(inventory, it->second.outside, &p);
        if (current && providerIndex.hasDate)
            it->second.providers.checkpoint(inventory, providerIndex.date, providerIndex.tick);
        check(output.emplace(anchor, std::move(inventory)).second);
    }
    // Buildings without a profile keep their saved records while they exist.
    for (const auto& [key, store] : stores) {
        const auto it = others.find(store.anchor);
        if (store.foreign && it != others.end() && it->second == key)
            check(output.emplace(store.anchor, merged(store.inventory, store.dormant, nullptr)).second);
    }
    const auto disk = [&](const std::string& key) -> const std::string& {
        return saved.empty() ? key : saved.at(key);
    };
    std::string rows;
    std::vector<const Installation*> kept;
    const auto select = [&](const Installation& t) {
        const auto active = live.find(t.site);
        const auto other = others.find(t.anchor);
        if (!output.contains(t.anchor) || !((active != live.end() && active->second == t.anchor) ||
                                            (other != others.end() && other->second == t.site)))
            return;
        check(t.anchor.find('\n') == std::string::npos);
        check(room_for_orders(kept.size(), 1));
        kept.push_back(&t);
    };
    // The live queue goes first, in queue order, so that it stays the live queue after a load.
    for (const auto& entry : orders)
        for (const auto& t : entry.second)
            select(t);
    for (const auto& t : parked)
        select(t);
    if (!saved.empty()) {
        save::Inventories translated;
        for (auto& [key, inventory] : output)
            check(translated.emplace(disk(key), std::move(inventory)).second);
        output.swap(translated);
    }
    auto encoded = save::encode_equipment(output);
    // Optional UI history. One byte per record in equipment file order.
    // The slot and definition checks alone decide which modules can operate.
    if (sections) {
        auto& extensions = sections->extensions;
        const auto old = extensions.find(inactiveKey);
        if (old == extensions.end() || old->second.version == 1) {
            std::map<std::string, std::set<InstanceId>> inactiveItems;
            for (const auto& [site, store] : stores) {
                if (store.dormant.empty() && store.outside.empty())
                    continue;
                if (store.anchor.empty() || (!saved.empty() && !saved.contains(store.anchor)))
                    continue;
                auto& ids = inactiveItems[disk(store.anchor)];
                for (const auto& item : store.dormant)
                    ids.insert(item.serial);
                for (const auto& item : store.outside)
                    ids.insert(item.serial);
            }
            extensions.erase(inactiveKey);
            if (!inactiveItems.empty()) {
                std::string flags;
                for (const auto& [anchor, inventory] : output) {
                    const auto found = inactiveItems.find(anchor);
                    for (const auto& item : inventory.records())
                        flags.push_back(
                            found != inactiveItems.end() && found->second.contains(item.serial) ? '1' : '0');
                }
                if (flags.find('1') != std::string::npos)
                    extensions.emplace(inactiveKey, save::OptionalSection{1, std::move(flags)});
            }
        }
    }
    std::ostringstream services;
    services.imbue(std::locale::classic());
    services << std::setprecision(17);
    size_t count{};
    for (const auto& [site, store] : stores) {
        if (store.anchor.empty() || (!saved.empty() && !saved.contains(store.anchor)) ||
            !output.contains(disk(store.anchor)))
            continue;
        for (const auto& [category, wear] : store.wear) {
            if (wear <= 0)
                continue;
            const auto* t = store.service && store.service->service == category ? &*store.service : nullptr;
            services << category << " " << wear << " " << (t ? static_cast<int>(t->phase) + 1 : 0) << " "
                     << (t ? t->type : 0) << " " << (t ? encode_recipe(t->recipe) : "-") << " "
                     << disk(store.anchor) << "\n";
            ++count;
        }
    }
    check(count <= maximum_orders * 128);
    const auto prefix = count ? "MBFM1 " + std::to_string(count) + "\n" + services.str() : std::string{};
    if (sections) {
        sections->maintenance = prefix;
        sections->orders.clear();
    }
    if (kept.empty())
        return sections ? std::move(encoded) : prefix + encoded;

    // MBFO1 stores the category, the offset in that category and the width of the ordered module.
    for (const auto* t : kept) {
        const auto cell = target(*t);
        rows += std::to_string(static_cast<unsigned>(t->phase)) + " " + std::to_string(cell.offset) + " " +
                std::to_string(t->type) + " " + t->module + " " + (t->replaces.empty() ? "-" : t->replaces) +
                " " + cell.category + " " + std::to_string(cell.width) + " " + encode_recipe(t->recipe) +
                " " + disk(t->anchor) + "\n";
    }
    auto work = "MBFO1 " + std::to_string(kept.size()) + "\n" + rows;
    if (!sections)
        return prefix + work + encoded;
    sections->orders = std::move(work);
    return encoded;
}
namespace {
struct SavedService {
    std::string category, anchor;
    double wear{};
    unsigned phase{}, type{};
    Recipe cost;
};
std::vector<SavedService> read_services(std::string_view& payload) {
    std::vector<SavedService> services;
    if (payload.starts_with("MBFM1 ")) {
        payload.remove_prefix(6);
        const auto line = [&]() {
            const auto end = payload.find('\n');
            check(end > 0 && end <= 4096);
            std::string value(payload.substr(0, end));
            payload.remove_prefix(end + 1);
            return value;
        };
        const auto header = line();
        unsigned count{};
        auto parsed = std::from_chars(header.data(), header.data() + header.size(), count);
        check(parsed.ec == std::errc{} && parsed.ptr == header.data() + header.size() && count &&
              count <= maximum_orders * 128);
        for (unsigned i = 0; i < count; ++i) {
            SavedService row;
            std::string recipe;
            std::istringstream input(line());
            input.imbue(std::locale::classic());
            check(bool(input >> row.category >> row.wear >> row.phase >> row.type >> recipe) &&
                  input.get() == ' ' && bool(std::getline(input, row.anchor)) && !row.anchor.empty() &&
                  row.phase <= 3 && row.wear > 0 && row.wear <= 1 &&
                  identifier(row.category.c_str()) == row.category);
            if (row.phase)
                row.cost = parse_recipe(recipe);
            else
                check(!row.type && recipe == "-");
            services.push_back(std::move(row));
        }
    }
    return services;
}
void restore_services(const std::vector<SavedService>& services, Stores& staged,
                      std::set<Site>& activeServices,
                      const std::map<Site, std::vector<Installation>>& restored,
                      const std::map<std::string, std::string>& remap) {
    if (services.empty())
        return;
    std::map<std::string, Site> byAnchor;
    for (const auto& [site, store] : staged)
        check(byAnchor.emplace(store.anchor, site).second);
    for (const auto& row : services) {
        auto found = byAnchor.find(remap.empty() ? row.anchor : remap.at(row.anchor));
        check(found != byAnchor.end());
        const auto& site = found->second;
        auto& store = staged.at(site);
        check(store.wear.emplace(row.category, row.wear).second);
        if (row.phase) {
            check(!store.service && !restored.contains(site));
            if (!store.foreign) {
                const auto& p = profile_of(site.asset);
                check(p.type == anyType || p.type == row.type);
                if (row.phase == 1 &&
                    (!store.inventory.occupied(row.category) || !find_range(p, row.category) ||
                     !find_range(p, row.category)->lifetime))
                    continue;
            }
            Installation t{site,
                           store.anchor,
                           0,
                           static_cast<InstallPhase>(row.phase - 1),
                           ++clockId,
                           row.type,
                           row.category,
                           row.cost,
                           {},
                           next_rank()};
            t.service = row.category;
            t.serviceWear = static_cast<float>(row.wear);
            store.service = std::make_unique<Installation>(std::move(t));
            activeServices.insert(site);
        }
    }
}
std::vector<Installation> read_orders(std::string_view& payload) {
    std::vector<Installation> rows;
    if (payload.starts_with("MBFO1 ")) {
        payload.remove_prefix(6);
        auto field = [&](char separator) {
            auto n = payload.find(separator);
            check(n > 0 && n <= 512);
            auto value = payload.substr(0, n);
            payload.remove_prefix(n + 1);
            return value;
        };
        auto number = [&](char separator) {
            auto token = field(separator);
            unsigned value{};
            auto end = token.data() + token.size();
            auto r = std::from_chars(token.data(), end, value);
            check(r.ec == std::errc{} && r.ptr == end);
            return value;
        };
        unsigned count = number('\n');
        // A building can have one order and also inactive orders.
        check(count && count <= maximum_orders);
        for (unsigned i = 0; i < count; ++i) {
            auto phase = number(' '), slot = number(' ');
            check(phase <= 2 && slot < 4096);
            auto type = number(' ');
            std::string module(field(' '));
            std::string old(field(' '));
            if (old == "-")
                old.clear();
            else
                check(identifier(old.c_str()) == old && old != module);
            std::string category(field(' '));
            const auto width = number(' ');
            check(identifier(category.c_str()) == category && slot < 128 && width && width <= 128 - slot);
            auto recipe = parse_recipe(field(' '));
            std::string anchor(field('\n'));
            check(identifier(module.c_str()) == module);
            rows.push_back(
                {{}, anchor, slot, static_cast<InstallPhase>(phase), 0, type, module, std::move(recipe)});
            rows.back().replaces = std::move(old);
            rows.back().unavailable = Installation::SavedSlot{std::move(category), slot, width};
        }
    }
    return rows;
}
} // namespace
static save::Inventories read_equipment(std::string_view payload) {
    auto result = save::decode_equipment(payload);
    for (const auto& entry : result)
        for (const auto& item : entry.second.records()) {
            const std::string_view text = item.settings;
            check(text.starts_with(slotPrefix));
            const auto offset = saved_cell(text.substr(slotPrefix.size()));
            check(offset && *offset < 128 && item.slots <= 128 - *offset);
        }
    return result;
}
void validate_sections(const save::GridImage& image) {
    std::string_view maintenance = image.maintenance, work = image.orders, links = image.connections;
    const auto equipment = read_equipment(image.equipment);
    for (const auto& row : read_services(maintenance))
        check(equipment.contains(row.anchor));
    for (const auto& row : read_orders(work))
        check(equipment.contains(row.anchor));
    (void)connections::decode(links);
    check(maintenance.empty() && work.empty() && links.empty());
}
namespace {
struct ActivityHistory {
    std::map<std::string, std::set<InstanceId>> inactive;
    bool invalid{};
    size_t count_restored(const Stores& staged) const {
        size_t count{};
        if (inactive.empty())
            return count;
        for (const auto& [site, store] : staged) {
            const auto previous = inactive.find(store.anchor);
            if (previous == inactive.end())
                continue;
            for (const auto& item : store.inventory.records())
                if (previous->second.contains(item.serial))
                    ++count;
        }
        return count;
    }
};
ActivityHistory read_activity(const save::GridImage* sections, const save::Inventories& saved,
                              const std::set<std::string>& unmatched, const auto& mapped) {
    ActivityHistory result;
    if (!sections)
        return result;
    const auto history = sections->extensions.find(inactiveKey);
    if (history == sections->extensions.end() || history->second.version != 1)
        return result;
    const auto& flags = history->second.payload;
    size_t index{};
    for (const auto& [anchor, inventory] : saved)
        for (const auto& item : inventory.records()) {
            if (index < flags.size() && flags[index] == '1' && !unmatched.contains(anchor))
                result.inactive[mapped(anchor)].insert(item.serial);
            ++index;
        }
    if (index != flags.size() || flags.find_first_not_of("01") != std::string::npos) {
        result.inactive.clear();
        result.invalid = true;
    }
    return result;
}
} // namespace
size_t restore(std::string_view payload, const Anchors& live, const Others& others,
               const std::map<std::string, std::string>& remap, const std::set<std::string>& unmatched,
               const save::GridImage* sections) {
    std::set<std::string> withheld;
    const auto mapped = [&](const std::string& anchor) -> const std::string& {
        const auto it = remap.find(anchor);
        check(remap.empty() || it != remap.end());
        return it == remap.end() ? anchor : it->second;
    };
    std::string_view maintenance, work;
    if (sections) {
        maintenance = sections->maintenance;
        work = sections->orders;
    }
    auto services = read_services(sections ? maintenance : payload);
    check(maintenance.empty());
    std::erase_if(services, [&](const SavedService& row) {
        if (!unmatched.contains(row.anchor))
            return false;
        withheld.insert(row.anchor);
        return true;
    });
    auto rows = read_orders(sections ? work : payload);
    check(work.empty());
    if (!rows.empty()) {
        std::map<std::string_view, Site> sites;
        std::map<Site, uint64_t> positions;
        for (const auto& [site, anchor] : live)
            check(sites.emplace(anchor, site).second);
        std::erase_if(rows, [&](const Installation& row) {
            if (!unmatched.contains(row.anchor))
                return false;
            withheld.insert(row.anchor);
            return true;
        });
        for (auto& row : rows) {
            const auto& anchor = row.anchor;
            const auto found = sites.find(mapped(anchor));
            const auto other = found == sites.end() ? others.find(mapped(anchor)) : others.end();
            check(found != sites.end() || other != others.end());
            const auto& site = found != sites.end() ? found->second : other->second;
            row.site = site;
            row.savedEarlier = positions[site]++;
        }
    }
    auto saved = read_equipment(payload);
    const auto history = read_activity(sections, saved, unmatched, mapped);
    for (const auto& key : withheld)
        check(saved.contains(key));
    for (const auto& key : unmatched)
        if (saved.erase(key))
            withheld.insert(key);
    if (!remap.empty()) {
        // An order must have an inventory at the original anchor. Reject a many-to-one mapping.
        for (auto& row : rows) {
            check(saved.contains(row.anchor));
            row.anchor = mapped(row.anchor);
        }
        save::Inventories renamed;
        for (auto& [anchor, inventory] : saved)
            check(renamed.emplace(mapped(anchor), std::move(inventory)).second);
        saved.swap(renamed);
    }
    std::lock_guard lock(guard);
    Stores staged;
    for (const auto& [key, anchor] : live) {
        const auto it = saved.find(anchor);
        if (it == saved.end())
            continue;
        const auto& p = profile_of(key.asset);
        if (p.capacity) {
            Store store{std::move(it->second), ++clockId, 0, {}, anchor};
            // Validate waiting orders against the full layout even if the provider is still loading.
            select_capacity(p, store, p.groups.front().size);
            staged.emplace(key, std::move(store));
            saved.erase(it);
            continue;
        }
        const auto& records = it->second.records();
        Inventory validation;
        std::vector<Installed> active, dormant;
        for (auto item : records) {
            const auto* def = p.catalog.find(item.id);
            const auto cell = resolve_cell(p, item);
            if (def && def->category == item.category && def->slots == item.slots && cell &&
                add(p, validation, item.id, *cell)) {
                item.settings = std::to_string(*cell);
                active.push_back(std::move(item));
            } else
                dormant.push_back(std::move(item));
        }
        // A later expansion can unlock an earlier saved module. Each successful pass
        // removes at least one record. Missing supports stay dormant with their original offsets.
        if (p.expandable) {
            while (std::erase_if(dormant, [&](const Installed& item) {
                const auto* def = p.catalog.find(item.id);
                const auto cell = resolve_cell(p, item);
                if (!def || def->category != item.category || def->slots != item.slots || !cell ||
                    !add(p, validation, item.id, *cell))
                    return false;
                active.push_back(item);
                active.back().settings = std::to_string(*cell);
                return true;
            })) {
            }
        }
        Store store{Inventory(std::move(active), it->second.last_serial()), ++clockId, 0, {}, anchor};
        store.dormant = std::move(dormant);
        staged.emplace(key, std::move(store));
        saved.erase(it);
    }
    for (const auto& [anchor, key] : others) {
        const auto it = saved.find(anchor);
        if (it == saved.end())
            continue;
        Store store{Inventory({}, it->second.last_serial()), ++clockId, 0, {}, anchor};
        store.dormant = it->second.records();
        store.foreign = true;
        check(staged.emplace(key, std::move(store)).second);
        saved.erase(it);
    }
    if (!saved.empty()) {
        const auto& expected = saved.begin()->first;
        const auto prefix = expected.substr(0, expected.find('|')) + "|";
        const std::string* candidate{};
        for (const auto& entry : live) {
            if (!entry.second.starts_with(prefix))
                continue;
            candidate = &entry.second;
            break;
        }
        throw std::invalid_argument("Unmatched building. Saved=" + expected.substr(0, 256) +
                                    " liveExample=" + (candidate ? candidate->substr(0, 256) : "none"));
    }
    std::map<Site, std::vector<Installation>> restored;
    std::vector<Installation> waiting, lost;
    const bool available = construction && canInstall;
    // At most one row of a building becomes the started order. Queued rows follow in file order.
    for (const auto phase : {InstallPhase::active, InstallPhase::complete, InstallPhase::queued}) {
        for (auto t : rows) {
            if (t.phase != phase)
                continue;
            check(staged.contains(t.site) && staged.at(t.site).anchor == t.anchor);
            const auto& store = staged.at(t.site);
            Profile* p = store.foreign ? nullptr : &profile_of(t.site.asset);
            const Part* part{};
            if (p) {
                check(accepts(*p, t.site.asset, t.type));
                part = find_part(*p, t.module);
            }
            // A paid order must never change category, width or target on a profile update.
            if (part && t.unavailable) {
                const auto& targetSlot = *t.unavailable;
                const auto* def = p->catalog.find(t.module);
                const auto* group = find_range(*p, targetSlot.category);
                if (!group || !def || def->category != targetSlot.category ||
                    def->slots != targetSlot.width || targetSlot.offset + targetSlot.width > group->size)
                    part = nullptr;
                else
                    t.slot = group->first + targetSlot.offset;
            }
            const auto queue = restored.find(t.site);
            const bool free = available && (phase == InstallPhase::queued || queue == restored.end());
            std::optional<unsigned> cell;
            if (part && free) {
                auto trial = store.inventory;
                if (queue != restored.end())
                    for (const auto& other : queue->second)
                        forecast(*p, trial, store.dormant, other);
                const auto* old = t.replaces.empty() ? nullptr : record_at(trial, t.slot, t.replaces);
                if (t.unavailable) {
                    // A returning module can occupy the space for a wider replacement.
                    auto exact = trial;
                    if (t.replaces.empty() ? add(*p, exact, t.module, t.slot)
                                           : exchange(*p, exact, t.replaces, t.module, t.slot))
                        t.unavailable.reset();
                    else
                        part = nullptr;
                }
                if (part && (phase != InstallPhase::queued ||
                             trial
                                 .preview(p->slots, p->choices, store.properties, t.module,
                                          old ? old->serial : 0, CheckMode::savedEquipment)
                                 .allowed())) {
                    // A replacement keeps its cell. A started one always stays.
                    if (!t.replaces.empty()) {
                        if (phase != InstallPhase::queued || exchanged(*p, store.properties, trial, t))
                            cell = t.slot;
                    } else if (!missing(trial, *part))
                        cell = place(*p, trial, store.dormant, t.module, t.slot);
                }
            }
            t.generation = ++clockId;
            t.rank = next_rank();
            if (cell)
                t.slot = *cell;
            if (phase == InstallPhase::queued) {
                // Nothing is paid. Drop an order that cannot start.
                if (cell)
                    restored[t.site].push_back(std::move(t));
                else
                    lost.push_back(std::move(t));
            } else if (free && (phase == InstallPhase::active || part)) {
                // An active order stays live, so that the native completion is recognized.
                restored[t.site].push_back(std::move(t));
            } else {
                waiting.push_back(std::move(t));
            }
        }
    }
    std::set<Site> activeServices;
    restore_services(services, staged, activeServices, restored, remap);
    historyInvalid = history.invalid;
    reactivated = history.count_restored(staged);
    orders.swap(restored);
    parked.swap(waiting);
    dropped.swap(lost);
    providerIndex.reset();
    siteLookup.clear();
    stores.swap(staged);
    serviceSites.swap(activeServices);
    for (auto& entry : stores)
        siteLookup.remember(entry);
    queryIndex.rebuild();
    confirmed.clear();
    failure = withheld.empty() ? Block::none : Block::recovery;
    return withheld.size();
}
bool has_initial_modules(std::string_view asset, uint32_t type) {
    std::lock_guard lock(guard);
    const auto it = lookup(asset);
    return it != profiles.end() && (it->second.initialRequests & queries::initial) &&
           accepts(it->second, asset, type);
}
void init_provider_site(const Site& site, uint32_t type, std::string_view anchor) {
    std::lock_guard lock(guard);
    const auto it = lookup(site.asset);
    if (blocked() || it == profiles.end() || it->second.request || it->second.initial.records().empty() ||
        !std::isfinite(site.x) || !std::isfinite(site.z) || anchor.empty() ||
        !accepts(it->second, site.asset, type))
        return;
    if (const auto previous = stores.find(site); previous != stores.end()) {
        auto& store = previous->second;
        if (store.foreign || store.handle || store.anchor == anchor)
            return;
        if (!store.anchor.empty()) {
            // A second live site at identical coordinates is ambiguous. Never take its inventory.
            if (!currentAnchor || currentAnchor(store.anchor))
                return;
            orders.erase(site);
            serviceSites.erase(site);
            providerIndex.forget(store);
            queryIndex.update(store, 0);
            siteLookup.forget(site);
            stores.erase(previous);
        }
    }
    auto& store = ensure(site, it->second, anchor);
    bind_anchor(site, store, anchor);
    refresh_capacity(it->second, site, store);
}
void update_providers(double date) noexcept {
    std::lock_guard lock(guard);
    if (!std::isfinite(date) || blocked() || !providers::enabled())
        return;
    if (providerIndex.hasDate) {
        if (!providerIndex.rebuild && !providerIndex.pending && providerIndex.date == date)
            return;
        if (date < providerIndex.date)
            providerIndex.reset();
    }
    try {
        providerIndex.begin(date);
        auto& work = providerIndex.work;
        for (size_t i = 0; i < work.size();) {
            auto& entry = *work[i];
            const auto& site = entry.first;
            auto& store = entry.second;
            try {
                const auto profile = lookup(site.asset);
                if (store.foreign || store.handle || store.destructionReported || store.anchor.empty() ||
                    (currentAnchor && !currentAnchor(store.anchor)) || profile == profiles.end() ||
                    profile->second.request) {
                    store.providers.reset();
                } else {
                    const auto& p = profile->second;
                    if (!store.providers.delivery(store.revision)) {
                        store.cache.reset();
                        ++providerIndex.sequence;
                    }
                    store.providers.update(site.asset, site.x, site.z, store.anchor, store.revision, p.slots,
                                           p.choices, store.inventory, store.properties, date,
                                           providers::Step{providerIndex.tick, providerIndex.sequence});
                }
            } catch (...) {
                store.providers.reset();
            }
            if (providerIndex.reschedule(entry))
                ++i;
        }
    } catch (...) {
        providerIndex.rebuild = true;
        updateFailed = true;
    }
}
static void check_store_lifetime(const Site& key, Store& store, bool notify) {
    // A retired building can be the last one with an effect, even without event listeners.
    if ((!notify && !store.requests && !store.providers.bound()) || store.destructionReported ||
        store.anchor.empty() || currentAnchor(store.anchor))
        return;
    providerIndex.forget(store);
    store.providers.reset();
    if (notify) {
        auto p = lookup(key.asset);
        signals::emit(
            signals::site(key, store.anchor, store.revision, p == profiles.end() ? 0 : p->second.type),
            MBF_EVENT_INVENTORY_DESTROYED);
    }
    store.destructionReported = true;
    queryIndex.update(store, 0);
}
void check_lifetime(const Site& site) {
    std::lock_guard lock(guard);
    const auto it = stores.find(site);
    if (currentAnchor && it != stores.end())
        check_store_lifetime(it->first, it->second, signals::listening());
}
void check_lifetimes() {
    std::lock_guard lock(guard);
    if (!currentAnchor)
        return;
    const bool notify = signals::listening();
    for (auto& [key, store] : stores)
        check_store_lifetime(key, store, notify);
}
void ready() {
    std::lock_guard lock(guard);
    signals::availability(failure == Block::recovery ? MBF_AVAILABILITY_READ_ONLY : MBF_AVAILABILITY_WORKING,
                          failure == Block::recovery ? MBF_CAUSE_RECOVERY : MBF_CAUSE_RESTORE);
    if (!signals::listening())
        return;
    for (auto& [key, store] : stores) {
        auto p = lookup(key.asset);
        auto e = signals::site(key, store.anchor, store.revision, p == profiles.end() ? 0 : p->second.type);
        e.reason = MBF_CAUSE_RESTORE;
        signals::emit(e, MBF_EVENT_INVENTORY_RESTORED);
    }
    auto e = signals::panel(0, 0, 0);
    e.reason = MBF_CAUSE_RESTORE;
    signals::emit(e, MBF_EVENT_INVENTORY_READY);
}
void read_only() {
    connections::clear();
    std::lock_guard lock(guard);
    providerIndex.reset();
    failure = Block::recovery;
    signals::availability(MBF_AVAILABILITY_READ_ONLY, MBF_CAUSE_RECOVERY);
    confirmed.clear();
}
Inactive inactive() {
    std::lock_guard lock(guard);
    const auto registry = registered_catalog();
    Inactive result;
    std::set<std::string, std::less<>> owners;
    const auto owner = [&](const std::string& id) {
        if (!registry.find(id))
            owners.insert(id.substr(0, id.find(':')));
    };
    for (const auto& entry : stores) {
        const auto& dormant = entry.second.dormant;
        const auto outside = entry.second.outside.size();
        result.outside += outside;
        result.modules += dormant.size() + outside;
        result.buildings += dormant.empty() && !outside ? 0u : 1u;
        for (const auto& item : dormant) {
            if (registry.find(item.id))
                ++result.incompatible;
            else
                ++result.missing;
            owner(item.id);
        }
    }
    result.orders = parked.size();
    result.droppedOrders = dropped.size();
    result.reactivated = reactivated;
    result.historyInvalid = historyInvalid;
    for (const auto& t : parked)
        owner(t.module);
    for (const auto& name : owners) {
        if (result.owners.size() + name.size() > 200) {
            result.owners += " ...";
            break;
        }
        result.owners += (result.owners.empty() ? "" : " ") + name;
    }
    return result;
}
void set_anchor_check(bool (*current)(std::string_view)) {
    std::lock_guard lock(guard);
    currentAnchor = current;
    providerIndex.rebuild = true;
}
bool usable() {
    std::lock_guard lock(guard);
    return !blocked();
}
bool update_failed() {
    std::lock_guard lock(guard);
    return updateFailed;
}
void clear(Block reason) {
    connections::clear();
    std::lock_guard lock(guard);
    if (signals::listening())
        for (auto& [key, store] : stores) {
            if (store.destructionReported)
                continue;
            auto p = lookup(key.asset);
            signals::emit(
                signals::site(key, store.anchor, store.revision, p == profiles.end() ? 0 : p->second.type),
                MBF_EVENT_INVENTORY_DESTROYED);
        }
    if (!stores.empty() || failure == Block::none)
        signals::reset();
    signals::availability(reason == Block::none ? MBF_AVAILABILITY_WORKING : MBF_AVAILABILITY_UNAVAILABLE);
    providerIndex.reset();
    siteLookup.clear();
    stores.clear();
    serviceSites.clear();
    for (auto& entry : profiles)
        entry.second.snapshots.clear();
    queryIndex.rebuild();
    confirmed.clear();
    orders.clear();
    parked.clear();
    dropped.clear();
    historyInvalid = false;
    updateFailed = false;
    reactivated = 0;
    failure = reason;
    resources::forget();
}
} // namespace mbf::grid
