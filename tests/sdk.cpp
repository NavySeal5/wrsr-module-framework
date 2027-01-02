#include "native_section.hpp"
#include "native_status.hpp"
#include "package_loader.hpp"
#include "save_events.hpp"
#include <catch2/catch_test_macros.hpp>
#include <construction_resources_api.h>
#include <mbf/api.h>
#include <mbf/grid.h>
#include <mbf/inventory_events.h>
#include <mbf/production.h>
#include <mbf/providers.h>
#include <mbf/selectors.h>
#include <mbf/wear.h>
#include <tesmio_api.h>
#include <vanilla_ui_extender_api.h>

#include <algorithm>
#include <array>
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mbf/effects.h>
#include <string>
#include <string_view>
#include <vector>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "native_hook.hpp"
#include <windows.h>

extern "C" unsigned TsmPluginApiVersion() noexcept;
extern "C" int TsmPluginInit(const TsmHost*, TsmPluginInfo*) noexcept;
extern "C" int TsmPluginStart() noexcept;

namespace {
std::vector<std::string> logged;
void log_line(const char* format, ...) {
    char text[512]{};
    va_list args;
    va_start(args, format);
    (void)std::vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    logged.emplace_back(text);
}
const MbfApi* published = nullptr;
const MbfInventoryEventsApi* inventoryEvents{};
const MbfSaveApi* saveApi{};
const MbfSaveApi* asciiApi{};
const MbfProvidersApi* providerService{};
const MbfSelectorApi* selectorService{};
int publish(const char* name, unsigned version, const void* table) {
    if (!std::strcmp(name, MBF_SELECTOR_SERVICE) && version == MBF_SELECTOR_VERSION) {
        selectorService = static_cast<const MbfSelectorApi*>(table);
        return 1;
    }
    if (!std::strcmp(name, MBF_PROVIDERS_SERVICE_NAME) && version == MBF_PROVIDERS_VERSION) {
        providerService = static_cast<const MbfProvidersApi*>(table);
        return 1;
    }
    if (!std::strcmp(name, MBF_INVENTORY_EVENTS_SERVICE_NAME) && version == MBF_INVENTORY_EVENTS_VERSION) {
        inventoryEvents = static_cast<const MbfInventoryEventsApi*>(table);
        return 1;
    }
    if (!std::strcmp(name, MBF_SAVE_SERVICE_NAME) && version == MBF_SAVE_ASCII_VERSION) {
        asciiApi = static_cast<const MbfSaveApi*>(table);
        return 1;
    }
    if (!std::strcmp(name, MBF_SAVE_SERVICE_NAME) && version == MBF_SAVE_VERSION) {
        saveApi = static_cast<const MbfSaveApi*>(table);
        return 1;
    }
    if (std::strcmp(name, "mbf.framework") || version != 2u || published) {
        return 0;
    }
    published = static_cast<const MbfApi*>(table);
    return 1;
}
TsmHost mock_host() {
    published = nullptr;
    TsmHost host{};
    host.apiVersion = TSM_API_VERSION;
    host.structSize = sizeof(host);
    host.log = log_line;
    host.provide = publish;
    return host;
}
} // namespace

TEST_CASE("GRML jumps require an intact continuation and a verified bridge") {
    using Byte = unsigned char;
    constexpr Byte original[16]{0x40, 0x55, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56};
    Byte bytes[16]{};
    std::memcpy(bytes, original, sizeof bytes);
    bytes[0] = 0xe9;
    auto* page = static_cast<Byte*>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    REQUIRE(page);
    const std::int32_t delta = 64 - 5;
    std::memcpy(bytes + 1, &delta, 4);
    std::memcpy(page, bytes, sizeof bytes);
    auto* target = reinterpret_cast<void*>(&log_line);
    std::memcpy(page + 64, "\xff\x25\0\0\0\0", 6);
    std::memcpy(page + 70, &target, sizeof target);
    CHECK_FALSE(grml_chain::destination(page, bytes, original));
    DWORD old{};
    REQUIRE(VirtualProtect(page, 4096, PAGE_EXECUTE_READ, &old));
    CHECK(grml_chain::destination(page, bytes, original) == target);
    bytes[5] ^= 1;
    CHECK_FALSE(grml_chain::destination(page, bytes, original));
    TsmHost loader{};
    loader.log = log_line;
    loader.exeBase = page;
    loader.exeSize = 4096;
    loader.installInlineHook = [](void*, void*, void**, const Byte*, size_t, const char*) {
        FAIL("Do not give a relative jump to the Tesmio installer");
        return 0;
    };
    void* previous{};
    CHECK_FALSE(mbf::native::install_chain(&loader, 0, original, reinterpret_cast<void*>(&mock_host),
                                           &previous, "test"));
    CHECK(VirtualFree(page, 0, MEM_RELEASE));
}

