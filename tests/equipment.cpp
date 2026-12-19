#include "equipment.hpp"
#include <catch2/catch_test_macros.hpp>
#include <string>
#include <string_view>

TEST_CASE("The provider copies equipment and does not replace a duplicate") {
    const auto& api = mbf::equipment_service();
    REQUIRE(mbfApiCompatible(&api));
    REQUIRE(api.registerEquipment != nullptr);
    REQUIRE(api.findEquipment != nullptr);
    char name[] = "test:drive";
    char category[] = "shared:machine";
    MbfEquipment input{sizeof(MbfEquipment), name, category, 2};
    REQUIRE(api.registerEquipment(&input) == MBF_OK);
    name[0] = 'x';
    category[0] = 'x';
    input.slots = 3;
    const auto* record = api.findEquipment("test:drive");
    REQUIRE(record != nullptr);
    REQUIRE(api.registerEquipment(&input) == MBF_OK);
    REQUIRE(api.findEquipment("xest:drive") != nullptr);
    REQUIRE(api.findEquipment("xest:drive")->slots == 3);
    input.id = "test:drive";
    REQUIRE(api.registerEquipment(&input) == MBF_DUPLICATE);
    REQUIRE(api.findEquipment("test:drive") == record);
    REQUIRE(std::string_view(record->id) == "test:drive");
    REQUIRE(std::string_view(record->category) == "shared:machine");
    REQUIRE(record->structSize == sizeof(MbfEquipment));
    REQUIRE(record->slots == 2);
}

TEST_CASE("The registry rejects invalid and incomplete definitions") {
    const auto& api = mbf::equipment_service();
    REQUIRE(api.registerEquipment(nullptr) == MBF_INVALID);
    REQUIRE(api.findEquipment(nullptr) == nullptr);
    MbfEquipment input{sizeof(MbfEquipment) - 1, "other:sample", "shared:category", 1};
    REQUIRE(api.registerEquipment(&input) == MBF_INVALID);
    input.structSize = sizeof(MbfEquipment);
    input.slots = 0;
    REQUIRE(api.registerEquipment(&input) == MBF_INVALID);
    input.slots = 1;
    input.category = nullptr;
    REQUIRE(api.registerEquipment(&input) == MBF_INVALID);
    input.category = "other";
    REQUIRE(api.registerEquipment(&input) == MBF_INVALID);
    REQUIRE(api.findEquipment("other:sample") == nullptr);
    input.category = "shared:category";
    const char* invalid[] = {nullptr, "", "no_separator", ":foo", "a:", "a:b:c", "x:UPPER", "y:space here"};
    for (const char* id : invalid) {
        input.id = id;
        REQUIRE(api.registerEquipment(&input) == MBF_INVALID);
        REQUIRE(api.findEquipment(id) == nullptr);
    }
    const std::string maximum = "a:" + std::string(125, 'b');
    input.id = maximum.c_str();
    REQUIRE(api.registerEquipment(&input) == MBF_OK);
    const std::string too_long = maximum + 'c';
    input.id = too_long.c_str();
    REQUIRE(api.registerEquipment(&input) == MBF_INVALID);
}
