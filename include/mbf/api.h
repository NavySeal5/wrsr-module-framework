#ifndef MBF_API_H
#define MBF_API_H

#include <stdint.h>

#define MBF_SERVICE_NAME "mbf.framework"
#define MBF_API_VERSION 1u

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
} MbfApi;

/* A non-null argument must point to a readable size field. */
static inline int mbfApiCompatible(const MbfApi* api) {
    return api && api->structSize >= sizeof(MbfApi) && api->apiVersion == MBF_API_VERSION;
}

#endif
