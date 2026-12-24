#include "building_wear.hpp"
#include "equipment.hpp"
#include "grid.hpp"
#include "identifier.hpp"
#include <atomic>
#include <cmath>
#include <cstring>

namespace mbf::building_wear {
namespace {
std::atomic<Reader> reader{};
uint32_t read(const void* building, const char* asset, double x, double z, MbfWear* out) noexcept {
    if (!building || !asset || !out || out->structSize != sizeof(MbfWear))
        return MBF_INVALID;
    const auto length = strnlen(asset, 128);
    const auto px = static_cast<float>(x), pz = static_cast<float>(z);
    if (!length || length == 128 || !std::isfinite(px) || !std::isfinite(pz))
        return MBF_INVALID;
    const auto run = reader.load();
    if (!run)
        return MBF_DENIED;
    double wear{};
    const auto result = run(building, asset, px, pz, wear);
    if (result != MBF_OK)
        return result;
    if (!(wear >= 0 && wear <= 1)) // Also rejects NaN.
        return MBF_NOT_FOUND;
    out->building = wear;
    return MBF_OK;
}
uint32_t bind(const char* equipmentId, double repairShare) noexcept {
    try {
        const auto id = identifier(equipmentId);
        if (id.empty() || !(repairShare >= 0 && repairShare <= 1)) // Also rejects NaN.
            return MBF_INVALID;
        if (!equipment_service().findEquipment(equipmentId))
            return MBF_NOT_FOUND;
        return grid::bind_wear(id, repairShare);
    } catch (...) {
        return MBF_ERROR;
    }
}
} // namespace

void set_reader(Reader value) noexcept {
    reader.store(value);
}
const MbfWearApi& service() noexcept {
    static const MbfWearRulesApi api{
        {sizeof(MbfWearRulesApi), MBF_WEAR_VERSION, read}, MBF_WEAR_RULES_VERSION, bind};
    return api.wear;
}
} // namespace mbf::building_wear
