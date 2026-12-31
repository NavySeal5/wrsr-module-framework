#include "resource_families.hpp"
#include <algorithm>

namespace mbf {
namespace {
using Id = std::string_view;
// 1.2.0.9, 2BDDF0..2C36B5. Resource offsets +CC and +E8, stride 20 hex.
// The generic store parser at 12FF1E requires a positive factor and a clear exclusion flag.
// For example, livestock has a covered factor but the game excludes that class.
constexpr Id covered[]{"plants",      "chemicals",   "fabric",   "alcohol",    "food",      "clothes",
                       "ecomponents", "mcomponents", "plastics", "eletronics", "explosives"};
constexpr Id open[]{"steel", "aluminium", "prefabpanels", "bricks",
                    "wood",  "boards",    "yellowcake",   "waste_plastic"};
constexpr Id aggregate[]{"gravel",       "rawgravel",   "coal",           "rawcoal", "iron",
                         "rawiron",      "bauxite",     "rawbauxite",     "uranium", "asphalt",
                         "waste_gravel", "waste_steel", "waste_aluminium"};
constexpr Id oil[]{"oil", "bitumen", "fuel", "kerosene", "fertiliser_liquid"};
constexpr Id cement[]{"cement", "alumina"};
constexpr Id cooler[]{"meat"};
constexpr Id livestock[]{"livestock"};
constexpr Id concrete[]{"concrete"};
constexpr Id general[]{"plants",    "steel",       "aluminium",   "prefabpanels", "bricks",     "wood",
                       "chemicals", "boards",      "yellowcake",  "fabric",       "alcohol",    "food",
                       "clothes",   "ecomponents", "mcomponents", "plastics",     "eletronics", "explosives"};
constexpr Id nuclear1[]{"uf6"};
constexpr Id nuclear2[]{"nuclearfuel", "nuclearfuelburned"};
constexpr Id water[]{"water", "usagewater"};
constexpr Id waste[]{"waste_gravel", "waste_steel",    "waste_aluminium", "waste_plastic", "waste_bio",
                     "fertiliser",   "waste_burnable", "waste_toxic",     "waste_other",   "waste_ash"};
constexpr Id cryo[]{"lox"};
constexpr Id hypergolic[]{"udmh", "n2o4"};
struct Family {
    Id name;
    std::span<const Id> rows;
    bool goods = true;
};
constexpr Family families[]{
    {"covered", covered},     {"open", open},          {"aggregate", aggregate}, {"oil", oil},
    {"cement", cement},       {"cooler", cooler},      {"livestock", livestock}, {"concrete", concrete},
    {"general", general},     {"nuclear1", nuclear1},  {"nuclear2", nuclear2},   {"water", water, false},
    {"sewage", water, false}, {"waste", waste, false}, {"cryo", cryo},           {"hypergolic", hypergolic}};
} // namespace
std::span<const Id> family_resources(Id family) noexcept {
    for (const auto& item : families)
        if (item.name == family)
            return item.rows;
    return {};
}
bool goods_family(Id family) noexcept {
    for (const auto& item : families)
        if (item.name == family)
            return item.goods;
    return false;
}
bool resource_in_family(Id resource, Id family) noexcept {
    const auto rows = family_resources(family);
    return std::find(rows.begin(), rows.end(), resource) != rows.end();
}
Id resource_family(Id resource) noexcept {
    Id match;
    for (const auto& item : families) {
        if (item.name == "general" ||
            std::find(item.rows.begin(), item.rows.end(), resource) == item.rows.end())
            continue;
        if (!match.empty())
            return {};
        match = item.name;
    }
    return match;
}
} // namespace mbf
