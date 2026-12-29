#include <catch2/catch_test_macros.hpp>
#include <mbf/capacity.h>
#include <mbf/save.h>
#include <mbf/wear.h>

#include <cstddef>
#include <string_view>
#include <type_traits>

extern "C" const MbfApi* mbfTestProvider(void);
extern "C" const MbfApi* mbfTestProductionProvider(void);
extern "C" const MbfApi* mbfTestWearProvider(void);
extern "C" const MbfApi* mbfTestWearRulesProvider(void);
extern "C" const MbfApi* mbfTestProductionEffectsProvider(void);
static_assert(MBF_CMAKE_PRODUCTION_EFFECTS_VERSION == MBF_PRODUCTION_EFFECTS_VERSION);
static_assert(MBF_EFFECTS_VERSION == 1u);
static_assert(offsetof(MbfProductionEffectsApi, effects) == 0);
static_assert(offsetof(MbfProductionEffectsApi, productionVersion) == sizeof(MbfEffectsApi));
static_assert(MBF_CMAKE_WEAR_RULES_VERSION == MBF_WEAR_RULES_VERSION);
static_assert(sizeof(MbfWearRulesApi) == 32 && offsetof(MbfWearRulesApi, wear) == 0);
static_assert(offsetof(MbfWearRulesApi, rulesVersion) == 16 && offsetof(MbfWearRulesApi, bindBuilding) == 24);
static_assert(MBF_CMAKE_WEAR_VERSION == MBF_WEAR_VERSION);
static_assert(sizeof(MbfWear) == 16 && offsetof(MbfWear, building) == 8);
static_assert(sizeof(MbfWearApi) == 16);
static_assert(offsetof(MbfWearExtension, wear) == sizeof(MbfProductionExtension));
static_assert(MBF_CMAKE_PRODUCTION_VERSION == MBF_PRODUCTION_VERSION);
static_assert(sizeof(MbfProductionValues) == 32);
static_assert(offsetof(MbfProductionExtension, production) == sizeof(MbfEffectsExtension));

static_assert(MBF_CMAKE_API_VERSION == MBF_API_VERSION);
static_assert(MBF_CMAKE_SAVE_VERSION == MBF_SAVE_VERSION && MBF_SAVE_VERSION == 2u);
static_assert(MBF_CMAKE_SAVE_ASCII_VERSION == MBF_SAVE_ASCII_VERSION && MBF_SAVE_ASCII_VERSION == 1u);
static_assert(offsetof(MbfSaveIdentityApi, base) == 0 && sizeof(MbfSaveApi) == 16);
static_assert(MBF_CMAKE_CAPACITY_COST_VERSION == MBF_CAPACITY_COST_VERSION);
static_assert(offsetof(MbfCapacityCostApi, fit) == 0);
static_assert(offsetof(MbfCapacityCostApi, costPermille) == sizeof(MbfCapacityFitApi));
static_assert(MBF_API_VERSION == 2u);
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

TEST_CASE("Production is an optional tail of the service table") {
    REQUIRE(mbfProduction(mbfTestProvider()) == nullptr);
    const auto* api = mbfTestProductionProvider();
    const auto* production = mbfProduction(api);
    REQUIRE(production);
    CHECK(production->features() == MBF_PRODUCTION_SCALING);
    CHECK(production->registerSource("asset", nullptr) == MBF_INVALID);
    MbfApi older = *api;
    older.structSize = sizeof(MbfEffectsExtension);
    CHECK(mbfProduction(&older) == nullptr);
}

TEST_CASE("Production effects are an optional tail of the effects table") {
    CHECK(mbfProductionEffects(mbfTestProvider()) == nullptr);
    const auto* api = mbfTestProductionEffectsProvider();
    // An older consumer accepts the larger effects table.
    REQUIRE(mbfEffects(api));
    const auto* production = mbfProductionEffects(api);
    REQUIRE(production);
    CHECK(production->registerProduction(nullptr, MBF_ELECTRICITY_KEEP) == MBF_INVALID);
    auto changed = *production;
    ++changed.productionVersion;
    MbfEffectsExtension table = *reinterpret_cast<const MbfEffectsExtension*>(api);
    table.effects = &changed.effects;
    CHECK(mbfProductionEffects(&table.previous.previous.base) == nullptr);
    changed = *production;
    changed.effects.structSize = sizeof(MbfEffectsApi);
    CHECK(mbfEffects(&table.previous.previous.base));
    CHECK(mbfProductionEffects(&table.previous.previous.base) == nullptr);
}

TEST_CASE("Building wear is an optional tail of the service table") {
    CHECK(mbfWear(mbfTestProvider()) == nullptr);
    CHECK(mbfWear(mbfTestProductionProvider()) == nullptr);
    const auto* api = mbfTestWearProvider();
    const auto* wear = mbfWear(api);
    REQUIRE(wear);
    // An older consumer still finds the earlier tables.
    CHECK(mbfProduction(api));
    MbfWear out{sizeof(out), 7};
    CHECK(wear->read(api, "asset", 0, 0, &out) == MBF_OK);
    CHECK(out.building == .5);
    MbfApi truncated = *api;
    truncated.structSize = sizeof(MbfProductionExtension);
    CHECK(mbfWear(&truncated) == nullptr);
    truncated.structSize = sizeof(MbfWearExtension) - 1;
    CHECK(mbfWear(&truncated) == nullptr);
}

TEST_CASE("Wear rules are an optional tail of the wear table") {
    CHECK(mbfWearRules(mbfTestProvider()) == nullptr);
    CHECK(mbfWearRules(mbfTestProductionProvider()) == nullptr);
    // A provider with the older wear table still serves mbfWear.
    CHECK(mbfWear(mbfTestWearProvider()));
    CHECK(mbfWearRules(mbfTestWearProvider()) == nullptr);
    const auto* api = mbfTestWearRulesProvider();
    // An older consumer accepts the larger wear table.
    REQUIRE(mbfWear(api));
    CHECK(mbfWear(api)->structSize == sizeof(MbfWearRulesApi));
    const auto* rules = mbfWearRules(api);
    REQUIRE(rules);
    CHECK(rules->bindBuilding("sample:part", .25) == MBF_OK);
    auto changed = *rules;
    ++changed.rulesVersion;
    MbfWearExtension table = *reinterpret_cast<const MbfWearExtension*>(api);
    table.wear = &changed.wear;
    CHECK(mbfWearRules(&table.previous.previous.previous.previous.base) == nullptr);
}
