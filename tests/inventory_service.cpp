#include "inventory_service.hpp"
#include "definitions.hpp"
#include "effects.hpp"
#include "equipment.hpp"
#include "equipment_dialog.hpp"
#include "grid.hpp"
#include "providers.hpp"
#include "save_codec.hpp"
#include "selectors.hpp"
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <limits>
#include <stdexcept>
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

namespace {
struct StateProbe {
    uint32_t installed{}, activated{}, deactivated{}, removed{}, loaded{}, updates{}, released{}, migrated{};
    uint32_t nested{};
    std::map<std::pair<uint64_t, std::string>, double> seen{};
} probe;
uint32_t onBehaviour(const MbfBehaviourContext* ctx, uint32_t event) {
    MbfValue value{};
    switch (event) {
    case MBF_BEHAVIOUR_INSTALL: {
        const MbfBehaviour again{
            sizeof(MbfBehaviour),    1, "samplegen:charge", nullptr, onBehaviour, 0, nullptr,
            {MBF_UPDATE_TICKS, 1, 0}};
        probe.nested = mbf::providers::service().registerBehaviour(&again);
        ++probe.installed;
        if (ctx->read(ctx->state, 1, "level", &value) != MBF_OK)
            return MBF_ERROR;
        value.number += static_cast<double>(ctx->serial);
        constexpr char bytes[] = {'a', 0, 'b'};
        const MbfValue blob{MBF_VALUE_BYTES, 3, 0, 0, bytes};
        if (ctx->write(ctx->state, "blob", &blob) != MBF_OK)
            return MBF_ERROR;
        return ctx->write(ctx->state, "level", &value);
    }
    case MBF_BEHAVIOUR_LOAD: {
        ++probe.loaded;
        if (ctx->read(ctx->state, 0, "blob", &value) != MBF_OK || value.type != MBF_VALUE_BYTES ||
            value.bytes != 3 || std::memcmp(value.data, "a\0b", 3) != 0)
            return MBF_ERROR;
        if (ctx->read(ctx->state, 0, "level", &value) != MBF_OK)
            return MBF_ERROR;
        probe.seen[{ctx->serial, ctx->binding}] = value.number;
        break;
    }
    case MBF_BEHAVIOUR_ACTIVATE:
        ++probe.activated;
        break;
    case MBF_BEHAVIOUR_DEACTIVATE:
        ++probe.deactivated;
        break;
    case MBF_BEHAVIOUR_REMOVE:
        ++probe.removed;
        break;
    case MBF_BEHAVIOUR_RELEASE:
        ++probe.released;
        break;
    case MBF_BEHAVIOUR_MIGRATE:
        ++probe.migrated;
        return MBF_ERROR;
    case MBF_BEHAVIOUR_UPDATE:
        ++probe.updates;
        if (ctx->read(ctx->state, 0, "level", &value) != MBF_OK)
            return MBF_ERROR;
        value.number += ctx->elapsedDays;
        return ctx->write(ctx->state, "level", &value);
    default:
        return MBF_ERROR;
    }
    return MBF_OK;
}
TEST_CASE("The provider service requires the complete current table") {
    const auto& api = mbf::providers::service();
    REQUIRE(mbfProvidersReady(&api));
    CHECK_FALSE(mbfProvidersReady(nullptr));
    auto table = api;
    for (uint32_t size = 0; size < sizeof(table); ++size) {
        table.structSize = size;
        CHECK_FALSE(mbfProvidersReady(&table));
    }
    table.structSize = sizeof(table) + 1;
    CHECK_FALSE(mbfProvidersReady(&table));
    table = api;
    table.version = 1;
    CHECK_FALSE(mbfProvidersReady(&table));
    table = api;
    table.registerBehaviour = nullptr;
    CHECK_FALSE(mbfProvidersReady(&table));
    table = api;
    table.registerProvider = nullptr;
    CHECK_FALSE(mbfProvidersReady(&table));
    table = api;
    table.registerBoundedBehaviour = nullptr;
    CHECK_FALSE(mbfProvidersReady(&table));
    table = api;
    table.registerFormatter = nullptr;
    CHECK_FALSE(mbfProvidersReady(&table));
}

TEST_CASE("Behaviour schedules require one valid unit and explicit permission for overrides") {
    using namespace mbf;
    const auto add = providers::service().registerBehaviour;
    MbfBehaviour spec{sizeof(MbfBehaviour), 1, "timing:locked", nullptr, onBehaviour, 0, nullptr, {}};
    for (auto schedule :
         {MbfUpdateSchedule{}, MbfUpdateSchedule{MBF_UPDATE_TICKS, 0, 0},
          MbfUpdateSchedule{MBF_UPDATE_MINUTES, 0, 0}, MbfUpdateSchedule{MBF_UPDATE_EVENTS_ONLY, 1, 0},
          MbfUpdateSchedule{MBF_UPDATE_TICKS, 1, 2}, MbfUpdateSchedule{99, 1, 0}}) {
        spec.schedule = schedule;
        CHECK(add(&spec) == MBF_INVALID);
    }
    spec.schedule = {MBF_UPDATE_EVENTS_ONLY, 0, 0};
    REQUIRE(add(&spec) == MBF_OK);
    BehaviourBinding binding{spec.id, "a", {}};
    CHECK(providers::valid(binding));
    binding.schedule = MbfUpdateSchedule{MBF_UPDATE_TICKS, 3, 0};
    CHECK_FALSE(providers::valid(binding));
    spec.id = "timing:variable";
    spec.schedule = {MBF_UPDATE_MINUTES, 60, 1};
    REQUIRE(add(&spec) == MBF_OK);
    binding.id = spec.id;
    CHECK(providers::valid(binding));
    const auto parse = [](const std::string& value) {
        return read_definitions("timer", std::string(R"({"version":1,"equipment":[{"id":"timing:meter",
            "category":"timing:slot","slots":1,"behaviours":[{"id":"timing:variable","binding":"a",
            "schedule":)") + value + "}]}]}",
                                "timing");
    };
    CHECK_NOTHROW(parse(R"({"ticks":10})"));
    for (const auto* invalid : {"{}", R"({"ticks":0})", R"({"ticks":1.5})", R"({"minutes":-1})",
                                R"({"eventsOnly":false})", R"({"seconds":1})", R"({"minutes":1,"ticks":2})"})
        CHECK_THROWS(parse(invalid));
}
TEST_CASE("Behaviour limits validate registration and binding values") {
    const auto& service = mbf::providers::service();
    REQUIRE(mbfProvidersReady(&service));
    const auto add = service.registerBoundedBehaviour;
    MbfParameter params[]{{"enabled", {MBF_VALUE_BOOL}, 0},
                          {"level", {MBF_VALUE_NUMBER, 0, 1.5}, 0},
                          {"offset", {MBF_VALUE_NUMBER}, 1}};
    MbfBehaviour spec{sizeof(MbfBehaviour), 1, "limits:charge", nullptr,
                      onBehaviour,          3, params,          {MBF_UPDATE_TICKS, 1, 0}};
    MbfParameterBounds rows[]{{"level", 0, 2}, {"offset", -4, 0}};
    CHECK(add(nullptr, 2, rows) == MBF_INVALID);
    CHECK(add(&spec, 2, nullptr) == MBF_INVALID);
    CHECK(add(&spec, 4, rows) == MBF_INVALID);
    const auto inf = std::numeric_limits<double>::infinity();
    const auto nan = std::numeric_limits<double>::quiet_NaN();
    const MbfParameterBounds bad[]{{nullptr, 0, 1},   {"", 0, 1},         {"unknown", 0, 2},
                                   {"enabled", 0, 1}, {"level", 2, 1},    {"level", 0, 1},
                                   {"level", 2, 3},   {"level", -inf, 2}, {"level", 0, inf},
                                   {"level", nan, 2}, {"level", 0, nan}};
    for (const auto& row : bad)
        CHECK(add(&spec, 1, &row) == MBF_INVALID);
    const MbfParameterBounds duplicate[]{rows[0], rows[0]};
    CHECK(add(&spec, 2, duplicate) == MBF_INVALID);
    CHECK_FALSE(mbf::providers::registered("limits"));
    REQUIRE(add(&spec, 2, rows) == MBF_OK);
    CHECK(service.registerBehaviour(&spec) == MBF_DUPLICATE);
    CHECK(add(&spec, 2, rows) == MBF_DUPLICATE);
    // Registration copies the declarations and limits.
    rows[0].maximum = 100;
    params[1].fallback.number = 30;
    using mbf::providers::valid;
    CHECK(valid({spec.id, "a", {{"offset", -4.}}}));
    CHECK(valid({spec.id, "a", {{"offset", 0.}, {"level", 2.}}}));
    CHECK(valid({spec.id, "a", {{"offset", -2.}, {"level", 0.}}}));
    CHECK_FALSE(valid({spec.id, "a", {}}));
    CHECK_FALSE(valid({spec.id, "a", {{"offset", -4.1}}}));
    CHECK_FALSE(valid({spec.id, "a", {{"offset", 0.1}}}));
    CHECK_FALSE(valid({spec.id, "a", {{"offset", 0.}, {"level", 2.1}}}));
    CHECK_FALSE(valid({spec.id, "a", {{"offset", 0.}, {"level", -0.1}}}));
    CHECK_FALSE(valid({spec.id, "a", {{"offset", 0.}, {"level", true}}}));
    CHECK_FALSE(valid({spec.id, "a", {{"offset", 0.}, {"level", nan}}}));
    CHECK_FALSE(valid({spec.id, "a", {{"offset", 0.}, {"extra", 1.}}}));
    spec.id = "limits:old";
    REQUIRE(service.registerBehaviour(&spec) == MBF_OK);
    CHECK(valid({spec.id, "a", {{"offset", 1000.}, {"level", -300.}}}));
}
TEST_CASE("Managed behaviours isolate repeated bindings and preserve custom bytes across a save") {
    const auto& service = mbf::providers::service();
    probe = {};
    const MbfParameter level{"level", {MBF_VALUE_NUMBER}, 1};
    const MbfBehaviour behaviour{
        sizeof(MbfBehaviour),    1, "samplegen:charge", nullptr, onBehaviour, 1, &level,
        {MBF_UPDATE_TICKS, 1, 0}};
    REQUIRE(service.registerBehaviour(&behaviour) == MBF_OK);
    CHECK(service.registerBehaviour(&behaviour) == MBF_DUPLICATE);
    CHECK(mbf::providers::registered("samplegen"));
    CHECK_FALSE(mbf::providers::valid({"samplegen:charge", "missing", {}}));
    CHECK_FALSE(mbf::providers::valid({"samplegen:charge", "wrong", {{"level", false}}}));
    const auto catalog = mbf::read_definitions("motor", R"({
        "version":1,"equipment":[{"id":"samplegen:motor","category":"samplegen:machine","slots":1,
        "operation":[{"property":"samplegen:on","min":1,"message":"Supply power."}],
        "behaviours":[{"id":"samplegen:charge","binding":"fuel","parameters":{"level":10}},
                      {"id":"samplegen:charge","binding":"filter","parameters":{"level":20}}]}]})",
                                               "samplegen");
    mbf::SlotProfile slots;
    REQUIRE(slots.define("samplegen", "samplegen:machine", {2}));
    mbf::Inventory inv;
    REQUIRE(inv.install(slots, catalog, {}, "samplegen:motor").allowed());
    REQUIRE(inv.install(slots, catalog, {}, "samplegen:motor").allowed());
    mbf::providers::Runtime live;
    CHECK_FALSE(live.active());
    auto tick = [&](uint64_t revision, double date, bool power) {
        live.update("plant", 1, 2, "A", revision, slots, catalog, inv, {{"samplegen:on", power ? 1. : 0.}},
                    date);
    };
    tick(1, 1, true);
    tick(1, 1, true);
    CHECK(probe.installed == 4);
    CHECK(probe.activated == 4);
    CHECK(live.active());
    CHECK(probe.nested == MBF_INVALID);
    CHECK(probe.updates == 0);
    tick(1, 1.5, true);
    CHECK(probe.updates == 4);
    tick(2, 2, false);
    tick(2, 3, false);
    CHECK(probe.deactivated == 4);
    CHECK_FALSE(live.active());
    CHECK(probe.updates == 4);
    auto bytes = mbf::save::encode_equipment({{"plant", inv}});
    live.reset();
    CHECK(probe.released == 4);
    inv = mbf::save::decode_equipment(bytes).at("plant");
    tick(3, 10, true);
    CHECK(probe.loaded == 4);
    CHECK(probe.installed == 4);
    CHECK(probe.seen.at({1, "fuel"}) == 11.5);
    CHECK(probe.seen.at({2, "fuel"}) == 12.5);
    CHECK(probe.seen.at({1, "filter"}) == 21.5);
    CHECK(probe.seen.at({2, "filter"}) == 22.5);
    REQUIRE(inv.remove(1));
    tick(4, 10, true);
    CHECK(probe.removed == 2);
    CHECK(probe.deactivated == 6);
    live.reset();
    CHECK(probe.released == 6);
    CHECK_FALSE(live.active());
    CHECK(probe.deactivated == 8);
    auto records = inv.records();
    auto& encoded = records.front().state;
    // The first entry in the private frame has a version after its two length-prefixed IDs.
    const std::string firstKey = "filter";
    const auto offset = encoded.find(firstKey);
    REQUIRE(offset != std::string::npos);
    encoded.at(offset + firstKey.size()) = 2;
    inv = mbf::Inventory(records, 2);
    tick(5, 11, true);
    CHECK(probe.migrated == 1);
    CHECK(probe.loaded == 5);
    CHECK(inv.records().front().state == encoded);
}
TEST_CASE("Behaviour writes survive frame resizing and roll back failed updates") {
    using namespace mbf;
    static unsigned step;
    static int64_t restored;
    static std::string label;
    step = 0;
    restored = 0;
    label.clear();
    const auto callback = +[](const MbfBehaviourContext* ctx, uint32_t event) -> uint32_t {
        const bool first = std::string_view(ctx->binding) == "a";
        MbfValue value{};
        auto get = [&] { return ctx->read(ctx->state, 0, "key", &value); };
        if (event == MBF_BEHAVIOUR_LOAD) {
            if (get() != MBF_OK)
                return MBF_ERROR;
            if (first && value.type == MBF_VALUE_STRING)
                label.assign(static_cast<const char*>(value.data), value.bytes);
            if (!first && value.type == MBF_VALUE_INTEGER)
                restored = value.integer;
            return MBF_OK;
        }
        if (event != MBF_BEHAVIOUR_INSTALL && event != MBF_BEHAVIOUR_UPDATE)
            return MBF_OK;
        const std::string text(step == 0 ? 1 : step == 3 ? 65536 : 20, step == 2 ? 'y' : 'x');
        const MbfValue change =
            first ? MbfValue{MBF_VALUE_STRING, static_cast<uint32_t>(text.size()), 0, 0, text.data()}
                  : MbfValue{MBF_VALUE_INTEGER, 0, 0, static_cast<int64_t>(step)};
        if (ctx->write(ctx->state, "key", &change) != MBF_OK || get() != MBF_OK ||
            value.type != change.type || value.integer != change.integer || value.bytes != change.bytes)
            return MBF_ERROR;
        if (!first && step == 2) {
            const MbfValue flag{MBF_VALUE_BOOL, 0, 0, 1};
            if (ctx->write(ctx->state, "flag", &flag) != MBF_OK || get() != MBF_OK || value.integer != 2)
                return MBF_ERROR;
        }
        return !first && step == 4 ? MBF_ERROR : MBF_OK;
    };
    const MbfBehaviour spec{sizeof(MbfBehaviour),    1, "speedtest:counter", nullptr, callback, 0, nullptr,
                            {MBF_UPDATE_TICKS, 1, 0}};
    REQUIRE(providers::service().registerBehaviour(&spec) == MBF_OK);
    const auto catalog = read_definitions("test", R"({
        "version":1,"equipment":[{"id":"speedtest:meter","category":"speedtest:slot","slots":1,
        "behaviours":[{"id":"speedtest:counter","binding":"a"},{"id":"speedtest:counter","binding":"b"}]}]})",
                                          "speedtest");
    SlotProfile slots;
    REQUIRE(slots.define("speedtest", "speedtest:slot", {1}));
    Inventory inv;
    REQUIRE(inv.install(slots, catalog, {}, "speedtest:meter").allowed());
    providers::Runtime runtime;
    auto tick = [&] { runtime.update("plant", 0, 1, "site", 1, slots, catalog, inv, {}, step + 1.); };
    tick();
    ++step;
    tick(); // The first field grows. The second field moves.
    ++step;
    tick(); // Same-size string and a second key in the other binding.
    runtime.reset();
    tick();
    CHECK(label == std::string(20, 'y'));
    CHECK(restored == 2);
    ++step;
    tick(); // The oversized write fails. The other binding can still commit.
    REQUIRE(runtime.active());
    const auto saved = inv.records().front().state;
    ++step;
    tick(); // The last active binding returns an error after its write.
    CHECK_FALSE(runtime.active());
    CHECK(inv.records().front().state == saved);
    runtime.reset();
    tick();
    CHECK(label == std::string(20, 'y'));
    CHECK(restored == 3);
}
std::vector<double> deliveries;
uint32_t receiveValue(const MbfProviderSite*, const char*, const MbfEffectResult* result) {
    deliveries.push_back(result ? result->value : -1);
    return MBF_OK;
}
TEST_CASE("Process teardown drops callback pointers while ordinary destruction releases live effects") {
    using namespace mbf;
    const auto& service = providers::service();
    const MbfGroup providerGroup{"finalprobe:bonus", MBF_ADDITIVE};
    const MbfProperty property{"finalprobe", "finalprobe:capacity", "m3", 100, 0, 1000, 1, &providerGroup};
    REQUIRE(effect_service().defineProperty(&property) == MBF_OK);
    const MbfPropertyProvider delivery{
        sizeof(MbfPropertyProvider), "finalprobe:receiver", property.id, nullptr, receiveValue, nullptr};
    REQUIRE(service.registerProvider(&delivery) == MBF_OK);
    const MbfParameter level{"level", {MBF_VALUE_NUMBER}, 0};
    const MbfBehaviour behaviour{
        sizeof(MbfBehaviour),    1, "finalprobe:meter", nullptr, onBehaviour, 1, &level,
        {MBF_UPDATE_TICKS, 1, 0}};
    REQUIRE(service.registerBehaviour(&behaviour) == MBF_OK);
    const auto catalog = read_definitions("end", R"({
        "version":1,"equipment":[{"id":"finalprobe:tank","category":"finalprobe:slot","slots":1,
        "effects":[{"id":"finalprobe:more","property":"finalprobe:capacity","group":"finalprobe:bonus","value":0.2}],
        "behaviours":[{"id":"finalprobe:meter","binding":"monitor"}]}]})",
                                          "finalprobe");
    SlotProfile slots;
    REQUIRE(slots.define("finalprobe", "finalprobe:slot", {1}));
    Inventory inv;
    REQUIRE(inv.install(slots, catalog, {}, "finalprobe:tank").allowed());
    probe = {};
    deliveries.clear();
    {
        providers::Runtime runtime;
        runtime.update("plant", 1, 2, "A", 1, slots, catalog, inv, {}, 1);
        REQUIRE(runtime.active());
        REQUIRE(runtime.bound());
        runtime.abandon();
        CHECK_FALSE(runtime.active());
        CHECK_FALSE(runtime.bound());
        runtime.abandon();
    }
    CHECK(probe.deactivated == 0);
    CHECK(probe.released == 0);
    REQUIRE(deliveries == std::vector<double>{120.});
    {
        providers::Runtime ordinary;
        ordinary.update("plant", 1, 2, "B", 1, slots, catalog, inv, {}, 1);
        REQUIRE(ordinary.active());
    }
    CHECK(probe.deactivated == 1);
    CHECK(probe.released == 1);
    CHECK(deliveries == std::vector<double>{120., 120., -1.});
}
namespace preview_test {
int mode{}, calls{}, writes{}, baseReads{};
uint32_t nested{};
const mbf::Catalog* current{};
uint32_t apply(const MbfProviderSite*, const char*, const MbfEffectResult*) {
    ++writes;
    return MBF_OK;
}
uint32_t base(const MbfProviderSite*, const char*, double* result) {
    ++baseReads;
    *result = 200;
    return MBF_OK;
}
uint32_t format(const char* property, const MbfEffectResult* before, const MbfEffectResult* after, char* text,
                uint32_t capacity) {
    ++calls;
    nested = mbf::providers::service().registerFormatter("display:nested", format);
    if (current && !mbf::providers::preview(*current, {}, {{"display:tank", 1}}, "test").empty())
        return MBF_DENIED;
    if (std::strcmp(property, "display:capacity") || std::strcmp(after->unit, "m3") || before->value != 100 ||
        after->value != 125 || before->groupCount != 0 || after->groupCount != 1)
        return MBF_INVALID;
    if (mode == 1)
        return MBF_DENIED;
    if (mode == 2) {
        std::memset(text, 'x', capacity);
        return MBF_OK;
    }
    if (mode == 3)
        throw std::runtime_error("Formatter failure");
    const char* output = mode == 4   ? "\xc0\xaf"
                         : mode == 5 ? "line\nbreak"
                         : mode == 6 ? ""
                                     : "Stored 125 m\xc2\xb3";
    const auto count = std::strlen(output) + 1;
    if (count > capacity)
        return MBF_NO_SPACE;
    std::memcpy(text, output, count);
    return MBF_OK;
}
} // namespace preview_test
TEST_CASE("Custom previews copy formatter output and never run site callbacks") {
    using namespace mbf;
    using namespace preview_test;
    const auto& api = providers::service();
    REQUIRE(mbfProvidersReady(&api));
    const MbfGroup rule{"display:bonus", MBF_ADDITIVE};
    const MbfProperty property{"display", "display:capacity", "m3", 100, 0, 1000, 1, &rule};
    REQUIRE(effect_service().defineProperty(&property) == MBF_OK);
    auto siteProperty = property;
    siteProperty.id = "display:live";
    REQUIRE(effect_service().defineProperty(&siteProperty) == MBF_OK);
    MbfPropertyProvider delivery{sizeof(MbfPropertyProvider), "display:one", property.id, nullptr,
                                 preview_test::apply,         nullptr};
    REQUIRE(api.registerProvider(&delivery) == MBF_OK);
    const auto catalog = read_definitions("display", R"({"version":1,"equipment":[
        {"id":"display:tank","category":"display:rack","slots":1,
         "effects":[{"id":"display:extra","property":"display:capacity","group":"display:bonus","value":0.25},
                    {"id":"display:site","property":"display:live","group":"display:bonus","value":0.1}]}]})",
                                          "display");
    const Quantities one{{"display:tank", 1}};
    const std::vector<std::wstring> fallback{L"display:capacity 100 to 125 m3"};
    CHECK(providers::preview(catalog, {}, one, "test") == fallback);
    CHECK(providers::preview(catalog, one, {}, "test") ==
          std::vector<std::wstring>{L"display:capacity 125 to 100 m3"});
    CHECK(providers::preview(catalog, one, one, "test").empty());
    CHECK(api.registerFormatter(nullptr, format) == MBF_INVALID);
    CHECK(api.registerFormatter("bad", format) == MBF_INVALID);
    CHECK(api.registerFormatter(property.id, nullptr) == MBF_INVALID);
    CHECK(api.registerFormatter("mbf:production", format) == MBF_DENIED);
    REQUIRE(api.registerFormatter(property.id, format) == MBF_OK);
    CHECK(api.registerFormatter(property.id, format) == MBF_DUPLICATE);
    current = &catalog;
    const auto row = providers::preview(catalog, {}, one, "test");
    current = nullptr;
    CHECK(row == std::vector<std::wstring>{L"Stored 125 m\u00b3"});
    CHECK(nested == MBF_INVALID);
    CHECK(calls == 1);
    for (mode = 1; mode <= 6; ++mode)
        CHECK(providers::preview(catalog, {}, one, "test") == fallback);
    CHECK(row == std::vector<std::wstring>{L"Stored 125 m\u00b3"});
    delivery.consumer = "display:two";
    REQUIRE(api.registerProvider(&delivery) == MBF_OK);
    CHECK(providers::preview(catalog, {}, one, "test").empty());
    delivery.property = siteProperty.id;
    delivery.selector = "display:missing";
    REQUIRE(api.registerProvider(&delivery) == MBF_OK);
    CHECK(providers::preview(catalog, {}, one, "test").empty());
    delivery.consumer = "display:live_consumer";
    delivery.selector = nullptr;
    delivery.base = base;
    REQUIRE(api.registerProvider(&delivery) == MBF_OK);
    CHECK(providers::preview(catalog, {}, one, "test").empty());
    CHECK(writes == 0);
    CHECK(baseReads == 0);
    SlotProfile slots;
    REQUIRE(slots.define("display", "display:rack", {1}));
    Inventory inventory;
    REQUIRE(inventory.install(slots, catalog, {}, "display:tank").allowed());
    providers::Runtime runtime;
    runtime.update("test", 0, 0, "preview", 7, slots, catalog, inventory, {}, 1);
    const auto* snapshot = runtime.delivery(7);
    REQUIRE(snapshot);
    CHECK_FALSE(runtime.delivery(8));
    CHECK(snapshot->failed.contains("display:capacity"));
    CHECK(snapshot->delivered.contains("display:live"));
    CHECK(providers::preview(catalog, one, {}, "test", snapshot) ==
          std::vector<std::wstring>{L"display:live 220 to 200 m3"});
    CHECK(baseReads == 1);
    CHECK(writes == 1);
}
TEST_CASE("Managed property providers send absolute results once and reject overlaps") {
    const auto& service = mbf::providers::service();
    const MbfGroup groupRule{"autop:bonus", MBF_ADDITIVE};
    const MbfProperty property{"autop", "autop:capacity", "m3", 100, 0, 1000, 1, &groupRule};
    REQUIRE(mbf::effect_service().defineProperty(&property) == MBF_OK);
    MbfPropertyProvider provider{
        sizeof(MbfPropertyProvider), "autop:first", property.id, nullptr, receiveValue, nullptr};
    REQUIRE(service.registerProvider(&provider) == MBF_OK);
    CHECK(service.registerProvider(&provider) == MBF_DUPLICATE);
    mbf::SlotProfile slots;
    REQUIRE(slots.define("autop", "autop:slot", {1}));
    auto catalog = mbf::read_definitions(
        "tank", R"({"version":1,"equipment":[{"id":"autop:tank","category":"autop:slot","slots":1,
      "effects":[{"id":"autop:more","property":"autop:capacity","group":"autop:bonus","value":0.2}]}]})",
        "autop");
    mbf::Inventory inv;
    REQUIRE(inv.install(slots, catalog, {}, "autop:tank").allowed());
    mbf::providers::Runtime runtime;
    auto tick = [&](uint64_t revision) {
        runtime.update("plant", 0, 0, "test", revision, slots, catalog, inv, {}, 1);
    };
    deliveries.clear();
    tick(1);
    tick(1);
    tick(2);
    REQUIRE(deliveries == std::vector<double>{120., 120.});
    REQUIRE(inv.remove(1));
    tick(3);
    CHECK(deliveries.back() == -1.);
    provider.consumer = "autop:other";
    REQUIRE(service.registerProvider(&provider) == MBF_OK);
    REQUIRE(inv.install(slots, catalog, {}, "autop:tank").allowed());
    tick(4);
    CHECK(deliveries.size() == 3);
}
} // namespace

