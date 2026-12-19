#ifndef MBF_API_H
#define MBF_API_H

#include <stdint.h>

#define MBF_SERVICE_NAME "mbf.framework"
#define MBF_API_VERSION 1u

/* The provider owns this table for the lifetime of the process.
 * Append new members only. Check the size before reading any new member. */
typedef struct MbfApi {
    uint32_t structSize;
    uint32_t apiVersion;
} MbfApi;

/* A non-null argument must point to a readable size field. */
static inline int mbfApiCompatible(const MbfApi* api) {
    return api && api->structSize >= sizeof(MbfApi) && api->apiVersion == MBF_API_VERSION;
}

#endif
