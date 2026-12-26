/*
 * Origin: include/construction_resources_api.h of the Construction Resources plugin,
 * service version 1. This copy makes the build independent of that repository.
 * Do not change the declarations here. Copy the file again if the service changes.
 */
/*
 * Service of the Construction Resources plugin for other TesmioLoader plugins. Plain C.
 *
 * A mod uses it to let the construction offices deliver a resource. The request wins over a 0 in
 * ConstructionResources.ini. It has no effect if Construction Resources has Enabled=0.
 *
 * Call enable in TsmPluginStart. The service is null if Construction Resources is not installed or
 * is off.
 *
 *     int TsmPluginStart(void)
 *     {
 *         const ConstructionResourcesApi* api = (const ConstructionResourcesApi*)
 *             host->consume(CONSTRUCTION_RESOURCES_SERVICE, CONSTRUCTION_RESOURCES_API_VERSION);
 *         if (api) {
 *             api->enable("wood", "my-mod");
 *         }
 *         return 0;
 *     }
 */
#ifndef CONSTRUCTION_RESOURCES_API_H
#define CONSTRUCTION_RESOURCES_API_H

#define CONSTRUCTION_RESOURCES_SERVICE "construction-resources"
#define CONSTRUCTION_RESOURCES_API_VERSION 1u

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ConstructionResourcesApi {
    unsigned structSize; /* sizeof(ConstructionResourcesApi) of the provider. */

    /* 1: the request is recorded. 0: it is refused (bad name, or too late).
     * The plugin copies the strings. The result does not say that the resource exists. */
    int (*enable)(const char* resource, const char* mod);

    /* Before the game loads the building definitions: 1 if the resource is requested.
     * After that: 1 if the plugin handles the resource. */
    int (*isEnabled)(const char* resource);
} ConstructionResourcesApi;

#ifdef __cplusplus
}
#endif

#endif /* CONSTRUCTION_RESOURCES_API_H */
