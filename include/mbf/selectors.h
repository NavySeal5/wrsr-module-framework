#ifndef MBF_SELECTORS_H
#define MBF_SELECTORS_H
#include <mbf/api.h>

#define MBF_SELECTOR_SERVICE "mbf.selectors"
#define MBF_SELECTOR_VERSION 1u

/* Startup registration. The framework copies the qualified ID.
 * Keep the callback loaded. The strings are valid only during the call.
 * Return 1 for a match or 0 for no match. Use original design facts only.
 * Callbacks must not re-enter the service. */
typedef struct MbfBuildingFacts {
    uint32_t structSize;
    const char* asset;
    const char* source;
    const char* type;
    const char* subtype;
    uint32_t workers;
    uint32_t educatedWorkers;
} MbfBuildingFacts;
typedef uint32_t (*MbfMatchBuilding)(const MbfBuildingFacts* design);
typedef struct MbfSelectorApi {
    uint32_t structSize;
    uint32_t version;
    uint32_t (*registerSelector)(const char* id, MbfMatchBuilding match);
} MbfSelectorApi;
#endif
