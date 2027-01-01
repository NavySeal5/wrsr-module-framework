#include "connection_orders.hpp"
#include "grid.hpp"
#include "instance_identity.hpp"
#include "inventory_events.hpp"
#include "inventory_file.hpp"
#include "inventory_service.hpp"
#include "native_effects.hpp"
#include "native_transformer.hpp"
#include "native_zip.hpp"
#include "providers.hpp"
#include "save_codec.hpp"
#include "save_events.hpp"
#include "save_slot.hpp"
#include "snapshot_files.hpp"
#include "zip_inventory.hpp"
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
#include <set>
#include <span>
#include <stdexcept>
#include <vector>

#include "native_status.hpp"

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
save::OptionalSections inventoryExtensions;
void *previousConstruct{}, *previousDestroy{};

// Clear only the old lifetime at this address. The constructor also runs for
// roads and during import. It must not issue an ID before the live scan.
Byte* construct_building(Byte* object) {
    if (instances.forget(reinterpret_cast<uintptr_t>(object)))
        host->log("ModularFramework constructor reused a tracked address. Retired previous building ID.");
    auto* result = reinterpret_cast<Byte* (*)(Byte*)>(previousConstruct)(object);
    office_building_changed(result, true);
    return result;
}
void destroy_building(Byte* object) {
    office_building_changed(object, false);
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
    if (!n || n >= text.size())
        throw std::runtime_error("The game did not supply a valid save name.");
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
save::InstanceTable::Placement placement(const std::array<float, 16>& m) {
    require(std::isfinite(m[12]) && std::isfinite(m[14]) && m[15] == 1);
    return {std::bit_cast<uint32_t>(m[0]), std::bit_cast<uint32_t>(m[2]), std::bit_cast<uint32_t>(m[12]),
            std::bit_cast<uint32_t>(m[13]), std::bit_cast<uint32_t>(m[14])};
}
std::string original_anchor(const save::InstanceTable::Placement& bits, std::string_view name, uint32_t type,
                            uint32_t index) {
    auto key = std::string(name) + "|" + std::to_string(type) + "|" + std::to_string(index);
    for (auto value : bits)
        key += "|" + std::to_string(value);
    return key;
}
} // namespace
bool matches_anchor(const Byte* building, std::string_view name, uint32_t type, std::string_view expected) {
    const auto index = field<uint32_t>(building, 0);
    const auto bits = placement(field<std::array<float, 16>>(building, 0x320));
    return instances.matches_anchor(index, reinterpret_cast<uintptr_t>(building), name, type, bits, expected);
}
std::string building_anchor(const Byte* building, std::string_view name, uint32_t type) {
    const auto index = field<uint32_t>(building, 0);
    const auto bits = placement(field<std::array<float, 16>>(building, 0x320));
    const auto pointer = reinterpret_cast<uintptr_t>(building);
    auto key = instances.known_anchor(index, pointer, name, type, bits);
    if (!key.empty())
        return key;
    return instances.lifetime(original_anchor(bits, name, type, index), pointer);
}
namespace {
struct ScanCounts {
    size_t entries{}, incomplete{}, missingDefinition{}, complete{};
    size_t index{};
    uint32_t observed{};
    bool unstable{};
};
template <class Visitor>
void visit_buildings(Visitor visit, ScanCounts* counts = nullptr, OfficeIndex* offices = nullptr) {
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
        if (counts && offices) {
            const auto id = field<uint32_t>(building, 0);
            if (id != index) {
                counts->unstable = true;
                counts->index = index;
                counts->observed = id;
                return;
            }
        }
        if (field<float>(building, 0x604) != 1) {
            // An unfinished office can open later without a second constructor.
            // Ignore missing definitions here. An unfinished site has no inventory.
            if (offices && host->readablePtr(building + 0x318, sizeof(Byte*))) {
                const Byte* def{};
                std::memcpy(&def, building + 0x318, sizeof(def));
                if (def && host->readablePtr(def + 0x368, sizeof(uint32_t))) {
                    uint32_t type{};
                    std::memcpy(&type, def + 0x368, sizeof(type));
                    if (type == 0xc)
                        offices->emplace(index, reinterpret_cast<uintptr_t>(building));
                }
            }
            if (counts && !offices && instances.forget(reinterpret_cast<uintptr_t>(building)))
                host->log("ModularFramework retired incomplete building at save. index=%u", index);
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
        if (offices && type == 0xc)
            offices->emplace(index, reinterpret_cast<uintptr_t>(building));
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
    OfficeIndex offices;
    save::InstanceTable::Live all;
    std::vector<Row> rows;
    grid::Anchors live;
    grid::Others others;

    void publish_office_index() {
        publish_offices(std::move(offices));
    }
    explicit BuildingScan(bool loading) {
        visit_buildings(
            [&](const Byte* building, std::string_view name, uint32_t type, uint32_t index) {
                const auto m = field<std::array<float, 16>>(building, 0x320);
                const bool supported = grid::supports(name, type);
                if (!supported && (!std::isfinite(m[12]) || !std::isfinite(m[14]) || m[15] != 1))
                    return;
                auto key = original_anchor(placement(m), name, type, index);
                const auto pointer = reinterpret_cast<uintptr_t>(building);
                require(all.emplace(key, pointer).second);
                rows.push_back({{std::string(name), m[12], m[14]}, std::move(key), pointer, supported});
            },
            &counts, loading ? &offices : nullptr);
    }
    // A site key has no height. Do not select one of two buildings at the same X and Z.
    bool exclude_duplicates() {
        std::set<grid::Site> seen, duplicates;
        for (const auto& row : rows)
            if (row.supported && !seen.insert(row.site).second)
                duplicates.insert(row.site);
        if (duplicates.empty())
            return false;
        std::erase_if(rows, [&](const Row& row) {
            if (!duplicates.contains(row.site))
                return false;
            all.erase(row.original);
            return true;
        });
        host->log("ModularFramework withheld duplicate building sites. Count=%zu", duplicates.size());
        return true;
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
uint64_t generation{};
// Lives through the release and initialization of the world. Only save_game and load_game change it.
save::ReloadSnapshot reloadInventory;
// An internal reload uses only the one-use image. ZIP imports have a separate source.
void keep_reload(const fs::path& dir, std::string payload) noexcept {
    try {
        auto print = fingerprint(dir);
        std::lock_guard lock(restoreGuard);
        reloadInventory.store(std::move(print), std::move(payload));
        host->log("ModularFramework inventory kept for reload");
    } catch (...) {
        inventory_notice(InventoryNotice::reload);
        host->log("ModularFramework inventory not kept for reload");
    }
}
std::string slot_name(const fs::path& dir) {
    const auto name = dir.filename().u8string();
    return {name.begin(), name.end()};
}
struct Recovery {
    fs::path dir;
    save::Snapshot original;
    InventoryNotice notice;
    std::string cause, name;
    std::optional<save::Overwrite> rejected;
    void show() const {
        inventory_notice(notice, 0, 0, cause.c_str(), generation, name.c_str());
    }
    bool unchanged() const {
        if (!rejected)
            return !save::has_inventory_files(dir);
        const auto now = save::inspect_overwrite(dir);
        return now && now->files == rejected->files;
    }
};
std::optional<Recovery> blocked;
// The native ZIP writer enumerates terrain_reload inside the synchronous save.
// Keep one capture for that call only. A nested save must not see its parent's data.
std::uintptr_t previousPack{};
bool zipReadReady{}, zipPackReady{};
fs::path archive_path(const fs::path& dir) {
    require(dir.parent_path() == media_root() / L"save");
    auto result = dir;
    result += L".zip";
    return result;
}
struct ZipSave {
    const fs::path& destination;
    const std::string& payload;
    uint64_t epoch;
    fs::path scratch;
    save::SlotTimes before{};
    save::AdditionalTimes extra{};
    std::string id;
    bool observed{}, called{};
    static thread_local ZipSave* active;

    void observe() noexcept {
        try {
            scratch = media_root() / L"terrain_reload";
            before = stamps(scratch);
            extra = save::additional_times(scratch, true);
            observed = true;
        } catch (...) {
            host->log("ModularFramework cannot check the temporary ZIP folder.");
        }
    }
    bool current() const {
        std::lock_guard lock(restoreGuard);
        return generation == epoch && grid::usable();
    }
    void stage() noexcept {
        const bool repeat = called;
        called = true;
        id.clear();
        try {
            // A previous menu check can leave another archive's companions here.
            // Retire only our files, even when inventory capture failed.
            save::clear_zip_staging(scratch);
            require(!repeat && observed && !payload.empty() && current());
            require(slot(native_path()) == destination);
            (void)archive_path(destination);
            const auto after = stamps(scratch);
            const auto later = save::additional_times(scratch);
            for (size_t i = 0; i < before.size(); ++i)
                require(after[i] && before[i] != after[i]);
            require(save::complete_write(extra, later));
            id = save::stage_zip_inventory(scratch, payload, [&] {
                return current() && stamps(scratch) == after && save::additional_times(scratch) == later;
            });
        } catch (const std::exception& e) {
            host->log("ModularFramework ZIP staging failed. %.320s", e.what());
        } catch (...) {
            host->log("ModularFramework ZIP staging failed.");
        }
        if (id.empty()) {
            try {
                save::clear_zip_staging(scratch);
            } catch (...) {
                host->log("ModularFramework cannot clear incomplete ZIP data.");
            }
        }
    }
    void verify() const noexcept {
        try {
            require(!id.empty() && current());
            const auto archive = archive_path(destination);
            save::verify_zip_inventory(archive, id);
            require(current());
            events::update(MBF_SAVE_VERIFIED, id);
            host->log("ModularFramework ZIP inventory saved in %s id=%s", slot_name(archive).c_str(),
                      id.c_str());
            clear_inventory_notice(InventoryNotice::zip);
            if (clear_inventory_notice(InventoryNotice::saveFailed))
                inventory_notice(InventoryNotice::saveOK);
            if (events::inventory.has_subscribers())
                inventory_notice(InventoryNotice::zipSubscriber);
            return;
        } catch (const std::exception& error) {
            host->log("ModularFramework cannot verify ZIP save. %.320s", error.what());
        } catch (...) {
            host->log("ModularFramework cannot verify ZIP save.");
        }
        inventory_notice(InventoryNotice::zip);
    }
};
thread_local ZipSave* ZipSave::active{};
void* pack_files() {
    if (ZipSave::active)
        ZipSave::active->stage();
    return std::bit_cast<void* (*)()>(previousPack)();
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
    std::optional<save::Overwrite> replacement;
    uint64_t capturedGeneration{};
    save::SlotMap before;
    save::AdditionalTimes earlier{};
    std::string payload, token, failure;
    uint64_t skipped{};
    bool sameSource{};
    bool reload = false, observed = false;
    try {
        inventory_slot("");
        const auto path = native_path();
        inventory_slot(printable(path).c_str());
        reload = save::reload_folder(path);
        if (reload) {
            std::lock_guard lock(restoreGuard);
            reloadInventory.clear();
        }
        dir = slot(path);
        inventory_slot(slot_name(dir).c_str());
        // Validate the live inventory independently of the old destination.
        try {
            std::lock_guard lock(restoreGuard);
            if (!reload && blocked) {
                skipped = generation;
                sameSource =
                    dir == blocked->dir && fingerprint(dir) == blocked->original && blocked->unchanged();
                host->log("ModularFramework module data not saved. Waiting for player confirmation.");
            } else {
                if (!grid::usable())
                    throw std::runtime_error("The module inventory is unavailable or still loading.");
                // The game writes the new list positions during this save, after our capture.
                BuildingScan scan(false);
                if (scan.counts.missingDefinition)
                    throw std::runtime_error("A building definition is missing.");
                scan.bind();
                save::InstanceTable::Remap saved;
                auto manifest = instances.capture(scan.all, &saved);
                save::GridImage image{std::move(manifest), capture_ports(scan.live, scan.others), {}};
                image.extensions = inventoryExtensions;
                image.connections = connections::encode(scan.live, scan.others, saved);
                image.equipment = grid::capture(scan.live, scan.others, saved, &image);
                grid::validate_sections(image);
                payload = save::encode_image(image);
                capturedGeneration = generation;
            }
        } catch (const std::exception& error) {
            failure = error.what();
            host->log("ModularFramework inventory capture refused. %.320s", error.what());
        }
        // A different destination may contain an old inventory. Keep the normal
        // write marker there so a partial native overwrite cannot revive it.
        if (!reload && !sameSource && (!skipped || (fs::exists(dir) && save::has_inventory_files(dir)))) {
            if (!payload.empty())
                replacement = save::inspect_overwrite(dir);
            if (!grid::usable() && (!fs::exists(dir) || !save::has_inventory_files(dir)))
                throw std::runtime_error(failure.empty() ? "No active module inventory." : failure);
            earlier = save::additional_times(dir, true);
            // The game can overwrite an old inventory's native files even if capture fails.
            if (!replacement || replacement->issue != save::SaveIssue::interrupted)
                token = save::begin_inventory(dir);
            before = observe_slots(dir);
            observed = true;
        }
    } catch (const std::exception& error) {
        failure = error.what();
        host->log("ModularFramework inventory capture refused. %.320s", error.what());
    } catch (...) {
        host->log("ModularFramework inventory capture refused");
    }
    // Always chain once. An interrupted folder write leaves its marker in place.
    ZipSave archive{dir, payload, capturedGeneration};
    if (zipPackReady && !reload)
        archive.observe();
    {
        struct Scope {
            ZipSave* previous{ZipSave::active};
            ~Scope() {
                ZipSave::active = previous;
            }
        } scope;
        ZipSave::active = zipPackReady && !reload ? &archive : nullptr;
        next(world);
    }
    if (reload) {
        if (!payload.empty())
            keep_reload(dir, std::move(payload));
        else
            inventory_notice(InventoryNotice::reload);
        return;
    }
    const bool zip =
        archive.called || (zipFlagReady && host->readablePtr(world + zipFlag, 1) && world[zipFlag] != 0);
    if (zip && !observed)
        archive.verify();
    if (skipped && !observed) {
        std::lock_guard lock(restoreGuard);
        if (blocked && generation == skipped) {
            try {
                if (sameSource && !zip && blocked->unchanged())
                    blocked->original = fingerprint(dir);
            } catch (...) {
                host->log("ModularFramework could not verify the updated folder. Reload before reset.");
            }
            blocked->show();
        }
        return;
    }
    if (!observed) {
        if (!zip)
            inventory_notice(InventoryNotice::saveFailed, 0, 0, failure.c_str());
        return;
    }
    try {
        const auto slots = observe_slots(dir);
        const auto later = save::additional_times(dir);
        if (slots.at(dir) == before.at(dir) && earlier == later) {
            // An archive can leave an existing folder of the same name unchanged.
            save::finish_inventory(dir, token);
            if (zip)
                archive.verify();
            else {
                inventory_notice(InventoryNotice::saveFailed, 0, 0,
                                 "The game did not update the save folder.");
                host->log("ModularFramework inventory skipped. No native folder change.");
            }
            return;
        }
        if (!replacement && token.empty() && fs::exists(dir))
            token = save::begin_inventory(dir);
        if (zip) {
            inventory_notice(InventoryNotice::saveFailed, 0, 0,
                             "The game changed the folder during a ZIP save.");
            host->log("ModularFramework folder changed during ZIP save. Keep the previous save.");
            return;
        }
        const auto target = save::written_slot(before, slots);
        if (!target || target->first != dir || !save::complete_write(earlier, later) || payload.empty()) {
            inventory_notice(InventoryNotice::saveFailed, 0, 0,
                             failure.empty() ? "The game did not finish writing one complete folder."
                                             : failure.c_str());
            host->log("ModularFramework inventory skipped. Incomplete native save or capture. Keep the "
                      "previous save.");
            return;
        }
        const auto current = [&] {
            std::lock_guard lock(restoreGuard);
            return generation == capturedGeneration && grid::usable() &&
                   save::stamps(dir) == target->second && save::additional_times(dir) == later;
        };
        const auto native = save::fingerprint(dir);
        if (replacement) {
            require(current());
            token = save::claim_overwrite(dir, *replacement, token);
        }
        const auto id = save::publish_inventory(dir, native, payload, current, token);
        if (replacement) {
            host->log("ModularFramework replaced %s destination", replacement->label());
            switch (replacement->issue) {
            case save::SaveIssue::incompatible:
                if (!save::numbered_autosave(dir.filename().native()))
                    inventory_notice(InventoryNotice::incompatibleReplaced);
                break;
            case save::SaveIssue::interrupted:
                inventory_notice(InventoryNotice::interruptedReplaced);
                break;
            case save::SaveIssue::damaged:
                inventory_notice(InventoryNotice::damagedReplaced);
                break;
            }
        }
        if (clear_inventory_notice(InventoryNotice::saveFailed) && !replacement)
            inventory_notice(InventoryNotice::saveOK);
        events::update(MBF_SAVE_VERIFIED, id);
        const auto name = dir.filename();
        host->log("ModularFramework inventory saved in %s", name.string().c_str());
        if (dir.parent_path().filename() == L"save" && !events::inventory.saved(name)) {
            inventory_notice(InventoryNotice::subscriber);
            host->log("ModularFramework a subscriber missed the save. For older mods use an ASCII name.");
        }
    } catch (const std::exception& error) {
        inventory_notice(InventoryNotice::saveFailed, 0, 0, error.what());
        host->log("ModularFramework inventory save failed. Keep the previous save. %.320s", error.what());
    } catch (...) {
        inventory_notice(InventoryNotice::saveFailed);
        host->log("ModularFramework inventory save failed. Keep the previous save.");
    }
}
bool waiting{}, reloadQueued{};
save::InventoryLoad queued;
uint64_t nextCheck{}, deadline{};
bool timedOut{}, retryRequested{};
void cancel_restore() {
    close_installer();
    reset_connections();
    reset_installation();
    std::lock_guard lock(restoreGuard);
    inventory_notice(InventoryNotice::none);
    retryRequested = false;
    ++generation;
    waiting = false;
    timedOut = false;
    deadline = 0;
    nextCheck = 0;
    queued = {};
    blocked.reset();
    instances.clear();
    inventoryExtensions.clear();
    events::update(MBF_SAVE_UNAVAILABLE);
}
// The import exposes the save path, but IDs can still contain temporary values.
// Keep only owned bytes in the enclosing synchronous initialization call.
fs::path selected_archive() {
    const auto text = field<std::array<char, 128>>(host->exeBase, zipLoadName);
    const auto n = strnlen(text.data(), text.size());
    require(n && n < text.size());
    return archive_path(slot({text.data(), n}));
}
struct PendingLoad {
    save::InventoryLoad load;
    std::optional<Recovery> candidate;
    bool emptySlot{}, reload{};
    static thread_local PendingLoad* active;
    PendingLoad* previous{active};
    uint64_t epoch{};
    bool zip{};
    fs::path archive;
    HANDLE selected{INVALID_HANDLE_VALUE};
    PendingLoad() {
        {
            std::lock_guard lock(restoreGuard);
            epoch = generation;
            if (active)
                active->cancel();
            active = this;
        }
        // Keep the selected archive stable while the game extracts it.
        // The menu's missing-item check can also extract an unrelated ZIP.
        if (zipReadReady) {
            try {
                zip = field<Byte>(host->exeBase, zipLoadFlag) != 0;
                if (zip) {
                    archive = selected_archive();
                    selected = CreateFileW(archive.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ, nullptr,
                                           OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
                    require(selected != INVALID_HANDLE_VALUE);
                }
            } catch (...) {
                zip = true;
                host->log("ModularFramework cannot identify the selected ZIP.");
            }
        }
    }
    void cancel() {
        load = {};
        candidate.reset();
        emptySlot = reload = false;
    }
    ~PendingLoad() {
        if (selected != INVALID_HANDLE_VALUE)
            CloseHandle(selected);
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
    std::optional<save::InventoryLoad> archived;
    bool fromZip{};
    if (enabled) {
        reset_effect_bindings();
        if (!PendingLoad::active)
            cancel_restore();
        grid::clear(grid::Block::unavailable);
        if (PendingLoad::active)
            PendingLoad::active->cancel();
        auto* pending = PendingLoad::active;
        if (pending && zipReadReady) {
            try {
                fromZip = pending->zip || field<Byte>(host->exeBase, zipLoadFlag) != 0;
                if (fromZip) {
                    require(pending->selected != INVALID_HANDLE_VALUE &&
                            field<Byte>(host->exeBase, zipLoadFlag) &&
                            selected_archive() == pending->archive && save::reload_folder(native_path()));
                    archived = save::read_zip_inventory(pending->archive, media_root() / L"terrain_reload");
                }
            } catch (const std::exception& e) {
                fromZip = true;
                host->log("ModularFramework ZIP inventory rejected. %.320s", e.what());
            } catch (...) {
                fromZip = true;
                host->log("ModularFramework ZIP inventory rejected.");
            }
        }
        if (fromZip) {
            std::lock_guard lock(restoreGuard);
            reloadInventory.clear();
        } else
            reload = enter_load();
    }
    reinterpret_cast<void (*)()>(previousLoad)();
    if (!enabled)
        return;
    auto* pending = PendingLoad::active;
    if (!pending) {
        inventory_notice(InventoryNotice::file);
        host->log("ModularFramework inventory blocked. Import outside world initialization.");
        return;
    }
    events::update(MBF_SAVE_REJECTED);
    constexpr auto reason = grid::Block::file;
    const char* stage = "resolve native save folder";
    std::string shown; // The native path, until it resolves.
    fs::path folder;
    auto reject = [&](InventoryNotice notice, const char* cause) {
        if (!folder.empty()) {
            try {
                auto evidence = save::inspect_overwrite(folder);
                if (evidence) {
                    pending->candidate = Recovery{folder, fingerprint(folder), notice,
                                                  cause,  slot_name(folder),   std::move(evidence)};
                    return;
                }
            } catch (const std::exception& e) {
                host->log("ModularFramework reset unavailable. %.320s", e.what());
            }
        }
        inventory_notice(notice, 0, 0, cause);
    };
    try {
        const auto source = native_path();
        if (fromZip) {
            inventory_slot(slot_name(pending->archive).c_str());
            if (!archived || !save::reload_folder(source)) {
                grid::clear(reason);
                inventory_notice(InventoryNotice::zipLoad);
                host->log("ModularFramework ZIP inventory unavailable. Keep the last complete save.");
                return;
            }
            pending->load = std::move(*archived);
            host->log("ModularFramework ZIP inventory verified id=%s. Waiting for building IDs.",
                      pending->load.id.c_str());
            return;
        }
        inventory_slot(printable(source).c_str());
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
                inventory_notice(InventoryNotice::reload);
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
        folder = dir;
        inventory_slot(slot_name(dir).c_str());
        shown.clear();
        // An interrupted save can also lack native files. Report the interruption first.
        (void)save::has_inventory_files(dir);
        stage = "read native save files";
        const auto before = stamps(dir);
        const auto current = fingerprint(dir);
        stage = "validate inventory and save ID";
        auto data = save::read_inventory(dir, current);
        if (before != stamps(dir))
            throw std::runtime_error("The game files changed during loading.");
        if (!data) {
            pending->candidate =
                Recovery{dir, current, InventoryNotice::firstUse, {}, slot_name(dir), std::nullopt};
            host->log("ModularFramework inventory missing. Confirm first use in the Modules section.");
            return;
        }
        pending->load = std::move(*data);
        host->log("ModularFramework inventory deferred until world initialization completes");
    } catch (const save::InterruptedSave& error) {
        reject(InventoryNotice::interrupted, error.what());
        grid::clear(grid::Block::interrupted);
        host->log("ModularFramework inventory rejected. %s", error.what());
    } catch (const save::UnsupportedFormat& error) {
        reject(InventoryNotice::format, error.what());
        grid::clear(grid::Block::format);
        host->log("ModularFramework inventory rejected. %s", error.what());
    } catch (const save::SnapshotMismatch& error) {
        reject(InventoryNotice::snapshot, error.what());
        grid::clear(grid::Block::snapshot);
        host->log("ModularFramework inventory rejected. %s", error.what());
    } catch (const std::exception& error) {
        grid::clear(reason);
        reject(InventoryNotice::file, error.what());
        host->log("ModularFramework inventory rejected. Failed to %s. %.640s%s", stage, error.what(),
                  shown.c_str());
    } catch (...) {
        grid::clear(reason);
        inventory_notice(InventoryNotice::file, 0, 0, stage);
        host->log("ModularFramework inventory rejected. Failed to %s.%s", stage, shown.c_str());
    }
}
void (*worldStart)() noexcept {};
void* previousProviderUpdate{};
bool providerClock{};
void provider_step(Byte* world);
void start_provider_clock() {
    if (providerClock || !providers::enabled())
        return;
    constexpr Byte tick[]{0x48, 0x8B, 0xC4, 0x55, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56,
                          0x41, 0x57, 0x48, 0x8D, 0xA8, 0x78, 0xFA, 0xFF, 0xFF};
    providerClock = install_chain(host, 0x1523B0, tick, reinterpret_cast<void*>(&provider_step),
                                  &previousProviderUpdate, "MBF provider clock");
    report(Route::clock, providerClock);
    host->log("ModularFramework provider clock %s", providerClock ? "world update" : "refresh fallback");
}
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
    start_provider_clock();
    PendingLoad pending;
    next();
    {
        std::lock_guard lock(restoreGuard);
        if (pending.epoch != generation)
            return;
        if (!zipPackReady)
            inventory_notice(InventoryNotice::zipCheck);
        if (pending.emptySlot) {
            grid::clear();
            discover_offices();
            events::update(MBF_SAVE_NEW);
            signals::emit(signals::panel(0, 0, 0), MBF_EVENT_INVENTORY_READY);
            return;
        }
        if (pending.candidate) {
            blocked = std::move(pending.candidate);
            if (!blocked->rejected) {
                grid::clear(grid::Block::file);
                events::update(MBF_SAVE_UNMARKED);
            }
            blocked->show();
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
        deadline = GetTickCount64() + 30000;
    }
    retry_inventory(GetTickCount64());
}
} // namespace
uint64_t retry_session() noexcept {
    std::lock_guard lock(restoreGuard);
    return timedOut ? generation : 0;
}
void request_inventory_retry(uint64_t session) noexcept {
    std::lock_guard lock(restoreGuard);
    if (!session || session != generation || !timedOut)
        return;
    timedOut = false;
    nextCheck = 0;
    deadline = GetTickCount64() + 30000;
    grid::clear(grid::Block::waiting);
    retryRequested = true;
    clear_inventory_notice(InventoryNotice::timeout);
    events::update(MBF_SAVE_WAITING);
}
uint64_t unmarked_session() noexcept {
    std::lock_guard lock(restoreGuard);
    return blocked && !blocked->rejected ? generation : 0;
}
uint64_t rejected_session() noexcept {
    std::lock_guard lock(restoreGuard);
    return blocked && blocked->rejected ? generation : 0;
}
void show_recovery(uint64_t session) noexcept {
    std::lock_guard lock(restoreGuard);
    if (blocked && session == generation)
        blocked->show();
}
static void confirm_defaults(uint64_t session, bool rejected) noexcept {
    std::lock_guard lock(restoreGuard);
    if (!session || session != generation || !blocked || blocked->rejected.has_value() != rejected)
        return;
    clear_inventory_notice(blocked->notice);
    try {
        if (fingerprint(blocked->dir) != blocked->original || !blocked->unchanged())
            throw std::runtime_error("The save files changed. Load the republic again.");
    } catch (const std::exception& error) {
        inventory_notice(InventoryNotice::file, 0, 0, error.what(), 0, blocked->name.c_str());
        blocked.reset();
        grid::clear(grid::Block::file);
        events::update(MBF_SAVE_REJECTED);
        host->log("ModularFramework cannot initialize module data. %.320s", error.what());
        return;
    }
    blocked.reset();
    grid::clear();
    discover_offices();
    events::update(MBF_SAVE_NEW);
    signals::emit(signals::panel(0, 0, 0), MBF_EVENT_INVENTORY_READY);
    clear_inventory_notice(InventoryNotice::saveFailed);
    inventory_notice(InventoryNotice::firstOK);
    host->log("ModularFramework player confirmed default modules. Pending next save.");
}
void initialize_unmarked(uint64_t session) noexcept {
    confirm_defaults(session, false);
}
void reset_rejected(uint64_t session) noexcept {
    confirm_defaults(session, true);
}
uint32_t building_id(uint32_t index, uint64_t* out) noexcept {
    if (!out)
        return MBF_INVALID;
    try {
        MbfSaveSnapshot snapshot{sizeof(MbfSaveSnapshot)};
        if (!enabled || !grid::usable() || events::snapshot(&snapshot) != MBF_OK ||
            (snapshot.status != MBF_SAVE_VERIFIED && snapshot.status != MBF_SAVE_NEW))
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
namespace {
// A profile can have initial modules even when no player has opened its building window.
// Check a bounded slice independently of the maintenance and construction settings.
void discover_provider_sites(uint64_t now) {
    static uint64_t next{};
    static uint32_t cursor{};
    if (now < next)
        return;
    next = now + 100;
    if (!grid::may_have_effects(queries::initial))
        return;
    const BuildingList buildings;
    if (cursor >= buildings.count)
        cursor = 0;
    for (unsigned n = 0; n < 128 && cursor < buildings.count; ++n) {
        const auto* building = buildings.complete(cursor++);
        if (!building)
            continue;
        const auto* def = field<const Byte*>(building, 0x318);
        if (!def)
            continue;
        const auto asset = field<std::array<char, 64>>(def, 0);
        const auto length = strnlen(asset.data(), asset.size());
        if (!length || length == asset.size())
            continue;
        const std::string_view name(asset.data(), length);
        const auto type = field<uint32_t>(def, 0x368);
        if (!grid::has_initial_modules(name, type))
            continue;
        const auto m = field<std::array<float, 16>>(building, 0x320);
        if (!std::isfinite(m[12]) || !std::isfinite(m[14]) || m[15] != 1)
            continue;
        grid::init_provider_site({std::string(name), m[12], m[14]}, type,
                                 building_anchor(building, name, type));
    }
}
void sample_providers(uint64_t now) noexcept {
    if (!waiting && !timedOut && providers::enabled() && grid::usable()) {
        try {
            const auto* w = host->exeBase + worldRva;
            const auto year = field<int>(w, 0x5bc), day = field<int>(w, 0x5b8);
            const auto time = field<float>(w, 0x5c4);
            // A repeated date does not advance behaviour time.
            if (year >= 1000 && year <= 3000 && day >= 0 && day < 365 && time >= 0 && time <= 60) {
                discover_provider_sites(now);
                grid::update_providers(year * 365. + day + time / 60.);
            }
        } catch (...) {
            host->log("ModularFramework cannot sample the provider clock.");
        }
    }
}
// Each update goes through the previous target once. Restore, discovery and simulation
// use the same lock. Never sample a partially loaded world.
void provider_step(Byte* world) {
    reinterpret_cast<void (*)(Byte*)>(previousProviderUpdate)(world);
    if (!enabled || !providerClock || world != host->exeBase + worldRva)
        return;
    std::lock_guard lock(restoreGuard);
    sample_providers(GetTickCount64());
}
// Construction and destruction hooks remove identities immediately. This audit
// also detects incomplete buildings and missed removals. Check one batch per frame.
bool audit_buildings() {
    constexpr size_t batch = 512;
    constexpr unsigned searchLimit = 4;
    const BuildingList buildings;
    require(!buildings.count ||
            (buildings.base && host->readablePtr(buildings.base, buildings.count * sizeof(Byte*))));
    const std::span list(reinterpret_cast<Byte* const*>(buildings.base), buildings.count);
    unsigned searches{};
    int64_t shift{};
    bool unreadable{};
    const auto complete = [&](uint32_t& hint, uintptr_t pointer) -> std::optional<bool> {
        const auto* b = std::bit_cast<const Byte*>(pointer);
        if (hint >= list.size() || list[hint] != b) {
            // Deleting an entry often moves a whole group by the same amount.
            const auto moved = static_cast<int64_t>(hint) + shift;
            if (moved >= 0 && static_cast<size_t>(moved) < list.size() &&
                list[static_cast<size_t>(moved)] == b)
                hint = static_cast<uint32_t>(moved);
            else {
                if (searches == searchLimit)
                    return std::nullopt;
                ++searches;
                const auto found = std::find(list.begin(), list.end(), b);
                if (found == list.end())
                    return false;
                const auto index = static_cast<uint32_t>(found - list.begin());
                shift = static_cast<int64_t>(index) - hint;
                hint = index;
            }
        }
        // Never read a stored address until it is in the current native list.
        if (!host->readablePtr(b + 0x604, sizeof(float))) {
            unreadable = true;
            return true;
        }
        float progress;
        std::memcpy(&progress, b + 0x604, sizeof(progress));
        return progress == 1;
    };
    const bool more = instances.prune(complete, batch);
    if (unreadable)
        host->log("ModularFramework building check deferred");
    return more;
}
grid::Site grid_site(save::InstanceTable::Location location) {
    return {std::move(location.asset), std::bit_cast<float>(location.placement[2]),
            std::bit_cast<float>(location.placement[4])};
}
void retire_buildings() {
    // Drop the identity lock before the grid checks the current anchor. A new
    // building can already occupy the old site when the notification arrives.
    auto retired = instances.take_retirements();
    if (retired.all) {
        grid::check_lifetimes();
        return;
    }
    for (auto& site : retired.sites)
        grid::check_lifetime(grid_site(std::move(site)));
}
} // namespace
void retry_inventory(uint64_t now) noexcept {
    if (!enabled)
        return;
    std::lock_guard lock(restoreGuard);
    if (!providerClock)
        sample_providers(now);
    if (timedOut || (waiting && now < nextCheck))
        return;
    if (!waiting) {
        try {
            if (now >= nextCheck) {
                if (grid::update_failed())
                    inventory_notice(InventoryNotice::building);
                nextCheck = now + 1000;
                if (audit_buildings())
                    nextCheck = now + 1;
            }
            retire_buildings();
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
        const auto& image = queued.image;
        const bool expected =
            !counts.entries &&
            (!save::InstanceTable::empty_manifest(image.instances) || !image.connections.empty() ||
             !image.orders.empty() || !image.maintenance.empty() || !image.equipment.starts_with("INV1") ||
             !save::decode_equipment(image.equipment).empty());
        if (counts.unstable || expected) {
            if (!nextCheck)
                host->log(
                    "ModularFramework inventory waiting for building IDs. entries=%zu index=%zu observed=%u",
                    counts.entries, counts.index, counts.observed);
            if (now >= deadline) {
                timedOut = true;
                grid::clear(grid::Block::timeout);
                events::update(MBF_SAVE_REJECTED);
                inventory_notice(InventoryNotice::timeout);
                host->log("ModularFramework inventory timed out after 30 seconds. Retry in Modules.");
                return;
            }
            nextCheck = now + 100;
            return;
        }
        stage = "match building instances";
        host->log("ModularFramework inventory scan entries=%zu incomplete=%zu missingDefinition=%zu "
                  "complete=%zu",
                  counts.entries, counts.incomplete, counts.missingDefinition, counts.complete);
        const bool duplicate = scan.exclude_duplicates();
        save::InstanceTable::Unmatched unmatched;
        const auto remap = instances.restore(image.instances, scan.all, &unmatched);
        if (!unmatched.empty()) {
            host->log("ModularFramework could not match building instances. Count=%zu first=%.256s",
                      unmatched.size(), unmatched.begin()->c_str());
            require(!remap.empty());
        }
        scan.bind();
        stage = "restore module grid";
        const std::string_view payload = image.equipment;
        size_t held{};
        bool recovery = duplicate;
        try {
            held = grid::restore(payload, scan.live, scan.others, remap, unmatched, &image);
        } catch (const std::exception& e) {
            if (image.orders.empty() && image.maintenance.empty())
                throw;
            host->log("ModularFramework work data rejected. %.640s. Checking equipment alone.", e.what());
            held = grid::restore(payload, scan.live, scan.others, remap, unmatched);
            recovery = true;
        }
        if (held) {
            recovery = true;
            host->log("ModularFramework withheld %zu inventories. Original records remain in the save.",
                      held);
        }
        if (!recovery) {
            try {
                stage = "restore connection orders";
                std::string_view links = image.connections;
                auto orders = connections::decode(links);
                require(links.empty());
                for (auto& order : orders)
                    order.anchor = remap.at(order.anchor);
                const auto dropped =
                    connections::restore(std::move(orders), scan.live, scan.others, connection_can_start);
                if (!dropped.empty())
                    inventory_notice(InventoryNotice::connection, dropped.size());
                for (const auto& line : dropped)
                    host->log("%s", line.c_str());
                require(dropped.empty());
                stage = "validate connection spots and wires";
                restore_ports(image.ports, scan.live, scan.others);
            } catch (const std::exception& e) {
                host->log("ModularFramework cannot %s. %.640s", stage, e.what());
                recovery = true;
            }
        }
        if (recovery) {
            grid::read_only();
            events::update(MBF_SAVE_REJECTED);
            inventory_notice(InventoryNotice::recovery);
            host->log("ModularFramework verified modules are read-only. Work and inventory saves stopped.");
        }
        // A retry can see temporary IDs. Publish only after a stable, successful restore.
        if (!recovery)
            scan.publish_office_index();
        grid::ready();
        const auto idle = grid::inactive();
        if (idle.historyInvalid)
            inventory_notice(InventoryNotice::history);
        if (idle.modules)
            inventory_notice(InventoryNotice::inactive, idle.modules, idle.buildings);
        if (idle.orders)
            inventory_notice(InventoryNotice::orders, idle.orders);
        if (idle.droppedOrders)
            inventory_notice(InventoryNotice::dropped, idle.droppedOrders);
        if (!recovery && !unmatched.empty())
            inventory_notice(InventoryNotice::unmatched, unmatched.size());
        host->log("ModularFramework inventory loaded. Inactive modules=%zu buildings=%zu orders=%zu",
                  idle.modules, idle.buildings, idle.orders);
        if (!idle.owners.empty())
            host->log("ModularFramework inventory missing module owners: %s", idle.owners.c_str());
        host->log("ModularFramework inactive reasons missing=%zu incompatible=%zu outsideCapacity=%zu",
                  idle.missing, idle.incompatible, idle.outside);
        if (!recovery) {
            if (retryRequested)
                inventory_notice(InventoryNotice::retryOK);
            if (idle.reactivated)
                inventory_notice(InventoryNotice::restored, idle.reactivated);
            inventoryExtensions = std::move(queued.image.extensions);
            events::update(reloadQueued ? MBF_SAVE_NEW : MBF_SAVE_VERIFIED, queued.id);
        }
    } catch (const save::UnsupportedFormat& error) {
        grid::clear(grid::Block::format);
        events::update(MBF_SAVE_REJECTED);
        inventory_notice(InventoryNotice::format);
        host->log("ModularFramework inventory rejected. %s", error.what());
    } catch (const std::exception& error) {
        grid::clear(reason);
        events::update(MBF_SAVE_REJECTED);
        inventory_notice(InventoryNotice::building, 0, 0, error.what());
        host->log("ModularFramework inventory rejected. Failed to %s. %.640s", stage, error.what());
    } catch (...) {
        grid::clear(reason);
        events::update(MBF_SAVE_REJECTED);
        inventory_notice(InventoryNotice::building);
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
// Use the last known site only to find a candidate order. The caller must verify its live anchor.
std::optional<grid::Site> tracked_site(const Byte* building) {
    auto location = instances.location_of(reinterpret_cast<uintptr_t>(building));
    if (!location)
        return std::nullopt;
    return grid_site(std::move(*location));
}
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
    zipReadReady = zip_load_binding(loader);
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
    zipPackReady =
        enabled && zipFlagReady && zipReadReady && install_zip_packer(loader, pack_files, &previousPack);
    report(Route::archive, zipPackReady);
    if (!zipPackReady)
        host->log("ModularFramework ZIP save disabled. Cannot verify the ZIP bindings.");
    grid::set_anchor_check([](std::string_view anchor) { return instances.current(anchor); });
    grid::clear(enabled ? grid::Block::none : grid::Block::unavailable);
    if (!enabled)
        inventory_notice(InventoryNotice::disabled);
    report(Route::inventory, enabled);
    host->log("ModularFramework inventory hooks %s", enabled ? "ready" : "disabled: unknown binding");
}
} // namespace mbf::native
