#include "inventory_service.hpp"
#include "equipment.hpp"
#include "equipment_dialog.hpp"
#include "grid.hpp"
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <string_view>

namespace {
constexpr auto small = "test:small";
constexpr auto large = "test:large";
constexpr auto category = "test:machine";
const std::array ids{small, large};
const MbfSlotGroup group{sizeof(MbfSlotGroup), 2, category};
MbfInventorySpec spec(uint64_t session, uint64_t building) {
    return {sizeof(MbfInventorySpec), 1, session, building, &group, 2, ids.data()};
}
const MbfInventoryApi& api() {
    const auto& registry = mbf::equipment_service();
    const MbfEquipment one{sizeof(MbfEquipment), small, category, 1};
    const MbfEquipment two{sizeof(MbfEquipment), large, category, 2};
    if (!registry.findEquipment(small)) {
        REQUIRE(registry.registerEquipment(&one) == MBF_OK);
    }
    if (!registry.findEquipment(large)) {
        REQUIRE(registry.registerEquipment(&two) == MBF_OK);
    }
    REQUIRE(mbfInventoryCompatible(registry.inventory));
    return *registry.inventory;
}
TEST_CASE("Inventory service and equipment dialog share one authoritative inventory") {
    const auto& service = api();
    const auto input = spec(1, 1);
    uint64_t handle = 0;
    REQUIRE(service.create(&input, &handle) == MBF_OK);
    REQUIRE(handle != 0);
    auto* panel = mbf::bound_panel(handle);
    REQUIRE(panel);
    MbfInventoryState state{sizeof(MbfInventoryState)};
    REQUIRE(service.state(handle, &state) == MBF_OK);
    REQUIRE(state.count == 0);
    MbfInventoryChange add{sizeof(MbfInventoryChange), handle, state.revision, 0, large};
    MbfInventoryTicket ticket{sizeof(MbfInventoryTicket)};
    REQUIRE(service.preview(&add, &ticket) == MBF_OK);
    CHECK(panel->inventory().records().empty());
    REQUIRE(service.apply(handle, ticket.token) == MBF_OK);
    CHECK(service.apply(handle, ticket.token) == MBF_STALE);
    CHECK(service.preview(&add, &ticket) == MBF_STALE);
    mbf::EquipmentDialog dialog;
    dialog.open(*panel);
    REQUIRE(dialog.overview().groups.size() == 1);
    CHECK(dialog.overview().groups.front().free == 0);
    CHECK(dialog.overview().groups.front().items.front().serial == ticket.serial);
    REQUIRE(service.state(handle, &state) == MBF_OK);
    CHECK(state.count == 1);
    add.revision = state.revision;
    CHECK(service.preview(&add, &ticket) == MBF_NO_SPACE);
    MbfInventoryItem copy{sizeof(MbfInventoryItem)};
    REQUIRE(service.item(handle, state.revision, 0, &copy) == MBF_OK);
    CHECK(copy.slots == 2);
    CHECK(copy.condition == 1);
    CHECK(std::string_view(copy.id) == large);
    CHECK(std::string_view(copy.category) == category);
    add.serial = copy.serial;
    add.equipmentId = small;
    REQUIRE(service.preview(&add, &ticket) == MBF_OK);
    REQUIRE(dialog.select(*panel, category, copy.serial));
    REQUIRE(dialog.inspect(*panel, *dialog.removal()).allowed());
    REQUIRE(dialog.submit(*panel).allowed());
    CHECK(service.apply(handle, ticket.token) == MBF_STALE);
    CHECK(service.item(handle, state.revision, 0, &copy) == MBF_STALE);
    REQUIRE(service.state(handle, &state) == MBF_OK);
    CHECK(state.count == 0);
    REQUIRE(service.close(handle) == MBF_OK);
    CHECK(mbf::bound_panel(handle) == nullptr);
    CHECK(std::string_view(copy.id) == large);
}
TEST_CASE("Preview tokens are local to a handle and cannot survive closing or reopening") {
    const auto& service = api();
    auto input = spec(10, 5);
    uint64_t a = 0, b = 0;
    REQUIRE(service.create(&input, &a) == MBF_OK);
    CHECK(service.create(&input, &b) == MBF_DUPLICATE);
    CHECK(b == 0);
    ++input.session;
    REQUIRE(service.create(&input, &b) == MBF_OK);
    MbfInventoryState state{sizeof(MbfInventoryState)};
    REQUIRE(service.state(a, &state) == MBF_OK);
    MbfInventoryChange change{sizeof(MbfInventoryChange), a, state.revision, 0, small};
    MbfInventoryTicket first{sizeof(MbfInventoryTicket)}, second{sizeof(MbfInventoryTicket)};
    REQUIRE(service.preview(&change, &first) == MBF_OK);
    REQUIRE(service.preview(&change, &second) == MBF_OK);
    CHECK(service.apply(a, first.token) == MBF_STALE);
    change.handle = b;
    REQUIRE(service.preview(&change, &first) == MBF_OK);
    CHECK(service.apply(b, second.token) == MBF_STALE);
    CHECK(service.apply(a, first.token) == MBF_STALE);
    REQUIRE(service.apply(a, second.token) == MBF_OK);
    CHECK(service.close(b) == MBF_OK);
    CHECK(service.close(b) == MBF_NOT_FOUND);
    CHECK(service.apply(b, first.token) == MBF_NOT_FOUND);
    const auto old = b;
    REQUIRE(service.create(&input, &b) == MBF_OK);
    CHECK(b != old);
    CHECK(service.apply(b, first.token) == MBF_STALE);
    REQUIRE(service.state(b, &state) == MBF_OK);
    CHECK(state.count == 0);
    REQUIRE(service.state(a, &state) == MBF_OK);
    CHECK(state.count == 1);
    CHECK(service.close(a) == MBF_OK);
    CHECK(service.close(b) == MBF_OK);
}

TEST_CASE("Reject incomplete and invalid records before modifying output or inventory") {
    const auto& service = api();
    uint64_t handle = 33;
    auto input = spec(77, 10);
    --input.structSize;
    CHECK(service.create(&input, &handle) == MBF_INVALID);
    ++input.structSize;
    const auto original = input;
    input.groups = nullptr;
    CHECK(service.create(&input, &handle) == MBF_INVALID);
    input = original;
    const std::array duplicate{group, group};
    input.groups = duplicate.data();
    input.groupCount = 2;
    CHECK(service.create(&input, &handle) == MBF_DUPLICATE);
    input = original;
    const std::array missing{small, "test:absent"};
    input.equipmentIds = missing.data();
    CHECK(service.create(&input, &handle) == MBF_NOT_FOUND);
    CHECK(handle == 33);
    input = original;
    input.equipmentCount = 1;
    REQUIRE(service.create(&input, &handle) == MBF_OK);
    MbfInventoryState state{sizeof(MbfInventoryState) - 1, 99, 99};
    CHECK(service.state(handle, &state) == MBF_INVALID);
    CHECK(state.count == 99);
    ++state.structSize;
    REQUIRE(service.state(handle, &state) == MBF_OK);
    MbfInventoryChange command{sizeof(MbfInventoryChange), handle, state.revision, 0, small};
    MbfInventoryTicket ticket{sizeof(MbfInventoryTicket) - 1, 42, 42};
    CHECK(service.preview(&command, &ticket) == MBF_INVALID);
    CHECK(ticket.token == 42);
    ++ticket.structSize;
    REQUIRE(service.preview(&command, &ticket) == MBF_OK);
    command.equipmentId = large;
    CHECK(service.preview(&command, &ticket) == MBF_NOT_FOUND);
    CHECK(service.apply(handle, ticket.token) == MBF_STALE);
    command.equipmentId = nullptr;
    CHECK(service.preview(&command, &ticket) == MBF_INVALID);
    command.serial = 91;
    CHECK(service.preview(&command, &ticket) == MBF_NOT_FOUND);
    --command.structSize;
    CHECK(service.preview(&command, &ticket) == MBF_INVALID);
    CHECK(service.preview(nullptr, &ticket) == MBF_INVALID);
    MbfInventoryItem row{sizeof(MbfInventoryItem) - 1};
    CHECK(service.item(handle, state.revision, 0, &row) == MBF_INVALID);
    ++row.structSize;
    CHECK(service.item(handle, state.revision, 0, &row) == MBF_NOT_FOUND);
    CHECK(service.close(handle) == MBF_OK);
    CHECK(service.state(handle, &state) == MBF_NOT_FOUND);
}
TEST_CASE("A linked grid deposits only when removal commits") {
    const auto& service = api();
    const MbfBuildingGroup slots{category, "Motors", 2, 0, nullptr};
    const MbfBuildingProfile profile{sizeof(MbfBuildingProfile), 22, "waste_works", 1, &slots};
    const MbfGridPart part{small, "Motor", "Test motor", nullptr, 2};
    REQUIRE(mbf::grid::service().configure(
                &profile, &part, 1, [](uint64_t, const char*, uint32_t) -> uint32_t { return MBF_OK; }) ==
            MBF_OK);
    auto input = spec(112, 8);
    uint64_t handle{};
    REQUIRE(service.create(&input, &handle) == MBF_OK);
    const mbf::grid::Site site{"waste_works", 1, 2};
    mbf::grid::link(site, handle, mbf::bound_panel(handle)->inventory());
    static unsigned calls{};
    mbf::grid::set_deposit([](const mbf::grid::Site&, uint32_t, std::string_view anchor,
                              const mbf::grid::Part& removed) noexcept {
        return ++calls == 2 && anchor == "anchor" && removed.id == small;
    });
    MbfInventoryState state{sizeof(MbfInventoryState)};
    REQUIRE(service.state(handle, &state) == MBF_OK);
    MbfInventoryChange change{sizeof(MbfInventoryChange), handle, state.revision, 0, small};
    MbfInventoryTicket ticket{sizeof(MbfInventoryTicket)};
    REQUIRE(service.preview(&change, &ticket) == MBF_OK);
    REQUIRE(service.apply(handle, ticket.token) == MBF_OK);
    change.serial = ticket.serial;
    change.equipmentId = nullptr;
    REQUIRE(service.state(handle, &state) == MBF_OK);
    change.revision = state.revision;
    for (unsigned attempt = 0; attempt < 2; ++attempt) {
        auto view = mbf::grid::view(site, 22, "anchor");
        REQUIRE(view);
        REQUIRE(mbf::grid::change(*view, 0, {}));
        REQUIRE(mbf::effect_service().condition(handle, "test:power", attempt) == MBF_OK);
        REQUIRE(mbf::grid::view(site, 22, "anchor")->pending);
        REQUIRE(service.state(handle, &state) == MBF_OK);
        change.revision = state.revision;
        REQUIRE(service.preview(&change, &ticket) == MBF_OK);
        CHECK(calls == attempt);
        CHECK(service.apply(handle, ticket.token) == (attempt ? MBF_OK : MBF_NO_SPACE));
        CHECK(service.apply(handle, ticket.token) == MBF_STALE);
        REQUIRE(service.state(handle, &state) == MBF_OK);
        CHECK(state.count == 1 - attempt);
        CHECK(calls == attempt + 1);
    }
    mbf::grid::set_deposit(nullptr);
    REQUIRE(service.close(handle) == MBF_OK);
}
TEST_CASE("Reject incomplete service tables") {
    auto copy = api();
    CHECK_FALSE(mbfInventoryCompatible(nullptr));
    --copy.structSize;
    CHECK_FALSE(mbfInventoryCompatible(&copy));
    ++copy.structSize;
    ++copy.apiVersion;
    CHECK_FALSE(mbfInventoryCompatible(&copy));
    --copy.apiVersion;
    copy.close = nullptr;
    CHECK_FALSE(mbfInventoryCompatible(&copy));
}
} // namespace
namespace {
double received;
unsigned consumerCalls, adapterCalls, releases;
uint32_t consumer(uint64_t, const char*, const MbfEffectResult* result) {
    if (!result) {
        ++releases;
        return MBF_OK;
    }
    ++consumerCalls;
    received = result->value;
    return MBF_OK;
}
uint32_t adapter(uint64_t, const char*, const MbfEffectResult* result) {
    if (result) {
        ++adapterCalls;
        received = result->value;
    }
    return MBF_OK;
}
TEST_CASE("A consumer replaces the production adapter for one inventory only") {
    auto& service = api();
    auto* e = mbfEffects(&mbf::equipment_service());
    REQUIRE(e);
    constexpr auto rate = "mbf:production_rate";
    const char* allowed[] = {"drive"};
    MbfGroup rule{"heat:bonus", MBF_ADDITIVE, 1, allowed};
    for (auto id : {"heat:boiler_efficiency", "heat:tank_capacity", "heat:minimum_workforce_rate"}) {
        MbfProperty property{"heat", id, "ratio", 1, 0, 2, 1, &rule};
        REQUIRE(e->defineProperty(&property) == MBF_OK);
    }
    constexpr char package[] =
        R"({"version":1,"equipment":[{"id":"drive:motor","category":"drive:machine","slots":1,
 "operation":[{"property":"test:power","min":1,"message":"Supply power."}],
 "effects":[{"id":"drive:boost","property":"mbf:production_rate","group":"mbf:additive","value":0.2,
 "electricity":"keep"},
 {"id":"drive:tank","property":"heat:tank_capacity","group":"heat:bonus","value":0.1}]}]})";
    REQUIRE(e->loadEquipment("drive", package, sizeof(package) - 1) == MBF_OK);
    const char* motor = "drive:motor";
    MbfModifier bonus{"other", "other:x", motor, "heat:boiler_efficiency", "heat:bonus", .1};
    CHECK(e->registerModifier(&bonus) == MBF_INVALID);
    bonus.owner = "drive";
    bonus.id = "drive:x";
    REQUIRE(e->registerModifier(&bonus) == MBF_OK);
    for (unsigned mode : {MBF_FRAMEWORK, MBF_CONSUMER, 3u, 4u, 5u, 6u}) {
        received = 0;
        adapterCalls = consumerCalls = releases = 0;
        const MbfSlotGroup driveGroup{sizeof(MbfSlotGroup), 2, "drive:machine"};
        MbfInventorySpec input{sizeof(MbfInventorySpec), 1, 81, mode, &driveGroup, 1, &motor};
        uint64_t h = 0;
        REQUIRE(service.create(&input, &h) == MBF_OK);
        MbfEffectResult out{};
        REQUIRE(e->query(h, rate, 0, &out, 0, nullptr) == MBF_OK);
        CHECK(out.mode == MBF_UNSUPPORTED);
        CHECK(e->dispatch(h, rate) == MBF_DENIED);
        mbf::bound_panel(h)->routes[rate].adapter = adapter;
        if (mode == 6) {
            REQUIRE(e->claim(h, rate, "heat:sim", 1, [](uint64_t, const char*, const MbfEffectResult*) {
                return MBF_ERROR;
            }) == MBF_OK);
            CHECK(e->dispatch(h, rate) == MBF_ERROR);
        } else if (mode == 5) {
            CHECK(e->claim(h, rate, "heat:sim", 9, consumer) == MBF_DENIED);
        } else if (mode != MBF_FRAMEWORK) {
            REQUIRE(e->claim(h, rate, mode == 4 ? "other:sim" : "heat:sim", 1, consumer) == MBF_OK);
            if (mode > 2)
                CHECK(e->claim(h, rate, mode == 4 ? "heat:sim" : "other:sim", 1, consumer) == MBF_DUPLICATE);
        }
        if (mode > 2) {
            CHECK(e->dispatch(h, rate) == MBF_DENIED);
            CHECK(adapterCalls + consumerCalls == 0);
            REQUIRE(service.close(h) == MBF_OK);
            continue;
        }
        REQUIRE(e->condition(h, "test:power", 1) == MBF_OK);
        auto change = [&](uint64_t serial, const char* equipment, double expected) {
            MbfInventoryState state{sizeof(MbfInventoryState)};
            REQUIRE(service.state(h, &state) == MBF_OK);
            MbfInventoryChange edit{sizeof(MbfInventoryChange), h, state.revision, serial, equipment};
            MbfInventoryTicket ticket{sizeof(MbfInventoryTicket)};
            REQUIRE(service.preview(&edit, &ticket) == MBF_OK);
            REQUIRE(e->query(h, rate, ticket.token, &out, 0, nullptr) == MBF_OK);
            CHECK(out.value == expected);
            CHECK(out.mode == mode);
            REQUIRE(service.apply(h, ticket.token) == MBF_OK);
            REQUIRE(e->query(h, rate, 0, &out, 0, nullptr) == MBF_OK);
            CHECK(out.value == expected);
            return ticket.serial;
        };
        auto serial = change(0, motor, 1.2);
        MbfBreakdown breakdown{};
        REQUIRE(e->query(h, rate, 0, &out, 0, &breakdown) == MBF_OK);
        CHECK(breakdown.count == 1);
        CHECK(breakdown.after == 1.2);
        for (auto id : {"heat:tank_capacity", "heat:boiler_efficiency"}) {
            REQUIRE(e->query(h, id, 0, &out, 0, nullptr) == MBF_OK);
            CHECK(out.value == 1.1);
            CHECK(out.mode == MBF_UNSUPPORTED);
        }
        for (int i = 0; i < 20; ++i)
            REQUIRE(e->dispatch(h, rate) == MBF_OK);
        CHECK(received == 1.2);
        uint32_t active = 0;
        REQUIRE(e->operating(h, serial, &active) == MBF_OK);
        CHECK(active == 1);
        CHECK(adapterCalls + consumerCalls == 1);
        CHECK(adapterCalls == (mode == MBF_FRAMEWORK ? 1u : 0u));
        REQUIRE(e->condition(h, "test:power", 0) == MBF_OK);
        CHECK(received == 1);
        REQUIRE(e->operating(h, serial, &active) == MBF_OK);
        CHECK(active == 0);
        REQUIRE(e->condition(h, "test:power", 1) == MBF_OK);
        CHECK(received == 1.2);
        CHECK(e->setBase(h, rate, "heat", 2) == MBF_DENIED);
        REQUIRE(e->setBase(h, rate, "mbf", 2) == MBF_OK);
        CHECK(received == 2.4);
        REQUIRE(e->invalidate(h, rate) == MBF_OK);
        CHECK(received == 2.4);
        serial = change(serial, motor, 2.4);
        change(serial, nullptr, 2);
        CHECK(received == 2);
        mbf::reset_effect_bindings();
        CHECK(e->dispatch(h, rate) == MBF_NOT_FOUND);
        REQUIRE(service.close(h) == MBF_OK);
        CHECK(e->dispatch(h, rate) == MBF_NOT_FOUND);
        if (mode == MBF_CONSUMER)
            CHECK(releases == 1);
    }
}
} // namespace
TEST_CASE("C groups preserve owner order and sorted custom inputs") {
    const auto& inventory = api();
    auto* effects = mbfEffects(&mbf::equipment_service());
    REQUIRE(effects);
    const MbfGroup groups[] = {{"demo:flat", MBF_FLAT},
                               {"demo:add", MBF_ADDITIVE},
                               {"demo:mult", MBF_MULTIPLICATIVE},
                               {"demo:best", MBF_STRONGEST},
                               {"demo:dim", MBF_DIMINISHING, 0, nullptr, .5},
                               {"demo:min", MBF_MINIMUM},
                               {"demo:max", MBF_MAXIMUM},
                               {"demo:set", MBF_OVERRIDE},
                               {"demo:custom", MBF_CUSTOM, 0, nullptr, 0,
                                [](double base, const double* inputs, uint32_t count, double* result) {
                                    if (count != 2 || inputs[0] != 1 || inputs[1] != 2)
                                        return MBF_INVALID;
                                    *result = base + inputs[0] + inputs[1];
                                    return MBF_OK;
                                }}};
    const auto input = spec(319, 5);
    for (bool reverse : {false, true}) {
        const char* property = reverse ? "demo:reverse" : "demo:forward";
        MbfProperty p{"demo", property, "units", 1, 0, 10, 9, groups};
        REQUIRE(effects->defineProperty(&p) == MBF_OK);
        for (unsigned i = 0; i < 10; ++i) {
            auto index = reverse ? 9 - i : i;
            auto name = std::string(property) + std::to_string(index);
            MbfModifier m{"demo",
                          name.c_str(),
                          small,
                          property,
                          groups[index < 9 ? index : 8].id,
                          index == 9   ? 2.0
                          : index == 7 ? 8.0
                                       : 1.0};
            REQUIRE(effects->registerModifier(&m) == MBF_OK);
        }
        uint64_t h = 0;
        REQUIRE(inventory.create(&input, &h) == MBF_OK);
        MbfInventoryChange add{sizeof(MbfInventoryChange), h, 1, 0, small};
        MbfInventoryTicket ticket{sizeof(MbfInventoryTicket)};
        REQUIRE(inventory.preview(&add, &ticket) == MBF_OK);
        REQUIRE(inventory.apply(h, ticket.token) == MBF_OK);
        double expected[] = {2, 4, 8, 9, 10, 10, 1, 8, 11};
        for (uint32_t i = 0; i < 9; ++i) {
            MbfEffectResult value{};
            MbfBreakdown groupResult{};
            REQUIRE(effects->query(h, property, 0, &value, i, &groupResult) == MBF_OK);
            CHECK(groupResult.after == expected[i]);
            CHECK(value.value == 10);
            CHECK(value.limited == 1);
        }
        REQUIRE(inventory.close(h) == MBF_OK);
    }
}
