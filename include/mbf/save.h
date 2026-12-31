#ifndef MBF_SAVE_H
#define MBF_SAVE_H
#include <mbf/api.h>

#define MBF_SAVE_SERVICE_NAME "mbf.save"
#define MBF_SAVE_ASCII_VERSION 1u
#define MBF_SAVE_VERSION 2u

/* Subscribe during plugin startup. Keep the callback loaded for the session.
 * The native save call has returned and the framework has replaced its inventory.
 * The callback runs synchronously on that thread. The folder name under
 * media_soviet/save is borrowed until return. Version 2 uses UTF-8. Version 1
 * receives only ASCII names. Subscribe to one version only. No ZIP or reload events.
 * Serial numbers identify notifications in this process only. Validate the
 * native snapshot and inventory independently. Do not call game functions,
 * subscribe again, or throw an exception from a callback. */
typedef void (*MbfSaved)(uint64_t serial, const char* slot);
typedef struct MbfSaveApi {
    uint32_t structSize;
    uint32_t apiVersion;
    uint32_t (*subscribe)(MbfSaved);
} MbfSaveApi;

/* Optional tail of both versions of mbf.save. Check base.structSize before
 * reading identityVersion. */
#define MBF_SAVE_IDENTITY_VERSION 1u
#define MBF_SAVE_UNAVAILABLE 0u
#define MBF_SAVE_WAITING 1u
#define MBF_SAVE_UNMARKED 2u
#define MBF_SAVE_REJECTED 3u
#define MBF_SAVE_NEW 4u
#define MBF_SAVE_LEGACY 5u /* Reserved. The framework no longer returns this status. */
#define MBF_SAVE_VERIFIED 6u

typedef struct MbfSaveSnapshot {
    uint32_t structSize;
    uint32_t status;
    char id[33]; /* 32 lower-case hex digits only for MBF_SAVE_VERIFIED. */
} MbfSaveSnapshot;

typedef struct MbfSaveIdentityApi {
    MbfSaveApi base;
    uint32_t identityVersion;
    /* Set out->structSize before this call. During MbfSaved this gives the
     * committed save ID. On load it gives the result for the current world.
     * Save the ID in your file. Check it again before you use that file. */
    uint32_t (*snapshot)(MbfSaveSnapshot* out);
    /* Simulation thread only, outside save callbacks. Use a current native
     * index for a complete building. The nonzero ID lasts within this
     * republic. Store it with the save ID. Never persist the native index. */
    uint32_t (*buildingId)(uint32_t index, uint64_t* out);
} MbfSaveIdentityApi;
#endif