TEST_CASE("The extender receives startup and late hook failures once per failed feature") {
    using namespace mbf::native;
    static TsmVanillaUIExtenderApi api{};
    static std::vector<std::wstring> reasons;
    reasons.clear();
    auto host = mock_host();
    TsmPluginInfo info{};
    REQUIRE(TsmPluginInit(&host, &info) == 0);
    host.consume = [](const char* name, unsigned version) -> const void* {
        return !std::strcmp(name, TSM_SERVICE_VANILLA_UI_EXTENDER) &&
                       version == TSM_VANILLA_UI_EXTENDER_VERSION
                   ? &api
                   : nullptr;
    };
    api.structSize = sizeof(api);
    api.reportProblem = [](const TsmProblem* issue) {
        if (issue && issue->structSize == sizeof(TsmProblem) && issue->mod &&
            std::wstring_view(issue->mod) == L"Module Framework" && issue->reason)
            reasons.emplace_back(issue->reason);
        return 1;
    };
    report(Route::load, false);
    report(Route::unload, true);
    report(Route::production_ui, false);
    CHECK(reasons.empty());
    REQUIRE(TsmPluginStart() == 0);
    REQUIRE(reasons.size() == 1);
    CHECK(reasons.front().find(L"cargo loading") != std::wstring::npos);
    CHECK(reasons.front().find(L"production display") != std::wstring::npos);
    CHECK(reasons.front().find(L"cargo unloading") == std::wstring::npos);
    CHECK(reasons.front().find(L"water loading") == std::wstring::npos);
    // The loader callbacks must remain available independently of the startup host record.
    const auto consume = host.consume;
    host.consume = nullptr;
    report(Route::load, false);
    CHECK(reasons.size() == 1);
    report(Route::unload, false);
    REQUIRE(reasons.size() == 2);
    CHECK(reasons.back().find(L"cargo unloading") != std::wstring::npos);
    host.consume = consume;
    notifyFailures = nullptr;
    reasons.clear();
    for (size_t i = 0; i < routeCount; ++i) {
        const auto route = static_cast<Route>(i);
        report(route, true);
        report(route, false);
    }
    report_hooks(host);
    REQUIRE(reasons.size() > 1);
    for (const auto& text : reasons) {
        CHECK(text.size() <= 255);
        CHECK(text.ends_with(L"See tesmioloader.log."));
    }
    for (auto& value : routeStatus)
        value = Availability::off;
    api.structSize = offsetof(TsmVanillaUIExtenderApi, reportProblem);
    reasons.clear();
    logged.clear();
    report(Route::clock, false);
    report_hooks(host);
    CHECK(reasons.empty());
    REQUIRE_FALSE(logged.empty());
    CHECK(logged.back().find("provider clock") != std::string::npos);
    api.structSize = sizeof(api);
    api.reportProblem = [](const TsmProblem*) { return 0; };
    report(Route::inventory, false);
    report_hooks(host);
    CHECK(logged.back().find("module inventory") != std::string::npos);
    for (auto& value : routeStatus)
        value = Availability::off;
}

