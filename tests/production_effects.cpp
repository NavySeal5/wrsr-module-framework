#include "effects.hpp"
#include "equipment.hpp"
#include "grid.hpp"
#include "native_effects.hpp"
#include "production.hpp"
#include "production_test.hpp"
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <mbf/buildings.h>

namespace {
using namespace mbf;
constexpr auto rate = "mbf:production_rate";
int installs{}, releases{};
double consumed{};
uint32_t install() noexcept {
    ++installs;
    return MBF_PRODUCTION_SCALING;
}
uint32_t consumer(uint64_t, const char*, const MbfEffectResult* result) {
    if (result)
        consumed = result->value;
    else
        ++releases;
    return MBF_OK;
}
uint32_t load(const char* json) {
    return effect_service().loadEquipment("fx", json, static_cast<uint32_t>(std::strlen(json)));
}
void configure(const char* asset, uint32_t type) {
    const MbfGridPart parts[]{{"fx:scale", "Scale", "Scale", nullptr, 4},
                              {"fx:keep", "Keep", "Keep", nullptr, 4}};
    const MbfBuildingGroup group{"fx:unit", "Units", 4, 0, nullptr};
    const MbfBuildingProfile profile{sizeof(MbfBuildingProfile), type, asset, 1, &group};
    REQUIRE(mbfGrid(&equipment_service())->configure(&profile, parts, 2, nullptr) == MBF_OK);
    mbfBuildings(&equipment_service())->reset(asset, 1);
}
uint64_t open(uint64_t building) {
    constexpr std::array ids{"fx:scale", "fx:keep"};
    const MbfSlotGroup group{sizeof(MbfSlotGroup), 4, "fx:unit"};
    const MbfInventorySpec spec{sizeof(MbfInventorySpec), 1, 7, building, &group, 2, ids.data()};
    uint64_t handle{};
    REQUIRE(equipment_service().inventory->create(&spec, &handle) == MBF_OK);
    return handle;
}
void add(uint64_t handle, const char* id) {
    const auto& api = *equipment_service().inventory;
    MbfInventoryState state{sizeof(MbfInventoryState)};
    REQUIRE(api.state(handle, &state) == MBF_OK);
    const MbfInventoryChange change{sizeof(MbfInventoryChange), handle, state.revision, 0, id};
    MbfInventoryTicket ticket{sizeof(MbfInventoryTicket)};
    REQUIRE(api.preview(&change, &ticket) == MBF_OK);
    REQUIRE(api.apply(handle, ticket.token) == MBF_OK);
}
uint32_t link(const char* asset, uint64_t handle) {
    return mbfBuildings(&equipment_service())->link(asset, 1, 1, 2, handle);
}

TEST_CASE("Production effects install on demand, resolve both factors and serve linked inventories") {
    production::set_installer(install);
    const auto& effects = effect_service();
    const auto* extension = mbfProductionEffects(&equipment_service());
    REQUIRE(extension);
    REQUIRE(load(R"({"version":1,"equipment":[{"id":"fx:plain","category":"fx:unit","slots":1},
        {"id":"fx:none","category":"fx:unit","slots":1}]})") == MBF_OK);
    CHECK(installs == 0);
    CHECK_FALSE(production::supports(6));
    REQUIRE(load(R"({"version":1,"equipment":[
{"id":"fx:scale","category":"fx:unit","slots":1,"effects":[{"id":"fx:scale_rate",
 "property":"mbf:production_rate","group":"mbf:additive","value":0.5,"electricity":"scale"}]},
{"id":"fx:keep","category":"fx:unit","slots":1,"effects":[{"id":"fx:keep_rate",
 "property":"mbf:production_rate","group":"mbf:additive","value":0.5,"electricity":"keep"}]}]})") == MBF_OK);
    CHECK(installs == 1);
    CHECK(production::supports(6));
    CHECK(production::supports(0x11));
    CHECK(production::supports(0x46));
    CHECK_FALSE(production::supports(7));
    CHECK_FALSE(production::supports(0x61));

    MbfModifier extra{"fx", "fx:extra", "fx:plain", rate, "mbf:additive", 1};
    CHECK(effects.registerModifier(&extra) == MBF_DENIED);
    CHECK(extension->registerProduction(nullptr, MBF_ELECTRICITY_KEEP) == MBF_INVALID);
    CHECK(extension->registerProduction(&extra, 2) == MBF_INVALID);
    auto other = extra;
    other.property = "heat:tank_capacity";
    CHECK(extension->registerProduction(&other, MBF_ELECTRICITY_KEEP) == MBF_INVALID);
    other = extra;
    other.owner = "mbf";
    CHECK(extension->registerProduction(&other, MBF_ELECTRICITY_KEEP) == MBF_DENIED);
    REQUIRE(extension->registerProduction(&extra, MBF_ELECTRICITY_KEEP) == MBF_OK);
    CHECK(extension->registerProduction(&extra, MBF_ELECTRICITY_KEEP) == MBF_DUPLICATE);

    const auto catalog = registered_catalog();
    auto factors = production_factors(catalog, {{{"fx:scale", 1}, {"fx:keep", 1}}, {}});
    REQUIRE(factors);
    CHECK(factors->amount == 2);
    CHECK(factors->electricity == 1.5);
    factors = production_factors(catalog, {{{"fx:plain", 1}}, {}});
    REQUIRE(factors);
    CHECK(factors->amount == 2);
    CHECK(factors->electricity == 1);
    CHECK_FALSE(production_factors(Catalog{}, {}));
    // A base other than 1 gives a value also without a production effect.
    factors = production_factors(Catalog{}, {}, 0);
    REQUIRE(factors);
    CHECK(factors->amount == 0);
    CHECK(factors->electricity == 0);
    factors = production_factors(catalog, {{{"fx:scale", 1}, {"fx:keep", 1}}, {}}, .5);
    REQUIRE(factors);
    CHECK(factors->amount == 1);
    CHECK(factors->electricity == .75);

    configure("fx_works", 6);
    grid::clear();
    const grid::Site site{"fx_works", 1, 2};
    const auto handle = open(1);
    add(handle, "fx:scale");
    REQUIRE(link("fx_works", handle) == MBF_OK);
    MbfEffectResult out{};
    REQUIRE(effects.query(handle, rate, 0, &out, 0, nullptr) == MBF_OK);
    CHECK(out.mode == MBF_FRAMEWORK);
    CHECK(grid::may_have_effects(queries::production));
    CHECK(grid::may_have_effects(site.asset, 6, site.x, site.z, queries::production));
    auto value = grid::production(site, 6, "");
    REQUIRE(value);
    CHECK(value->amount == 1.5);
    CHECK(value->electricity == 1.5);
    add(handle, "fx:keep");
    value = grid::production(site, 6, "");
    REQUIRE(value);
    CHECK(value->amount == 2);
    CHECK(value->electricity == 1.5);

    // A consumer claims after the framework adapter delivered.
    REQUIRE(effects.claim(handle, rate, "heat:sim", 1, consumer) == MBF_OK);
    CHECK_FALSE(grid::may_have_effects(site.asset, 6, site.x, site.z, queries::production));
    CHECK_FALSE(grid::production(site, 6, ""));
    REQUIRE(effects.dispatch(handle, rate) == MBF_OK);
    CHECK(consumed == 2);
    REQUIRE(effects.query(handle, rate, 0, &out, 0, nullptr) == MBF_OK);
    CHECK(out.mode == MBF_CONSUMER);
    CHECK(effects.claim(handle, rate, "heat:sim", 1, consumer) == MBF_STALE);
    REQUIRE(link("fx_works", handle) == MBF_OK);
    CHECK_FALSE(grid::production(site, 6, ""));
    REQUIRE(equipment_service().inventory->close(handle) == MBF_OK);
    CHECK(releases == 1);

    // A consumer source or an unsupported type gets no framework adapter.
    configure("fx_source", 6);
    configure("fx_other", 22);
    REQUIRE(mbfProduction(&equipment_service())
                ->registerSource("fx_source",
                                 [](const void*, const char*, double, double, uint32_t,
                                    MbfProductionValues*) -> uint32_t { return MBF_ERROR; }) == MBF_OK);
    uint64_t building = 2;
    for (const auto* asset : {"fx_source", "fx_other"}) {
        const auto next = open(building++);
        add(next, "fx:scale");
        REQUIRE(link(asset, next) == MBF_OK);
        REQUIRE(effects.query(next, rate, 0, &out, 0, nullptr) == MBF_OK);
        CHECK(out.mode == MBF_UNSUPPORTED);
        REQUIRE(equipment_service().inventory->close(next) == MBF_OK);
    }
    CHECK(installs == 1);
    grid::clear();
}

