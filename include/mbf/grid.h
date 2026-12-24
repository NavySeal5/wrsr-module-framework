#ifndef MBF_GRID_H
#define MBF_GRID_H
#include <mbf/buildings.h>
#define MBF_GRID_VERSION 1u
#define MBF_INSTALLER_VERSION 1u
#define MBF_CONSTRUCTION_VERSION 1u

/* Startup data. The provider copies all strings. Icons are 12 by 10 pixels,
 * row major, '.' transparent, '0' to '9' use the framework palette.
 * Pass NULL to use the framework's spare-part icon. */
typedef struct MbfGridPart {
    const char* id;
    const char* name;
    const char* details;
    const char* pixels;
    uint32_t limit;
} MbfGridPart;

/* Called only for a linked simulation. Queue the change without calling back
 * into the provider. The provider displays the resulting inventory on apply. */
typedef uint32_t (*MbfGridRequest)(uint64_t handle, const char* id, uint32_t install);

typedef struct MbfGridApi {
    uint32_t structSize;
    uint32_t apiVersion;
    uint32_t (*configure)(const MbfBuildingProfile*, const MbfGridPart*, uint32_t, MbfGridRequest);
    /* Copy counts in registration order. MBF_NOT_FOUND means no stored inventory. */
    uint32_t (*counts)(const char* asset, double x, double z, uint32_t* output, uint32_t count);
} MbfGridApi;

typedef struct MbfGridExtension {
    MbfExtendedApi previous;
    const MbfGridApi* grid;
} MbfGridExtension;
static inline const MbfGridApi* mbfGrid(const MbfApi* api) {
    if (!mbfBuildings(api) || api->structSize < sizeof(MbfGridExtension))
        return 0;
    const MbfGridApi* g = ((const MbfGridExtension*)api)->grid;
    return g && g->structSize >= sizeof(MbfGridApi) && g->apiVersion == MBF_GRID_VERSION && g->configure &&
                   g->counts
               ? g
               : 0;
}
/* Optional tail on grid v1. One entry per part in the same order.
 * Printable ASCII, up to 28 bytes per cost/effect line and dependency name.
 * A non-null category requires an installed item in that group at installation.
 * The framework copies all fields. Estimates are display data only. */
typedef struct MbfInstallation {
    const char* id;
    const char* cost[2];
    const char* dependency;
    const char* requiredCategory;
    const char* effects[2];
} MbfInstallation;
typedef struct MbfInstallerApi {
    MbfGridApi grid;
    uint32_t installerVersion;
    uint32_t (*configureInstaller)(const MbfBuildingProfile*, const MbfGridPart*, uint32_t, MbfGridRequest,
                                   const MbfInstallation*);
} MbfInstallerApi;
static inline const MbfInstallerApi* mbfInstaller(const MbfApi* api) {
    const MbfGridApi* g = mbfGrid(api);
    if (!g || g->structSize < sizeof(MbfInstallerApi))
        return 0;
    const MbfInstallerApi* ext = (const MbfInstallerApi*)g;
    return ext->installerVersion == MBF_INSTALLER_VERSION && ext->configureInstaller ? ext : 0;
}
/* Optional tail on installer v1. One bill per part in registration order.
 * Use positive finite workdays and tonnes. Zero materials means labour only.
 * All arrays and names are copied during configureConstruction. */
typedef struct MbfConstructionMaterial {
    const char* resource;
    float tonnes;
} MbfConstructionMaterial;
typedef struct MbfConstructionBill {
    const char* id;
    float workdays;
    uint32_t materialCount;
    const MbfConstructionMaterial* materials;
} MbfConstructionBill;
typedef struct MbfConstructionApi {
    MbfInstallerApi installer;
    uint32_t constructionVersion;
    uint32_t (*configureConstruction)(const MbfBuildingProfile*, const MbfGridPart*, uint32_t, MbfGridRequest,
                                      const MbfInstallation*, const MbfConstructionBill*);
} MbfConstructionApi;
static inline const MbfConstructionApi* mbfConstruction(const MbfApi* api) {
    const MbfInstallerApi* p = mbfInstaller(api);
    if (!p || p->grid.structSize < sizeof(MbfConstructionApi))
        return 0;
    const MbfConstructionApi* ext = (const MbfConstructionApi*)p;
    return ext->constructionVersion == MBF_CONSTRUCTION_VERSION && ext->configureConstruction ? ext : 0;
}
#endif
