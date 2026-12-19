#include <catch2/catch_test_macros.hpp>
#include <mbf/api.h>
#include <tesmio_api.h>

#include <cstddef>
#include <cstring>
#include <string_view>

extern "C" unsigned TsmPluginApiVersion() noexcept;
extern "C" int TsmPluginInit(const TsmHost*, TsmPluginInfo*) noexcept;
extern "C" int TsmPluginStart() noexcept;

namespace {
void log_line(const char*, ...) {}
const MbfApi* published = nullptr;
int publish(const char* name, unsigned version, const void* table) {
    if (std::strcmp(name, "mbf.framework") || version != 1u || published) {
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

TEST_CASE("Init publishes the service before Start without a dependent plugin") {
    auto host = mock_host();
    TsmPluginInfo info{};
    REQUIRE(TsmPluginApiVersion() == TSM_API_VERSION);
    REQUIRE(TsmPluginInit(&host, &info) == 0);
    REQUIRE(std::string_view(info.name) == "ModularFramework");
    REQUIRE(mbfApiCompatible(published));
    REQUIRE(published->registerEquipment != nullptr);
    REQUIRE(published->findEquipment != nullptr);
    const MbfEquipment part{sizeof(MbfEquipment), "sample:lamp", "sample:fixture", 1};
    REQUIRE(published->registerEquipment(&part) == MBF_OK);
    REQUIRE(TsmPluginStart() == 0);
    REQUIRE(published->findEquipment(part.id) != nullptr);
}

TEST_CASE("Reject disabled configuration and unsupported hosts before publication") {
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
    host.configString = [](const char* path, const char* section, const char* key, char* result, int size,
                           const char* fallback) {
        if (std::strcmp(path, "plugins\\ModularFramework.ini") == 0 &&
            std::strcmp(section, "ModularFramework") == 0 && std::strcmp(key, "Enabled") == 0 &&
            std::strcmp(fallback, "1") == 0 && size >= 2) {
            result[0] = '0';
            result[1] = '\0';
            return 1;
        }
        return 0;
    };
    REQUIRE(TsmPluginInit(&host, &info) != 0);
    REQUIRE(published == nullptr);
    host.configString = nullptr;
    host.provide = nullptr;
    REQUIRE(TsmPluginInit(&host, &info) != 0);
    host.provide = [](const char*, unsigned, const void*) -> int { return 0; };
    REQUIRE(TsmPluginInit(&host, &info) != 0);
}