TEST_CASE("The production test option configures six building types") {
    CHECK(configure_production_test() == 6);
    // A configured asset is not changed.
    CHECK(configure_production_test() == 0);
    constexpr std::array<std::pair<const char*, uint32_t>, 6> assets{{{"coal_processing", 6},
                                                                      {"powerplant_coal", 0x11},
                                                                      {"water_treatment_small", 0x61},
                                                                      {"sewage_treatment_small", 0x62},
                                                                      {"coal_mine", 7},
                                                                      {"oil_mine", 7}}};
    for (const auto& [asset, type] : assets)
        CHECK(grid::supports(asset, type));
    const auto catalog = registered_catalog();
    const auto check = [&](const Quantities& active, double amount, double electricity) {
        const auto factors = production_factors(catalog, {active, {}});
        REQUIRE(factors);
        CHECK(factors->amount == amount);
        CHECK(factors->electricity == electricity);
    };
    check({{"mbftest:boost_scale", 1}}, 1.5, 1.5);
    check({{"mbftest:boost_keep", 1}}, 1.5, 1);
    check({{"mbftest:half_scale", 1}}, .5, .5);
    check({{"mbftest:boost_scale", 1}, {"mbftest:boost_keep", 1}, {"mbftest:half_scale", 1}}, 1, .75);
}
} // namespace
