#ifndef MBF_SAVE_H
#define MBF_SAVE_H
#include <mbf/api.h>

#define MBF_SAVE_SERVICE_NAME "mbf.save"
#define MBF_SAVE_VERSION 1u

/* Subscribe during plugin startup. Keep the callback loaded for the session.
 * The native save call has returned and the framework has replaced its inventory.
 * The callback runs synchronously on that thread. The ASCII folder name under
 * media_soviet/save is borrowed until return. No ZIP or reload folder events.
 * Serial numbers identify notifications in this process only. Validate the
 * native snapshot and inventory independently. Do not call game functions,
 * subscribe again, or throw an exception from a callback. */
typedef void (*MbfSaved)(uint64_t serial, const char* slot);
typedef struct MbfSaveApi {
    uint32_t structSize;
    uint32_t apiVersion;
    uint32_t (*subscribe)(MbfSaved);
} MbfSaveApi;
#endif
