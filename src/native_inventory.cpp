#include "connection_orders.hpp"
#include "grid.hpp"
#include "instance_identity.hpp"
#include "inventory_file.hpp"
#include "inventory_service.hpp"
#include "native_transformer.hpp"
#include "save_codec.hpp"
#include "save_events.hpp"
#include "save_slot.hpp"
#include "snapshot_files.hpp"
#include <tesmio_api.h>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "native_hook.hpp"
#include <windows.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <stdexcept>
#include <unordered_set>
#include <vector>

namespace mbf::native {
void retry_inventory(uint64_t now) noexcept;
namespace {
namespace fs = std::filesystem;
using Byte = unsigned char;
const TsmHost* host{};
void *previousSave{}, *previousLoad{}, *previousRelease{}, *previousInitialize{};
bool enabled{};
bool zipFlagReady{};
// The game sets this flag inside the save call for autosaves. The manual
// save caller reads the same byte on return, then clears it.
constexpr size_t zipFlag = 0x14dee;
bool zip_binding(const TsmHost& loader) {
    constexpr Byte check[]{0x80, 0xbf, 0xee, 0x4d, 0x01, 0x00, 0x00};
    for (auto rva : {0x450fdaU, 0x453198U})
        if (loader.exeSize < rva + sizeof(check) || !loader.readablePtr ||
            !loader.readablePtr(loader.exeBase + rva, sizeof(check)) ||
            std::memcmp(loader.exeBase + rva, check, sizeof(check)) != 0)
            return false;
    return true;
}
save::InstanceTable instances;
void *previousConstruct{}, *previousDestroy{};

// Clear only the old lifetime at this address. The constructor also runs for
// roads and during import. It must not issue an ID before the live scan.
Byte* construct_building(Byte* object) {
    instances.forget(reinterpret_cast<uintptr_t>(object));
    return reinterpret_cast<Byte* (*)(Byte*)>(previousConstruct)(object);
}
void destroy_building(Byte* object) {
    instances.forget(reinterpret_cast<uintptr_t>(object));
    reinterpret_cast<void (*)(Byte*)>(previousDestroy)(object);
}
constexpr auto worldRva = 0xA1EF20;
void require(bool ok) {
    if (!ok)
        throw std::runtime_error("Native slot check failed");
}
template <class T> T field(const Byte* base, size_t offset) {
    if (!base || !host->readablePtr(base + offset, sizeof(T)))
        throw std::runtime_error("Unreadable native field at decimal offset " + std::to_string(offset));
    T result;
    std::memcpy(&result, base + offset, sizeof(T));
    return result;
}
std::string native_path() {
    const auto text = field<std::array<char, 128>>(host->exeBase + worldRva, 0xa20);
    const auto n = strnlen(text.data(), text.size());
    require(n > 0 && n < text.size());
    return {text.data(), n};
}
fs::path media_root() {
    wchar_t exe[MAX_PATH]{};
    const auto size = GetModuleFileNameW(nullptr, exe, MAX_PATH);
    require(size && size < MAX_PATH);
    return fs::path(exe).parent_path() / L"media_soviet";
}
// Native text for one log line.
std::string printable(std::string_view text) {
    std::string result(text.substr(0, 96));
    for (auto& c : result)
        if (c < ' ' || c > '~')
            c = '?';
    return result;
}
fs::path slot(const std::string& path) {
    const auto root = media_root();
    if (path == "saved_last")
        return root / L"saved_last";
    if (save::reload_folder(path))
        return root / L"terrain_reload";
    require(path.starts_with("save/") || path.starts_with("save\\"));
    // Decode the game path before checking separators. Check the round trip
    // before using the name for a save or a notification.
    const auto bytes = path.substr(5);
    const fs::path leaf(bytes);
    const auto& name = leaf.native();
    require(leaf.string() == bytes && !name.empty() && name.back() != L'.' && name.back() != L' ' &&
            name.find_first_of(L"/\\:<>\"|?*") == std::wstring::npos &&
            std::ranges::none_of(name, [](wchar_t c) { return c < 32 || c == 127; }));
    return root / L"save" / name;
}
std::string original_anchor(const Byte* building, std::string_view name, uint32_t type, uint32_t index) {
    const auto m = field<std::array<float, 16>>(building, 0x320);
    require(std::isfinite(m[12]) && std::isfinite(m[14]) && m[15] == 1);
    auto key = std::string(name) + "|" + std::to_string(type) + "|" + std::to_string(index);
    for (auto i : {0, 2, 12, 13, 14})
        key += "|" + std::to_string(std::bit_cast<uint32_t>(m[i]));
    return key;
}
} // namespace
std::string building_anchor(const Byte* building, std::string_view name, uint32_t type) {
    return instances.lifetime(original_anchor(building, name, type, field<uint32_t>(building, 0)),
                              reinterpret_cast<uintptr_t>(building));
}
namespace {
struct ScanCounts {
    size_t entries{}, incomplete{}, missingDefinition{}, complete{};
    size_t index{};
    uint32_t observed{};
    bool unstable{};
};
template <class Visitor>
void visit_buildings(Visitor visit, ScanCounts* counts = nullptr, bool loading = false) {
    const auto* world = host->exeBase + worldRva;
    const auto* base = field<const Byte*>(world, 0x11bb8);
    const auto first = reinterpret_cast<uintptr_t>(base);
    const auto last = field<uintptr_t>(world, 0x11bc0);
    require(first <= last && (last - first) % 8 == 0 && (last - first) / 8 < 1000000);
    for (auto at = first; at < last; at += 8) {
        const auto* building = field<const Byte*>(base + (at - first), 0);
        if (!building)
            continue;
        const auto index = static_cast<uint32_t>((at - first) / 8);
        if (counts)
            ++counts->entries;
        if (counts && loading) {
            const auto id = field<uint32_t>(building, 0);
            if (id != index) {
                counts->unstable = true;
                counts->index = index;
                counts->observed = id;
                return;
            }
        }
        if (field<float>(building, 0x604) != 1) {
            if (counts)
                ++counts->incomplete;
            continue;
        }
        const auto* definition = field<const Byte*>(building, 0x318);
        if (!definition) {
            if (counts)
                ++counts->missingDefinition;
            continue;
        }
        const auto asset = field<std::array<char, 64>>(definition, 0);
        const auto n = strnlen(asset.data(), asset.size());
        if (!n || n == asset.size()) {
            if (counts)
                ++counts->missingDefinition;
            continue;
        }
        const std::string_view name(asset.data(), n);
        const auto type = field<uint32_t>(definition, 0x368);
        if (counts)
            ++counts->complete;
        visit(building, name, type, index);
    }
}
struct BuildingScan {
    struct Row {
        grid::Site site;
        std::string original;
        uintptr_t pointer;
        bool supported;
    };
    ScanCounts counts{};
    save::InstanceTable::Live all;
    std::vector<Row> rows;
    grid::Anchors live;
    grid::Others others;

