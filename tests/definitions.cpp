#include "definitions.hpp"
#include "effects.hpp"
#include "equipment.hpp"
#include "equipment_panel.hpp"
#include "inventory_service.hpp"
#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace {
using namespace mbf;
constexpr std::string_view simple =
    R"({"version":1,"equipment":[{"id":"demo:one","category":"demo:machines","slots":1}]})";
std::string package(std::string_view slots, std::string_view more = "") {
    return std::string(R"({"version":1,"equipment":[{"id":"demo:one","category":"demo:machines","slots":)") +
           std::string(slots) + std::string(more) + "}]}";
}
Catalog load(std::string_view input) {
    return read_definitions("parts.jsonc", input, "demo");
}

TEST_CASE("Reject malformed effects and unknown providers before publication") {
    for (auto data :
         {R"(,"effects":[])", R"(,"effects":[{"id":"bad:x","property":"a:b","group":"a:c","value":2}])",
          R"(,"effects":[{"id":"demo:x","property":"a:b","group":"a:c"}])",
          R"(,"effects":[{"id":"demo:x","property":"a:b","group":"a:c","value":1e999}])"})
        CHECK_THROWS_AS(load(package("1", data)), DefinitionError);
    for (auto prop :
         {R"(missing:property","value":1)", R"(mbf:production_rate","value":1,"electricity":"keep")"}) {
        auto json = package("1", std::string(R"(,"effects":[{"id":"demo:x","property":")") + prop +
                                     R"(,"group":"mbf:override"}])");
        CHECK_THROWS_AS(validate_effects(load(json)), std::invalid_argument);
    }
}
TEST_CASE("Production effects require an electricity choice") {
    const auto effect = [](std::string_view property, std::string_view more) {
        return package("1", std::string(R"(,"effects":[{"id":"demo:x","property":")") +
                                std::string(property) + R"(","group":"mbf:additive","value":1)" +
                                std::string(more) + "}]");
    };
    constexpr auto rate = "mbf:production_rate";
    for (const bool scales : {false, true}) {
        const auto catalog =
            load(effect(rate, scales ? R"(,"electricity":"scale")" : R"(,"electricity":"keep")"));
        CHECK(catalog.find("demo:one")->rules.effects.at(0).scales_electricity == scales);
    }
    CHECK_FALSE(load(effect("a:b", "")).find("demo:one")->rules.effects.at(0).scales_electricity);
    for (const auto& json : {effect(rate, ""), effect(rate, R"(,"electricity":"half")"),
                             effect(rate, R"(,"electricity":1)"), effect("a:b", R"(,"electricity":"keep")")})
        CHECK_THROWS_AS(load(json), DefinitionError);
}
TEST_CASE("Equipment removal waste uses positive tonnes and known resources") {
    const auto read = [](std::string_view value) {
        return load(package("1", std::string(R"(,"removalWaste":)") + std::string(value)))
            .find("demo:one")
            ->rules.removal_waste;
    };
    CHECK(load(simple).find("demo:one")->rules.removal_waste.empty());
    CHECK(read(R"({"waste_steel":0.25,"waste_other":0.5})") == "waste_steel:0.25,waste_other:0.5");
    for (const auto* bad : {"{}", "[]", "null", R"({"steel":1})", R"({"waste_other":0})",
                            R"({"waste_other":-1})", R"({"waste_other":"1"})", R"({"waste_other":1e40})",
                            R"({"waste_other":1e-50})", R"({"waste_other":1,"waste_other":2})"})
        CHECK_THROWS_AS(read(bad), DefinitionError);
}

