#include <catch2/catch_test_macros.hpp>
#include <mbf/api.h>
#include <tesmio_api.h>

#include <cstddef>
#include <cstring>

namespace {
static_assert(TSM_API_VERSION == 4u);

bool publish_service(const TsmHost& host) {
    constexpr auto required_size = offsetof(TsmHost, provide) + sizeof(host.provide);
    if (host.structSize < required_size || host.apiVersion != TSM_API_VERSION || !host.provide) {
        return false;
    }
    static const MbfApi api{sizeof(MbfApi), MBF_API_VERSION};
    return host.provide(MBF_SERVICE_NAME, MBF_API_VERSION, &api) != 0;
}
} // namespace

TEST_CASE("Publish a versioned table to a mock TesmioLoader host") {
    TsmHost host{};
    host.apiVersion = TSM_API_VERSION;
    host.structSize = sizeof(host);
    REQUIRE(!publish_service(host));
    host.provide = [](const char* name, unsigned version, const void* table) -> int {
        return std::strcmp(name, "mbf.framework") == 0 && version == 1u &&
               mbfApiCompatible(static_cast<const MbfApi*>(table));
    };
    REQUIRE(publish_service(host));
    host.structSize = offsetof(TsmHost, provide);
    REQUIRE(!publish_service(host));
    host.structSize = sizeof(host);
    host.provide = [](const char*, unsigned, const void*) -> int { return 0; };
    REQUIRE(!publish_service(host));
}
