#ifndef MBF_GRID_H
#define MBF_GRID_H
#include <mbf/buildings.h>
#define MBF_GRID_VERSION 1u
#define MBF_INSTALLER_VERSION 1u
#define MBF_CONSTRUCTION_VERSION 1u
#define MBF_REPLACEMENT_VERSION 1u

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
/* Simulation thread only. Call after the specialist simulation has populated
 * the handle. Use the same generation as reset(). Keep both arrays distinct,
 * with count entries in registration order. A grid can lack an inventory
 * before the first link. The inventory must exist after a successful link.
 * Both the building and grid services are required. If either is missing,
 * return MBF_NOT_FOUND. Close the handle on any failure, including
 * failure of the final read. Closing a handle releases its link. */
typedef struct MbfInventorySite {
    const char* asset;
    uint32_t generation;
    double x;
    double z;
} MbfInventorySite;

static inline uint32_t mbfBindSite(const MbfApi* api, const MbfInventorySite* site, uint64_t handle,
                                   uint32_t count, const uint32_t* expected, uint32_t allowMissing,
                                   uint32_t* scratch) {
    if (!mbfApiCompatible(api) || !site || !site->asset || !site->asset[0] || !site->generation || !handle ||
        !count || !expected || !scratch || scratch == expected || allowMissing > 1)
        return MBF_INVALID;
    const MbfBuildingApi* buildings = mbfBuildings(api);
    const MbfGridApi* grid = mbfGrid(api);
    if (!buildings || !grid)
        return MBF_NOT_FOUND;
    for (uint32_t linked = 0; linked < 2; ++linked) {
        if (linked) {
            const uint32_t status = buildings->link(site->asset, site->generation, site->x, site->z, handle);
            if (status != MBF_OK)
                return status;
        }
        const uint32_t status = grid->counts(site->asset, site->x, site->z, scratch, count);
        if (!linked && allowMissing && status == MBF_NOT_FOUND)
            continue;
        if (status != MBF_OK)
            return status;
        for (uint32_t i = 0; i < count; ++i)
            if (expected[i] != scratch[i])
                return MBF_STALE;
    }
    return MBF_OK;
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
/* Optional tail on construction v1. The player can replace an installed module with
 * another module of the same slot group. An inventory without a link needs no call.
 * Called only for a linked simulation. Queue one change that replaces one unit of
 * oldId with newId. Use one inventory change with the serial of the old item, so that
 * the old module stays if the change fails. Do not call back into the provider. */
typedef uint32_t (*MbfGridReplace)(uint64_t handle, const char* oldId, const char* newId);
/* A separate bill for one pair of modules. Without it, the usual bill of the new
 * module applies. The rules for amounts are those of MbfConstructionBill. */
typedef struct MbfReplacementBill {
    const char* oldId;
    const char* newId;
    float workdays;
    uint32_t materialCount;
    const MbfConstructionMaterial* materials;
} MbfReplacementBill;
typedef struct MbfReplacementApi {
    MbfConstructionApi construction;
    uint32_t replacementVersion;
    /* Startup only, after the grid of this exact asset name is configured. One call for
     * each asset. A null request blocks replacement while the inventory is linked.
     * Pass zero and NULL without separate bills. The framework copies the bills. */
    uint32_t (*configureReplacement)(const char* asset, MbfGridReplace request, uint32_t billCount,
                                     const MbfReplacementBill* bills);
} MbfReplacementApi;
static inline const MbfReplacementApi* mbfReplacement(const MbfApi* api) {
    const MbfConstructionApi* p = mbfConstruction(api);
    if (!p || p->installer.grid.structSize < sizeof(MbfReplacementApi))
        return 0;
    const MbfReplacementApi* ext = (const MbfReplacementApi*)p;
    return ext->replacementVersion == MBF_REPLACEMENT_VERSION && ext->configureReplacement ? ext : 0;
}

/* Register once after equipment registration, before configuring the grid.
 * A per-module player setting overrides this default. Explicit bills still win.
 * The text is copied. A second registration of the same value is harmless. */
#define MBF_RECIPE_DEFAULTS_VERSION 1u
typedef struct MbfRecipeDefaultsApi {
    MbfReplacementApi replacement;
    uint32_t defaultsVersion;
    uint32_t (*setDefault)(const char* equipmentId, const char* recipe);
} MbfRecipeDefaultsApi;
static inline const MbfRecipeDefaultsApi* mbfRecipeDefaults(const MbfApi* api) {
    const MbfGridApi* grid = mbfGrid(api);
    if (!grid || grid->structSize < sizeof(MbfRecipeDefaultsApi))
        return 0;
    const MbfRecipeDefaultsApi* ext = (const MbfRecipeDefaultsApi*)grid;
    return ext->defaultsVersion == MBF_RECIPE_DEFAULTS_VERSION && ext->setDefault ? ext : 0;
}
#endif
