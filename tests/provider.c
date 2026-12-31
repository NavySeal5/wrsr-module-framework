#include <mbf/inventory_events.h>
#include <mbf/save.h>
#include <mbf/wear.h>

static uint32_t checkEquipment(const MbfEquipment* entry) {
    return entry && entry->structSize == sizeof(MbfEquipment) && entry->slots == 2 ? MBF_OK : MBF_INVALID;
}

const MbfApi* mbfTestProvider(void) {
    static const MbfApi table = {sizeof(MbfApi), MBF_API_VERSION, checkEquipment, 0, 0};
    return &table;
}

static uint32_t testSource(const char* asset, MbfProductionQuery query) {
    return asset && query ? MBF_OK : MBF_INVALID;
}
static uint32_t testFeatures(void) {
    return MBF_PRODUCTION_SCALING;
}

const MbfApi* mbfTestProductionProvider(void) {
    static const MbfProductionApi production = {sizeof(MbfProductionApi), MBF_PRODUCTION_VERSION, testSource,
                                                testFeatures};
    static MbfProductionExtension table;
    table.previous.previous.previous.base.structSize = sizeof(table);
    table.previous.previous.previous.base.apiVersion = MBF_API_VERSION;
    table.production = &production;
    return &table.previous.previous.previous.base;
}

static uint32_t testDefine(const MbfProperty* p) {
    return p ? MBF_OK : MBF_INVALID;
}
static uint32_t testModifier(const MbfModifier* m) {
    return m ? MBF_OK : MBF_INVALID;
}
static uint32_t testLoad(const char* owner, const char* json, uint32_t bytes) {
    return owner && json && bytes ? MBF_OK : MBF_INVALID;
}
static uint32_t testClaim(uint64_t h, const char* p, const char* c, uint32_t v, MbfApplyEffect f) {
    return h && p && c && v && f ? MBF_OK : MBF_INVALID;
}
static uint32_t testBase(uint64_t h, const char* p, const char* o, double v) {
    (void)v;
    return h && p && o ? MBF_OK : MBF_INVALID;
}
static uint32_t testCondition(uint64_t h, const char* id, double v) {
    (void)v;
    return h && id ? MBF_OK : MBF_INVALID;
}
static uint32_t testQuery(uint64_t h, const char* p, uint64_t t, MbfEffectResult* out, uint32_t i,
                          MbfBreakdown* b) {
    (void)t;
    (void)i;
    (void)b;
    return h && p && out ? MBF_OK : MBF_INVALID;
}
static uint32_t testRoute(uint64_t h, const char* p) {
    return h && p ? MBF_OK : MBF_INVALID;
}
static uint32_t testOperating(uint64_t h, uint64_t serial, uint32_t* active) {
    return h && serial && active ? MBF_OK : MBF_INVALID;
}
static uint32_t testProduction(const MbfModifier* m, uint32_t electricity) {
    return m && electricity <= MBF_ELECTRICITY_SCALE ? MBF_OK : MBF_INVALID;
}

const MbfApi* mbfTestProductionEffectsProvider(void) {
    static const MbfProductionEffectsApi effects = {
        {sizeof(MbfProductionEffectsApi), MBF_EFFECTS_VERSION, testDefine, testModifier, testLoad, testClaim,
         testBase, testCondition, testQuery, testRoute, testOperating, testRoute},
        MBF_PRODUCTION_EFFECTS_VERSION,
        testProduction};
    /* The effects check needs only the earlier headers of the chain. */
    static MbfEffectsExtension table;
    table.previous.previous.base.structSize = sizeof(table);
    table.previous.previous.base.apiVersion = MBF_API_VERSION;
    table.effects = &effects.effects;
    return &table.previous.previous.base;
}

static uint32_t testWear(const void* building, const char* asset, double x, double z, MbfWear* out) {
    (void)x;
    (void)z;
    if (!building || !asset || !out)
        return MBF_INVALID;
    out->building = .5;
    return MBF_OK;
}

static uint32_t testBind(const char* equipmentId, double repairShare) {
    return equipmentId && repairShare >= 0 && repairShare <= 1 ? MBF_OK : MBF_INVALID;
}

const MbfApi* mbfTestWearRulesProvider(void) {
    static const MbfWearRulesApi rules = {
        {sizeof(MbfWearRulesApi), MBF_WEAR_VERSION, testWear}, MBF_WEAR_RULES_VERSION, testBind};
    static MbfWearExtension table;
    table.previous = *(const MbfProductionExtension*)mbfTestProductionProvider();
    table.previous.previous.previous.previous.base.structSize = sizeof(table);
    table.wear = &rules.wear;
    return &table.previous.previous.previous.previous.base;
}

const MbfApi* mbfTestWearProvider(void) {
    static const MbfWearApi wear = {sizeof(MbfWearApi), MBF_WEAR_VERSION, testWear};
    static MbfWearExtension table;
    table.previous = *(const MbfProductionExtension*)mbfTestProductionProvider();
    table.previous.previous.previous.previous.base.structSize = sizeof(table);
    table.wear = &wear;
    return &table.previous.previous.previous.previous.base;
}
