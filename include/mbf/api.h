#ifndef MBF_API_H
#define MBF_API_H

#include <stdint.h>

#define MBF_SERVICE_NAME "mbf.framework"
#define MBF_FRAMEWORK_VERSION "0.6.1"
#define MBF_API_VERSION 2u

#define MBF_OK 0u
#define MBF_INVALID 1u
#define MBF_DUPLICATE 2u
#define MBF_ERROR 3u

/* Each ID is a null-terminated string of up to 127 bytes.
 * Use namespace:name with lowercase ASCII letters, digits, dot, _ or -.
 * Both parts must have at least one character. */
typedef struct MbfEquipment {
    uint32_t structSize;
    const char* id;
    const char* category;
    uint32_t slots;
} MbfEquipment;

/* All inventory calls run on the same thread, after registration. Inputs are
 * borrowed for one call. The caller initializes structSize on each output.
 * On failure outputs are unchanged. Identifiers follow MbfEquipment rules.
 * The caller supplies one distinct nonzero session and building pair per
 * building. Handles, revisions and tickets are transient. Never save them. */
#define MBF_INVENTORY_VERSION 1u
#define MBF_STALE 4u
#define MBF_NOT_FOUND 5u
#define MBF_NO_SPACE 6u
#define MBF_DENIED 7u

typedef struct MbfSlotGroup {
    uint32_t structSize;
    uint32_t capacity;
    const char* category;
} MbfSlotGroup;

typedef struct MbfInventorySpec {
    uint32_t structSize;
    uint32_t groupCount;
    uint64_t session;
    uint64_t building;
    const MbfSlotGroup* groups; /* Fixed stride for inventory version 1. */
    uint32_t equipmentCount;
    const char* const* equipmentIds; /* Allowed registered equipment. */
} MbfInventorySpec;

typedef struct MbfInventoryState {
    uint32_t structSize;
    uint32_t count;
    uint64_t revision;
} MbfInventoryState;

typedef struct MbfInventoryItem {
    uint32_t structSize;
    uint32_t slots;
    uint64_t serial;
    double condition;
    char id[128];
    char category[128];
} MbfInventoryItem;

typedef struct MbfInventoryChange {
    uint32_t structSize;
    uint64_t handle;
    uint64_t revision;
    uint64_t serial;         /* Zero installs. A nonzero value selects an existing item. */
    const char* equipmentId; /* NULL removes. Otherwise install or replace. */
} MbfInventoryChange;

typedef struct MbfInventoryTicket {
    uint32_t structSize;
    uint64_t token;
    uint64_t serial; /* Proposed item serial, or zero for removal. */
} MbfInventoryTicket;

typedef struct MbfInventoryApi {
    uint32_t structSize;
    uint32_t apiVersion;
    uint32_t (*create)(const MbfInventorySpec* spec, uint64_t* handle);
    uint32_t (*state)(uint64_t handle, MbfInventoryState* result);
    uint32_t (*item)(uint64_t handle, uint64_t revision, uint32_t index, MbfInventoryItem* result);
    /* One pending preview per handle. Each new attempt cancels its predecessor.
     * Apply validates and consumes the matching ticket. No construction or payment. */
    uint32_t (*preview)(const MbfInventoryChange* command, MbfInventoryTicket* result);
    uint32_t (*apply)(uint64_t handle, uint64_t token);
    uint32_t (*close)(uint64_t handle);
} MbfInventoryApi;

static inline int mbfInventoryCompatible(const MbfInventoryApi* table) {
    return table && table->structSize >= sizeof(MbfInventoryApi) &&
           table->apiVersion == MBF_INVENTORY_VERSION && table->create && table->state && table->item &&
           table->preview && table->apply && table->close;
}

/* The provider owns this table for the lifetime of the process.
 * Append new members only. Check the size before reading any new member.
 * Call both functions on the loader thread during TsmPluginStart.
 * Other consumers can register later in the same startup sequence. */
typedef struct MbfApi {
    uint32_t structSize;
    uint32_t apiVersion;
    /* Copies both strings. Requires at least one slot. Returns MBF_OK on success. */
    uint32_t (*registerEquipment)(const MbfEquipment* equipment);
    /* Returns an immutable provider-owned record or NULL. Never free the result. */
    const MbfEquipment* (*findEquipment)(const char* id);
    const MbfInventoryApi* inventory;
} MbfApi;

/* A non-null argument must point to a readable size field. */
static inline int mbfApiCompatible(const MbfApi* api) {
    return api && api->structSize >= sizeof(MbfApi) && api->apiVersion == MBF_API_VERSION;
}

#endif