TEST_CASE("Save notifications identify a slot after inventory replacement") {
    auto host = mock_host();
    TsmPluginInfo info{};
    saveApi = nullptr;
    asciiApi = nullptr;
    REQUIRE(TsmPluginInit(&host, &info) == 0);
    REQUIRE(inventoryEvents);
    REQUIRE(inventoryEvents->version == 1);
    REQUIRE(inventoryEvents->structSize == sizeof(MbfInventoryEventsApi));
    REQUIRE(saveApi);
    REQUIRE(asciiApi);
    REQUIRE(asciiApi->apiVersion == 1);
    REQUIRE(asciiApi->structSize == saveApi->structSize);
    REQUIRE(saveApi->structSize >= sizeof(MbfSaveApi));
    REQUIRE(saveApi->apiVersion == MBF_SAVE_VERSION);
    REQUIRE(saveApi->structSize >= sizeof(MbfSaveIdentityApi));
    const auto* details = reinterpret_cast<const MbfSaveIdentityApi*>(saveApi);
    REQUIRE(details->identityVersion == MBF_SAVE_IDENTITY_VERSION);
    MbfSaveSnapshot snapshot{};
    CHECK(details->snapshot(&snapshot) == MBF_INVALID);
    snapshot.structSize = sizeof(snapshot);
    REQUIRE(details->snapshot(&snapshot) == MBF_OK);
    CHECK(snapshot.status == MBF_SAVE_UNAVAILABLE);
    uint64_t instance = 8;
    CHECK(details->buildingId(1, &instance) == MBF_STALE);
    CHECK(instance == 8);
    CHECK(details->buildingId(1, nullptr) == MBF_INVALID);
    mbf::events::update(MBF_SAVE_VERIFIED, "0123456789abcdef0123456789abcdef");
    REQUIRE(details->snapshot(&snapshot) == MBF_OK);
    CHECK(snapshot.status == MBF_SAVE_VERIFIED);
    CHECK(std::string_view(snapshot.id) == "0123456789abcdef0123456789abcdef");
    for (auto state : {MBF_SAVE_WAITING, MBF_SAVE_UNMARKED, MBF_SAVE_REJECTED, MBF_SAVE_NEW}) {
        mbf::events::update(state);
        REQUIRE(details->snapshot(&snapshot) == MBF_OK);
        CHECK(snapshot.status == state);
        CHECK(!snapshot.id[0]);
    }
    static std::vector<std::string> events;
    events.clear();
    const MbfSaved fn = [](uint64_t serial, const char* slot) {
        events.push_back(std::to_string(serial) + "/" + slot);
    };
    CHECK(saveApi->subscribe(nullptr) == MBF_INVALID);
    REQUIRE(saveApi->subscribe(fn) == MBF_OK);
    CHECK(saveApi->subscribe(fn) == MBF_DUPLICATE);
    CHECK(asciiApi->subscribe(fn) == MBF_DUPLICATE);
    REQUIRE(asciiApi->subscribe([](uint64_t serial, const char* slot) {
        events.push_back("old" + std::to_string(serial) + "/" + slot);
    }) == MBF_OK);
    for (auto bad : {"../bad", "x\\y", "x:", "bad.", "bad ", "\x7f", "a\nb"})
        CHECK_FALSE(mbf::events::inventory.saved(bad));
    CHECK(mbf::events::inventory.saved("manual"));
    CHECK_FALSE(mbf::events::inventory.saved(L"café"));
    CHECK_FALSE(mbf::events::inventory.saved(L"工場"));
    CHECK(mbf::events::inventory.saved("autosave2"));
    CHECK(events == std::vector<std::string>{"1/manual", "old1/manual", "2/café", "3/工場", "4/autosave2",
                                             "old4/autosave2"});
}

