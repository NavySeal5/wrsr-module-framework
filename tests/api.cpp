#include <catch2/catch_test_macros.hpp>
#include <mbf/api.h>

#include <cstddef>
#include <string_view>
#include <type_traits>

extern "C" const MbfApi* mbfTestProvider(void);

static_assert(MBF_CMAKE_API_VERSION == MBF_API_VERSION);
static_assert(MBF_API_VERSION == 1u);
static_assert(std::is_standard_layout_v<MbfApi> && std::is_trivially_copyable_v<MbfApi>);
static_assert(offsetof(MbfApi, structSize) == 0);
static_assert(offsetof(MbfApi, apiVersion) == 4);

TEST_CASE("C and C++ agree on the service table header") {
    REQUIRE(std::string_view(MBF_SERVICE_NAME) == "mbf.framework");
    const auto* api = mbfTestProvider();
    REQUIRE(mbfApiCompatible(api));
    REQUIRE(api->structSize == sizeof(MbfApi));
    const MbfEquipment entry{sizeof(MbfEquipment), "sample:part", "sample:slot", 2};
    REQUIRE(api->registerEquipment(&entry) == MBF_OK);
    REQUIRE(api->registerEquipment(nullptr) == MBF_INVALID);
    REQUIRE(!mbfApiCompatible(nullptr));
    MbfApi candidate = *api;
    --candidate.structSize;
    REQUIRE(!mbfApiCompatible(&candidate));
    candidate = *api;
    ++candidate.apiVersion;
    REQUIRE(!mbfApiCompatible(&candidate));
    struct Extended {
        MbfApi header;
        uint32_t extra;
    };
    const Extended future{{sizeof(Extended), MBF_API_VERSION}, 0};
    REQUIRE(mbfApiCompatible(&future.header));
}
