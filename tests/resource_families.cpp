#include "resource_families.hpp"
#include "selectors.hpp"
#include <catch2/catch_test_macros.hpp>
using namespace mbf;

TEST_CASE("Transport classes use native resource IDs and preserve overlap") {
    CHECK(resource_family("steel") == "open");
    CHECK(resource_in_family("steel", "general"));
    CHECK(resource_family("rawbauxite") == "aggregate");
    CHECK(resource_family("plants") == "covered");
    CHECK(resource_family("alumina") == "cement");
    CHECK(resource_family("meat") == "cooler");
    CHECK_FALSE(resource_in_family("meat", "general"));
    CHECK_FALSE(resource_in_family("livestock", "covered"));
    CHECK(resource_in_family("waste_gravel", "aggregate"));
    CHECK(resource_in_family("waste_gravel", "waste"));
    CHECK(resource_family("waste_gravel").empty());
    CHECK(resource_family("usagewater").empty());
    CHECK(resource_family("custom_resource").empty());
    CHECK(family_resources("unknown").empty());
}
TEST_CASE("Generic storage expands only the resources available to that design") {
    auto storage = design_facts("yard", "vanilla", "$TYPE_STORAGE\n$STORAGE RESOURCE_TRANSPORT_OPEN 100\n");
    CHECK(storage.values.at("stores").contains("steel"));
    CHECK(storage.values.at("stores").contains("bricks"));
    CHECK_FALSE(storage.values.at("stores").contains("food"));
    auto special = design_facts("basic", "vanilla",
                                "$TYPE_STORAGE\n$STORAGE_SPECIAL RESOURCE_TRANSPORT_OPEN 100 steel\n");
    CHECK(special.values.at("stores") == Names{"steel"});
    auto mill = design_facts("mill", "vanilla",
                             "$TYPE_FACTORY\n$STORAGE_IMPORT RESOURCE_TRANSPORT_GRAVEL 200\n$STORAGE_EXPORT "
                             "RESOURCE_TRANSPORT_OPEN 60\n$PRODUCTION steel 1\n$CONSUMPTION coal 2\n");
    CHECK(mill.values.at("stores") == Names{"steel", "coal"});
    CHECK(mill.values.at("producesFamily") == Names{"open"});
    CHECK(mill.values.at("consumesFamily") == Names{"aggregate"});
}
TEST_CASE("Recipes use known families without storage and keep explicit custom storage") {
    auto plant = design_facts("test", "workshop",
                              "$TYPE_FACTORY\n$PRODUCTION steel 1\n$CONSUMPTION_PER_SECOND custom "
                              "2\n$STORAGE_IMPORT_SPECIAL RESOURCE_TRANSPORT_COVERED 10 custom\n");
    CHECK(plant.values.at("producesFamily") == Names{"open"});
    CHECK(plant.values.at("consumesFamily") == Names{"covered"});
}
TEST_CASE("Only goods capacity contributes to the numerical goods selector") {
    auto home = design_facts("home", "vanilla",
                             "$TYPE_LIVING\n$STORAGE RESOURCE_TRANSPORT_PASSANGER 50\n$STORAGE "
                             "RESOURCE_TRANSPORT_HEATING 5\n$STORAGE RESOURCE_TRANSPORT_ELETRIC 7\n");
    CHECK(home.numbers.at("residentCapacity") == 50);
    CHECK_FALSE(home.numbers.contains("storageCapacity"));
    CHECK_FALSE(home.values.at("hasProperty").contains("mbf:storage_capacity"));
    auto stop = design_facts("stop", "vanilla",
                             "$TYPE_PASSANGER_STATION\n$STORAGE RESOURCE_TRANSPORT_PASSANGER 80\n$STORAGE "
                             "RESOURCE_TRANSPORT_SEWAGE 10\n$STORAGE RESOURCE_TRANSPORT_WATER 20\n$STORAGE "
                             "RESOURCE_TRANSPORT_OPEN 9\n");
    CHECK(stop.values.at("hasProperty").contains("mbf:passenger_capacity"));
    CHECK(stop.numbers.at("storageCapacity") == 9);
}