TEST_CASE("Init publishes the service before Start without a dependent plugin") {
    auto host = mock_host();
    TsmPluginInfo info{};
    REQUIRE(TsmPluginApiVersion() == TSM_API_VERSION);
    REQUIRE(TsmPluginInit(&host, &info) == 0);
    REQUIRE(std::string_view(info.name) == "Module Framework");
    REQUIRE(mbfApiCompatible(published));
    REQUIRE(providerService);
    REQUIRE(selectorService);
    CHECK(selectorService->registerSelector);
    CHECK(providerService->version == MBF_PROVIDERS_VERSION);
    CHECK(providerService->registerBehaviour);
    CHECK(providerService->registerProvider);
    REQUIRE(published->registerEquipment != nullptr);
    REQUIRE(published->findEquipment != nullptr);
    REQUIRE(mbfInventoryCompatible(published->inventory));
    const auto* production = mbfProduction(published);
    REQUIRE(production);
    REQUIRE(mbfEffects(published));
    REQUIRE(mbfReplacement(published));
    REQUIRE(mbfReplacement(published)->configureReplacement("no_profile", nullptr, 0, nullptr) ==
            MBF_NOT_FOUND);
    // The test program is not the game. Registration installs nothing.
    REQUIRE(production->registerSource("heating_test_asset",
                                       [](const void*, const char*, double, double, uint32_t,
                                          MbfProductionValues*) -> uint32_t { return MBF_ERROR; }) == MBF_OK);
    REQUIRE(production->features() == 0);
    const auto* wear = mbfWear(published);
    REQUIRE(wear);
    MbfWear reading{sizeof(reading), 7};
    REQUIRE(wear->read(&reading, "heating_test_asset", 0, 0, &reading) == MBF_DENIED);
    const MbfEquipment part{sizeof(MbfEquipment), "sample:lamp", "sample:fixture", 1};
    const auto* rules = mbfWearRules(published);
    REQUIRE(rules);
    REQUIRE(rules->wear.structSize == sizeof(MbfWearRulesApi));
    REQUIRE(rules->bindBuilding(part.id, .25) == MBF_NOT_FOUND);
    REQUIRE(published->registerEquipment(&part) == MBF_OK);
    REQUIRE(rules->bindBuilding(part.id, .25) == MBF_OK);
    REQUIRE(TsmPluginStart() == 0);
    // An unverified executable never gets a reader.
    REQUIRE(wear->read(&reading, "heating_test_asset", 0, 0, &reading) == MBF_DENIED);
    REQUIRE(reading.building == 7);
    REQUIRE(published->findEquipment(part.id) != nullptr);
}

TEST_CASE("Startup reads only the supported framework settings and Debug probes") {
    auto host = mock_host();
    TsmPluginInfo info{};
    static std::vector<std::string> keys;
    keys.clear();
    host.configString = [](const char* path, const char* section, const char* key, char* result, int size,
                           const char* fallback) {
        if (std::string_view(section) == "ModularFramework") {
            CHECK(std::string_view(path) == "plugins\\ModularFramework.ini");
            keys.emplace_back(key);
            if (std::string_view(key) == "ModuleConstruction")
                CHECK(std::string_view(fallback) == "1");
            if (std::string_view(key) == "DisabledPackages")
                CHECK(std::string_view(fallback).empty());
        }
        strcpy_s(result, static_cast<size_t>(size), fallback);
        return 1;
    };
    REQUIRE(TsmPluginInit(&host, &info) == 0);
    REQUIRE(TsmPluginStart() == 0);
    std::vector<std::string> expected{"DisabledPackages", "ModuleConstruction"};
#ifdef MBF_DEVELOPER_PROBES
    expected.insert(expected.end(), {"ConstructionProbeAsset", "ProductionTest", "WasteProbeBuilding"});
#endif
    std::sort(expected.begin(), expected.end());
    std::sort(keys.begin(), keys.end());
    CHECK(keys == expected);
    CHECK(published->findEquipment("mbftest:boost_scale") == nullptr);
}

TEST_CASE("Reject unsupported hosts before publication") {
    auto host = mock_host();
    TsmPluginInfo info{};
    REQUIRE(TsmPluginInit(nullptr, &info) != 0);
    REQUIRE(TsmPluginInit(&host, nullptr) != 0);
    host.structSize = offsetof(TsmHost, provide);
    REQUIRE(TsmPluginInit(&host, &info) != 0);
    host.structSize = sizeof(host);
    host.apiVersion = 3;
    REQUIRE(TsmPluginInit(&host, &info) != 0);
    host.apiVersion = TSM_API_VERSION;
    CHECK(published == nullptr);
    host.provide = nullptr;
    REQUIRE(TsmPluginInit(&host, &info) != 0);
    host.provide = [](const char*, unsigned, const void*) -> int { return 0; };
    REQUIRE(TsmPluginInit(&host, &info) != 0);
}

