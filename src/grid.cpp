#include "grid.hpp"
#include "building_modules.hpp"
#include "connection_orders.hpp"
#include "effects.hpp"
#include "equipment.hpp"
#include "identifier.hpp"
#include "mirrored_asset.hpp"
#include "resource_requests.hpp"
#include "save_codec.hpp"
#include <algorithm>
#include <atomic>
#include <bitset>
#include <charconv>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <memory>
#include <mutex>
#include <set>
#include <stdexcept>

namespace mbf::grid {
namespace {
// Limit for the order rows of a saved file.
constexpr unsigned maximum_orders = 100'000;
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
};
struct Profile {
    uint32_t type{};
    SlotProfile slots;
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
    bool explicitBills{};
    // Data of configureReplacement. A bill is for one pair of old and new module.
    bool replacementConfigured{};
    MbfGridReplace replace{};
    std::map<std::pair<std::string, std::string>, Recipe> bills{};
    // Cache of the value for the initial inventory.
    bool initialKnown{};
    std::optional<Production> initialProduction{};
};
struct Repeat {
    std::string id;
    unsigned slot, count;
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
};
std::mutex guard;
std::vector<std::pair<View, Repeat>> confirmed;
std::map<std::string, Profile, std::less<>> profiles;
// A mirrored building uses the profile of its base asset. An explicit mirrored profile has priority.
// Registration and duplicate checks use the exact name.
auto lookup(std::string_view asset) {
    const auto it = profiles.find(asset);
    return it != profiles.end() ? it : profiles.find(base_asset(asset));
}
Profile& profile_of(std::string_view asset) {
    const auto it = lookup(asset);
    if (it == profiles.end())
        throw std::out_of_range("No module profile");
    return it->second;
}
std::map<Site, Store> stores;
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
// The queue of each building, in queue order. A started order is first. A list is never empty.
std::map<Site, std::vector<Installation>> orders;
std::vector<Installation> dropped;
std::atomic<uint64_t> ranks{};
// Saved orders that cannot run now.
std::vector<Installation> parked;
// Startup bindings. A world change keeps them.
std::map<std::string, RepairRule, std::less<>> wearRules;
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
// The grid uses absolute cells in memory. New saves use a zero-based offset in the
// saved category. Unmarked settings are absolute cells from older saves.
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
    if (p.capacity)
        select_capacity(p, store, capacity_at(p, site));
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
        store.revision = ++clockId;
    }
}
bool fits(const Inventory& inv, const Range& g, unsigned cell, unsigned slots) {
    if (cell < g.first || cell >= g.first + g.size || slots > g.first + g.size - cell)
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
// Puts 'id' in the place of 'old', which starts at this cell. The first cell does not change.
bool exchange(const Profile& p, Inventory& inv, std::string_view old, const std::string& id, unsigned cell) {
    const auto* item = record_at(inv, cell, old);
    const auto* def = p.catalog.find(id);
    if (!item || !def || item->id == id || def->category != item->category)
        return false;
    const auto serial = item->serial;
    auto rest = inv;
    if (!rest.remove(serial) || !fits(rest, range(p, def->category), cell, def->slots) ||
        !inv.install(p.slots, p.catalog, {}, id, serial).allowed())
        return false;
    auto items = inv.records();
    for (auto& record : items)
        if (record.serial == inv.last_serial())
            record.settings = std::to_string(cell);
    inv = Inventory(std::move(items), inv.last_serial());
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
void load_recipe(Part& item) {
    item.reason.clear();
    item.requirements.clear();
    item.recipe = {};
    try {
        item.recipe = parse_recipe(readRecipe ? readRecipe(item.id.c_str()) : std::string(defaultRecipe));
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
uint32_t configureParts(const MbfBuildingProfile* spec, const MbfGridPart* opts, uint32_t count,
                        MbfGridRequest request, const MbfInstallation* info, const MbfConstructionBill* bills,
                        double baseProduction = 1, MbfCapacityQuery capacity = nullptr,
                        MbfEquipmentFit accepts = nullptr, MbfCostPermille costPermille = nullptr) noexcept {
    try {
        if (!spec || spec->structSize < sizeof(*spec) || !spec->asset || !*spec->asset || !spec->groups ||
            !opts || !count || count > 128 || !spec->groupCount || spec->groupCount > 32)
            return MBF_INVALID;
        if (!std::isfinite(baseProduction) || baseProduction < 0 || baseProduction > 1)
            return MBF_INVALID;
        Profile p;
        p.type = spec->type;
        p.baseProduction = baseProduction;
        p.capacity = capacity;
        p.accepts = accepts;
        p.costPermille = costPermille;
        check(!costPermille || (capacity && accepts));
        if (capacity)
            check(spec->groupCount == 1 && !spec->groups[0].initialCount);
        p.request = request;
        unsigned offset = 0;
        for (uint32_t i = 0; i < spec->groupCount; ++i) {
            const auto& g = spec->groups[i];
            const std::string category(identifier(g.category));
            check(!category.empty() && g.capacity <= 128 && g.initialCount <= g.capacity &&
                  p.slots.define(category.substr(0, category.find(':')), category, {g.capacity}));
            p.groups.push_back({category, label(g.label, 32), offset, g.capacity});
            offset += g.capacity;
        }
        const auto registry = registered_catalog();
        for (uint32_t i = 0; i < count; ++i) {
            const auto& opt = opts[i];
            check(!identifier(opt.id).empty());
            const auto* part = equipment_service().findEquipment(opt.id);
            check(part && opt.limit && p.slots.find(part->category) && (!capacity || part->slots == 1));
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
            if (!pixels || strnlen(pixels, 121) != 120 ||
                !std::all_of(pixels, pixels + 120, [](char c) { return c == '.' || (c >= '0' && c <= '9'); }))
                pixels = fallback;
            Part item{opt.id, label(opt.name, 36), label(opt.details, 60), pixels};
            item.slots = part->slots;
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
                item.recipe = recipe_from_api(bills[i]);
                item.requirements = describe(item.recipe);
            }
            p.parts.push_back(std::move(item));
        }
        for (uint32_t i = 0; i < spec->groupCount; ++i) {
            const auto& g = spec->groups[i];
            for (uint32_t j = 0; j < g.initialCount; ++j) {
                check(g.initialEquipment && add(p, p.initial, g.initialEquipment,
                                                p.groups[i].first + p.initial.occupied(g.category)));
            }
        }
        p.explicitBills = bills != nullptr;
        const auto status = building_service().registerProfile(spec);
        if (status != MBF_OK)
            return status;
        std::lock_guard lock(guard);
        if (!p.explicitBills)
            for (auto& part : p.parts)
                load_recipe(part);
        if (prepareRemoval)
            for (auto& part : p.parts)
                prepareRemoval(part);
        for (const auto& part : profiles.emplace(spec->asset, std::move(p)).first->second.parts)
            resources::request(part.recipe);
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
        if (blocked())
            return MBF_STALE;
        const auto found = lookup(asset);
        if (found == profiles.end())
            return MBF_NOT_FOUND;
        const auto& p = found->second;
        if (p.parts.size() != count)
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
        // A profile has at most 128 modules.
        if (billCount > 128 * 127 || (billCount && !bills))
            return MBF_INVALID;
        std::map<std::pair<std::string, std::string>, Recipe> staged;
        for (uint32_t i = 0; i < billCount; ++i) {
            const auto& bill = bills[i];
            const std::string old(identifier(bill.oldId)), id(identifier(bill.newId));
            const auto* from = p.catalog.find(old);
            const auto* to = p.catalog.find(id);
            if (!from || !to || from == to || from->category != to->category)
                return MBF_INVALID;
            const MbfConstructionBill values{bill.newId, bill.workdays, bill.materialCount, bill.materials};
            if (!staged.emplace(std::pair{old, id}, recipe_from_api(values)).second)
                return MBF_INVALID;
        }
        p.bills.swap(staged);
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
Store& ensure(const Site& site, const Profile& p) {
    auto [it, created] = stores.try_emplace(site);
    // A supported building at the site of a building without a profile is a different building.
    if (created || it->second.foreign) {
        if (!created) {
            orders.erase(site);
            it->second = {};
        }
        it->second.inventory = p.initial;
        it->second.revision = ++clockId;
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
    store.inventory = std::move(next);
    store.pending.reset();
    if (accepted && reserved(site) && orders.at(site).front().phase == InstallPhase::complete)
        erase_order(site, orders.at(site).front().generation);
    prune(site, store, passed);
    store.revision = ++clockId;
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
    const auto factors = production_factors(catalog, {active_equipment(inventory, p.slots, catalog, {}), {}},
                                            p.baseProduction);
    if (!factors)
        return std::nullopt;
    return Production{factors->amount, factors->electricity};
}
} // namespace
uint32_t configure_package(const MbfBuildingProfile* spec, const MbfGridPart* parts, uint32_t count,
                           const MbfInstallation* info, const MbfConstructionBill* bills,
                           double baseProduction, MbfCapacityQuery capacity, MbfEquipmentFit accepts,
                           MbfCostPermille costPermille) noexcept {
    return configureParts(spec, parts, count, nullptr, info, bills, baseProduction, capacity, accepts,
                          costPermille);
}
const MbfGridApi& service() noexcept {
    static constexpr MbfReplacementApi api{{{{sizeof(MbfReplacementApi), MBF_GRID_VERSION, configure, counts},
                                             MBF_INSTALLER_VERSION,
                                             configureImpl},
                                            MBF_CONSTRUCTION_VERSION,
                                            configureConstruction},
                                           MBF_REPLACEMENT_VERSION,
                                           configureReplacement};
    return api.construction.installer.grid;
}
std::optional<Production> production(const Site& site, uint32_t type, std::string_view anchor) noexcept {
    try {
        std::lock_guard lock(guard);
        const auto found = lookup(site.asset);
        if (found == profiles.end() || (blocked() && found->second.baseProduction == 1) ||
            !accepts(found->second, site.asset, type))
            return std::nullopt;
        auto& p = found->second;
        // Without module data, a building must not get more than its base.
        if (blocked())
            return Production{p.baseProduction, p.baseProduction};
        // The same choice as capture(). A store of another building does not count.
        const auto it = stores.find(site);
        auto* store = it != stores.end() && (it->second.anchor.empty() || it->second.anchor == anchor)
                          ? &it->second
                          : nullptr;
        // A consumer simulation owns a linked inventory. Use only its set value.
        if (store && store->handle)
            return store->linked;
        if (p.request)
            return std::nullopt;
        if (!store) {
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
void set_production(uint64_t handle, const Production* value) noexcept {
    // clang-tidy 16 stops on an optional that depends on a pointer test.
    const Production next = value ? *value : Production{};
    const bool present = value != nullptr;
    std::lock_guard lock(guard);
    for (auto& entry : stores) {
        auto& store = entry.second;
        if (handle && store.handle == handle)
            store.linked = present ? std::optional(next) : std::nullopt;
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
        for (const auto& part : profile.parts) {
            auto& module = result.at(part.id);
            if (module.buildings.empty())
                module.name = part.name;
            const auto& def = *profile.choices.find(part.id);
            const auto& group = range(profile, def.category);
            auto& use = module.buildings[asset];
            use = {group.name, group.size, std::min(def.rules.limit, group.size / def.slots), part};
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
    auto& store = ensure(site, p);
    if (!anchor.empty()) {
        if (!store.anchor.empty() && store.anchor != anchor) {
            if (store.handle)
                return {};
            orders.erase(site);
            store = Store{p.initial, ++clockId};
        }
        store.anchor = anchor;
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
    if (blocked())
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
        for (unsigned i = g.first; i < g.first + std::min(g.size, store.available); ++i) {
            Cell cell{i, 0, {}, {}};
            for (const auto& item : inv.records()) {
                const auto n = position(item);
                if (i < n || i >= n + item.slots)
                    continue;
                cell.serial = item.serial;
                for (const auto& part : p.parts)
                    if (part.id == item.id)
                        cell.installed = std::make_shared<Part>(part);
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
            group.cells.push_back(std::move(cell));
        }
        result.groups.push_back(std::move(group));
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
// 'commit' false only checks the bin. An unknown old module of a replacement has no waste.
bool settle_removal(const Site& site, const Profile& profile, const Store& store, const std::string& id,
                    bool replacement = false, bool commit = true) {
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
        if (!blocked() && settle_removal(site, profile_of(site.asset), store, id, replacement))
            return true;
        store.pending.reset();
        store.revision = ++clockId;
        return false;
    }
    return true;
}
void set_recipe_reader(ReadRecipe reader) {
    std::lock_guard lock(guard);
    readRecipe = reader;
    for (auto& entry : profiles)
        if (!entry.second.explicitBills)
            for (auto& part : entry.second.parts) {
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
        entry.second.repeat.reset();
        entry.second.cache.reset();
        entry.second.revision = ++clockId;
    }
}
uint32_t bind_wear(std::string_view id, double share, WearSource source) {
    std::lock_guard lock(guard);
    const RepairRule rule{source, share};
    const auto [it, added] = wearRules.try_emplace(std::string(id), rule);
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
            for (const auto& type : transformer::types)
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
    if (blocked() || !matches(ticket))
        return false;
    if (!(ticket.phase == InstallPhase::queued && phase == InstallPhase::active) &&
        !(ticket.phase == InstallPhase::active && phase == InstallPhase::complete))
        return false;
    if (phase == InstallPhase::active && !stores.at(ticket.site).foreign && !order_fits(ticket))
        return false;
    // Only the head of the two stores can start.
    if (phase == InstallPhase::active)
        for (const auto& other : connections::queued(ticket.site))
            if (before(other, ticket))
                return false;
    orders.at(ticket.site).front().phase = phase;
    stores.at(ticket.site).cache.reset();
    return true;
}
bool abandon(const Installation& ticket) {
    std::lock_guard lock(guard);
    if (!find_order(ticket))
        return false;
    auto& store = stores.at(ticket.site);
    store.revision = ++clockId;
    const auto found = lookup(ticket.site.asset);
    const auto passed = found == profiles.end() || store.foreign ? std::set<uint64_t>{}
                                                                 : lawful(ticket.site, found->second, store);
    // The ticket can be a reference into the queue.
    const auto site = ticket.site;
    erase_order(site, ticket.generation);
    prune(site, store, passed);
    return true;
}
bool cancel(const Site& site, uint64_t generation) {
    std::unique_ptr<Installation> found;
    {
        std::lock_guard lock(guard);
        const auto it = orders.find(site);
        if (blocked() || it == orders.end())
            return false;
        for (const auto& t : it->second)
            if (t.generation == generation && t.phase == InstallPhase::queued)
                found = std::make_unique<Installation>(t);
    }
    return found && abandon(*found);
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
    const auto end = std::min(store.available, group.first + group.size);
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
    if (store.revision != v.revision || !part || !accepted_at(p, v.site, id) ||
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
    queue.insert(queue.end(), std::make_move_iterator(batch.begin()), std::make_move_iterator(batch.end()));
    store.revision = ++clockId;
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
                    std::erase_if(store.dormant,
                                  [&](const Installed& saved) { return saved.serial == serial; });
                    store.revision = ++clockId;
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
                erase_order(v.site, parked.back().generation);
                prune(v.site, store, passed);
                store.revision = ++clockId;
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
    if (store.handle) {
        const bool swap = !previous.empty();
        const auto request = profile.request;
        const auto replacement = profile.replace;
        if (swap ? !replacement : !request)
            return false;
        // A consumer stops its simulation if a change fails. Check the bin first.
        if (swap && !settle_removal(v.site, profile, store, previous, true, false))
            return false;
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
    if (install.empty() && !settle_removal(v.site, profile, store, id))
        return false;
    // The old module goes to the bin one time, at the exchange. A full bin keeps all as it is.
    if (!previous.empty() && !settle_removal(v.site, profile, store, previous, true))
        return false;
    // A replacement order that did not exchange can change the room of the later orders.
    const auto passed = moved ? lawful(v.site, profile, store) : std::set<uint64_t>{};
    store.inventory = std::move(next);
    if (ticket)
        erase_order(v.site, ticket->generation);
    if (moved)
        prune(v.site, store, passed);
    store.revision = ++clockId;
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
            const auto site = parked.back().site;
            const auto generation = parked.back().generation;
            const auto passed = store.foreign || blocked() ? std::set<uint64_t>{}
                                                           : lawful(site, profile_of(site.asset), store);
            erase_order(site, generation);
            prune(site, store, passed);
            store.revision = ++clockId;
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
    auto& store = ensure(site, it->second);
    store.repeat.reset();
    reconcile(site, store, it->second, actual);
    if (store.handle != handle)
        store.linked.reset();
    store.handle = handle;
    assign(store, properties);
    return MBF_OK;
}
void sync(uint64_t handle, const Inventory& actual, const Properties& properties) noexcept {
    std::lock_guard lock(guard);
    try {
        for (auto& [key, store] : stores)
            if (store.handle == handle && !store.foreign) {
                auto repeat = std::move(store.repeat);
                const bool accepted = reconcile(key, store, profile_of(key.asset), actual);
                assign(store, properties);
                if (repeat && accepted && !paid())
                    confirmed.emplace_back(View{key, store.revision}, std::move(*repeat));
            }
    } catch (...) {
        failure = Block::unavailable;
    }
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
            store.revision = ++clockId;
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
    // No reliable mapping for this legacy order. Retain the absolute cell.
    return {"-", t.slot, 0};
}
} // namespace
std::string capture(const Anchors& live, const Others& others,
                    const std::map<std::string, std::string>& saved) {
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
    if (kept.empty())
        return encoded;
    // MBFI4 stores the category, the offset in that category and the width of the ordered module.
    for (const auto* t : kept) {
        const auto cell = target(*t);
        rows += std::to_string(static_cast<unsigned>(t->phase)) + " " + std::to_string(cell.offset) + " " +
                std::to_string(t->type) + " " + t->module + " " + (t->replaces.empty() ? "-" : t->replaces) +
                " " + cell.category + " " + std::to_string(cell.width) + " " + encode_recipe(t->recipe) +
                " " + disk(t->anchor) + "\n";
    }
    return "MBFI4 " + std::to_string(kept.size()) + "\n" + rows + encoded;
}
void restore(std::string_view payload, const Anchors& live, const Others& others,
             const std::map<std::string, std::string>& remap) {
    const auto mapped = [&](const std::string& anchor) -> const std::string& {
        const auto it = remap.find(anchor);
        check(remap.empty() || it != remap.end());
        return it == remap.end() ? anchor : it->second;
    };
    std::vector<Installation> rows;
    const bool legacy = payload.starts_with("MBFI1 ");
    const bool relative = payload.starts_with("MBFI4 ");
    const bool replacing = relative || payload.starts_with("MBFI3 ");
    if (legacy || replacing || payload.starts_with("MBFI2 ")) {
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
        unsigned count = legacy ? 1u : number('\n');
        // A building can have one order and also inactive orders.
        check(count && count <= maximum_orders);
        std::map<std::string_view, Site> sites;
        std::map<Site, uint64_t> positions;
        for (const auto& [site, anchor] : live)
            check(sites.emplace(anchor, site).second);
        for (unsigned i = 0; i < count; ++i) {
            auto phase = number(' '), slot = number(' ');
            check(phase <= 2 && slot < 4096);
            auto type = legacy ? 70u : number(' ');
            std::string module(legacy ? "heating:plant.temperature_control" : field(' '));
            std::string old(replacing ? field(' ') : "-");
            if (old == "-")
                old.clear();
            else
                check(identifier(old.c_str()) == old && old != module);
            std::optional<Installation::SavedSlot> targetSlot;
            if (relative) {
                std::string category(field(' '));
                const auto width = number(' ');
                if (category == "-")
                    check(!width);
                else {
                    check(identifier(category.c_str()) == category && slot < 128 && width &&
                          width <= 128 - slot);
                    targetSlot = Installation::SavedSlot{std::move(category), slot, width};
                }
            }
            auto recipe = parse_recipe(legacy ? "workdays:2,steel:0.2" : field(' '));
            std::string anchor(field('\n'));
            check(identifier(module.c_str()) == module);
            const auto found = sites.find(mapped(anchor));
            const auto other = found == sites.end() ? others.find(mapped(anchor)) : others.end();
            check(found != sites.end() || other != others.end());
            const auto& site = found != sites.end() ? found->second : other->second;
            check(!legacy || base_asset(site.asset) == "heating_plant_small");
            rows.push_back(
                {site, anchor, slot, static_cast<InstallPhase>(phase), 0, type, module, std::move(recipe)});
            rows.back().replaces = std::move(old);
            rows.back().unavailable = std::move(targetSlot);
            rows.back().savedEarlier = positions[site]++;
        }
    }
    auto saved = save::decode_equipment(payload);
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
    std::map<Site, Store> staged;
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
        std::vector<std::optional<unsigned>> cells(records.size());
        std::vector<Installed> unknown;
        const auto known = [&](const Installed& item) {
            const auto* def = p.catalog.find(item.id);
            return def && def->category == item.category && def->slots == item.slots;
        };
        // First the records that keep their saved cells.
        for (size_t i = 0; i < records.size(); ++i) {
            if (!known(records[i]))
                unknown.push_back(records[i]);
            else if (const auto cell = resolve_cell(p, records[i]);
                     cell && add(p, validation, records[i].id, *cell))
                cells[i] = cell;
        }
        // Only a legacy absolute cell can move. A missing relative slot stays dormant.
        std::vector<Installed> active, dormant;
        for (size_t i = 0; i < records.size(); ++i) {
            auto item = records[i];
            if (!cells[i] && !item.settings.starts_with(slotPrefix) && known(item))
                cells[i] = place(p, validation, unknown, item.id);
            if (cells[i])
                item.settings = std::to_string(*cells[i]);
            (cells[i] ? active : dormant).push_back(std::move(item));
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
                    // Check the whole target before any legacy fallback can choose a free cell.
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
    orders.swap(restored);
    parked.swap(waiting);
    dropped.swap(lost);
    stores.swap(staged);
    confirmed.clear();
    failure = Block::none;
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
        result.modules += dormant.size();
        result.buildings += dormant.empty() ? 0u : 1u;
        for (const auto& item : dormant)
            owner(item.id);
    }
    result.orders = parked.size();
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
}
bool usable() {
    std::lock_guard lock(guard);
    return !blocked();
}
void clear(Block reason) {
    connections::clear();
    std::lock_guard lock(guard);
    stores.clear();
    confirmed.clear();
    orders.clear();
    parked.clear();
    dropped.clear();
    failure = reason;
    resources::forget();
}
} // namespace mbf::grid
