#ifndef MBF_BUILDINGS_H
#define MBF_BUILDINGS_H
#include <mbf/api.h>

#define MBF_BUILDINGS_VERSION 1u

/* Startup only. The framework copies the profile and resolves the initial
 * equipment against its registry. Pass NULL for an empty group. */
typedef struct MbfBuildingGroup {
    const char* category;
    const char* label;
    uint32_t capacity;
    uint32_t initialCount;
    const char* initialEquipment;
} MbfBuildingGroup;

typedef struct MbfBuildingProfile {
    uint32_t structSize;
    uint32_t type;
    const char* asset;
    uint32_t groupCount;
    const MbfBuildingGroup* groups;
} MbfBuildingProfile;

typedef struct MbfBuildingApi {
    uint32_t structSize;
    uint32_t apiVersion;
    uint32_t (*registerProfile)(const MbfBuildingProfile* profile);
    /* Invalidate the previous world before linking any inventories. */
    void (*reset)(const char* asset, uint32_t generation);
    /* Simulation thread only. Positions are the native placement X and Z.
     * Closing the inventory removes the association. Never persist handles. */
    uint32_t (*link)(const char* asset, uint32_t generation, double x, double z, uint64_t handle);
} MbfBuildingApi;

/* Optional tail. A v2 host without this extension still supports inventories. */
typedef struct MbfExtendedApi {
    MbfApi base;
    const MbfBuildingApi* buildings;
} MbfExtendedApi;

static inline const MbfBuildingApi* mbfBuildings(const MbfApi* api) {
    if (!mbfApiCompatible(api) || api->structSize < sizeof(MbfExtendedApi))
        return 0;
    const MbfBuildingApi* b = ((const MbfExtendedApi*)api)->buildings;
    return b && b->structSize >= sizeof(MbfBuildingApi) && b->apiVersion == MBF_BUILDINGS_VERSION &&
                   b->registerProfile && b->reset && b->link
               ? b
               : 0;
}
#endif