namespace {
TEST_CASE("Initial equipment honours DLL selectors before a building window opens and releases on reset") {
    using namespace mbf;
    probe = {};
    const MbfParameter level{"level", {MBF_VALUE_NUMBER}, 0};
    const MbfBehaviour behaviour{
        sizeof(MbfBehaviour),    1, "samplegrid:meter", "samplegrid:allowed", onBehaviour, 1, &level,
        {MBF_UPDATE_TICKS, 1, 0}};
    REQUIRE(providers::service().registerBehaviour(&behaviour) == MBF_OK);
    REQUIRE(selector_service().registerSelector(
                "samplegrid:allowed", [](const MbfBuildingFacts* design) -> uint32_t {
                    return std::string_view(design->asset) == "grid_plant" ? 1U : 0U;
                }) == MBF_OK);
    publish_selectors(
        {}, {{"grid_plant", BuildingFacts{"grid_plant"}}, {"grid_other", BuildingFacts{"grid_other"}}});
    constexpr char json[] =
        R"({"version":1,"equipment":[{"id":"samplegrid:display","category":"samplegrid:unit","slots":1,
    "behaviours":[{"id":"samplegrid:meter","binding":"monitor"}]}]})";
    REQUIRE(effect_service().loadEquipment("samplegrid", json, sizeof(json) - 1) == MBF_OK);
    const MbfBuildingGroup slots{"samplegrid:unit", "Display", 1, 1, "samplegrid:display"};
    const MbfGridPart part{"samplegrid:display", "Meter", "Meter details", nullptr, 1};
    grid::clear();
    for (const char* asset : {"grid_plant", "grid_other"}) {
        const MbfBuildingProfile profile{sizeof(MbfBuildingProfile), 6, asset, 1, &slots};
        REQUIRE(grid::service().configure(&profile, &part, 1, nullptr) == MBF_OK);
        grid::init_provider_site({asset, 1, 1}, 6, asset);
        grid::init_provider_site({asset, 1, 1}, 6, asset);
    }
    grid::update_providers(1);
    grid::update_providers(2);
    CHECK(probe.installed == 1);
    CHECK(probe.activated == 1);
    CHECK(probe.updates == 1);
    grid::read_only();
    CHECK(probe.released == 1);
    CHECK(probe.deactivated == 1);
    grid::read_only();
    grid::clear();
    CHECK(probe.released == 1);
    CHECK(probe.deactivated == 1);
    grid::init_provider_site({"grid_plant", 1, 1}, 6, "next");
    grid::update_providers(3);
    CHECK(probe.activated == 2);
    grid::clear();
    CHECK(probe.released == 2);
    CHECK(probe.deactivated == 2);
    publish_selectors({}, {});
}
} // namespace
