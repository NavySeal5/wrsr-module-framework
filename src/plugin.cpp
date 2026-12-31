#include "building_scan.hpp"
#include "effects.hpp"
#include "equipment.hpp"
#include "grid.hpp"
#include "inventory_events.hpp"
#include "local_input.hpp"
#include "native_effects.hpp"
#include "native_people_hooks.hpp"
#include "native_section.hpp"
#include "native_status.hpp"
#include "native_storage_hooks.hpp"
#include "native_transformer.hpp"
#include "native_utilities_hooks.hpp"
#include "package_loader.hpp"
#include "production.hpp"
#include "providers.hpp"
#include "resource_requests.hpp"
#include "save_events.hpp"
#include "selectors.hpp"
#include <construction_resources_api.h>
#include <tesmio_api.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstring>
#include <string_view>
#ifdef MBF_DEVELOPER_PROBES
#include "production_test.hpp"
#include <charconv>
#endif

namespace {
static_assert(TSM_API_VERSION == 4u);
constexpr const char* ini = "plugins\\ModularFramework.ini";
// Settings and resource requests keep the original ID across display name changes.
constexpr const char* modId = "ModularFramework";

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
bool exclusionsReady{};
mbf::Names disabledPackages;
// One commit in each process.
mbf::PackageLoader packageLoader;
mbf::native::Options options{};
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
        const bool accepted = !delivery || delivery->enable(resource, modId) != 0;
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
#ifdef MBF_DEVELOPER_PROBES
int waste_target(const TsmHost& host) noexcept {
    constexpr auto key = "WasteProbeBuilding";

    int id = -1;
    if (host.configString) {
        char value[32]{};
        host.configString(ini, modId, key, value, sizeof(value), "-1");
        value[sizeof(value) - 1] = 0;
        const auto end = value + std::strlen(value);
        const auto parsed = std::from_chars(value, end, id);
        if (parsed.ec != std::errc{} || parsed.ptr != end || id < -1 || id > 999999) {
            host.log("ModularFramework invalid %s='%s', using -1", key, value);
            return -1;
        }
    } else if (host.configInt) {
        id = host.configInt(ini, modId, key, -1);
        if (id < -1 || id > 999999) {
            host.log("ModularFramework invalid %s=%d, using -1", key, id);
            return -1;
        }
    }
    return id;
}
#endif
bool enabled(const TsmHost& host, const char* key, bool fallback = true) noexcept {
    const int standard = fallback ? 1 : 0;
    if (host.configString) {
        char value[8]{};
        host.configString(ini, modId, key, value, static_cast<int>(sizeof(value)), fallback ? "1" : "0");
        if ((value[0] == '0' || value[0] == '1') && value[1] == '\0') {
            return value[0] == '1';
        }
        value[sizeof(value) - 1] = '\0';
        host.log("ModularFramework  invalid %s='%s', using %d", key, value, standard);
    } else if (host.configInt) {
        const int value = host.configInt(ini, modId, key, standard);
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
    host.configString(ini, modId, "DisabledPackages", value, static_cast<int>(sizeof(value)), "");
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
        if (!mbf::native::verified_build() || !mbf::native::inventory_ready()) {
            host.log(
                "ModularFramework  packages not loaded. The world initialization hook is not installed.");
            return;
        }
        // The native production hooks must go in at the normal time.
        if (found.production)
            mbf::production::require();
        if (found.waste)
            mbf::native::start_production_waste(host);
        if (found.pollution)
            mbf::native::start_pollution(host);
        const auto has = [&](std::initializer_list<const char*> names) {
            for (const auto* name : names)
                if (found.properties.contains(name))
                    return true;
            return false;
        };
        if (has({"mbf:worker_slots", "mbf:educated_worker_slots", "mbf:service_slots",
                 "mbf:resident_capacity", "mbf:living_quality", "mbf:passenger_capacity"}))
            mbf::native::start_people(host);
        if (has({"mbf:water_consumption", "mbf:sewage_production", "mbf:heating_consumption"}))
            mbf::native::start_utilities(host);
        if (has({"mbf:loading_speed", "mbf:unloading_speed"}))
            mbf::native::start_storage(host);
        if (!found.electricity.empty())
            mbf::native::start_electricity(host, found.electricity);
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
    mbf::native::notifyFailures = nullptr;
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
    *info = {"Module Framework", MBF_PLUGIN_VERSION};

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
    if (!host->provide(MBF_PROVIDERS_SERVICE_NAME, MBF_PROVIDERS_VERSION, &mbf::providers::service()))
        host->log("ModularFramework automatic provider service unavailable.");
    mbf::events::inventory = {};
    mbf::events::update(MBF_SAVE_UNAVAILABLE);
    if (!host->provide(MBF_SELECTOR_SERVICE, MBF_SELECTOR_VERSION, &mbf::selector_service()))
        host->log("ModularFramework selector service unavailable.");
    if (!host->provide(MBF_INVENTORY_EVENTS_SERVICE_NAME, MBF_INVENTORY_EVENTS_VERSION, &mbf::signals::api))
        host->log("ModularFramework inventory events unavailable.");
    if (!host->provide(MBF_SAVE_SERVICE_NAME, MBF_SAVE_VERSION, &mbf::events::api))
        host->log("ModularFramework  cannot publish UTF-8 save notifications.");
    if (!host->provide(MBF_SAVE_SERVICE_NAME, MBF_SAVE_ASCII_VERSION, &mbf::events::asciiApi))
        host->log("ModularFramework  cannot publish legacy ASCII save notifications.");

    options.moduleConstruction = enabled(*host, "ModuleConstruction");
    host->log("ModularFramework ModuleConstruction=%d", static_cast<int>(options.moduleConstruction));
#ifdef MBF_DEVELOPER_PROBES
    options.productionTest = enabled(*host, "ProductionTest", false);
    options.wasteBuilding = waste_target(*host);
    auto& constructionAsset = options.constructionAsset;
    constructionAsset[0] = 0;
    if (host->configString)
        host->configString(ini, modId, "ConstructionProbeAsset", constructionAsset, sizeof(constructionAsset),
                           "off");
    constructionAsset[65] = 0;
    if (std::strlen(constructionAsset) > 63 || std::strcmp(constructionAsset, "off") == 0)
        constructionAsset[0] = 0;
    host->log("ModularFramework ConstructionProbeAsset=%s", constructionAsset[0] ? constructionAsset : "off");
    host->log("ModularFramework WasteProbeBuilding=%d", options.wasteBuilding);
#endif
    try {
        read_disabled(*host);
        exclusionsReady = true;
        host->log("ModularFramework disabled packages=%zu", disabledPackages.size());
    } catch (...) {
        exclusionsReady = false;
        host->log("ModularFramework cannot read DisabledPackages. Skipping package discovery.");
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
#ifdef MBF_DEVELOPER_PROBES
        // Register the test modules before the native bindings read the profiles.
        const uint32_t assets = options.productionTest ? mbf::configure_production_test() : 0U;
        uiHost->log("ModularFramework ProductionTest=%d assets=%u", static_cast<int>(options.productionTest),
                    assets);
#endif
        mbf::native::start(*uiHost, options);
        if (exclusionsReady)
            scan_packages(*uiHost);
        scan_buildings(*uiHost);
        starting = false;
        log_requests();
        // A late failure needs only the loader callbacks. Do not retain a borrowed host for reports.
        static TsmHost reporter{};
        reporter.structSize = sizeof(reporter);
        reporter.log = uiHost->log;
        reporter.consume = uiHost->structSize >= offsetof(TsmHost, consume) + sizeof(uiHost->consume)
                               ? uiHost->consume
                               : nullptr;
        mbf::native::notifyFailures = []() noexcept { mbf::native::report_hooks(reporter); };
        mbf::native::report_hooks(reporter);
    }
    // Consumers can already hold service pointers. Keep the provider loaded.
    return 0;
}