TEST_CASE("The wear field binds native wear with a repair share") {
    const auto rule = [](std::string_view more) {
        return load(package("1", more)).find("demo:one")->rules.repair;
    };
    CHECK(rule("").source == WearSource::exempt);
    CHECK(rule(R"(,"wear":{"input":"machine"})") == RepairRule{WearSource::native, .25});
    CHECK(rule(R"(,"wear":{"input":"building"})") == RepairRule{WearSource::building, .25});
    CHECK(rule(R"(,"wear":{"repairShare":0,"input":"machine"})") == RepairRule{WearSource::native, 0});
    CHECK(rule(R"(,"wear":{"input":"building","repairShare":1,},)") == RepairRule{WearSource::building, 1});
    for (const auto* bad :
         {R"(,"wear":{})", R"(,"wear":"machine")", R"(,"wear":{"repairShare":0.5})",
          R"(,"wear":{"input":"use"})", R"(,"wear":{"input":1})",
          R"(,"wear":{"input":"machine","share":0.5})", R"(,"wear":{"input":"machine","repairShare":-0.1})",
          R"(,"wear":{"input":"machine","repairShare":1.1})",
          R"(,"wear":{"input":"machine","repairShare":1e999})",
          R"(,"wear":{"input":"machine","repairShare":"1"})",
          R"(,"wear":{"input":"machine","input":"machine"})",
          R"(,"wear":{"input":"machine","repairShare":1,"repairShare":1})",
          R"(,"wear":{"input":"machine"},"wear":{"input":"machine"})"}) {
        CHECK_THROWS_AS(load(package("1", bad)), DefinitionError);
    }
    try {
        (void)load("{\"version\":1,\"equipment\":[{\"wear\":{\"input\":\"machine\",\n\"share\":1}}]}");
        FAIL("Invalid package accepted");
    } catch (const DefinitionError& e) {
        CHECK(e.line == 2);
        CHECK(e.column == 1);
        CHECK(std::string(e.what()) == "parts.jsonc:2:1: Unknown wear field");
    }
}
TEST_CASE("The example controls installation and operation with different rules") {
    std::ifstream input(MBF_DEFINITION_EXAMPLE, std::ios::binary);
    REQUIRE(input.good());
    const std::string text(std::istreambuf_iterator<char>{input}, {});
    const auto catalog = read_definitions("equipment.jsonc", text, "sample");
    REQUIRE(catalog.definitions().size() == 2);
    SlotProfile profile;
    REQUIRE(profile.define("sample", "sample:machine", {3}));
    Inventory inventory;
    CHECK(inventory.preview(profile, catalog, {}, "sample:control").detail == "Install a drive.");
    CHECK(inventory.preview(profile, catalog, {}, "sample:drive").detail == "Research the drive.");
    const auto drive = inventory.install(profile, catalog, {{"sample:research", 1}}, "sample:drive");
    REQUIRE(drive.allowed());
    CHECK(inventory.operation(profile, catalog, {}, drive.serial).detail == "Supply power.");
    CHECK(inventory.operation(profile, catalog, {{"sample:power", .1}}, drive.serial).allowed());
    CHECK_FALSE(inventory.operation(profile, catalog, {{"sample:power", 1.01}}, drive.serial).allowed());
    REQUIRE(inventory.install(profile, catalog, {}, "sample:control").allowed());
    CHECK(inventory.occupied("sample:machine") == 3);
}

