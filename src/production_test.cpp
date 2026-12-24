#include "production_test.hpp"
#include "effects.hpp"
#include "equipment.hpp"
#include <array>
#include <mbf/grid.h>

namespace mbf {
namespace {
constexpr char package[] = R"({"version":1,"equipment":[
{"id":"mbftest:boost_scale","category":"mbftest:unit","slots":1,"effects":[
 {"id":"mbftest:boost_scale_rate","property":"mbf:production_rate","group":"mbf:additive","value":0.5,
  "electricity":"scale"}]},
{"id":"mbftest:boost_keep","category":"mbftest:unit","slots":1,"effects":[
 {"id":"mbftest:boost_keep_rate","property":"mbf:production_rate","group":"mbf:additive","value":0.5,
  "electricity":"keep"}]},
{"id":"mbftest:half_scale","category":"mbftest:unit","slots":1,"effects":[
 {"id":"mbftest:half_scale_rate","property":"mbf:production_rate","group":"mbf:multiplicative",
  "value":-0.5,"electricity":"scale"}]}]})";
struct Asset {
    const char* name;
    uint32_t type;
};
constexpr std::array assets{Asset{"coal_processing", 6},
                            Asset{"powerplant_coal", 0x11},
                            Asset{"water_treatment_small", 0x61},
                            Asset{"sewage_treatment_small", 0x62},
                            Asset{"coal_mine", 7},
                            Asset{"oil_mine", 7}};
} // namespace

uint32_t configure_production_test() noexcept {
    const auto& api = equipment_service();
    const auto* grid = mbfInstaller(&api);
    if (!grid)
        return 0;
    if (!api.findEquipment("mbftest:boost_scale") &&
        effect_service().loadEquipment("mbftest", package, sizeof(package) - 1) != MBF_OK)
        return 0;
    constexpr std::array parts{
        MbfGridPart{"mbftest:boost_scale", "Boost, more power", "Output +50%. Power +50%.", nullptr, 4},
        MbfGridPart{"mbftest:boost_keep", "Boost, same power", "Output +50%. Power as before.", nullptr, 4},
        MbfGridPart{"mbftest:half_scale", "Half rate", "Output -50%. Power -50%.", nullptr, 4}};
    constexpr std::array info{MbfInstallation{"mbftest:boost_scale",
                                              {"Developer test", nullptr},
                                              "Free slot",
                                              nullptr,
                                              {"Output +50%", "Electricity +50%"}},
                              MbfInstallation{"mbftest:boost_keep",
                                              {"Developer test", nullptr},
                                              "Free slot",
                                              nullptr,
                                              {"Output +50%", "Electricity unchanged"}},
                              MbfInstallation{"mbftest:half_scale",
                                              {"Developer test", nullptr},
                                              "Free slot",
                                              nullptr,
                                              {"Output -50%", "Electricity -50%"}}};
    const MbfBuildingGroup group{"mbftest:unit", "Production test", 4, 0, nullptr};
    uint32_t count = 0;
    for (const auto& asset : assets) {
        const MbfBuildingProfile profile{sizeof(MbfBuildingProfile), asset.type, asset.name, 1, &group};
        if (grid->configureInstaller(&profile, parts.data(), static_cast<uint32_t>(parts.size()), nullptr,
                                     info.data()) == MBF_OK)
            ++count;
    }
    return count;
}
} // namespace mbf