TEST_CASE("Modules require the building section extension and skip unrelated buildings") {
    auto host = mock_host();
    using mbf::native::register_modules;
    REQUIRE_FALSE(register_modules(host));
    static TsmVanillaUIExtenderApi api{};
    static TsmBuildingSection section{};
    host.consume = [](const char* name, unsigned version) -> const void* {
        if (std::strcmp(name, TSM_SERVICE_VANILLA_UI_EXTENDER) || version != 1)
            return nullptr;
        return &api;
    };
    api.registerBuildingSection = [](const TsmBuildingSection* p) {
        section = *p;
        return 1;
    };
    api.structSize = offsetof(TsmVanillaUIExtenderApi, registerBuildingSection);
    REQUIRE_FALSE(register_modules(host));
    api.structSize = sizeof(api);
    REQUIRE_FALSE(register_modules(host));
    static int topCalls{};
    api.registerBuildingSectionAt = [](const TsmBuildingSection* p, int placement, const char* anchor,
                                       int missing) {
        if (placement != VUE_TOP || anchor || missing != VUE_SKIP)
            return 0;
        section = *p;
        ++topCalls;
        return 1;
    };
    api.structSize = offsetof(TsmVanillaUIExtenderApi, registerBuildingSectionAt);
    REQUIRE_FALSE(register_modules(host));
    REQUIRE(topCalls == 0);
    api.structSize = sizeof(api);
    REQUIRE(register_modules(host));
    REQUIRE(topCalls == 1);
    REQUIRE(std::string_view(section.id) == "mbf.modules");
    REQUIRE(std::wstring_view(section.title) == L"Modules");
    REQUIRE(section.draw);
    TsmBuildingFrame frame{};
    frame.asset = "unrelated";
    CHECK_FALSE(section.visible(&frame, section.userData));
}

TEST_CASE("The library requires the sidebar and a working icon, independently of building sections") {
    using mbf::native::register_library;
    auto host = mock_host();
    REQUIRE_FALSE(register_library(host));
    static TsmVanillaUIExtenderApi api{};
    static TsmSidebarAction button{};
    static bool found{}, problem{};
    host.consume = [](const char* name, unsigned version) -> const void* {
        return std::strcmp(name, TSM_SERVICE_VANILLA_UI_EXTENDER) == 0 && version == 1 ? &api : nullptr;
    };
    api.useIcon = [](const char* id, const char* path) {
        return int(found && !std::strcmp(id, "mbf_library") && !std::strcmp(path, "editor/maintab_list.png"));
    };
    api.registerSidebarAction = [](const TsmSidebarAction* action) {
        button = *action;
        return 1;
    };
    api.reportProblem = [](const TsmProblem* issue) {
        problem = issue->reason && issue->mod && std::wstring_view(issue->mod) == L"Module Framework";
        return 1;
    };
    api.structSize = offsetof(TsmVanillaUIExtenderApi, useIcon);
    CHECK_FALSE(register_library(host));
    CHECK(problem);
    problem = false;
    api.structSize = sizeof(api);
    CHECK_FALSE(register_library(host));
    CHECK(problem);
    CHECK_FALSE(button.onClick);
    found = true;
    REQUIRE(register_library(host));
    REQUIRE(button.onClick);
    CHECK(button.userData == &host);
    CHECK(std::string_view(button.id) == "mbf_library");
    CHECK(std::wstring_view(button.title) == L"Module Library");
    REQUIRE(mbf::native::toggle_library(nullptr));
    logged.clear();
    button.onClick(button.userData);
    CHECK_FALSE(mbf::native::installer_open());
    CHECK(logged.empty());
}

TEST_CASE("The host log receives the reason for rejected equipment") {
    auto host = mock_host();
    TsmPluginInfo info{};
    REQUIRE(TsmPluginInit(&host, &info) == 0);
    const auto* effects = mbfEffects(published);
    REQUIRE(effects);
    constexpr char bad[] = "{\n \"other\": 1}";
    logged.clear();
    REQUIRE(effects->loadEquipment("sample", bad, sizeof(bad) - 1) == MBF_INVALID);
    REQUIRE(logged.size() == 1);
    CHECK(logged[0] ==
          "ModularFramework  equipment rejected: sample/equipment.jsonc:2:2: Unknown package property");
    // A failed service publication must release the log callback.
    host.provide = [](const char*, unsigned, const void*) -> int { return 0; };
    REQUIRE(TsmPluginInit(&host, &info) != 0);
    logged.clear();
    REQUIRE(effects->loadEquipment("sample", bad, sizeof(bad) - 1) == MBF_INVALID);
    CHECK(logged.empty());
}