TEST_CASE("Standard JSON and JSONC produce the same equipment keys without changing strings") {
    const auto ordinary = load(simple);
    const auto annotated = load("\xef\xbb\xbf"
                                R"(/* header */ {
        "equipment": [{ "name":"https://例.example/*x*/ \"\\\/\b\f\n\r\t\u0416\ud83d\ude80",
         "i\u0064":"demo:one", "slots":1.0e+0, "category":"demo:machines",
         "subgroup":"Small turbines", "excludes":["demo:two",], "exclusiveGroup":"demo:type", "limit":2,},],
         "version":1, // value
    } // EOF)");
    REQUIRE(ordinary.find("demo:one"));
    const auto* part = annotated.find("demo:one");
    REQUIRE(part);
    CHECK(part->category == ordinary.find("demo:one")->category);
    CHECK(ordinary.find("demo:one")->rules.subgroup.empty());
    CHECK(part->rules.subgroup == "Small turbines");
    CHECK(part->slots == 1);
    CHECK(part->rules.limit == 2);
    CHECK(part->rules.excludes.contains("demo:two"));
    CHECK(part->rules.exclusive_group == "demo:type");
    CHECK(part->rules.display_name == "https://例.example/*x*/ \"\\/\b\f\n\r\tЖ🚀");
}
TEST_CASE("A rejected package does not register a valid prefix or overwrite existing equipment") {
    const auto existing = load(simple);
    const auto text = R"({"version":1,"equipment":[
    {"id":"demo:two","slots":1,"category":"other:shared"},
    {"id":"demo:one","slots":2,"category":"other:shared"}]})";
    CHECK_THROWS_AS(read_definitions("duplicate", text, "demo", existing), DefinitionError);
    CHECK_THROWS_AS(read_definitions("wrong", simple, "someone"), DefinitionError);
    REQUIRE(existing.find("demo:one"));
    CHECK(existing.find("demo:one")->slots == 1);
    CHECK_FALSE(existing.find("demo:two"));
    const auto extra = read_definitions(
        "valid", R"({"version":1,"equipment":[{"id":"addon:one","category":"demo:machines","slots":4}]})",
        "addon", existing);
    CHECK(extra.definitions().size() == 2);
    CHECK(existing.definitions().size() == 1);
}
TEST_CASE("Locations count CRLF once and use Unicode character columns") {
    try {
        (void)load("\xef\xbb\xbf{\r\n\"version\":1,\r/*温*/ \"bad\":3}");
        FAIL("Invalid package accepted");
    } catch (const DefinitionError& e) {
        CHECK(e.file == "parts.jsonc");
        CHECK(e.line == 3);
        CHECK(e.column == 7);
        CHECK(std::string(e.what()) == "parts.jsonc:3:7: Unknown package property");
    }
}
TEST_CASE("Invalid data, duplicate keys and wrong rules fail closed") {
    for (const auto* raw :
         {"", "{}", "[]", "/*", "//foo", "{,}", "{version:1}", "{\"version\":1,\"equipment\":[]}",
          R"({"version":1,"ver\u0073ion":1})", R"({"version":2,"equipment":[]})"}) {
        CHECK_THROWS_AS(load(raw), DefinitionError);
    }
    for (const auto* raw : {"0",
                            "-1",
                            "null",
                            "true",
                            "1.1",
                            "01",
                            "+1",
                            "1.",
                            "1e",
                            "-",
                            "0x01",
                            "1e9999",
                            "NaN",
                            "4294967296",
                            "1.00000000000000000000001",
                            "9.99999999999999999e-1",
                            "0.1",
                            "1/*x*/2",
                            "1,,",
                            "[]",
                            "{}"}) {
        CHECK_THROWS_AS(load(package(raw)), DefinitionError);
    }
    for (const auto* raw :
         {R"(,"id":"demo:two")", R"(,"limit":0)", R"(,"extra":1)", R"(,"name":"\u0000")",
          R"(,"name":"\uD800")", R"(,"name":"\uDC01")", R"(,"name":"\ud800\uabba")", R"(,"name":"\qa")",
          R"(,"name":"\u000x")", R"(,"exclusiveGroup":"Invalid")", R"(,"excludes":["demo:a","demo:a"])",
          R"(,"operation":[{"message":"x","equipment":"demo:x","min":-1}])",
          R"(,"installation":[{"message":"x","property":"demo:a","max":1,"min":2}])",
          R"(,"installation":[{"message":"x","property":"demo:a","equipment":"demo:b","min":1}])",
          R"(,"installation":[{"message":"x","equipment":"demo:a","min":1.000000000000000000001}])",
          R"(,"operation":[{"message":"x","property":"demo:a"}])",
          R"(,"operation":[{"property":"demo:a","min":1}])"}) {
        CHECK_THROWS_AS(load(package("1", raw)), DefinitionError);
    }
    for (const auto* n : {"1", "1.0", "10e-1", "0.1e+1", "100.000e-2", "4294967295", "4.294967295e9"}) {
        CHECK_NOTHROW(load(package(n)));
    }
    for (const auto* malformed :
         {"\x80", "\xc1\x80", "\xe0\x80\x80", "\xed\xa0\x80", "\xf4\x90\x80\x80", "\xff", "\xce"}) {
        CHECK_THROWS_AS(load(std::string(simple) + "//" + malformed), DefinitionError);
    }
    CHECK_THROWS_AS(load(std::string(simple) + '\0'), DefinitionError);
    CHECK_THROWS_AS(load(std::string(simple) + "{}"), DefinitionError);
    CHECK_THROWS_AS(load(std::string(4194305, ' ')), DefinitionError);
}
TEST_CASE("Every truncated prefix of a complete document fails with a location") {
    const auto data = package(
        "2",
        R"(,"name":"\ud83d\ude80 /*ok*/","operation":[{"property":"demo:a","min":-1.23e-2,"message":"Перевірка"}])");
    REQUIRE_NOTHROW(load(data));
    for (std::size_t n = 0; n < data.size(); ++n) {
        try {
            (void)load(std::string_view(data).substr(0, n));
            FAIL("Accepted a truncated document");
        } catch (const DefinitionError& e) {
            REQUIRE(e.line == 1);
            REQUIRE(e.column >= 1);
            REQUIRE(e.column <= n + 1);
        }
    }
}
} // namespace

