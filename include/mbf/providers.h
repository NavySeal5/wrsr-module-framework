#ifndef MBF_PROVIDERS_H
#define MBF_PROVIDERS_H
#include "effects.h"
#include <stddef.h>

#define MBF_PROVIDERS_SERVICE_NAME "mbf.providers"
#define MBF_PROVIDERS_VERSION 3u
#define MBF_VALUE_NUMBER 1u
#define MBF_VALUE_BOOL 2u
#define MBF_VALUE_STRING 3u
#define MBF_VALUE_BYTES 4u
#define MBF_VALUE_INTEGER 5u

#define MBF_BEHAVIOUR_INSTALL 1u
#define MBF_BEHAVIOUR_LOAD 2u
#define MBF_BEHAVIOUR_ACTIVATE 3u
#define MBF_BEHAVIOUR_UPDATE 4u
#define MBF_BEHAVIOUR_DEACTIVATE 5u
#define MBF_BEHAVIOUR_REMOVE 6u
#define MBF_BEHAVIOUR_MIGRATE 7u
#define MBF_BEHAVIOUR_RELEASE 8u

/* Startup registration. All names are copied. The DLL must stay loaded.
 * A selector is a qualified selector ID or NULL for unrestricted operation.
 * Callbacks run on the game thread. Do not throw or re-enter other services.
 * Copy borrowed data before the callback returns. */
typedef struct MbfProviderSite {
    const char *asset, *anchor;
    float x, z;
    uint64_t revision;
} MbfProviderSite;

typedef struct MbfValue {
    uint32_t type, bytes;
    double number;
    int64_t integer;  /* Boolean values are 0 and 1. */
    const void* data; /* Bytes or UTF-8 string of length bytes. */
} MbfValue;
typedef struct MbfBehaviourContext {
    const MbfProviderSite* site;
    const char *module, *behaviour, *binding;
    uint64_t serial;
    double elapsedDays;
    uint32_t savedVersion, currentVersion;
    void* state;
    /* parameter = 1 for immutable parameters, 0 for private saved values.
     * A value returned by read expires on write or callback return.
     * Pass NULL to write to erase a key. Custom codecs store MBF_VALUE_BYTES.
     * During MIGRATE rewrite the older data. Failure preserves the original. */
    uint32_t (*read)(void* state, uint32_t parameter, const char* key, MbfValue* value);
    uint32_t (*write)(void* state, const char* key, const MbfValue* value);
} MbfBehaviourContext;
typedef uint32_t (*MbfBehaviourCallback)(const MbfBehaviourContext*, uint32_t event);
typedef struct MbfParameter {
    const char* name;
    MbfValue fallback; /* Number, boolean or string. */
    uint32_t required;
} MbfParameter;
/* A tick is one advance of the sampled simulation date. The first update
 * is staggered. Subsequent updates receive all elapsed active game time.
 * Schedules affect UPDATE only. Use zero interval for events only. */
#define MBF_UPDATE_TICKS 1u
#define MBF_UPDATE_MINUTES 2u
#define MBF_UPDATE_EVENTS_ONLY 3u
typedef struct MbfUpdateSchedule {
    uint32_t mode;
    uint32_t interval;      /* Positive tick count or simulated minutes. */
    uint32_t allowOverride; /* 1 permits the binding's JSON schedule. */
} MbfUpdateSchedule;
typedef struct MbfBehaviour {
    uint32_t structSize, stateVersion;
    const char *id, *selector;
    MbfBehaviourCallback callback;
    uint32_t parameterCount;
    const MbfParameter* parameters;
    MbfUpdateSchedule schedule;
} MbfBehaviour;
typedef struct MbfPropertyProvider {
    uint32_t structSize;
    const char *consumer, *property, *selector;
    /* NULL result releases the previous contribution. */
    uint32_t (*apply)(const MbfProviderSite*, const char*, const MbfEffectResult*);
    /* Optional. Write the absolute unmodified base. */
    uint32_t (*base)(const MbfProviderSite*, const char*, double*);
} MbfPropertyProvider;

/* One entry for each bounded MBF_VALUE_NUMBER parameter. Bounds are finite and
 * inclusive. The fallback and all supplied values must be in range. */
typedef struct MbfParameterBounds {
    const char* name;
    double minimum, maximum;
} MbfParameterBounds;

/* A pure display callback. Return MBF_OK after writing one nonempty UTF-8
 * line, including its terminating NUL, within capacity bytes. Use the supplied
 * results only. Do not retain pointers, change game state or call services. */
typedef uint32_t (*MbfFormatEffect)(const char* property, const MbfEffectResult* before,
                                    const MbfEffectResult* after, char* text, uint32_t capacity);

typedef struct MbfProvidersApi {
    uint32_t structSize, version;
    uint32_t (*registerBehaviour)(const MbfBehaviour*);
    uint32_t (*registerProvider)(const MbfPropertyProvider*);
    /* Each name must refer to one declared numeric parameter. Duplicate bounds
     * are invalid. Registration copies all entries. */
    uint32_t (*registerBoundedBehaviour)(const MbfBehaviour*, uint32_t count,
                                         const MbfParameterBounds* bounds);
    /* Register at most one formatter per custom property. */
    uint32_t (*registerFormatter)(const char* property, MbfFormatEffect format);
} MbfProvidersApi;
/* Check the complete table before registration, even when using only one function. */
static inline int mbfProvidersReady(const MbfProvidersApi* api) {
    return api && api->structSize == sizeof(*api) && api->version == MBF_PROVIDERS_VERSION &&
           api->registerBehaviour && api->registerProvider && api->registerBoundedBehaviour &&
           api->registerFormatter;
}
#endif
