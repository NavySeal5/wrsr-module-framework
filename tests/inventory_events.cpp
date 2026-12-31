#include "inventory_events.hpp"
#include "connection_orders.hpp"
#include "construction.hpp"
#include "effects.hpp"
#include "equipment.hpp"
#include "inventory_service.hpp"
#include <catch2/catch_test_macros.hpp>
#include <limits>
#include <mbf/buildings.h>
#include <mbf/effects.h>
#include <stdexcept>
using namespace mbf;
namespace {
using signals::Event;
struct Recorder {
    uint64_t token{};
    std::vector<Event> log;
    static void record(const Event* e, void* context) {
        static_cast<Recorder*>(context)->log.push_back(*e);
    }
    void start(MbfInventoryFilter filter = {sizeof(MbfInventoryFilter), 0, MBF_EVENTS_ALL}) {
        REQUIRE(signals::api.subscribe(&filter, record, this, &token) == MBF_OK);
    }
    ~Recorder() {
        signals::api.unsubscribe(token);
    }
    std::vector<uint32_t> types() {
        signals::dispatch();
        std::vector<uint32_t> result;
        for (auto& e : log)
            result.push_back(e.type);
        return result;
    }
};
TEST_CASE("Only successful inventory changes reach the listener") {
    Recorder r;
    r.start();
    auto& framework = equipment_service();
    MbfEquipment part{sizeof(MbfEquipment), "event:m", "event:g", 1};
    if (!framework.findEquipment(part.id))
        REQUIRE(framework.registerEquipment(&part) == MBF_OK);
    MbfSlotGroup group{sizeof(MbfSlotGroup), 2, part.category};
    const char* ids[] = {part.id};
    MbfInventorySpec spec{sizeof(MbfInventorySpec), 1, 55, 66, &group, 1, ids};
    auto& api = *framework.inventory;
    uint64_t h{};
    REQUIRE(api.create(&spec, &h) == MBF_OK);
    MbfInventoryState state{sizeof(MbfInventoryState)};
    REQUIRE(api.state(h, &state) == MBF_OK);
    MbfInventoryChange add{sizeof(MbfInventoryChange), h, state.revision, 0, part.id};
    MbfInventoryTicket ticket{sizeof(MbfInventoryTicket)};
    REQUIRE(api.preview(&add, &ticket) == MBF_OK);
    CHECK(r.log.empty());
    CHECK(r.types() == std::vector<uint32_t>{MBF_EVENT_INVENTORY_CREATED});
    REQUIRE(api.apply(h, ticket.token) == MBF_OK);
    CHECK(api.apply(h, ticket.token) == MBF_STALE);
    SECTION("Removal work has its own order ID and cancellation leaves the module installed") {
        signals::dispatch();
        r.log.clear();
        auto& panel = *bound_panel(h);
        auto removal = panel.preview({panel.key(), ChangeKind::remove, part.category, ticket.serial, {}});
        WorkPolicy policy{};
        policy.wait_for_approval = true;
        REQUIRE(Construction::plan(panel, removal, policy).allowed());
        REQUIRE(Construction::cancel(panel, panel.key()).result.allowed());
        REQUIRE(r.types() == std::vector<uint32_t>{MBF_EVENT_ORDER_QUEUED, MBF_EVENT_INVENTORY_CHANGED,
                                                   MBF_EVENT_ORDER_CANCELLED, MBF_EVENT_INVENTORY_CHANGED});
        CHECK(r.log[0].orderType == MBF_ORDER_REMOVE);
        CHECK(r.log[0].orderId == r.log[2].orderId);
        CHECK(panel.inventory().records().size() == 1);
        REQUIRE(api.close(h) == MBF_OK);
        return;
    }
    SECTION("Close the inventory after installation") {
        REQUIRE(api.close(h) == MBF_OK);
        REQUIRE(r.types() == std::vector<uint32_t>{MBF_EVENT_INVENTORY_CREATED, MBF_EVENT_MODULE_INSTALLED,
                                                   MBF_EVENT_INVENTORY_CHANGED,
                                                   MBF_EVENT_INVENTORY_DESTROYED});
        CHECK(r.log[1].buildingId == 66);
        CHECK(r.log[1].sessionId == 55);
        CHECK(r.log[1].serial == ticket.serial);
    }
}
TEST_CASE("Replacement matches the old module and threshold crossings follow condition") {
    Recorder r, old;
    double levels[] = {.25, .75};
    MbfInventoryFilter f{sizeof(f), 5, MBF_EVENTS_ALL, 12, nullptr, "event", "event:g", levels, 2};
    r.start(f);
    f.moduleId = "event:a";
    old.start(f);
    levels[0] = .9;
    auto e = signals::site({"asset", 1, 2}, "key#c", 8, 5);
    Installed a{1, "event:a", "event:g", 1, "A"}, b{2, "event:b", "event:g", 1, "B"};
    signals::modules(e, Inventory({a}, 1), Inventory({b}, 2));
    signals::condition(e, b, 1, 0);
    signals::condition(e, b, 0, 1);
    e.buildingId = 4;
    signals::condition(e, b, 1, 0);
    REQUIRE(old.types() == std::vector<uint32_t>{MBF_EVENT_MODULE_REPLACED});
    REQUIRE(r.types() ==
            std::vector<uint32_t>{MBF_EVENT_MODULE_REPLACED, MBF_EVENT_CONDITION_THRESHOLD_CROSSED,
                                  MBF_EVENT_CONDITION_THRESHOLD_CROSSED, MBF_EVENT_MODULE_FAILED,
                                  MBF_EVENT_CONDITION_THRESHOLD_CROSSED,
                                  MBF_EVENT_CONDITION_THRESHOLD_CROSSED, MBF_EVENT_MODULE_REPAIRED});
    CHECK(r.log[0].previousSerial == 1);
    CHECK(r.log[0].serial == 2);
    CHECK(r.log[1].threshold == .75);
    CHECK(r.log[2].threshold == .25);
    CHECK(r.log[4].threshold == .25);
    CHECK(r.log[5].threshold == .75);
}
TEST_CASE("Dispatch isolates exceptions and defers nested reports") {
    Recorder r;
    MbfInventoryFilter f{sizeof(f), 0, MBF_EVENTS_ALL};
    uint64_t bad{}, nested{};
    auto fail = [](const Event*, void*) { throw std::runtime_error("listener failed"); };
    double level = std::numeric_limits<double>::quiet_NaN();
    f.thresholds = &level;
    f.thresholdCount = 1;
    CHECK(signals::api.subscribe(&f, fail, nullptr, &bad) == MBF_INVALID);
    f.thresholdCount = 0;
    REQUIRE(signals::api.subscribe(&f, fail, nullptr, &bad) == MBF_OK);
    REQUIRE(signals::api.subscribe(
                &f,
                [](const Event* e, void* p) {
                    signals::api.unsubscribe(*static_cast<uint64_t*>(p));
                    signals::changed(*e);
                    signals::dispatch();
                },
                &nested, &nested) == MBF_OK);
    r.start();
    signals::emit({}, MBF_EVENT_INVENTORY_READY);
    Recorder later;
    later.start();
    signals::dispatch();
    CHECK(later.log.empty());
    CHECK(r.log.size() == 1);
    CHECK(signals::api.unsubscribe(bad) == MBF_NOT_FOUND);
    REQUIRE(r.types() == std::vector<uint32_t>{MBF_EVENT_INVENTORY_READY, MBF_EVENT_INVENTORY_CHANGED});
    CHECK(later.log.size() == 1);
}
TEST_CASE("A connection queue reports only committed orders") {
    grid::clear();
    Recorder r;
    r.start();
    grid::Installation ticket{{"asset", 3, 4}, "site#f", 0,     grid::InstallPhase::queued, 0, 1,
                              "event:wire",    {},       "port"};
    ticket.recipe.days = 1;
    REQUIRE(connections::add(ticket));
    auto head = connections::order(ticket.site);
    REQUIRE(head);
    CHECK_FALSE(connections::transition(*head, grid::InstallPhase::complete));
    REQUIRE(connections::cancel(ticket.site, head->generation, true));
    REQUIRE(r.types() == std::vector<uint32_t>{MBF_EVENT_ORDER_QUEUED, MBF_EVENT_INVENTORY_CHANGED,
                                               MBF_EVENT_ORDER_CANCELLED, MBF_EVENT_INVENTORY_CHANGED});
    CHECK(r.log.front().orderType == MBF_ORDER_CONNECTION);
}
TEST_CASE("A slot change deactivates the module. Restore and demolition do not replay installation.") {
    grid::clear();
    static uint32_t capacity = 2;
    constexpr char json[] =
        R"({"version":1,"equipment":[{"id":"lifetime:a","category":"lifetime:unit","slots":1}]})";
    REQUIRE(effect_service().loadEquipment("lifetime", json, sizeof(json) - 1) == MBF_OK);
    const MbfGridPart part{"lifetime:a", "Unit", "A", nullptr, 2};
    const MbfBuildingGroup group{"lifetime:unit", "Units", 2, 0, nullptr};
    const MbfBuildingProfile profile{sizeof(MbfBuildingProfile), 22, "lifetime_factory", 1, &group};
    REQUIRE(grid::configure_package(&profile, &part, 1, nullptr, nullptr, 1,
                                    [](const char*, float, float) { return capacity; }) == MBF_OK);
    grid::Site site{profile.asset, 1, 2};
    grid::Anchors sites{{site, "anchor#1"}};
    Recorder r;
    r.start();
    auto view = [&] { return grid::view(site, 22, "anchor#1"); };
    auto initial = view();
    REQUIRE(initial);
    REQUIRE(grid::change(*initial, 1, part.id));
    REQUIRE(r.types() == std::vector<uint32_t>{MBF_EVENT_INVENTORY_CREATED, MBF_EVENT_MODULE_INSTALLED,
                                               MBF_EVENT_INVENTORY_CHANGED});
    r.log.clear();
    capacity = 1;
    REQUIRE(view());
    REQUIRE(view());
    REQUIRE(r.types() == std::vector<uint32_t>{MBF_EVENT_SLOT_CAPACITY_CHANGED,
                                               MBF_EVENT_INVENTORY_LAYOUT_CHANGED,
                                               MBF_EVENT_MODULE_DEACTIVATED, MBF_EVENT_INVENTORY_CHANGED});
    r.log.clear();
    capacity = 2;
    REQUIRE(view());
    REQUIRE(r.types() == std::vector<uint32_t>{MBF_EVENT_SLOT_CAPACITY_CHANGED,
                                               MBF_EVENT_INVENTORY_LAYOUT_CHANGED, MBF_EVENT_MODULE_ACTIVATED,
                                               MBF_EVENT_INVENTORY_CHANGED});
    auto saved = grid::capture(sites);
    grid::clear(grid::Block::waiting);
    signals::dispatch();
    r.log.clear();
    grid::restore(saved, sites);
    grid::ready();
    REQUIRE(r.types() == std::vector<uint32_t>{MBF_EVENT_INVENTORY_AVAILABILITY_CHANGED,
                                               MBF_EVENT_INVENTORY_RESTORED, MBF_EVENT_INVENTORY_READY});
    r.log.clear();
    grid::set_anchor_check([](std::string_view) { return false; });
    grid::check_lifetimes();
    grid::check_lifetimes();
    grid::clear();
    grid::set_anchor_check(nullptr);
    CHECK(r.types() == std::vector<uint32_t>{MBF_EVENT_INVENTORY_DESTROYED, MBF_EVENT_INVENTORY_RESET});
}
TEST_CASE("The module report API restricts the events a module can send") {
    Recorder r;
    r.start();
    auto e = signals::panel(1, 2, 3);
    e.structSize = sizeof(e);
    e.version = 1;
    e.serial = 4;
    signals::copy(e.moduleId, "event:a");
    e.type = MBF_EVENT_INVENTORY_RESET;
    CHECK(signals::api.report(&e) == MBF_INVALID);
    e.type = MBF_EVENT_PORT_CONNECTED;
    CHECK(signals::api.report(&e) == MBF_INVALID);
    signals::copy(e.portId, "port");
    e.orderType = MBF_ORDER_REMOVE;
    e.orderId = 5;
    for (auto type : {MBF_EVENT_MODULE_SETTINGS_CHANGED, MBF_EVENT_MODULE_STATE_CHANGED,
                      MBF_EVENT_ORDER_PAUSED, MBF_EVENT_ORDER_RESUMED, MBF_EVENT_MODULE_ACTIVATED,
                      MBF_EVENT_MODULE_DEACTIVATED, MBF_EVENT_PORT_CONNECTED, MBF_EVENT_PORT_DISCONNECTED,
                      MBF_EVENT_OPERATING_REQUIREMENTS_CHANGED, MBF_EVENT_EFFECTS_CHANGED}) {
        e.type = type;
        REQUIRE(signals::api.report(&e) == MBF_OK);
    }
    signals::dispatch();
    REQUIRE(r.log.size() == 20);
    for (size_t i = 1; i < r.log.size(); ++i)
        CHECK(r.log[i].sequence > r.log[i - 1].sequence);
}
} // namespace
