#include "building_scan.hpp"
#include "effects.hpp"
#include "equipment.hpp"
#include "grid.hpp"
#include "local_input.hpp"
#include "native_section.hpp"
#include "native_transformer.hpp"
#include "package_loader.hpp"
#include "production.hpp"
#include "production_test.hpp"
#include "resource_requests.hpp"
#include "save_events.hpp"
#include <construction_resources_api.h>
#include <tesmio_api.h>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstring>
#include <string_view>

namespace {
static_assert(TSM_API_VERSION == 4u);
constexpr const char* ini = "plugins\\ModularFramework.ini";
constexpr const char* name = "ModularFramework";

const TsmHost* uiHost{};
const TsmHost* logHost{};
void report_equipment(const char* reason) noexcept {
    if (logHost)
        logHost->log("ModularFramework  equipment rejected: %s", reason);
}
void report_type(const char* asset, uint32_t profile, uint32_t game) noexcept {
    if (logHost)
        logHost->log("ModularFramework  building type differs asset=%.63s profile=%u game=%u", asset, profile,
                     game);
}
bool packageScan{};
mbf::Names disabledPackages;
// One commit in each process.
mbf::PackageLoader packageLoader;
bool showModules{}, moduleConstruction{}, productionTest{};
uint32_t connectionFamilies{~0U};
int wasteBuilding{-1};
char constructionAsset[66]{};
long long milliseconds(std::chrono::steady_clock::time_point start) {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start)
        .count();
}
// Construction Resources. Null if it is not installed or is off.
const ConstructionResourcesApi* delivery{};
// The requests of TsmPluginStart go into one log line. A later request has its own line.
bool starting{}, missingLogged{};
std::string requestedNames, refusedNames;
void log_requests() noexcept {
    if (!logHost)
        return;
    if (!requestedNames.empty()) {
        if (delivery)
            logHost->log("ModularFramework  requested construction resources: %s", requestedNames.c_str());
        else if (!missingLogged) {
            missingLogged = true;
            logHost->log("ModularFramework  offices cannot deliver: %s. Install or enable Construction "
                         "Resources.",
                         requestedNames.c_str());
        }
    }
    if (!refusedNames.empty())
        logHost->log("ModularFramework  Construction Resources refused: %s", refusedNames.c_str());
    requestedNames.clear();
    refusedNames.clear();
}
void request_resource(const char* resource) noexcept {
    try {
        const bool accepted = !delivery || delivery->enable(resource, name) != 0;
        auto& list = accepted ? requestedNames : refusedNames;
        if (!list.empty())
            list += ", ";
        list += resource;
        if (!starting)
            log_requests();
    } catch (...) { // NOLINT(bugprone-empty-catch): only the log line is lost.
    }
}
void connect_delivery(const TsmHost& host) noexcept {
    delivery = nullptr;
    if (host.structSize >= offsetof(TsmHost, consume) + sizeof(host.consume) && host.consume) {
        const auto* api = static_cast<const ConstructionResourcesApi*>(
            host.consume(CONSTRUCTION_RESOURCES_SERVICE, CONSTRUCTION_RESOURCES_API_VERSION));
        if (api &&
            api->structSize >= offsetof(ConstructionResourcesApi, isEnabled) + sizeof(api->isEnabled) &&
            api->enable && api->isEnabled)
            delivery = api;
    }
    mbf::native::set_delivery(delivery ? delivery->isEnabled : nullptr);
    mbf::resources::set_sink(request_resource);
}
void scan_buildings(const TsmHost& host) noexcept {
    try {
        const auto start = std::chrono::steady_clock::now();
        const auto roots = mbf::local::item_roots();
        auto found = mbf::scan_building_costs(roots);
        mbf::native::cache_buildings(std::move(found.buildings));
        host.log("ModularFramework  building costs read files=%zu rejected=%zu ms=%lld", found.files,
                 found.rejected, milliseconds(start));
    } catch (...) {
        host.log("ModularFramework  cannot read the building costs");
    }
}
int waste_target(const TsmHost& host) noexcept {
    constexpr auto key = "WasteProbeBuilding";

    int id = -1;
    if (host.configString) {
        char value[32]{};
        host.configString(ini, name, key, value, sizeof(value), "-1");
        value[sizeof(value) - 1] = 0;
        const auto end = value + std::strlen(value);
        const auto parsed = std::from_chars(value, end, id);
        if (parsed.ec != std::errc{} || parsed.ptr != end || id < -1 || id > 999999) {
            host.log("ModularFramework invalid %s='%s', using -1", key, value);
            return -1;
        }
    } else if (host.configInt) {
        id = host.configInt(ini, name, key, -1);
        if (id < -1 || id > 999999) {
            host.log("ModularFramework invalid %s=%d, using -1", key, id);
            return -1;
        }
    }
    return id;
}
bool enabled(const TsmHost& host, const char* key, bool fallback = true) noexcept {
    const int standard = fallback ? 1 : 0;
    if (host.configString) {
        char value[8]{};
        host.configString(ini, name, key, value, static_cast<int>(sizeof(value)), fallback ? "1" : "0");
        if ((value[0] == '0' || value[0] == '1') && value[1] == '\0') {
            return value[0] == '1';
        }
        value[sizeof(value) - 1] = '\0';
        host.log("ModularFramework  invalid %s='%s', using %d", key, value, standard);
    } else if (host.configInt) {
        const int value = host.configInt(ini, name, key, standard);
        if (value == 0 || value == 1) {
            return value == 1;
        }
        host.log("ModularFramework  invalid %s=%d, using %d", key, value, standard);
    }
    return fallback;
}
void read_disabled(const TsmHost& host) {
    disabledPackages.clear();
    if (!host.configString)
        return;
    char value[2048]{};
    host.configString(ini, name, "DisabledPackages", value, static_cast<int>(sizeof(value)), "");
    value[sizeof(value) - 1] = 0;
    std::string_view rest(value);
    if (rest.size() == sizeof(value) - 1)
        host.log("ModularFramework  DisabledPackages is too long. The end of the list can be lost.");
    while (!rest.empty()) {
        const auto comma = rest.find(',');
        auto id = rest.substr(0, comma);
        rest.remove_prefix(comma == std::string_view::npos ? rest.size() : comma + 1);
        const auto first = id.find_first_not_of(" \t");
        if (first == std::string_view::npos)
            continue;
        id = id.substr(first, id.find_last_not_of(" \t") - first + 1);
        if (mbf::package_name(id))
            disabledPackages.emplace(id);
        else
            host.log("ModularFramework  invalid DisabledPackages entry '%.*s'",
                     static_cast<int>(std::min<size_t>(id.size(), 125)), id.data());
    }
}
void log_messages(const std::vector<mbf::PackageMessage>& messages) {
    for (const auto& message : messages)
        logHost->log(message.rejected ? "ModularFramework  package rejected: %.768s"
                                      : "ModularFramework  package warning: %.768s",
                     message.text.c_str());
}
void commit_packages() noexcept {
    try {
        const auto start = std::chrono::steady_clock::now();
        const auto report = packageLoader.commit([](const char* name) -> const MbfCapacityApi* {
            if (!logHost || logHost->structSize < offsetof(TsmHost, consume) + sizeof(logHost->consume) ||
                !logHost->consume)
                return nullptr;
            if (const auto* api = logHost->consume(name, MBF_CAPACITY_COST_VERSION))
                return static_cast<const MbfCapacityApi*>(api);
            if (const auto* api = logHost->consume(name, MBF_CAPACITY_FIT_VERSION))
                return static_cast<const MbfCapacityApi*>(api);
            return static_cast<const MbfCapacityApi*>(logHost->consume(name, MBF_CAPACITY_VERSION));
        });
        if (!report || !logHost)
            return;
        log_messages(report->messages);
        for (const auto& package : report->accepted)
            logHost->log("ModularFramework  package %.125s %u.%u.%u accepted equipment=%zu profiles=%zu "
                         "path=%.512s",
                         package.id.c_str(), package.version[0], package.version[1], package.version[2],
                         package.equipment, package.profiles, package.path.c_str());
        logHost->log("ModularFramework  packages loaded accepted=%zu rejected=%zu ms=%lld",
                     report->accepted.size(), report->rejected, milliseconds(start));
    } catch (...) {
        if (logHost)
            logHost->log("ModularFramework  cannot load the packages");
    }
}
void scan_packages(const TsmHost& host) noexcept {
    try {
        const auto start = std::chrono::steady_clock::now();
        const auto roots = mbf::local::item_roots();
        const auto found = packageLoader.prepare(roots, disabledPackages);
        log_messages(found.messages);
        host.log("ModularFramework  packages read accepted=%zu rejected=%zu ms=%lld", found.accepted,
                 found.rejected, milliseconds(start));
        if (!found.accepted)
            return;
        if (!mbf::native::inventory_ready()) {
            host.log(
                "ModularFramework  packages not loaded. The world initialization hook is not installed.");
            return;
        }
        // The native production hooks must go in at the normal time.
        if (found.production)
            mbf::production::require();
        mbf::native::set_world_start(commit_packages);
    } catch (...) {
        host.log("ModularFramework  cannot read the packages");
    }
}
} // namespace

