#ifndef MBF_PRODUCTION_H
#define MBF_PRODUCTION_H
#include "effects.h"
#define MBF_PRODUCTION_VERSION 1u
/* Purpose of one query. */
#define MBF_PRODUCTION_TICK 1u
#define MBF_PRODUCTION_DISPLAY 2u
/* Feature bits. A bit is set after its native binding is verified and installed. */
#define MBF_PRODUCTION_SCALING 1u
#define MBF_PRODUCTION_SHOWN 2u
/* Water and sewage treatment recipe. */
#define MBF_PRODUCTION_TREATMENT 4u
/* Mines and oil wells: recipe and measured output. */
#define MBF_PRODUCTION_MINES 8u
/* SCALING covers factories, power plants and heating plants. A consumer must check
 * the bit for the building type. Water wells and the woodcutting post are not
 * supported. A source for them has no effect. */
/* All values are ratios to the building type definition. They must be finite and
 * not negative. amount scales the native inputs and outputs of one tick. The
 * shown values scale the two maxima in the building window. */
typedef struct MbfProductionValues {
    uint32_t structSize;
    double amount, shownInput, shownOutput;
} MbfProductionValues;
/* The pointer is transient. Use it only for comparison. asset and the position
 * identify the building. MBF_OK applies the values. Each other result keeps the
 * native behaviour. The call comes from the simulation thread or the UI thread.
 * Do not throw, block for a long time or call the provider again. */
typedef uint32_t (*MbfProductionQuery)(const void* building, const char* asset, double x, double z,
                                       uint32_t purpose, MbfProductionValues* out);
typedef struct MbfProductionApi {
    uint32_t structSize, apiVersion;
    /* Startup only. One source for each asset. The second returns MBF_DUPLICATE.
     * The first registration installs the native bindings. */
    uint32_t (*registerSource)(const char* asset, MbfProductionQuery);
    /* Installed features. Valid after a successful registration. */
    uint32_t (*features)(void);
} MbfProductionApi;
typedef struct MbfProductionExtension {
    MbfEffectsExtension previous;
    const MbfProductionApi* production;
} MbfProductionExtension;
static inline const MbfProductionApi* mbfProduction(const MbfApi* api) {
    if (!mbfApiCompatible(api) || api->structSize < sizeof(MbfProductionExtension))
        return 0;
    const MbfProductionApi* p = ((const MbfProductionExtension*)api)->production;
    return p && p->structSize >= sizeof(MbfProductionApi) && p->apiVersion == MBF_PRODUCTION_VERSION &&
                   p->registerSource && p->features
               ? p
               : 0;
}
#endif