    explicit BuildingScan(bool loading) {
        visit_buildings(
            [&](const Byte* building, std::string_view name, uint32_t type, uint32_t index) {
                const auto m = field<std::array<float, 16>>(building, 0x320);
                const bool supported = grid::supports(name, type);
                if (!supported && (!std::isfinite(m[12]) || !std::isfinite(m[14]) || m[15] != 1))
                    return;
                auto key = original_anchor(building, name, type, index);
                const auto pointer = reinterpret_cast<uintptr_t>(building);
                require(all.emplace(key, pointer).second);
                rows.push_back({{std::string(name), m[12], m[14]}, std::move(key), pointer, supported});
            },
            &counts, loading);
    }
    void bind() {
        for (auto& row : rows) {
            auto key = instances.lifetime(row.original, row.pointer);
            if (row.supported) {
                if (!live.emplace(row.site, std::move(key)).second)
                    throw std::runtime_error("Duplicate site for " + row.site.asset);
            } else
                require(others.emplace(std::move(key), row.site).second);
        }
    }
};

struct BuildingList {
    const Byte* base;
    size_t count;

    BuildingList() {
        const auto* world = host->exeBase + worldRva;
        base = field<const Byte*>(world, 0x11bb8);
        const auto first = reinterpret_cast<uintptr_t>(base);
        const auto last = field<uintptr_t>(world, 0x11bc0);
        require(first <= last && (last - first) % 8 == 0 && (last - first) / 8 < 1000000);
        count = (last - first) / 8;
    }
    Byte* at(uint32_t index) const {
        return index < count ? field<Byte*>(base, static_cast<size_t>(index) * 8) : nullptr;
    }
    const Byte* complete(uint32_t index) const {
        const auto* b = at(index);
        if (!b || field<uint32_t>(b, 0) != index || field<float>(b, 0x604) != 1)
            return nullptr;
        return b;
    }
};
using save::fingerprint;
using save::stamps;
save::SlotMap observe_slots(const fs::path& reported) {
    save::SlotMap slots{{reported, stamps(reported)}};
    const auto parent = reported.parent_path();
    const auto saves = parent.filename() == L"save" ? parent : parent / L"save";
    if (fs::exists(saves)) {
        for (const auto& entry : fs::directory_iterator(saves)) {
            const auto& path = entry.path();
            if (!save::numbered_autosave(path.filename().native()) || !entry.is_directory())
                continue;
            const auto attributes = GetFileAttributesW(path.c_str());
            require(attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_REPARSE_POINT));
            if (_wcsicmp(path.c_str(), reported.c_str()) != 0)
                slots.emplace(path, stamps(path));
        }
    }
    return slots;
}
// The input loop can run while paused. Serialize retries with world changes.
std::mutex restoreGuard;
// Lives through the release and initialization of the world. Only save_game and load_game change it.
save::ReloadSnapshot reloadInventory;
// The reload folder gets no inventory file, because ZIP saves use the same folder.
void keep_reload(const fs::path& dir, std::string payload) noexcept {
    try {
        auto print = fingerprint(dir);
        std::lock_guard lock(restoreGuard);
        reloadInventory.store(std::move(print), std::move(payload));
        host->log("ModularFramework inventory kept for reload");
    } catch (...) {
        host->log("ModularFramework inventory not kept for reload");
    }
}
void save_game(Byte* world) {
    using Fn = void (*)(Byte*);
    auto next = reinterpret_cast<Fn>(previousSave);
    if (!enabled || world != host->exeBase + worldRva) {
        next(world);
        return;
    }
    retry_inventory(GetTickCount64());
    fs::path dir;
    save::SlotMap before;
    save::AdditionalTimes earlier{};
    std::string payload, token;
    bool reload = false, observed = false;
    try {
        const auto path = native_path();
        reload = save::reload_folder(path);
        if (reload) {
            std::lock_guard lock(restoreGuard);
            reloadInventory.clear();
        }
        dir = slot(path);
        if (!reload) {
            // A save before the player confirms first use must stay unmarked.
            if (!grid::usable() && (!fs::exists(dir) || !save::has_inventory_files(dir)))
                throw std::runtime_error("No active inventory");
            earlier = save::additional_times(dir);
            // The game can overwrite an old inventory's native files even if capture fails.
            token = save::begin_inventory(dir);
            before = observe_slots(dir);
            observed = true;
        }
        std::lock_guard lock(restoreGuard);
        require(grid::usable());
        // The game writes the new list positions during this save, after our capture.
        BuildingScan scan(false);
        require(!scan.counts.missingDefinition);
        scan.bind();
        save::InstanceTable::Remap saved;
        auto manifest = instances.capture(scan.all, &saved);
        payload = save::encode_image({std::move(manifest), capture_ports(scan.live, scan.others),
                                      connections::encode(scan.live, scan.others, saved) +
                                          grid::capture(scan.live, scan.others, saved)});
    } catch (const std::exception& error) {
        host->log("ModularFramework inventory capture refused. %.320s", error.what());
    } catch (...) {
        host->log("ModularFramework inventory capture refused");
    }
    // Always chain once. A crash or an interrupted folder write leaves the marker in place.
    next(world);
    if (reload) {
        if (!payload.empty())
            keep_reload(dir, std::move(payload));
        return;
    }
    const bool zip = zipFlagReady && host->readablePtr(world + zipFlag, 1) && world[zipFlag] != 0;
    if (zip) {
        host->log("ModularFramework ZIP saves do not include module data. Use Save As without ZIP.");
        queue_zip_warning();
    }
    if (!observed)
        return;
    try {
        const auto slots = observe_slots(dir);
        const auto later = save::additional_times(dir);
        if (slots.at(dir) == before.at(dir) && earlier == later) {
            // An archive can leave an existing folder of the same name unchanged.
            save::finish_inventory(dir, token);
            if (!zip)
                host->log("ModularFramework inventory skipped. No native folder change.");
            return;
        }
        if (zip) {
            host->log("ModularFramework folder changed during ZIP save. Keep the previous save.");
            return;
        }
        const auto target = save::written_slot(before, slots);
        if (!target || target->first != dir || !save::complete_write(earlier, later) || payload.empty()) {
            host->log("ModularFramework inventory skipped. Incomplete native save or capture. Keep the "
                      "previous save.");
            return;
        }
        const auto current = [&] {
            return save::stamps(dir) == target->second && save::additional_times(dir) == later;
        };
        const auto id = save::publish_inventory(dir, save::fingerprint(dir), payload, current, token);
        events::update(MBF_SAVE_VERIFIED, id);
        const auto name = dir.filename();
        host->log("ModularFramework inventory saved in %s", name.string().c_str());
        if (dir.parent_path().filename() == L"save" && !events::inventory.saved(name))
            host->log("ModularFramework a subscriber missed the save. For older mods use an ASCII name.");
    } catch (const std::exception& error) {
        host->log("ModularFramework inventory save failed. Keep the previous save. %.320s", error.what());
    } catch (...) {
        host->log("ModularFramework inventory save failed. Keep the previous save.");
    }
}
bool waiting{}, reloadQueued{};
save::InventoryLoad queued;
using Unmarked = std::optional<std::pair<fs::path, save::Snapshot>>;
Unmarked unmarked;
uint64_t nextCheck{}, generation{};
void cancel_restore() {
    clear_zip_warning();
    close_installer();
    reset_transformers();
    std::lock_guard lock(restoreGuard);
    ++generation;
    waiting = false;
    nextCheck = 0;
    queued = {};
    unmarked.reset();
    instances.clear();
    events::update(MBF_SAVE_UNAVAILABLE);
}
// The import exposes the save path, but IDs can still contain temporary values.
// Keep only owned bytes in the enclosing synchronous initialization call.
struct PendingLoad {
    save::InventoryLoad load;
    Unmarked unmarked;
    bool emptySlot{}, reload{};
    static thread_local PendingLoad* active;
    PendingLoad* previous{active};
    uint64_t epoch{};
    PendingLoad() {
        std::lock_guard lock(restoreGuard);
        epoch = generation;
        if (active)
            active->cancel();
        active = this;
    }
    void cancel() {
        load = {};
        unmarked.reset();
        emptySlot = reload = false;
    }
    ~PendingLoad() {
        active = previous;
    }
};
thread_local PendingLoad* PendingLoad::active{};

// Call before the native load, which can delete the reload folder.
// A load from a different folder drops the kept inventory.
std::optional<save::Snapshot> enter_load() noexcept {
    try {
        const auto path = native_path();
        if (save::reload_folder(path))
            return fingerprint(slot(path));
        std::lock_guard lock(restoreGuard);
        reloadInventory.clear();
    } catch (...) { // NOLINT(bugprone-empty-catch): the checks after the load report the failure.
    }
    return std::nullopt;
}
void load_game() {
    std::optional<save::Snapshot> reload;
    if (enabled) {
        reset_effect_bindings();
        if (!PendingLoad::active)
            cancel_restore();
        grid::clear(grid::Block::unavailable);
        if (PendingLoad::active)
            PendingLoad::active->cancel();
        reload = enter_load();
    }
    reinterpret_cast<void (*)()>(previousLoad)();
    if (!enabled)
        return;
    auto* pending = PendingLoad::active;
    if (!pending) {
        host->log("ModularFramework inventory blocked. Import outside world initialization.");
        return;
    }
    events::update(MBF_SAVE_REJECTED);
    constexpr auto reason = grid::Block::file;
    const char* stage = "resolve native save folder";
    std::string shown; // The native path, until it resolves.
    try {
        const auto source = native_path();
        shown = " path=" + printable(source);
        if (save::blank_template(source)) {
            pending->emptySlot = true;
            host->log("ModularFramework inventory blank terrain");
            return;
        }
        if (save::reload_folder(source)) {
            std::optional<std::string> payload;
            {
                std::lock_guard lock(restoreGuard);
                if (reload)
                    payload = reloadInventory.take(*reload);
                else
                    reloadInventory.clear();
            }
            // An extracted ZIP save uses this folder too. Thus it is never a new slot.
            if (!payload) {
                grid::clear(reason);
                host->log("ModularFramework inventory blocked. No kept inventory matches terrain_reload. "
                          "readable=%d",
                          reload.has_value());
                return;
            }
            pending->load.image = save::decode_image(*payload);
            pending->reload = true;
            host->log("ModularFramework inventory deferred until world initialization completes");
            return;
        }
        if (save::map_template(source)) {
            // A map folder with module data cannot be verified. An absolute path replaces the root.
            const auto map = media_root() / source;
            require(!fs::exists(map) || !save::has_inventory_files(map));
            pending->emptySlot = true;
            host->log("ModularFramework inventory new game on map %s", printable(source).c_str());
            return;
        }
        const auto dir = slot(source);
        shown.clear();
        stage = "read native save files";
        const auto before = stamps(dir);
        const auto current = fingerprint(dir);
        stage = "validate inventory and save ID";
        auto data = save::read_inventory(dir, current);
        require(before == stamps(dir));
        if (!data) {
            pending->unmarked = std::make_pair(dir, current);
            host->log("ModularFramework inventory missing. Confirm first use in the Modules section.");
            return;
        }
        pending->load = std::move(*data);
        host->log("ModularFramework inventory deferred until world initialization completes");
    } catch (const save::SnapshotMismatch& error) {
        grid::clear(grid::Block::snapshot);
        host->log("ModularFramework inventory rejected. %s", error.what());
    } catch (const std::exception& error) {
        grid::clear(reason);
        host->log("ModularFramework inventory rejected. Failed to %s. %.640s%s", stage, error.what(),
                  shown.c_str());
    } catch (...) {
        grid::clear(reason);
        host->log("ModularFramework inventory rejected. Failed to %s.%s", stage, shown.c_str());
    }
}
void (*worldStart)() noexcept {};
void initialize_game() {
    const auto next = reinterpret_cast<void (*)()>(previousInitialize);
    if (!enabled) {
        next();
        return;
    }
    cancel_restore();
    reset_effect_bindings();
    grid::clear(grid::Block::unavailable);
    // All plugins have started. The native function loads the buildings.
    if (worldStart)
        worldStart();
    PendingLoad pending;
    next();
    {
        std::lock_guard lock(restoreGuard);
        if (pending.epoch != generation)
            return;
        if (pending.emptySlot) {
            grid::clear();
            events::update(MBF_SAVE_NEW);
            return;
        }
        if (pending.unmarked) {
            unmarked = std::move(pending.unmarked);
            grid::clear(grid::Block::file);
            events::update(MBF_SAVE_UNMARKED);
            return;
        }
        if (pending.load.image.equipment.empty())
            return;
        grid::clear(grid::Block::waiting);
        events::update(MBF_SAVE_WAITING);
        queued = std::move(pending.load);
        reloadQueued = pending.reload;
        nextCheck = 0;
        waiting = true;
    }
    retry_inventory(GetTickCount64());
}
} // namespace
uint64_t unmarked_session() noexcept {
    std::lock_guard lock(restoreGuard);
    return unmarked ? generation : 0;
}
void initialize_unmarked(uint64_t session) noexcept {
    std::lock_guard lock(restoreGuard);
    if (!session || session != generation || !unmarked)
        return;
    try {
        const auto& [dir, original] = *unmarked;
        if (fingerprint(dir) != original || save::has_inventory_files(dir))
            throw std::runtime_error("Save files changed");
        unmarked.reset();
        grid::clear();
        events::update(MBF_SAVE_NEW);
        host->log("ModularFramework player confirmed first use. Save in a new folder.");
    } catch (...) {
        unmarked.reset();
        grid::clear(grid::Block::file);
        events::update(MBF_SAVE_REJECTED);
        host->log("ModularFramework cannot confirm first use. Reload the save.");
    }
}
uint32_t building_id(uint32_t index, uint64_t* out) noexcept {
    if (!out)
        return MBF_INVALID;
    try {
        MbfSaveSnapshot snapshot{sizeof(MbfSaveSnapshot)};
        if (!enabled || !grid::usable() || events::snapshot(&snapshot) != MBF_OK ||
            (snapshot.status != MBF_SAVE_VERIFIED && snapshot.status != MBF_SAVE_LEGACY &&
             snapshot.status != MBF_SAVE_NEW))
            return MBF_STALE;
        const auto* b = BuildingList{}.complete(index);
        if (!b)
            return MBF_NOT_FOUND;
        const auto* def = field<const Byte*>(b, 0x318);
        const auto asset = field<std::array<char, 64>>(def, 0);
        const auto n = strnlen(asset.data(), asset.size());
        require(n > 0 && n < asset.size());
        const auto key = building_anchor(b, {asset.data(), n}, field<uint32_t>(def, 0x368));
        const auto serial =
            instances.serial(std::string_view(key).substr(0, key.rfind('#')), reinterpret_cast<uintptr_t>(b));
        if (!serial)
            return MBF_STALE;
        *out = serial;
        return MBF_OK;
    } catch (...) {
        return MBF_ERROR;
    }
}
void retry_inventory(uint64_t now) noexcept {
    if (!enabled)
        return;
    std::lock_guard lock(restoreGuard);
    if (now < nextCheck)
        return;
    if (!waiting) {
        nextCheck = now + 1000;
        if (!grid::usable())
            return;
        try {
            const BuildingList buildings;
            std::optional<std::unordered_set<uintptr_t>> present;
            instances.prune([&](uint32_t index, uintptr_t pointer) {
                if (reinterpret_cast<uintptr_t>(buildings.at(index)) != pointer) {
                    if (!present) {
                        present.emplace();
                        present->reserve(buildings.count);
                        for (uint32_t i = 0; i < buildings.count; ++i)
                            present->insert(reinterpret_cast<uintptr_t>(buildings.at(i)));
                    }
                    if (!present->contains(pointer))
                        return false;
                }
                return field<float>(std::bit_cast<const Byte*>(pointer), 0x604) == 1;
            });
        } catch (...) {
            host->log("ModularFramework building check deferred");
        }
        return;
    }
    constexpr auto reason = grid::Block::building;
    const char* stage = "enumerate native buildings";
    try {
        BuildingScan scan(true);
        const auto& counts = scan.counts;
        stage = "read connection orders";
        std::string_view payload = queued.image.equipment;
        auto orders = connections::decode(payload);
        const bool expected =
            !counts.entries &&
            (!save::InstanceTable::empty_manifest(queued.image.instances) || !orders.empty() ||
             payload.starts_with("MBFI") || !save::decode_equipment(payload).empty());
        if (counts.unstable || expected) {
            if (!nextCheck)
                host->log(
                    "ModularFramework inventory waiting for building IDs. entries=%zu index=%zu observed=%u",
                    counts.entries, counts.index, counts.observed);
            nextCheck = now + 100;
            return;
        }
        stage = "match building instances";
        host->log("ModularFramework inventory scan entries=%zu incomplete=%zu missingDefinition=%zu "
                  "complete=%zu",
                  counts.entries, counts.incomplete, counts.missingDefinition, counts.complete);
        const auto remap = instances.restore(queued.image.instances, scan.all);
        scan.bind();
        stage = "restore module grid";
        grid::restore(payload, scan.live, scan.others, remap);
        stage = "restore connection orders";
        for (auto& order : orders)
            order.anchor = remap.at(order.anchor);
        const auto dropped =
            connections::restore(std::move(orders), scan.live, scan.others, connection_can_start);
        for (const auto& line : dropped)
            host->log("%s", line.c_str());
        require(dropped.empty());
        stage = "validate connection spots and wires";
        restore_ports(queued.image.ports, scan.live, scan.others);
        const auto idle = grid::inactive();
        host->log("ModularFramework inventory loaded. Inactive modules=%zu buildings=%zu orders=%zu",
                  idle.modules, idle.buildings, idle.orders);
        if (!idle.owners.empty())
            host->log("ModularFramework inventory missing module owners: %s", idle.owners.c_str());
        events::update(reloadQueued        ? MBF_SAVE_NEW
                       : queued.id.empty() ? MBF_SAVE_LEGACY
                                           : MBF_SAVE_VERIFIED,
                       queued.id);
    } catch (const std::exception& error) {
        grid::clear(reason);
        events::update(MBF_SAVE_REJECTED);
        host->log("ModularFramework inventory rejected. Failed to %s. %.640s", stage, error.what());
    } catch (...) {
        grid::clear(reason);
        events::update(MBF_SAVE_REJECTED);
        host->log("ModularFramework inventory rejected. Failed to %s.", stage);
    }
    waiting = false;
    queued = {};
}
namespace {
void release_game() {
    if (enabled) {
        reset_effect_bindings();
        cancel_restore();
        if (PendingLoad::active)
            PendingLoad::active->cancel();
        grid::clear();
    }
    reinterpret_cast<void (*)()>(previousRelease)();
}

} // namespace
// The index in a live key is only a hint after a demolition. Check membership
// before reading any fields through the recorded address.
Byte* tracked_building(std::string_view anchor) {
    uint32_t hint{};
    const auto pointer = instances.pointer_for(anchor, &hint);
    if (!pointer)
        return nullptr;
    const BuildingList buildings;
    auto* b = std::bit_cast<Byte*>(pointer);
    if (buildings.at(hint) != b) {
        if (!buildings.count || !host->readablePtr(buildings.base, buildings.count * sizeof(Byte*)))
            return nullptr;
        const auto* first = reinterpret_cast<Byte* const*>(buildings.base);
        if (std::find(first, first + buildings.count, b) == first + buildings.count)
            return nullptr;
    }
    // A queued installation can wait through a temporary change of progress.
    return b;
}
uintptr_t removal_building(const grid::Site& site, uint32_t expected, std::string_view anchor) {
    uintptr_t found{};
    visit_buildings([&](const Byte* building, std::string_view name, uint32_t type, uint32_t) {
        if (type != expected || name != site.asset)
            return;
        const auto m = field<std::array<float, 16>>(building, 0x320);
        if (m[12] != site.x || m[14] != site.z)
            return;
        require(!found && !anchor.empty() && building_anchor(building, name, type) == anchor);
        found = reinterpret_cast<uintptr_t>(building);
    });
    return found;
}
bool inventory_ready() {
    return enabled;
}
void set_world_start(void (*callback)() noexcept) noexcept {
    worldStart = callback;
}
void start_inventory(const TsmHost& loader) {
    host = &loader;
    zipFlagReady = zip_binding(loader);
    if (!zipFlagReady)
        host->log("ModularFramework ZIP warning disabled. Unknown archive flag binding.");
    constexpr Byte release[]{0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c,
                             0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18};
    constexpr Byte initialize[]{0x40, 0x55, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41,
                                0x57, 0x48, 0x8d, 0xac, 0x24, 0xa0, 0xc0, 0xff, 0xff};
    constexpr Byte load[]{0x40, 0x55, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41,
                          0x57, 0x48, 0x8d, 0xac, 0x24, 0xf0, 0x33, 0xff, 0xff};
    constexpr Byte saveBytes[]{0x4c, 0x8b, 0xdc, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56,
                               0x41, 0x57, 0x48, 0x81, 0xec, 0x40, 0x0a, 0,    0};
    // Verified prologues end on instruction boundaries. Avoid the registration
    // entry shared with Waterworks, which needs the caller's return address.
    constexpr Byte construct[]{0x48, 0x89, 0x4c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x40,
                               0x48, 0xc7, 0x44, 0x24, 0x20, 0xfe, 0xff, 0xff, 0xff};
    constexpr Byte destroy[]{0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x74,
                             0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x20};
    const bool created =
        install_chain(host, 0x276c10, construct, reinterpret_cast<void*>(&construct_building),
                      &previousConstruct, "MBF building constructor");
    const bool destroyed = install_chain(host, 0x17d500, destroy, reinterpret_cast<void*>(&destroy_building),
                                         &previousDestroy, "MBF building destructor");
    host->log("ModularFramework building lifetime hooks create=%d destroy=%d", created, destroyed);
    enabled =
        created && destroyed &&
        install_chain(host, 0x2b08c0, release, reinterpret_cast<void*>(&release_game), &previousRelease,
                      "MBF release") &&
        install_chain(host, 0x2a83e0, initialize, reinterpret_cast<void*>(&initialize_game),
                      &previousInitialize, "MBF initialize") &&
        install_chain(host, 0x455300, load, reinterpret_cast<void*>(&load_game), &previousLoad, "MBF load") &&
        install_chain(host, 0x450f50, saveBytes, reinterpret_cast<void*>(&save_game), &previousSave,
                      "MBF save");
    grid::set_anchor_check([](std::string_view anchor) { return instances.current(anchor); });
    grid::clear(enabled ? grid::Block::none : grid::Block::unavailable);
    host->log("ModularFramework inventory hooks %s", enabled ? "ready" : "disabled: unknown binding");
}
} // namespace mbf::native
