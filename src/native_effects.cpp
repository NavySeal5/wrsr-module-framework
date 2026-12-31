#include "native_effects.hpp"
#include "grid.hpp"
#include "native_identity.hpp"
namespace mbf::native {
bool matches_anchor(const unsigned char*, std::string_view, uint32_t, std::string_view);
std::string building_anchor(const unsigned char*, std::string_view, uint32_t);
std::shared_ptr<const SiteEffects> site_effects(const void* building, queries::Mask requested,
                                                Identity* identity) noexcept {
    static thread_local bool reading{};
    if (reading || !grid::may_have_effects(requested))
        return {};
    struct Reset {
        bool& flag;
        ~Reset() {
            flag = false;
        }
    } reset{reading};
    reading = true;
    try {
        Identity local;
        auto& id = identity ? *identity : local;
        grid::ReadyEffects ready;
        if (!identify(building, id, true) || !*id.asset ||
            !grid::may_have_effects(id.asset, id.type, id.x, id.z, requested, &ready))
            return {};
        // Reconcile changed indices through the usual lifetime path on a miss.
        if (ready.effects &&
            matches_anchor(static_cast<const unsigned char*>(building), id.asset, id.type, *ready.anchor))
            return std::move(ready.effects);
        const auto anchor = building_anchor(static_cast<const unsigned char*>(building), id.asset, id.type);
        return grid::site_effects({id.asset, id.x, id.z}, id.type, anchor);
    } catch (...) {
        return {};
    }
}
} // namespace mbf::native
