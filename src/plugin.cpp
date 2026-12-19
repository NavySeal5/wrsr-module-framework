#include "equipment.hpp"
#include <tesmio_api.h>

#include <cstddef>

namespace {
static_assert(TSM_API_VERSION == 4u);
constexpr const char* ini = "plugins\\ModularFramework.ini";
constexpr const char* name = "ModularFramework";

bool enabled(const TsmHost& host) noexcept {
    if (host.configString) {
        char value[8]{};
        host.configString(ini, name, "Enabled", value, static_cast<int>(sizeof(value)), "1");
        if ((value[0] == '0' || value[0] == '1') && value[1] == '\0') {
            return value[0] == '1';
        }
        value[sizeof(value) - 1] = '\0';
        host.log("ModularFramework  invalid Enabled='%s', using 1", value);
    } else if (host.configInt) {
        const int value = host.configInt(ini, name, "Enabled", 1);
        if (value == 0 || value == 1) {
            return value == 1;
        }
        host.log("ModularFramework  invalid Enabled=%d, using 1", value);
    }
    return true;
}
} // namespace

extern "C" __declspec(dllexport) unsigned TsmPluginApiVersion() noexcept {
    return TSM_API_VERSION;
}

extern "C" __declspec(dllexport) int TsmPluginInit(const TsmHost* host, TsmPluginInfo* info) noexcept {
    if (!host || !info || host->structSize < offsetof(TsmHost, log) + sizeof(host->log) || !host->log) {
        return 1;
    }
    if (host->apiVersion < TSM_API_VERSION ||
        host->structSize < offsetof(TsmHost, provide) + sizeof(host->provide) || !host->provide) {
        host->log("ModularFramework  requires TesmioLoader API 4 with service publication");
        return 1;
    }
    *info = {name, MBF_PLUGIN_VERSION};
    const bool active = enabled(*host);
    host->log("ModularFramework  Enabled=%d", static_cast<int>(active));
    if (!active) {
        return 1;
    }
    if (!host->provide(MBF_SERVICE_NAME, MBF_API_VERSION, &mbf::equipment_service())) {
        host->log("ModularFramework  cannot publish %s v%u", MBF_SERVICE_NAME, MBF_API_VERSION);
        return 1;
    }
    host->log("ModularFramework  published %s v%u", MBF_SERVICE_NAME, MBF_API_VERSION);
    return 0;
}

extern "C" __declspec(dllexport) int TsmPluginStart() noexcept {
    // Consumers can already hold service pointers. Keep the provider loaded.
    return 0;
}
