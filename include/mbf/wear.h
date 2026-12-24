#ifndef MBF_WEAR_H
#define MBF_WEAR_H
#include "production.h"
#define MBF_WEAR_VERSION 1u
#define MBF_WEAR_RULES_VERSION 1u
/* building is the structural wear: 0 is new, 1 is fully worn. Machine wear is not included. */
typedef struct MbfWear {
    uint32_t structSize;
    double building;
} MbfWear;
typedef struct MbfWearApi {
    uint32_t structSize, apiVersion;
    /* Call on the simulation thread. The pointer is transient. It is valid only for a building
     * that the caller has just found in the current world. asset and the position must match
     * that building. out is unchanged on failure.
     * MBF_OK: out holds the wear.
     * MBF_INVALID: null or malformed argument, or wrong structSize.
     * MBF_DENIED: the executable is not verified.
     * MBF_NOT_FOUND: the identity at the pointer does not match, the memory is unreadable,
     * or the wear is not finite in [0,1]. */
    uint32_t (*read)(const void* building, const char* asset, double x, double z, MbfWear* out);
} MbfWearApi;
/* Optional tail on wear v1. */
typedef struct MbfWearRulesApi {
    MbfWearApi wear;
    uint32_t rulesVersion;
    /* Call at startup, after registerEquipment. Each installed module with this ID follows the
     * structural wear of its building. repairShare, from 0 to 1, is the part of its installation
     * cost that full wear adds to a building reconstruction (materials and workdays).
     * MBF_OK: bound. The same share again also returns MBF_OK.
     * MBF_INVALID: bad ID, or a share that is not finite or is outside 0 to 1.
     * MBF_NOT_FOUND: the equipment is not registered.
     * MBF_DUPLICATE: the ID is bound with another share. */
    uint32_t (*bindBuilding)(const char* equipmentId, double repairShare);
} MbfWearRulesApi;
typedef struct MbfWearExtension {
    MbfProductionExtension previous;
    const MbfWearApi* wear;
} MbfWearExtension;
static inline const MbfWearApi* mbfWear(const MbfApi* api) {
    if (!mbfApiCompatible(api) || api->structSize < sizeof(MbfWearExtension))
        return 0;
    const MbfWearApi* p = ((const MbfWearExtension*)api)->wear;
    return p && p->structSize >= sizeof(MbfWearApi) && p->apiVersion == MBF_WEAR_VERSION && p->read ? p : 0;
}
static inline const MbfWearRulesApi* mbfWearRules(const MbfApi* api) {
    const MbfWearApi* p = mbfWear(api);
    if (!p || p->structSize < sizeof(MbfWearRulesApi))
        return 0;
    const MbfWearRulesApi* ext = (const MbfWearRulesApi*)p;
    return ext->rulesVersion == MBF_WEAR_RULES_VERSION && ext->bindBuilding ? ext : 0;
}
#endif
