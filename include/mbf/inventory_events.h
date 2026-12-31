#ifndef MBF_INVENTORY_EVENTS_H
#define MBF_INVENTORY_EVENTS_H
#include <mbf/api.h>
#define MBF_INVENTORY_EVENTS_SERVICE_NAME "mbf.inventory.events"
#define MBF_INVENTORY_EVENTS_VERSION 1u

#define MBF_EVENT_INVENTORY_CREATED 1u
#define MBF_EVENT_INVENTORY_RESTORED 2u
#define MBF_EVENT_INVENTORY_DESTROYED 3u
#define MBF_EVENT_INVENTORY_READY 4u
#define MBF_EVENT_INVENTORY_RESET 5u
#define MBF_EVENT_INVENTORY_AVAILABILITY_CHANGED 6u
#define MBF_EVENT_MODULE_INSTALLED 7u
#define MBF_EVENT_MODULE_REMOVED 8u
#define MBF_EVENT_MODULE_REPLACED 9u
#define MBF_EVENT_MODULE_ACTIVATED 10u
#define MBF_EVENT_MODULE_DEACTIVATED 11u
#define MBF_EVENT_MODULE_SETTINGS_CHANGED 12u
#define MBF_EVENT_MODULE_STATE_CHANGED 13u
#define MBF_EVENT_ORDER_QUEUED 14u
#define MBF_EVENT_ORDER_STARTED 15u
#define MBF_EVENT_ORDER_PAUSED 16u
#define MBF_EVENT_ORDER_RESUMED 17u
#define MBF_EVENT_ORDER_COMPLETED 18u
#define MBF_EVENT_ORDER_CANCELLED 19u
#define MBF_EVENT_ORDER_FAILED 20u
#define MBF_EVENT_CONDITION_THRESHOLD_CROSSED 21u
#define MBF_EVENT_MODULE_REPAIRED 22u
#define MBF_EVENT_MODULE_FAILED 23u
#define MBF_EVENT_OPERATING_REQUIREMENTS_CHANGED 24u
#define MBF_EVENT_EFFECTS_CHANGED 25u
#define MBF_EVENT_SLOT_CAPACITY_CHANGED 26u
#define MBF_EVENT_INVENTORY_LAYOUT_CHANGED 27u
#define MBF_EVENT_PORT_ADDED 28u
#define MBF_EVENT_PORT_REMOVED 29u
#define MBF_EVENT_PORT_CONNECTED 30u
#define MBF_EVENT_PORT_DISCONNECTED 31u
#define MBF_EVENT_INVENTORY_CHANGED 32u
#define MBF_EVENT_MASK(type) (UINT64_C(1) << ((type)-1u))
#define MBF_EVENTS_LIFECYCLE UINT64_C(0x3f)
#define MBF_EVENTS_MODULES UINT64_C(0x1fc0)
#define MBF_EVENTS_ORDERS UINT64_C(0xfe000)
#define MBF_EVENTS_OPERATION UINT64_C(0x1f00000)
#define MBF_EVENTS_LAYOUT UINT64_C(0x7e000000)
#define MBF_EVENTS_ALL UINT64_C(0xffffffff)

#define MBF_AVAILABILITY_UNAVAILABLE 0u
#define MBF_AVAILABILITY_WORKING 1u
#define MBF_AVAILABILITY_READ_ONLY 2u
#define MBF_ORDER_INSTALL 1u
#define MBF_ORDER_REPLACE 2u
#define MBF_ORDER_REMOVE 3u
#define MBF_ORDER_MAINTENANCE 4u
#define MBF_ORDER_CONNECTION 5u

#define MBF_CAUSE_GAME 1u
#define MBF_CAUSE_RESTORE 2u
#define MBF_CAUSE_ORDER 3u
#define MBF_CAUSE_MODULE 4u
#define MBF_CAUSE_WEAR 5u
#define MBF_CAUSE_RECOVERY 6u

typedef struct MbfInventoryEvent {
    uint32_t structSize, version, type, reason;
    uint64_t sequence, sessionId, buildingId, inventoryRevision;
    uint64_t serial, previousSerial, orderId;
    uint32_t buildingType, orderType;
    float x, z;
    double oldValue, newValue, threshold;
    char asset[256], moduleId[128], previousModuleId[128], category[128], portId[128], propertyId[128];
} MbfInventoryEvent;

/* The event is valid until the callback returns. Do not unload a subscribed DLL.
 * Use the game thread. A change from a callback waits for the next dispatch. */
typedef void (*MbfInventoryListener)(const MbfInventoryEvent* event, void* context);
typedef struct MbfInventoryFilter {
    uint32_t structSize, buildingType;
    uint64_t mask, buildingId;
    const char *moduleId, *moduleNamespace, *category;
    /* Supply up to 32 distinct condition thresholds in (0,1). Default 0.5. */
    const double* thresholds;
    uint32_t thresholdCount;
} MbfInventoryFilter;

typedef struct MbfInventoryEventsApi {
    uint32_t structSize, version;
    uint32_t (*subscribe)(const MbfInventoryFilter*, MbfInventoryListener, void*, uint64_t* token);
    uint32_t (*unsubscribe)(uint64_t token);
    /* Report a confirmed transition owned by the module. The service assigns
     * sequence and reason. See docs/inventory-events.md for permitted types. */
    uint32_t (*report)(const MbfInventoryEvent*);
} MbfInventoryEventsApi;
#endif
