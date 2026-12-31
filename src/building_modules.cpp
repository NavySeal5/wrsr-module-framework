#include "building_modules.hpp"
#include "equipment.hpp"
#include "equipment_panel.hpp"
#include "grid.hpp"
#include "identifier.hpp"
#include "inventory_service.hpp"
#include "mirrored_asset.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>
#include <sstream>

namespace mbf {
namespace {
struct Link {
    std::string asset;
    double x, z;
    std::shared_ptr<const ModuleRows> rows;
};
struct Profile {
    uint32_t type{}, generation{};
    std::vector<std::pair<std::string, std::wstring>> labels;
    std::shared_ptr<const ModuleRows> defaults;
    std::map<uint64_t, Link> links;
};
std::mutex guard;
std::map<std::string, Profile, std::less<>> profiles;

// A mirrored building uses the profile of its base asset. An explicit mirrored profile has priority.
// Registration and duplicate checks use the exact name.
auto lookup(std::string_view asset) {
    const auto it = profiles.find(asset);
    return it != profiles.end() ? it : profiles.find(base_asset(asset));
}

std::wstring title(std::string id) {
    id.erase(0, id.find_last_of(":.") + 1);
    std::replace(id.begin(), id.end(), '_', ' ');
    if (!id.empty() && id.front() >= 'a' && id.front() <= 'z')
        id.front() = static_cast<char>(id.front() - 'a' + 'A');
    return {id.begin(), id.end()};
}

std::shared_ptr<const ModuleRows> describe(const Profile& profile, const EquipmentPanel& panel, bool live) {
    auto result = std::make_shared<ModuleRows>();
    result->live = live;
    if (!live)
        result->lines.emplace_back(L"Default layout (no live inventory)");
    const auto view = panel.view();
    if (view.groups.size() != profile.labels.size())
        return {};
    for (const auto& [category, label] : profile.labels) {
        const auto group = std::find_if(view.groups.begin(), view.groups.end(),
                                        [&](const auto& g) { return g.category == category; });
        if (group == view.groups.end() || group->unavailable)
            return {};
        result->lines.push_back(label + L"    " + std::to_wstring(group->free) + L" of " +
                                std::to_wstring(group->capacity) + L" slots free");
        std::map<std::string, unsigned> counts;
        for (const auto& item : group->items)
            ++counts[item.id];
        for (const auto& [id, count] : counts) {
            result->lines.push_back(L"    " + std::to_wstring(count) + L" x " + title(id));
            if (!live)
                continue;
            for (const auto& property : effect_properties(panel.layout().catalog, id)) {
                MbfEffectResult value{};
                std::wostringstream line;
                line << L"      " << title(property) << L"  ";
                if (effect_service().query(panel.key().session, property.c_str(), 0, &value, 0, nullptr) !=
                    MBF_OK)
                    line << L"Unavailable";
                else {
                    line << value.value << L" " << value.unit << L"  ";
                    if (!value.mode)
                        line << value.reason;
                    else {
                        auto inputs = panel.inputs(panel.inventory());
                        line << (value.mode == MBF_FRAMEWORK ? L"Framework" : L"Consumer")
                             << (inputs.active.contains(id) ? L" active" : L" inactive");
                    }
                }
                result->lines.push_back(line.str());
            }
        }
    }
    return result;
}

uint32_t publish_profile(const MbfBuildingProfile* spec, bool extend,
                         const std::function<uint32_t()>& commit = {}) noexcept {
    try {
        if (extend && spec && spec->structSize >= sizeof(*spec) && !spec->groupCount && spec->asset &&
            strnlen(spec->asset, 64) < 64) {
            std::lock_guard lock(guard);
            const auto it = profiles.find(spec->asset);
            if (it == profiles.end())
                return MBF_NOT_FOUND;
            return it->second.links.empty() && (it->second.type == grid::anyType ||
                                                spec->type == grid::anyType || spec->type == it->second.type)
                       ? (commit ? commit() : MBF_OK)
                       : MBF_DENIED;
        }
        if (!spec || spec->structSize < sizeof(*spec) || !spec->asset || !*spec->asset || !spec->groups ||
            !spec->groupCount || spec->groupCount > 32 || strnlen(spec->asset, 64) == 64)
            return MBF_INVALID;
        Profile profile;
        profile.type = spec->type;
        auto layout = std::make_shared<EquipmentLayout>();
        for (uint32_t i = 0; i < spec->groupCount; ++i) {
            const auto& g = spec->groups[i];
            const std::string category(identifier(g.category));
            if (category.empty() || !g.label || !*g.label || strnlen(g.label, 32) == 32 || !g.capacity ||
                g.initialCount > g.capacity || g.initialCount > 256 ||
                !layout->slots.define(category.substr(0, category.find(':')), category, {g.capacity}))
                return MBF_INVALID;
            profile.labels.emplace_back(category, std::wstring(g.label, g.label + std::strlen(g.label)));
            if (g.initialCount) {
                const auto* part =
                    g.initialEquipment ? equipment_service().findEquipment(g.initialEquipment) : nullptr;
                if (!part || category != part->category || !add_registered(layout->catalog, *part))
                    return MBF_INVALID;
            }
        }
        EquipmentPanel initial(1, 1, layout);
        for (uint32_t i = 0; i < spec->groupCount; ++i) {
            const auto& g = spec->groups[i];
            for (uint32_t n = 0; n < g.initialCount; ++n) {
                const auto ticket =
                    initial.preview({initial.key(), ChangeKind::install, g.category, 0, g.initialEquipment});
                if (!initial.apply(ticket).allowed())
                    return MBF_DENIED;
            }
        }
        profile.defaults = describe(profile, initial, false);
        if (!profile.defaults)
            return MBF_INVALID;
        std::lock_guard lock(guard);
        if (!extend) {
            return profiles.emplace(spec->asset, std::move(profile)).second ? MBF_OK : MBF_DUPLICATE;
        }
        auto it = profiles.find(spec->asset);
        if (it == profiles.end())
            return MBF_NOT_FOUND;
        auto& current = it->second;
        if (!current.links.empty() ||
            (current.type != grid::anyType && spec->type != grid::anyType && current.type != spec->type) ||
            current.labels.size() + profile.labels.size() > 32)
            return MBF_DENIED;
        for (const auto& label : profile.labels)
            if (std::any_of(current.labels.begin(), current.labels.end(),
                            [&](const auto& old) { return old.first == label.first; }))
                return MBF_DUPLICATE;
        auto rows = std::make_shared<ModuleRows>(*current.defaults);
        rows->lines.insert(rows->lines.end(), profile.defaults->lines.begin() + 1,
                           profile.defaults->lines.end());
        auto labels = current.labels;
        labels.insert(labels.end(), profile.labels.begin(), profile.labels.end());
        if (commit) {
            const auto code = commit();
            if (code != MBF_OK)
                return code;
        }
        current.labels.swap(labels);
        current.defaults = std::move(rows);
        return MBF_OK;
    } catch (...) {
        return MBF_ERROR;
    }
}

void reset(const char* asset, uint32_t generation) noexcept {
    if (!asset)
        return;
    std::lock_guard lock(guard);
    // The same profile as link. Without a mirrored profile, this also drops the links of the base asset.
    const auto it = lookup(asset);
    if (it != profiles.end()) {
        for (const auto& entry : it->second.links)
            grid::unlink(entry.first);
        it->second.links.clear();
        it->second.generation = generation;
    }
}

uint32_t link_inventory(const char* asset, uint32_t generation, double x, double z,
                        uint64_t handle) noexcept {
    if (!asset || !generation || !std::isfinite(x) || !std::isfinite(z))
        return MBF_INVALID;
    try {
        const auto* panel = bound_panel(handle);
        if (!panel)
            return MBF_NOT_FOUND;
        std::unique_lock lock(guard);
        const auto it = lookup(asset);
        if (it == profiles.end())
            return MBF_NOT_FOUND;
        auto& p = it->second;
        if (p.generation != generation)
            return MBF_STALE;
        // A mirrored asset can share its profile, but each inventory belongs to one site.
        for (const auto& entry : profiles) {
            const auto prior = entry.second.links.find(handle);
            if (prior != entry.second.links.end() && (&entry.second != &p || prior->second.asset != asset ||
                                                      prior->second.x != x || prior->second.z != z))
                return MBF_DUPLICATE;
        }
        for (const auto& [key, location] : p.links)
            if (key != handle && location.x == x && location.z == z)
                return MBF_DUPLICATE;
        auto rows = describe(p, *panel, true);
        if (!rows)
            return MBF_INVALID;
        const auto status = grid::link({asset, static_cast<float>(x), static_cast<float>(z)}, handle,
                                       panel->inventory(), panel->conditions());
        if (status != MBF_OK)
            return status;
        p.links.insert_or_assign(handle, Link{asset, x, z, std::move(rows)});
        const auto type = p.type != grid::anyType ? p.type : grid::bound_type(asset);
        lock.unlock();
        // The link stays valid if the production binding fails.
        bind_production(handle, asset, type);
        return MBF_OK;
    } catch (...) {
        return MBF_ERROR;
    }
}
} // namespace

uint32_t register_profile(const MbfBuildingProfile* spec) noexcept {
    return publish_profile(spec, false);
}
uint32_t extend_building_profile(const MbfBuildingProfile* spec,
                                 const std::function<uint32_t()>& commit) noexcept {
    return publish_profile(spec, true, commit);
}
const MbfBuildingApi& building_service() noexcept {
    static constexpr MbfBuildingApi table{sizeof(MbfBuildingApi), MBF_BUILDINGS_VERSION, register_profile,
                                          reset, link_inventory};
    return table;
}

std::shared_ptr<const ModuleRows> building_rows(std::string_view asset, uint32_t type, double x,
                                                double z) noexcept {
    if (!std::isfinite(x) || !std::isfinite(z))
        return {};
    std::lock_guard lock(guard);
    const auto it = lookup(asset);
    if (it == profiles.end())
        return {};
    // A profile without a type takes the first native type.
    if (it->second.type == grid::anyType)
        it->second.type = type;
    if (it->second.type != type)
        return {};
    for (const auto& [key, location] : it->second.links)
        if (location.asset == asset && location.x == x && location.z == z)
            return location.rows;
    return it->second.defaults;
}

bool has_building_profile(std::string_view asset) {
    std::lock_guard lock(guard);
    return profiles.contains(asset);
}

void refresh_building(uint64_t handle) noexcept {
    // Refresh status only. A condition change must not consume a pending grid request.
    std::lock_guard lock(guard);
    for (auto& [asset, p] : profiles) {
        const auto it = p.links.find(handle);
        if (it == p.links.end())
            continue;
        it->second.rows.reset();
        try {
            if (const auto* panel = bound_panel(handle))
                it->second.rows = describe(p, *panel, true);
        } catch (...) {
        }
    }
}

void unlink_building(uint64_t handle) noexcept {
    grid::unlink(handle);
    std::lock_guard lock(guard);
    for (auto& [asset, p] : profiles)
        p.links.erase(handle);
}
} // namespace mbf