TEST_CASE("Registration keeps existing pointers and enforces JSONC rules in a service inventory") {
    using namespace mbf;
    const auto& service = equipment_service();
    const MbfEquipment original{sizeof(MbfEquipment), "rules:existing", "rules:group", 1};
    REQUIRE(service.registerEquipment(&original) == MBF_OK);
    const auto* previous = service.findEquipment(original.id);
    REQUIRE(previous);
    const auto rejected = R"({"version":1,"equipment":[
       {"id":"rules:rejected","category":"rules:group","slots":1},
       {"id":"rules:existing","category":"rules:group","slots":2}]})";
    REQUIRE_THROWS_AS(register_definitions("duplicate", rejected, "rules"), DefinitionError);
    CHECK_FALSE(service.findEquipment("rules:rejected"));
    const auto accepted = R"({"version":1,"equipment":[
       {"id":"rules:drive","name":"Drive","category":"rules:group","slots":2,"limit":1,
        "installation":[{"property":"rules:research","min":1,"message":"Research first."}],
        "operation":[{"property":"rules:power","min":1,"message":"Power required."}],},
    ]})";
    register_definitions("drive", accepted, "rules");
    CHECK(service.findEquipment(original.id) == previous);
    CHECK(previous->slots == 1);
    const auto* drive = service.findEquipment("rules:drive");
    REQUIRE(drive);
    CHECK(drive->slots == 2);
    CHECK(service.registerEquipment(drive) == MBF_DUPLICATE);
    const auto& api = *service.inventory;
    const MbfSlotGroup group{sizeof(MbfSlotGroup), 5, "rules:group"};
    const char* ids[]{"rules:drive", "rules:existing"};
    const MbfInventorySpec spec{sizeof(MbfInventorySpec), 1, 17, 19, &group, 2, ids};
    uint64_t handle = 0;
    REQUIRE(api.create(&spec, &handle) == MBF_OK);
    auto* panel = bound_panel(handle);
    REQUIRE(panel);
    MbfInventoryState state{sizeof(MbfInventoryState)};
    MbfInventoryTicket ticket{sizeof(MbfInventoryTicket)};
    const auto preview = [&]() {
        REQUIRE(api.state(handle, &state) == MBF_OK);
        const MbfInventoryChange add{sizeof(MbfInventoryChange), handle, state.revision, 0, "rules:drive"};
        return api.preview(&add, &ticket);
    };
    CHECK(preview() == MBF_DENIED);
    panel->refresh({{"rules:research", 1}});
    REQUIRE(preview() == MBF_OK);
    REQUIRE(api.apply(handle, ticket.token) == MBF_OK);
    auto view = panel->view();
    REQUIRE(view.groups.size() == 1);
    REQUIRE(view.groups.front().items.size() == 1);
    CHECK(view.groups.front().items.front().name == "Drive");
    CHECK(view.groups.front().items.front().operation.detail == "Power required.");
    CHECK(preview() == MBF_DENIED);
    panel->refresh({{"rules:power", 1}});
    view = panel->view();
    CHECK(view.groups.front().items.front().operation.allowed());
    CHECK(api.close(handle) == MBF_OK);
}

namespace {
std::vector<std::string> reports;
void record(const char* text) noexcept {
    reports.emplace_back(text);
}
uint32_t offer(const char* owner, const char* json) {
    return effect_service().loadEquipment(owner, json, static_cast<uint32_t>(std::strlen(json)));
}

TEST_CASE("A failed equipment load reports its reason one time") {
    set_diagnostic(record);
    CHECK(offer("diag", "{\n  \"other\": 1}") == MBF_INVALID);
    REQUIRE(reports.size() == 1);
    CHECK(reports[0] == "diag/equipment.jsonc:2:3: Unknown package property");
    // A failure after the parser has no position.
    reports.clear();
    CHECK(offer("diag", R"({"version":1,"equipment":[{"id":"diag:one","category":"diag:unit","slots":1,
"effects":[{"id":"diag:x","property":"diag:missing","group":"diag:add","value":1}]}]})") == MBF_INVALID);
    REQUIRE(reports.size() == 1);
    CHECK(reports[0].starts_with("diag/equipment.jsonc: "));
    reports.clear();
    CHECK(offer("mbf", "{}") == MBF_DENIED);
    CHECK(effect_service().loadEquipment("diag", nullptr, 0) == MBF_INVALID);
    CHECK(effect_service().loadEquipment(nullptr, "{}", 2) == MBF_INVALID);
    CHECK(reports == std::vector<std::string>{"mbf/equipment.jsonc: Refused owner or empty input",
                                              "diag/equipment.jsonc: Refused owner or empty input",
                                              "(none)/equipment.jsonc: Refused owner or empty input"});
    reports.clear();
    CHECK(
        offer("diag", R"({"version":1,"equipment":[{"id":"diag:one","category":"diag:unit","slots":1}]})") ==
        MBF_OK);
    CHECK(reports.empty());
    set_diagnostic(nullptr);
    CHECK(offer("diag", "{}") == MBF_INVALID);
    CHECK(reports.empty());
}
} // namespace
