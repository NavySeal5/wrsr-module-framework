#include "connection_orders.hpp"
#include "grid.hpp"
#include "inventory_service.hpp"
#include "native_transformer.hpp"
#include "save_codec.hpp"
#include "save_events.hpp"
#include "save_slot.hpp"
#include <tesmio_api.h>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "native_hook.hpp"
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <stdexcept>
#include <wincrypt.h>

namespace mbf::native {
void retry_inventory(uint64_t now) noexcept;
namespace {
namespace fs = std::filesystem;
using Byte = unsigned char;
const TsmHost* host{};
void *previousSave{}, *previousLoad{}, *previousRelease{}, *previousInitialize{};
bool enabled{};
constexpr auto companion = L"ModularFramework.inventory";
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
    const auto name = path.substr(5);
    require(!name.empty() && name.back() != '.' && name.back() != ' ' &&
            name.find_first_of("/\\:<>\"|?*") == std::string::npos);
    return root / L"save" / name;
}
} // namespace
std::string building_anchor(const Byte* building, std::string_view name, uint32_t type) {
    const auto m = field<std::array<float, 16>>(building, 0x320);
    require(std::isfinite(m[12]) && std::isfinite(m[14]) && m[15] == 1);
    auto key =
        std::string(name) + "|" + std::to_string(type) + "|" + std::to_string(field<uint32_t>(building, 0));
    for (auto i : {0, 2, 12, 13, 14})
        key += "|" + std::to_string(std::bit_cast<uint32_t>(m[i]));
    return key;
}
namespace {
struct ScanCounts {
    size_t entries{}, incomplete{}, missingDefinition{}, complete{};
    size_t index{};
    uint32_t observed{};
    bool unstable{};
};
template <class Visitor> void visit_buildings(Visitor visit, ScanCounts* counts = nullptr) {
    const auto* world = host->exeBase + worldRva;
    const auto* base = field<const Byte*>(world, 0x11bb8);
    const auto first = reinterpret_cast<uintptr_t>(base);
    const auto last = field<uintptr_t>(world, 0x11bc0);
    require(first <= last && (last - first) % 8 == 0 && (last - first) / 8 < 1000000);
    for (auto at = first; at < last; at += 8) {
        const auto* building = field<const Byte*>(base + (at - first), 0);
        if (!building)
            continue;
        if (counts) {
            ++counts->entries;
            const auto index = (at - first) / 8;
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
        if (n == asset.size())
            continue;
        const std::string_view name(asset.data(), n);
        const auto type = field<uint32_t>(definition, 0x368);
        if (counts)
            ++counts->complete;
        visit(building, name, type);
    }
}
grid::Anchors anchors(ScanCounts* counts = nullptr) {
    grid::Anchors result;
    visit_buildings(
        [&](const Byte* building, std::string_view name, uint32_t type) {
            if (!grid::supports(name, type))
                return;
            const auto m = field<std::array<float, 16>>(building, 0x320);
            if (!std::isfinite(m[12]) || !std::isfinite(m[14]) || m[15] != 1)
                throw std::runtime_error("Invalid transform for " + std::string(name));
            auto key = building_anchor(building, name, type);
            if (!result.emplace(grid::Site{std::string(name), m[12], m[14]}, std::move(key)).second)
                throw std::runtime_error("Duplicate site for " + std::string(name));
        },
        counts);
    return result;
}
// All other complete buildings. Their saved modules stay inactive.
grid::Others other_buildings() {
    grid::Others result;
    visit_buildings([&](const Byte* building, std::string_view name, uint32_t type) {
        if (grid::supports(name, type))
            return;
        const auto m = field<std::array<float, 16>>(building, 0x320);
        if (!std::isfinite(m[12]) || !std::isfinite(m[14]) || m[15] != 1)
            return;
        result.emplace(building_anchor(building, name, type), grid::Site{std::string(name), m[12], m[14]});
    });
    return result;
}
constexpr std::array files{L"header.bin", L"buildings.bin", L"buildings_game.bin", L"vehicles.bin"};
using Times = save::SlotTimes;
static_assert(files.size() == Times{}.size());
Times stamps(const fs::path& dir) {
    Times times{};
    for (size_t i = 0; i < files.size(); ++i) {
        WIN32_FILE_ATTRIBUTE_DATA data{};
        if (GetFileAttributesExW((dir / files[i]).c_str(), GetFileExInfoStandard, &data) &&
            (data.nFileSizeHigh || data.nFileSizeLow))
            times[i] = std::bit_cast<uint64_t>(data.ftLastWriteTime);
    }
    return times;
}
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
save::Snapshot fingerprint(const fs::path& dir) {
    const auto times = stamps(dir);
    std::string digest, stamp;
    for (size_t i = 0; i < files.size(); ++i) {
        require(times[i] != 0);
        stamp += std::to_string(times[i]) + "-";
        const auto path = dir / files[i];
        const auto size = fs::file_size(path);
        require(size > 0 && size <= MAXDWORD);
        const auto file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                      FILE_ATTRIBUTE_NORMAL, nullptr);
        require(file != INVALID_HANDLE_VALUE);
        const auto mapping = CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr);
        CloseHandle(file);
        require(mapping != nullptr);
        const auto* data =
            static_cast<const Byte*>(MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, static_cast<SIZE_T>(size)));
        CloseHandle(mapping);
        require(data != nullptr);
        Byte hash[32]{};
        DWORD length = sizeof(hash);
        const auto ok =
            CryptHashCertificate2(L"SHA256", 0, nullptr, data, static_cast<DWORD>(size), hash, &length);
        UnmapViewOfFile(data);
        require(ok && length == sizeof(hash));
        constexpr char hex[] = "0123456789abcdef";
        for (auto b : hash) {
            digest += hex[b >> 4];
            digest += hex[b & 15];
        }
    }
    require(stamps(dir) == times);
    return {dir.filename().string(), digest, stamp};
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
    std::string payload;
    bool reload = false;
    try {
        const auto path = native_path();
        reload = save::reload_folder(path);
        if (reload) {
            std::lock_guard lock(restoreGuard);
            reloadInventory.clear();
        }
        dir = slot(path);
        if (!reload)
            before = observe_slots(dir);
        const auto live = anchors();
        const auto others = other_buildings();
        payload = connections::encode(live, others) + grid::capture(live, others);
    } catch (...) {
        host->log("ModularFramework inventory capture refused");
    }
    next(world);
    if (payload.empty())
        return;
    if (reload) {
        keep_reload(dir, std::move(payload));
        return;
    }
    try {
        const auto target = save::written_slot(before, observe_slots(dir));
        if (!target) {
            host->log("ModularFramework inventory skipped. Cannot identify one complete native save.");
            return;
        }
        dir = target->first;
        const auto& after = target->second;
        const auto bytes = save::encode({fingerprint(dir), "mbf.grid", 1, payload});
        const auto temp = dir / L"ModularFramework.inventory.tmp";
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        out.close();
        require(out.good() && stamps(dir) == after);
        require(MoveFileExW(temp.c_str(), (dir / companion).c_str(),
                            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0);
        const auto name = dir.filename().string();
        host->log("ModularFramework inventory saved in %s", name.c_str());
        if (dir.parent_path().filename() == L"save")
            events::inventory.saved(name);
    } catch (...) {
        host->log("ModularFramework inventory save failed. Keep the previous save.");
    }
}
std::atomic_bool waiting{};
std::string queued;
uint64_t nextCheck{}, generation{};
void cancel_restore() {
    close_installer();
    reset_transformers();
    std::lock_guard lock(restoreGuard);
    ++generation;
    waiting = false;
    std::string{}.swap(queued);
}
// The import exposes the save path, but IDs can still contain temporary values.
// Keep only owned bytes in the enclosing synchronous initialization call.
struct PendingLoad {
    std::string payload;
    bool emptySlot{};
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
        payload.clear();
        emptySlot = false;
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
            pending->payload = std::move(*payload);
            host->log("ModularFramework inventory deferred until world initialization completes");
            return;
        }
        if (save::map_template(source)) {
            // A map folder with module data cannot be verified. An absolute path replaces the root.
            require(!fs::exists(media_root() / source / companion));
            pending->emptySlot = true;
            host->log("ModularFramework inventory new game on map %s", printable(source).c_str());
            return;
        }
        const auto dir = slot(source);
        stage = "read inventory file";
        shown.clear();
        const auto path = dir / companion;
        if (!fs::exists(path)) {
            pending->emptySlot = true;
            host->log("ModularFramework inventory new slot");
            return;
        }
        const auto size = fs::file_size(path);
        require(size > 0 && size <= save::maximum_bytes);
        std::string bytes(static_cast<size_t>(size), '\0');
        std::ifstream in(path, std::ios::binary);
        in.read(bytes.data(), static_cast<std::streamsize>(size));
        require(in.good());
        stage = "validate inventory format and checksum";
        auto data = save::decode(bytes);
        require(data.owner == "mbf.grid" && data.version == 1);
        stage = "read native save files";
        const auto current = fingerprint(dir);
        if (data.snapshot != current) {
            grid::clear(grid::Block::snapshot);
            host->log(
                "ModularFramework inventory rejected slot=%s. Match: folder=%d content=%d timestamps=%d",
                current.slot.c_str(), data.snapshot.slot == current.slot,
                data.snapshot.native == current.native, data.snapshot.generation == current.generation);
            return;
        }
        require(!data.payload.empty());
        pending->payload = std::move(data.payload);
        host->log("ModularFramework inventory deferred until world initialization completes");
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
            return;
        }
        if (pending.payload.empty())
            return;
        grid::clear(grid::Block::waiting);
        queued = std::move(pending.payload);
        nextCheck = 0;
        waiting = true;
    }
    retry_inventory(GetTickCount64());
}
} // namespace
void retry_inventory(uint64_t now) noexcept {
    if (!waiting)
        return;
    std::lock_guard lock(restoreGuard);
    if (!waiting || now < nextCheck)
        return;
    constexpr auto reason = grid::Block::building;
    const char* stage = "enumerate native buildings";
    try {
        ScanCounts counts{};
        const auto live = anchors(&counts);
        stage = "read connection orders";
        std::string_view payload = queued;
        auto orders = connections::decode(payload);
        // An order row always belongs to a building. The equipment decoder does not accept order rows.
        const bool expected = !counts.entries && (!orders.empty() || payload.starts_with("MBFI") ||
                                                  !save::decode_equipment(payload).empty());
        if (counts.unstable || expected) {
            if (!nextCheck)
                host->log(
                    "ModularFramework inventory waiting for building IDs. entries=%zu index=%zu observed=%u",
                    counts.entries, counts.index, counts.observed);
            nextCheck = now + 100;
            return;
        }
        host->log("ModularFramework inventory scan entries=%zu incomplete=%zu missingDefinition=%zu "
                  "complete=%zu supported=%zu",
                  counts.entries, counts.incomplete, counts.missingDefinition, counts.complete, live.size());
        stage = "restore module grid";
        const auto others = other_buildings();
        grid::restore(payload, live, others);
        stage = "restore connection orders";
        for (const auto& line : connections::restore(std::move(orders), live, others, connection_can_start))
            host->log("%s", line.c_str());
        const auto idle = grid::inactive();
        host->log("ModularFramework inventory loaded. Inactive modules=%zu buildings=%zu orders=%zu",
                  idle.modules, idle.buildings, idle.orders);
        if (!idle.owners.empty())
            host->log("ModularFramework inventory missing module owners: %s", idle.owners.c_str());
    } catch (const std::exception& error) {
        grid::clear(reason);
        host->log("ModularFramework inventory rejected. Failed to %s. %.640s", stage, error.what());
    } catch (...) {
        grid::clear(reason);
        host->log("ModularFramework inventory rejected. Failed to %s.", stage);
    }
    waiting = false;
    std::string{}.swap(queued);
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
uintptr_t removal_building(const grid::Site& site, uint32_t expected, std::string_view anchor) {
    uintptr_t found{};
    visit_buildings([&](const Byte* building, std::string_view name, uint32_t type) {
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
    constexpr Byte release[]{0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c,
                             0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18};
    constexpr Byte initialize[]{0x40, 0x55, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41,
                                0x57, 0x48, 0x8d, 0xac, 0x24, 0xa0, 0xc0, 0xff, 0xff};
    constexpr Byte load[]{0x40, 0x55, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41,
                          0x57, 0x48, 0x8d, 0xac, 0x24, 0xf0, 0x33, 0xff, 0xff};
    constexpr Byte saveBytes[]{0x4c, 0x8b, 0xdc, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56,
                               0x41, 0x57, 0x48, 0x81, 0xec, 0x40, 0x0a, 0,    0};
    enabled =
        install_chain(host, 0x2b08c0, release, reinterpret_cast<void*>(&release_game), &previousRelease,
                      "MBF release") &&
        install_chain(host, 0x2a83e0, initialize, reinterpret_cast<void*>(&initialize_game),
                      &previousInitialize, "MBF initialize") &&
        install_chain(host, 0x455300, load, reinterpret_cast<void*>(&load_game), &previousLoad, "MBF load") &&
        install_chain(host, 0x450f50, saveBytes, reinterpret_cast<void*>(&save_game), &previousSave,
                      "MBF save");
    grid::clear(enabled ? grid::Block::none : grid::Block::unavailable);
    host->log("ModularFramework inventory hooks %s", enabled ? "ready" : "disabled: unknown binding");
}
} // namespace mbf::native
