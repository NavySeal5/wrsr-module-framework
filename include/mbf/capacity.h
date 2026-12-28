#ifndef MBF_CAPACITY_H
#define MBF_CAPACITY_H
#include <stdint.h>

/* Publish this service in TsmPluginInit. Append the capacityProvider name
 * from the building profile to the prefix. Keep the table until process exit.
 * The framework can query it on any thread under the grid lock. Read a
 * snapshot only. Do not call the framework or throw. X and Z are native
 * placement coordinates. Return zero for an unknown or unverified site. */
#define MBF_CAPACITY_PREFIX "mbf.slots."
#define MBF_CAPACITY_VERSION 1u
typedef uint32_t (*MbfCapacityQuery)(const char* asset, float x, float z);
typedef struct MbfCapacityApi {
    uint32_t structSize;
    uint32_t apiVersion;
    MbfCapacityQuery capacity;
} MbfCapacityApi;

/* Version 2 also checks each new installation and replacement. Set the
 * base size to sizeof(MbfCapacityFitApi) and the version to 2. Return 1
 * only if the module fits this site. Use the full module ID. */
#define MBF_CAPACITY_FIT_VERSION 2u
typedef uint32_t (*MbfEquipmentFit)(const char* asset, float x, float z, const char* moduleId);
typedef struct MbfCapacityFitApi {
    MbfCapacityApi base;
    MbfEquipmentFit accepts;
} MbfCapacityFitApi;

/* Version 3 adds one multiplier for the whole site. Return 1000 for the
 * base bill, 500 for half, or zero when the site cannot be verified.
 * The framework scales workdays and tonnes for new orders and the module
 * share of repairs. Orders already in the queue retain their own bills. */
#define MBF_CAPACITY_COST_VERSION 3u
typedef uint32_t (*MbfCostPermille)(const char* asset, float x, float z);
typedef struct MbfCapacityCostApi {
    MbfCapacityFitApi fit;
    MbfCostPermille costPermille;
} MbfCapacityCostApi;
#endif