namespace {
bool logged_text(std::string_view text) {
    for (const auto& line : logged)
        if (line.find(text) != std::string::npos)
            return true;
    return false;
}
// The test program stands for the game. Its folder contains the local items.
struct LocalItems {
    std::filesystem::path root;
    LocalItems() {
        wchar_t path[MAX_PATH]{};
        const auto n = GetModuleFileNameW(nullptr, path, MAX_PATH);
        REQUIRE((n && n < MAX_PATH));
        root = std::filesystem::path(path).parent_path() / "media_soviet";
        std::filesystem::remove_all(root);
        add("1", "sdk.pack");
        add("2", "sdk.off");
    }
    void add(const char* item, const std::string& id) const {
        const auto folder = root / "workshop_wip" / item / "mbf";
        std::filesystem::create_directories(folder);
        std::ofstream(folder / "manifest.jsonc")
            << "{\"format\":1,\"id\":\"" << id << "\",\"version\":\"1.0.0\",\"definitions\":[\"e.json\"]}";
        std::ofstream(folder / "e.json") << "{\"version\":1,\"equipment\":[{\"id\":\"" << id
                                         << ":a\",\"category\":\"" << id << ":unit\",\"slots\":1}]}";
    }
    ~LocalItems() {
        std::error_code ignored;
        std::filesystem::remove_all(root, ignored);
    }
};
} // namespace

TEST_CASE("Only active packages request the native effects that they use") {
    const LocalItems items;
    std::ofstream(items.root / "workshop_wip/2/mbf/e.json") << R"({
        "version":1,"equipment":[{"id":"sdk.off:a","category":"sdk.off:unit","slots":1,"effects":[
            {"id":"sdk.off:jobs","property":"mbf:worker_slots","group":"mbf:additive","value":0.1},
            {"id":"sdk.off:heat","property":"mbf:heating_consumption","group":"mbf:additive","value":0.1},
            {"id":"sdk.off:load","property":"mbf:loading_speed","group":"mbf:additive","value":0.1},
            {"id":"sdk.off:lamp","property":"mbf:electricity_consumption","component":"lighting","group":"mbf:additive","value":0.1}
        ]}]})";
    const std::array roots{items.root / "workshop_wip"};
    mbf::PackageLoader loader;
    const auto active = loader.prepare(roots, {});
    REQUIRE(active.accepted == 2);
    CHECK(active.properties == mbf::Names{"mbf:worker_slots", "mbf:heating_consumption", "mbf:loading_speed",
                                          "mbf:electricity_consumption"});
    CHECK(active.electricity == mbf::Names{"lighting"});
    CHECK_FALSE(active.production);
    const auto excluded = loader.prepare(roots, {"sdk.off"});
    REQUIRE(excluded.accepted == 1);
    CHECK(excluded.properties.empty());
    CHECK(excluded.electricity.empty());
}

TEST_CASE("Package discovery and the building scan run without a settings file") {
    const LocalItems items;
    auto host = mock_host();
    TsmPluginInfo info{};
    logged.clear();
    REQUIRE(TsmPluginInit(&host, &info) == 0);
    CHECK_FALSE(logged_text("packages read"));
    CHECK(logged_text("ModuleConstruction=1"));
    REQUIRE(TsmPluginStart() == 0);
    CHECK(logged_text("packages read accepted=2 rejected=0"));
    CHECK(logged_text("building costs read"));
    CHECK(logged_text("packages not loaded"));
}

