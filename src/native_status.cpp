#include "native_status.hpp"
#include <initializer_list>
namespace mbf::native {
namespace {
using A = Availability;
using R = Route;
A combined(std::initializer_list<R> routes) noexcept {
    bool ready = false, missing = false, failed = false;
    for (auto route : routes) {
        const auto value = status(route);
        ready |= value == A::ready;
        missing |= value != A::ready;
        failed |= value == A::failed;
    }
    if (ready)
        return missing ? A::partial : A::ready;
    return failed ? A::failed : A::off;
}
} // namespace
Availability availability(std::string_view property, std::string_view component, std::string_view family,
                          unsigned type) noexcept {
    if (property == "mbf:module_slots")
        return A::ready;
    if (property == "mbf:worker_slots" || property == "mbf:educated_worker_slots")
        return type == 6 || type == 7 || type == 0x11 || type == 0x46 || type == 0x61 || type == 0x62 ||
                       type == 0x5C
                   ? status(R::factory_staff)
                   : status(R::workforce);
    if (property == "mbf:service_slots")
        return status(R::services);
    if (property == "mbf:resident_capacity" || property == "mbf:living_quality") {
        if (type && type != 2)
            return A::unsupported;
        return status(property == "mbf:resident_capacity" ? R::housing : R::quality);
    }
    if (property == "mbf:passenger_capacity")
        return type && type != 1 ? A::unsupported : combined({R::passengers, R::passenger_warning});
    if (property == "mbf:loading_speed" || property == "mbf:unloading_speed") {
        const bool load = property == "mbf:loading_speed";
        if (family == "vehicles")
            return status(R::objects);
        if (family == "water" || family == "sewage")
            return status(load ? R::water_load : R::water_unload);
        if (family == "waste")
            return status(load ? R::waste_load : R::waste_unload);
        if (family.empty())
            return load ? combined({R::load, R::water_load, R::waste_load, R::objects, R::cabins})
                        : combined({R::unload, R::water_unload, R::waste_unload, R::objects});
        return load ? combined({R::load, R::cabins}) : status(R::unload);
    }
    if (property == "mbf:water_consumption")
        return status(R::water);
    if (property == "mbf:sewage_production")
        return status(R::sewage);
    if (property == "mbf:heating_consumption")
        return status(R::heat);
    if (property == "mbf:pollution_production")
        return combined({R::pollution, R::direct_pollution});
    if (property == "mbf:waste_production")
        return combined({R::waste, R::direct_waste});
    if (property == "mbf:electricity_consumption") {
        if (component == "lighting")
            return status(R::lighting);
        if (component == "loading")
            return status(R::power_load);
        if (component == "unloading")
            return status(R::power_unload);
        if (component == "living")
            return status(R::living);
        if (!component.empty() && component != "recipe")
            return A::unsupported;
    }
    if (property == "mbf:production_rate" || property == "mbf:electricity_consumption") {
        if (type == 7)
            return status(R::mines);
        if (type == 0x61 || type == 0x62)
            return status(R::treatment);
    } else if (property != "mbf:production" && property != "mbf:consumption" &&
               property != "mbf:consumption_per_second")
        return A::unknown;
    if (type == 7)
        return status(R::mines);
    if (type == 0x61 || type == 0x62) {
        if (property == "mbf:production" || family == "water" || family == "sewage")
            return A::unsupported;
        return status(R::treatment) == A::ready ? A::partial : status(R::treatment);
    }
    if (!type)
        return A::unknown;
    return type == 6 || type == 0x11 || type == 0x46 ? status(R::recipe) : A::unsupported;
}
std::wstring_view status_text(Availability value) noexcept {
    switch (value) {
    case A::ready:
        return L"Adapter ready";
    case A::off:
        return L"Adapter off";
    case A::failed:
        return L"Binding failed";
    case A::partial:
        return L"Limited support";
    case A::unsupported:
        return L"Unsupported";
    default:
        return L"Availability unknown";
    }
}
} // namespace mbf::native