extern "C" __declspec(dllexport) unsigned TsmPluginApiVersion() noexcept {
    return TSM_API_VERSION;
}

extern "C" __declspec(dllexport) int TsmPluginInit(const TsmHost* host, TsmPluginInfo* info) noexcept {
    uiHost = nullptr;
    logHost = nullptr;
    mbf::set_diagnostic(nullptr);
    mbf::grid::set_type_report(nullptr);
    mbf::native::set_world_start(nullptr);
    mbf::resources::set_sink(nullptr);
    delivery = nullptr;
    starting = missingLogged = false;
    requestedNames.clear();
    refusedNames.clear();
    if (!host || !info || host->structSize < offsetof(TsmHost, log) + sizeof(host->log) || !host->log) {
        return 1;
    }
    if (host->apiVersion < TSM_API_VERSION ||
        host->structSize < offsetof(TsmHost, provide) + sizeof(host->provide) || !host->provide) {
        host->log("ModularFramework  requires TesmioLoader API 4 with service publication");
        return 1;
    }
    *info = {name, MBF_PLUGIN_VERSION};
    const bool active = enabled(*host, "Enabled");
    host->log("ModularFramework  Enabled=%d", static_cast<int>(active));
    if (!active) {
        return 1;
    }
    // A consumer can load equipment as soon as the service is published.
    logHost = host;
    mbf::set_diagnostic(report_equipment);
    mbf::grid::set_type_report(report_type);
    if (!host->provide(MBF_SERVICE_NAME, MBF_API_VERSION, &mbf::equipment_service())) {
        mbf::set_diagnostic(nullptr);
        mbf::grid::set_type_report(nullptr);
        logHost = nullptr;
        host->log("ModularFramework  cannot publish %s v%u", MBF_SERVICE_NAME, MBF_API_VERSION);
        return 1;
    }
    host->log("ModularFramework  published %s v%u", MBF_SERVICE_NAME, MBF_API_VERSION);
    mbf::events::inventory = {};
    mbf::events::update(MBF_SAVE_UNAVAILABLE);
    if (!host->provide(MBF_SAVE_SERVICE_NAME, MBF_SAVE_VERSION, &mbf::events::api))
        host->log("ModularFramework  cannot publish UTF-8 save notifications.");
    if (!host->provide(MBF_SAVE_SERVICE_NAME, MBF_SAVE_ASCII_VERSION, &mbf::events::asciiApi))
        host->log("ModularFramework  cannot publish legacy ASCII save notifications.");
    const bool probe = enabled(*host, "ModulesProbe");
    host->log("ModularFramework  ModulesProbe=%d", static_cast<int>(probe));
    showModules = probe;
    moduleConstruction = enabled(*host, "ModuleConstruction");
    productionTest = enabled(*host, "ProductionTest", false);
    // Bit numbers follow mbf::transformer::Family. Power (bit 0) has no setting.
    connectionFamilies = 1;
    unsigned family = 1;
    for (auto key : {"ConnectionHeating", "ConnectionSteam", "ConnectionWater", "ConnectionSewage",
                     "ConnectionBulk", "ConnectionConveyor", "ConnectionPipe"}) {
        connectionFamilies |= static_cast<uint32_t>(enabled(*host, key)) << family;
        ++family;
    }
    host->log("ModularFramework ConnectionFamilies=0x%X", connectionFamilies);
    wasteBuilding = waste_target(*host);
    if (host->configString)
        host->configString(ini, name, "ConstructionProbeAsset", constructionAsset, sizeof(constructionAsset),
                           "off");
    constructionAsset[65] = 0;
    if (std::strlen(constructionAsset) > 63 || std::strcmp(constructionAsset, "off") == 0)
        constructionAsset[0] = 0;
    host->log("ModularFramework ConstructionProbeAsset=%s", constructionAsset[0] ? constructionAsset : "off");
    host->log("ModularFramework WasteProbeBuilding=%d", wasteBuilding);
    packageScan = enabled(*host, "PackageScan", false);
    host->log("ModularFramework PackageScan=%d", static_cast<int>(packageScan));
    try {
        read_disabled(*host);
    } catch (...) {
        packageScan = false;
        host->log("ModularFramework  cannot read DisabledPackages. PackageScan is off.");
    }
    mbf::native::configure_removal(*host);
    mbf::native::prepare_production(*host);
    uiHost = host;
    return 0;
}

extern "C" __declspec(dllexport) int TsmPluginStart() noexcept {
    if (uiHost) {
        // The requests close when the game stores the first building definition. Send them now.
        starting = true;
        connect_delivery(*uiHost);
        // Register the test modules before the native bindings read the profiles.
        const uint32_t assets = productionTest ? mbf::configure_production_test() : 0U;
        uiHost->log("ModularFramework ProductionTest=%d assets=%u", static_cast<int>(productionTest), assets);
        mbf::native::start(*uiHost, showModules, wasteBuilding, constructionAsset, moduleConstruction,
                           connectionFamilies);
        if (packageScan)
            scan_packages(*uiHost);
        // Only the Modules window can install a connection module.
        if (showModules)
            scan_buildings(*uiHost);
        starting = false;
        log_requests();
    }
    // Consumers can already hold service pointers. Keep the provider loaded.
    return 0;
}