TEST_CASE("The package scan respects exclusions and waits for the world hook") {
    const LocalItems items;
    auto host = mock_host();
    host.configString = [](const char*, const char*, const char* key, char* result, int size,
                           const char* fallback) {
        if (std::string_view(key) == "DisabledPackages")
            fallback = " sdk.off ,Bad Id,";
        if (std::string_view(key) == "ModuleConstruction")
            fallback = "0";
        strcpy_s(result, static_cast<size_t>(size), fallback);
        return 1;
    };
    TsmPluginInfo info{};
    logged.clear();
    REQUIRE(TsmPluginInit(&host, &info) == 0);
    CHECK(logged_text("invalid DisabledPackages entry 'Bad Id'"));
    CHECK(logged_text("ModuleConstruction=0"));
    // A consumer can register between Init and Start.
    const MbfEquipment part{sizeof(MbfEquipment), "sdkplugin:a", "sdkplugin:unit", 1};
    REQUIRE(published->registerEquipment(&part) == MBF_OK);
    REQUIRE(TsmPluginStart() == 0);
    CHECK(logged_text("disabled package sdk.off"));
    CHECK(logged_text("packages read accepted=1 rejected=0"));
    // The mock host has no native hooks. Nothing is registered.
    CHECK(logged_text("packages not loaded"));
    CHECK(published->findEquipment("sdk.pack:a") == nullptr);
    CHECK(published->findEquipment("sdk.off:a") == nullptr);
}

namespace {
std::vector<std::string> enabledNames;
int enable_resource(const char* resource, const char* mod) {
    if (std::strcmp(mod, "ModularFramework") != 0)
        return 0;
    enabledNames.emplace_back(resource);
    return std::strcmp(resource, "sdk_refused") == 0 ? 0 : 1;
}
const ConstructionResourcesApi resourcesApi{sizeof(ConstructionResourcesApi), enable_resource,
                                            [](const char*) { return 1; }};
// A consumer plugin registers one building with one material.
void consumer_building(const char* asset, const char* id, const char* material) {
    const MbfEquipment part{sizeof(MbfEquipment), id, "sdkres:unit", 1};
    REQUIRE(published->registerEquipment(&part) == MBF_OK);
    const MbfBuildingGroup group{"sdkres:unit", "Units", 1, 0, nullptr};
    const MbfBuildingProfile profile{sizeof(MbfBuildingProfile), 7, asset, 1, &group};
    const MbfGridPart option{id, "Unit", "Unit", nullptr, 1};
    const MbfConstructionMaterial item{material, 1};
    const MbfConstructionBill bill{id, 1, 1, &item};
    REQUIRE(mbfConstruction(published)->configureConstruction(&profile, &option, 1, nullptr, nullptr,
                                                              &bill) == MBF_OK);
}
} // namespace

TEST_CASE("Start requests the materials of consumers before and after it") {
    auto host = mock_host();
    host.consume = [](const char* name, unsigned version) -> const void* {
        return std::strcmp(name, CONSTRUCTION_RESOURCES_SERVICE) == 0 && version == 1 ? &resourcesApi
                                                                                      : nullptr;
    };
    TsmPluginInfo info{};
    REQUIRE(TsmPluginInit(&host, &info) == 0);
    // This consumer started first. Nothing goes out before Start of the framework.
    consumer_building("sdk_early", "sdkres:early", "sdk_early");
    consumer_building("sdk_refuse", "sdkres:refused", "sdk_refused");
    CHECK(enabledNames.empty());
    logged.clear();
    REQUIRE(TsmPluginStart() == 0);
    CHECK(enabledNames == std::vector<std::string>{"sdk_early", "sdk_refused"});
    CHECK(logged_text("requested construction resources: sdk_early"));
    CHECK(logged_text("Construction Resources refused: sdk_refused"));
    consumer_building("sdk_late", "sdkres:late", "sdk_late");
    CHECK(enabledNames.back() == "sdk_late");
    CHECK(logged_text("requested construction resources: sdk_late"));
}

TEST_CASE("Without Construction Resources one line names the materials") {
    auto host = mock_host();
    TsmPluginInfo info{};
    REQUIRE(TsmPluginInit(&host, &info) == 0);
    consumer_building("sdk_alone", "sdkres:alone", "sdk_alone");
    logged.clear();
    REQUIRE(TsmPluginStart() == 0);
    consumer_building("sdk_alone_late", "sdkres:alone_late", "sdk_alone_late");
    CHECK(std::count_if(logged.begin(), logged.end(), [](const std::string& line) {
              return line.find("Install or enable Construction Resources") != std::string::npos;
          }) == 1);
    CHECK(logged_text("offices cannot deliver: sdk_alone."));
}
