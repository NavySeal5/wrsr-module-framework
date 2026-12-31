#include "selectors.hpp"
#include <catch2/catch_test_macros.hpp>
using namespace mbf;
namespace {
bool declares(const BuildingFacts& facts, std::string property) {
    Selector selector;
    selector.values["hasProperty"].insert("mbf:" + property);
    return matches(selector, facts, {});
}
BuildingFacts scan(std::string_view ini) {
    return design_facts("plant", "vanilla", ini);
}
} // namespace
TEST_CASE("Design selectors distinguish recipe rows, design rate and electric demand") {
    const auto factory = scan("$TYPE_FACTORY\n$WORKERS_NEEDED 5\n$PRODUCTION steel 2\n$CONSUMPTION iron "
                              "4\n$CONSUMPTION_PER_SECOND eletric 0.1\n$POLLUTION_HIGH\n$HEATING_DISABLE\n");
    for (auto property : {"worker_slots", "production", "production_rate", "consumption",
                          "consumption_per_second", "electricity_consumption", "water_consumption",
                          "sewage_production", "waste_production", "pollution_production"})
        CHECK(declares(factory, property));
    CHECK_FALSE(declares(factory, "heating_consumption"));
    CHECK_FALSE(declares(factory, "module_slots"));
    CHECK(factory.numbers.at("powerConsumption") == .1);
    const auto wind = scan("$TYPE_POWERPLANT\n$PRODUCTION eletric 4\n$PRODUCTION_CONNECT_TO_WIND 25\n");
    CHECK(declares(wind, "production_rate"));
    CHECK_FALSE(declares(wind, "electricity_consumption"));
    const auto cargo = scan("$TYPE_CARGO_STATION\n$ELETRIC_CONSUMPTION_LOADING_FIXED "
                            "0.5\n$VEHICLE_LOADING_FACTOR 3\n$VEHICLE_UNLOADING_FACTOR 2\n");
    CHECK(declares(cargo, "electricity_consumption"));
    CHECK(declares(cargo, "loading_speed"));
    CHECK(declares(cargo, "unloading_speed"));
    CHECK_FALSE(declares(cargo, "production_rate"));
    CHECK_FALSE(cargo.numbers.contains("powerConsumption"));
}
TEST_CASE("Utility selectors require evidence and respect independent exclusions") {
    const auto empty = scan("$TYPE_MONUMENT\n$END\n$WORKERS_NEEDED 2\n");
    CHECK(empty.values.at("usesWater").contains("true"));
    CHECK(empty.values.at("hasProperty").empty());
    const auto fountain = scan("$TYPE_MONUMENT\n$SEWAGE_DISABLE\n$WATER_STORAGE_FILL_FULL_SUBSTATION\n");
    CHECK(declares(fountain, "water_consumption"));
    CHECK_FALSE(declares(fountain, "sewage_production"));
    const auto site =
        scan("$WATERSEWAGE_DISABLE\n$ELECTRIC_DISABLE\n$PROFESORS_NEEDED 2\n$CITIZEN_ABLE_SERVE 8\n");
    CHECK(declares(site, "educated_worker_slots"));
    CHECK(declares(site, "service_slots"));
    CHECK(declares(site, "heating_consumption"));
    CHECK_FALSE(declares(site, "electricity_consumption"));
    CHECK_FALSE(declares(site, "water_consumption"));
    CHECK_FALSE(declares(site, "sewage_production"));
    const auto plant = scan("$CONSUMPTION water 1\n$WATER_NOT_PRODUCE_SEWAGE_FROM_PRODUCTION\n");
    CHECK(declares(plant, "water_consumption"));
    CHECK_FALSE(declares(plant, "sewage_production"));
    CHECK(declares(scan("$HEATING_ENABLE\n"), "heating_consumption"));
}
TEST_CASE("Waste inputs, ash and occupied buildings describe different waste sources") {
    const auto sorter = scan("$TYPE_FACTORY\n$WORKERS_NEEDED 4\n$CONSUMPTION waste 2\n$WASTE_EXTRACTION "
                             "waste_steel 0.5\n$WASTE_DISABLE\n");
    CHECK(declares(sorter, "production_rate"));
    CHECK_FALSE(declares(sorter, "production"));
    CHECK_FALSE(declares(sorter, "waste_production"));
    const auto bin = scan("$TYPE_TRASH_CONTAINER\n$STORAGE_TRASH_BIG RESOURCE_TRANSPORT_WASTE 52\n");
    CHECK_FALSE(declares(bin, "waste_production"));
    const std::string disabled = "$TYPE_FACTORY\n$CONSUMPTION waste 2\n$WORKERS_NEEDED "
                                 "3\n$WASTE_PRODUCTION_DISABLE\n$WASTE_WORKERS_DISABLE\n";
    CHECK_FALSE(declares(scan(disabled), "waste_production"));
    CHECK(declares(scan(disabled + "$WASTE_PRODUCTION_ASH\n"), "waste_production"));
    CHECK(declares(scan("$WORKERS_NEEDED 3\n$WASTE_PRODUCTION_DISABLE\n"), "waste_production"));
    CHECK_FALSE(declares(scan("$CITIZEN_ABLE_SERVE 3\n$WASTE_CUSTOMERS_DISABLE\n"), "waste_production"));
}
TEST_CASE("Cargo stations use default rates without explicit factors") {
    const auto station = scan("$TYPE_CARGO_STATION\n$VEHICLE_STATION 1\n");
    CHECK(declares(station, "loading_speed"));
    CHECK(declares(station, "unloading_speed"));
    CHECK(declares(station, "electricity_consumption"));
    const auto depot = scan("$TYPE_STORAGE\n$VEHICLE_STATION 1\n$VEHICLE_LOADING_FACTOR 0\n");
    CHECK_FALSE(declares(depot, "loading_speed"));
    CHECK(declares(depot, "unloading_speed"));
}
TEST_CASE("Treatment keeps its coupled balance and permits independent inputs") {
    for (const auto* type : {"$TYPE_SEWAGE_TREATMENT", "$TYPE_WATER_TREATMENT"}) {
        const auto facts = scan(type);
        CHECK_FALSE(independent_row(facts, "water", true));
        CHECK_FALSE(independent_row(facts, "usagewater", true));
        CHECK_FALSE(independent_row(facts, "chemicals", false));
        CHECK(independent_row(facts, "chemicals", true));
    }
}
TEST_CASE("Automatic housing has a resident capability without a numerical capacity") {
    const auto home = scan(
        "$TYPE_LIVING\n$STORAGE_LIVING_AUTO shape1\n$STORAGE_LIVING_AUTO shape2\n$QUALITY_OF_LIVING 0.86\n");
    for (auto property :
         {"resident_capacity", "living_quality", "waste_production", "electricity_consumption",
          "water_consumption", "sewage_production", "heating_consumption"})
        CHECK(declares(home, property));
    CHECK_FALSE(declares(home, "passenger_capacity"));
    CHECK_FALSE(home.numbers.contains("residentCapacity"));
    CHECK(home.values.at("storesFamily").contains("passenger"));
}
