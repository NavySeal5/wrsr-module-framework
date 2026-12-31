#ifndef MBF_EFFECTS_H
#define MBF_EFFECTS_H
#include "grid.h"
#define MBF_EFFECTS_VERSION 1u
#define MBF_PRODUCTION_EFFECTS_VERSION 1u
/* Electricity of a production modifier. It is relative to the native consumption. */
#define MBF_ELECTRICITY_KEEP 0u
#define MBF_ELECTRICITY_SCALE 1u
#define MBF_UNSUPPORTED 0u
#define MBF_FRAMEWORK 1u
#define MBF_CONSUMER 2u
#define MBF_FLAT 0u
#define MBF_ADDITIVE 1u
#define MBF_MULTIPLICATIVE 2u
#define MBF_STRONGEST 3u
#define MBF_DIMINISHING 4u
#define MBF_MINIMUM 5u
#define MBF_MAXIMUM 6u
#define MBF_OVERRIDE 7u
#define MBF_CUSTOM 8u
/* Simulation thread only. Copy inputs on registration. Callbacks must stay loaded,
 * return MBF_OK on success and never throw or reenter the service. */
typedef uint32_t (*MbfCalculate)(double, const double*, uint32_t, double*);
typedef struct MbfGroup {
    const char* id;
    uint32_t method, allowedCount;
    const char* const* allowed;
    double retention;
    MbfCalculate calculate;
} MbfGroup;
typedef struct MbfProperty {
    const char *owner, *id, *unit;
    double base, minimum, maximum;
    uint32_t groupCount;
    const MbfGroup* groups;
} MbfProperty;
typedef struct MbfModifier {
    const char *owner, *id, *equipment, *property, *group;
    double value;
} MbfModifier;
typedef struct MbfEffectResult {
    double base, value;
    uint64_t revision;
    uint32_t mode, limited, groupCount;
    char unit[128], reason[128];
} MbfEffectResult;
typedef struct MbfBreakdown {
    double before, after;
    uint64_t count;
    char group[128];
} MbfBreakdown;
/* Receive absolute results. A null result releases the binding. */
typedef uint32_t (*MbfApplyEffect)(uint64_t, const char*, const MbfEffectResult*);
typedef struct MbfEffectsApi {
    uint32_t structSize, apiVersion;
    uint32_t (*defineProperty)(const MbfProperty*);
    uint32_t (*registerModifier)(const MbfModifier*);
    uint32_t (*loadEquipment)(const char* owner, const char* json, uint32_t bytes);
    uint32_t (*claim)(uint64_t handle, const char* property, const char* consumer, uint32_t version,
                      MbfApplyEffect);
    uint32_t (*setBase)(uint64_t, const char* property, const char* owner, double);
    uint32_t (*condition)(uint64_t, const char* id, double);
    /* Zero ticket selects current operation. Pass a null breakdown to ignore the group index. */
    uint32_t (*query)(uint64_t, const char*, uint64_t ticket, MbfEffectResult*, uint32_t index,
                      MbfBreakdown*);
    uint32_t (*dispatch)(uint64_t, const char*);
    uint32_t (*operating)(uint64_t handle, uint64_t serial, uint32_t* active);
    uint32_t (*invalidate)(uint64_t, const char*);
} MbfEffectsApi;
typedef struct MbfEffectsExtension {
    MbfGridExtension previous;
    const MbfEffectsApi* effects;
} MbfEffectsExtension;
static inline const MbfEffectsApi* mbfEffects(const MbfApi* api) {
    if (!mbfApiCompatible(api) || api->structSize < sizeof(MbfEffectsExtension))
        return 0;
    const MbfEffectsApi* e = ((const MbfEffectsExtension*)api)->effects;
    return e && e->structSize >= sizeof(MbfEffectsApi) && e->apiVersion == MBF_EFFECTS_VERSION &&
                   e->defineProperty && e->registerModifier && e->loadEquipment && e->claim && e->setBase &&
                   e->condition && e->query && e->dispatch && e->operating && e->invalidate
               ? e
               : 0;
}
/* Optional tail on effects v1. registerModifier refuses mbf:production_rate.
 * registerProduction accepts only that property. */
typedef struct MbfProductionEffectsApi {
    MbfEffectsApi effects;
    uint32_t productionVersion;
    uint32_t (*registerProduction)(const MbfModifier*, uint32_t electricity);
} MbfProductionEffectsApi;
static inline const MbfProductionEffectsApi* mbfProductionEffects(const MbfApi* api) {
    const MbfEffectsApi* e = mbfEffects(api);
    if (!e || e->structSize < sizeof(MbfProductionEffectsApi))
        return 0;
    const MbfProductionEffectsApi* ext = (const MbfProductionEffectsApi*)e;
    return ext->productionVersion == MBF_PRODUCTION_EFFECTS_VERSION && ext->registerProduction ? ext : 0;
}
/* Optional linked simulation support. Register one set of properties at startup.
 * createBound creates an inventory, claims all routes, then sends their first values.
 * It closes the inventory on failure. Existing inventory functions still own the handle. */
#define MBF_LINKED_EFFECTS_VERSION 1u
typedef struct MbfLinkedEffectsApi {
    MbfProductionEffectsApi previous;
    uint32_t version;
    uint32_t (*registerConsumer)(const char* consumer, uint32_t count, const char* const* properties,
                                 MbfApplyEffect callback);
    uint32_t (*createBound)(const char* consumer, const MbfInventorySpec* spec, uint64_t* handle);
} MbfLinkedEffectsApi;
static inline const MbfLinkedEffectsApi* mbfLinkedEffects(const MbfApi* api) {
    const MbfEffectsApi* e = mbfEffects(api);
    if (!e || e->structSize < sizeof(MbfLinkedEffectsApi))
        return 0;
    const MbfLinkedEffectsApi* ext = (const MbfLinkedEffectsApi*)e;
    return ext->version == MBF_LINKED_EFFECTS_VERSION && ext->registerConsumer && ext->createBound ? ext : 0;
}
#endif
