// Example for a disposable republic. The simulation only counts operating days.
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <mbf/providers.h>
#include <mbf/selectors.h>
#include <tesmio_api.h>

namespace {
const TsmHost* host{};
uint32_t factory(const MbfBuildingFacts* design) {
    return design && design->structSize >= sizeof(*design) && design->type &&
                   std::strcmp(design->type, "factory") == 0
               ? 1U
               : 0U;
}
uint32_t apply(const MbfProviderSite* site, const char* property, const MbfEffectResult* result) {
    if (result)
        host->log("Provider example %s %.2f at %s", property, result->value, site->asset);
    else
        host->log("Provider example released %s at %s", property, site->asset);
    return MBF_OK;
}
uint32_t counter(const MbfBehaviourContext* ctx, uint32_t event) {
    if (event == MBF_BEHAVIOUR_MIGRATE)
        return MBF_DENIED;
    if (event != MBF_BEHAVIOUR_UPDATE && event != MBF_BEHAVIOUR_LOAD)
        return MBF_OK;
    MbfValue rate{}, days{MBF_VALUE_NUMBER};
    const auto status = ctx->read(ctx->state, 0, "days", &days);
    if ((status != MBF_OK && status != MBF_NOT_FOUND) || days.type != MBF_VALUE_NUMBER)
        return MBF_INVALID;
    if (event == MBF_BEHAVIOUR_LOAD) {
        host->log("Provider example %s restored %.3f days", ctx->binding, days.number);
        return MBF_OK;
    }
    if (ctx->read(ctx->state, 1, "rate", &rate) != MBF_OK)
        return MBF_ERROR;
    days.number += rate.number * ctx->elapsedDays;
    return ctx->write(ctx->state, "days", &days);
}
uint32_t format_rating(const char*, const MbfEffectResult* before, const MbfEffectResult* after, char* text,
                       uint32_t capacity) {
    const auto n = std::snprintf(text, capacity, "Meter rating %.2f to %.2f %s", before->value, after->value,
                                 after->unit);
    return n >= 0 && static_cast<uint32_t>(n) < capacity ? MBF_OK : MBF_NO_SPACE;
}
bool setup() {
    const auto* api = static_cast<const MbfApi*>(host->consume(MBF_SERVICE_NAME, MBF_API_VERSION));
    const auto* effects = mbfEffects(api);
    const auto* selectors =
        static_cast<const MbfSelectorApi*>(host->consume(MBF_SELECTOR_SERVICE, MBF_SELECTOR_VERSION));
    const auto* providers =
        static_cast<const MbfProvidersApi*>(host->consume(MBF_PROVIDERS_SERVICE_NAME, MBF_PROVIDERS_VERSION));
    if (!effects || !selectors || selectors->structSize < sizeof(*selectors) ||
        selectors->version != MBF_SELECTOR_VERSION || !selectors->registerSelector ||
        !mbfProvidersReady(providers))
        return false;
    const MbfGroup group{"meter:add", MBF_ADDITIVE};
    const MbfProperty property{"meter", "meter:rating", "points", 100, 0, 1000, 1, &group};
    const MbfPropertyProvider delivery{
        sizeof(MbfPropertyProvider), "meter:display", property.id, "meter:factory", apply, nullptr};
    const MbfParameter rate{"rate", {MBF_VALUE_NUMBER, 0, 1.0}, 0};
    const MbfParameterBounds bounds{"rate", 0.0, 10.0};
    const MbfBehaviour behaviour{
        sizeof(MbfBehaviour), 1, "meter:hours", "meter:factory", counter, 1, &rate, {MBF_UPDATE_TICKS, 1, 1}};
    return selectors->registerSelector("meter:factory", factory) == MBF_OK &&
           effects->defineProperty(&property) == MBF_OK && providers->registerProvider(&delivery) == MBF_OK &&
           providers->registerBoundedBehaviour(&behaviour, 1, &bounds) == MBF_OK &&
           providers->registerFormatter(property.id, format_rating) == MBF_OK;
}
} // namespace
extern "C" __declspec(dllexport) unsigned TsmPluginApiVersion() noexcept {
    return TSM_API_VERSION;
}
extern "C" __declspec(dllexport) int TsmPluginInit(const TsmHost* loader, TsmPluginInfo* info) noexcept {
    if (!loader || !info || loader->structSize < offsetof(TsmHost, consume) + sizeof(loader->consume) ||
        loader->apiVersion < TSM_API_VERSION || !loader->consume || !loader->log)
        return 1;
    host = loader;
    *info = {"Module Provider Example", "0.1.0"};
    return 0;
}
extern "C" __declspec(dllexport) int TsmPluginStart() noexcept {
    if (!setup())
        host->log("Provider example registration failed. Check framework services.");
    // A successful registration can retain a callback even after a later failure.
    return 0;
}
