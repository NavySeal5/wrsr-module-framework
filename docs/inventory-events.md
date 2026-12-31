# Inventory events

The optional service `mbf.inventory.events` uses version 1 of
[inventory_events.h](../include/mbf/inventory_events.h). Request the
service at plugin startup. The main framework API stays at version 2.
No event data goes into a save.

## Subscribe

Use the game thread. Check the service size, version and function
pointers. For example, use this C code to track module replacements
and low condition for one module namespace.

```c
#include <mbf/inventory_events.h>
#include <stddef.h>

static uint64_t subscription;
static void observe(const MbfInventoryEvent *event, void *context) {
    (void)context;
    /* Copy the fields you need before you return. */
    if (event->type == MBF_EVENT_MODULE_REPLACED) {
        /* Use previousModuleId and moduleId. */
    } else if (event->newValue < event->oldValue) {
        /* Condition decreased to or through event->threshold. */
    }
}

static uint32_t watch(const MbfInventoryEventsApi *api) {
    const double levels[] = {0.25, 0.5};
    MbfInventoryFilter filter = {0};
    if (!api || api->structSize < sizeof(*api) ||
        api->version != MBF_INVENTORY_EVENTS_VERSION ||
        !api->subscribe || !api->unsubscribe)
        return MBF_INVALID;
    filter.structSize = sizeof(filter);
    filter.mask = MBF_EVENT_MASK(MBF_EVENT_MODULE_REPLACED) |
                  MBF_EVENT_MASK(MBF_EVENT_CONDITION_THRESHOLD_CROSSED);
    filter.moduleNamespace = "factory";
    filter.thresholds = levels;
    filter.thresholdCount = 2;
    return api->subscribe(&filter, observe, NULL, &subscription);
}
```

The service copies the filter. Zero building fields and null strings
accept all values. Each specified filter must match. A replacement
can match either module ID. A namespace ends before the colon.
Use a separate subscription without item filters for building and
session events. A building summary can have no module ID.

Use `MBF_EVENTS_ALL`, a group mask or individual event masks. A zero
mask is invalid. Supply up to 32 distinct thresholds between 0 and 1,
exclusive. The default is 0.5. The low side includes equality. A change
that crosses several thresholds gives one callback per threshold in
crossing order. These callbacks share the source sequence number.

## Delivery

The framework queues confirmed changes. It calls listeners in registration
order during input refresh, outside inventory locks. A preview, a rejected
request or an unconfirmed linked edit gives no installation event.
A callback can unsubscribe. Changes from a callback wait for the next
refresh. Call `api->unsubscribe(subscription)` before you release the
context or unload the plugin. Do not throw across the DLL boundary.
The dispatcher removes a listener if it catches a C++ exception.

Use current inventory data to initialize a new subscriber. There is no
replay. A sequence number identifies a source event in this process.
Filters can cause gaps. The native session changes on reset. A panel
uses the session and building IDs from its inventory specification.
Native buildings use the lifetime serial in the building anchor. A zero
ID or revision means the source has no such value. Use the asset and
site coordinates when necessary. An order ID is local to its order
source. Use the order type and building with the ID.

## Event groups

| Mask | Events and use |
| --- | --- |
| `MBF_EVENTS_LIFECYCLE` | InventoryCreated, InventoryRestored, InventoryDestroyed, InventoryReady, InventoryReset, InventoryAvailabilityChanged. Ready follows the restore batch. Availability can be working, read-only or unavailable. |
| `MBF_EVENTS_MODULES` | ModuleInstalled, ModuleRemoved, ModuleReplaced, ModuleActivated, ModuleDeactivated, ModuleSettingsChanged, ModuleStateChanged. Replacement gives both serials and IDs. Capacity loss deactivates retained modules. |
| `MBF_EVENTS_ORDERS` | OrderQueued, OrderStarted, OrderPaused, OrderResumed, OrderCompleted, OrderCancelled, OrderFailed. Types include installation, replacement, removal, maintenance and connection. An immediate removal has no order. An unknown material can pause a queued order. |
| `MBF_EVENTS_OPERATION` | ConditionThresholdCrossed, ModuleRepaired, ModuleFailed, OperatingRequirementsChanged, EffectsChanged. A condition of zero indicates failure. Applied effects identify the property. |
| `MBF_EVENTS_LAYOUT` | SlotCapacityChanged, InventoryLayoutChanged, PortAdded, PortRemoved, PortConnected, PortDisconnected. A port event identifies the connection point. |
| `MBF_EVENT_MASK(MBF_EVENT_INVENTORY_CHANGED)` | InventoryChanged gives one summary for a committed change. Use it to refresh a building view. |

Restore does not replay installations. A verified port write gives an
add or removal event. The framework compares wire status only for
matching port layouts on the same live building. It can miss a short
change between observations. It does not infer a disconnection from
a missing building or a failed read.

## Report module changes

Use `report` only for confirmed changes that your module controls.
The service trusts the caller for ownership. It does not change the
inventory. Do not repeat a change that the framework already reports.
Initialize the event to zero. Set structSize, version, type, sessionId,
buildingId and moduleId. Set oldValue and newValue when applicable.

- Supply serial for activation, deactivation, settings, state, operating
  requirements, effects, failure or repair.
- Supply orderId and orderType for a pause or a restart.
- Supply portId for a connection or disconnection.

The service assigns the sequence and the module reason. It rejects
other event types. A successful report also gives one InventoryChanged.
Use the separate [save service](save-events.md) for completed saves.

## In-game checks

Use a disposable republic and a listener that records all events.
Install, replace and remove a module. Cancel a queued order. Complete
a paid order. Verify the order ID and the final module event. Attach
and detach a wire with the building view open. Save and reload. Check
that restored inventories precede Ready. Demolish a building and check
for one destruction event. Start a new republic and check the session ID.
