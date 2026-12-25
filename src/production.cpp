#include "production.hpp"
#include "mirrored_asset.hpp"
#include <cmath>
#include <cstring>

namespace mbf::production {
namespace {
std::atomic<Installer> installer{};
std::atomic<uint32_t> installed{};
std::atomic<bool> attempted{};
bool ratio(double value) noexcept {
    return std::isfinite(value) && value >= 0;
}
uint32_t register_source(const char* asset, MbfProductionQuery query) noexcept {
    const auto result = sources().add(asset, query);
    // Change nothing in the game until a consumer needs it.
    if (result == MBF_OK)
        require();
    return result;
}
uint32_t features() noexcept {
    return installed.load();
}
} // namespace

uint32_t Sources::add(const char* asset, MbfProductionQuery query) noexcept {
    if (!asset || !query)
        return MBF_INVALID;
    const auto length = strnlen(asset, 128);
    if (!length || length == 128)
        return MBF_INVALID;
    try {
        const std::lock_guard lock(guard_);
        if (sealed_.load())
            return MBF_DENIED;
        if (exact(asset))
            return MBF_DUPLICATE;
        const auto count = count_.load();
        if (count == capacity)
            return MBF_NO_SPACE;
        auto& source = sources_[count];
        std::memcpy(source.asset.data(), asset, length + 1);
        source.query = query;
        count_.store(count + 1, std::memory_order_release);
        return MBF_OK;
    } catch (...) {
        return MBF_ERROR;
    }
}
MbfProductionQuery Sources::find(const char* asset) const noexcept {
    if (!asset)
        return nullptr;
    const auto query = exact(asset);
    return query || !is_mirrored(asset) ? query : exact(base_asset(asset));
}
MbfProductionQuery Sources::exact(std::string_view asset) const noexcept {
    const auto count = count_.load(std::memory_order_acquire);
    for (std::size_t i = 0; i < count; ++i)
        if (asset == sources_[i].asset.data())
            return sources_[i].query;
    return nullptr;
}
void Sources::seal() noexcept {
    sealed_.store(true);
}
bool Sources::query(const void* building, const char* asset, double x, double z, uint32_t purpose,
                    MbfProductionValues& values) noexcept {
    const auto source = find(asset);
    if (!source)
        return false;
    MbfProductionValues out{sizeof(out), 1, 1, 1};
    try {
        if (source(building, asset, x, z, purpose, &out) != MBF_OK || !ratio(out.amount) ||
            !ratio(out.shownInput) || !ratio(out.shownOutput))
            return false;
    } catch (...) {
        return false;
    }
    values = out;
    return true;
}
Sources& sources() noexcept {
    static Sources instance;
    return instance;
}
void set_installer(Installer value) noexcept {
    installer.store(value);
}
void require() noexcept {
    if (const auto run = installer.load(); run && !attempted.exchange(true))
        installed.store(run());
}
bool supports(uint32_t type) noexcept {
    uint32_t feature{};
    switch (type) {
    case 6:
    case 0x11:
    case 0x46:
        feature = MBF_PRODUCTION_SCALING;
        break;
    case 0x61:
    case 0x62:
        feature = MBF_PRODUCTION_TREATMENT;
        break;
    case 7:
        feature = MBF_PRODUCTION_MINES;
        break;
    default:
        break;
    }
    return (installed.load() & feature) != 0;
}
const MbfProductionApi& service() noexcept {
    static const MbfProductionApi api{sizeof(MbfProductionApi), MBF_PRODUCTION_VERSION, register_source,
                                      features};
    return api;
}
} // namespace mbf::production
