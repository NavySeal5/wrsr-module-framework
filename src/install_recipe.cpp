#include "install_recipe.hpp"
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace mbf::grid {
namespace {
struct Label {
    std::string_view name, label;
};
// The native materials of the offices come first.
constexpr Label vanilla[]{{"steel", "Steel"},
                          {"bricks", "Bricks"},
                          {"boards", "Boards"},
                          {"prefabpanels", "Panels"},
                          {"concrete", "Concrete"},
                          {"gravel", "Gravel"},
                          {"asphalt", "Asphalt"},
                          {"mcomponents", "Mechanical"},
                          {"ecomponents", "Electronic"},
                          {"aluminium", "Aluminium"},
                          {"wood", "Wood"},
                          {"yellowcake", "Uranium oxide"},
                          {"waste_plastic", "Plastic waste"},
                          {"plants", "Crops"},
                          {"chemicals", "Chemicals"},
                          {"fabric", "Fabric"},
                          {"alcohol", "Alcohol"},
                          {"food", "Food"},
                          {"clothes", "Clothes"},
                          {"plastics", "Plastics"},
                          {"eletronics", "Electronics"},
                          {"explosives", "Explosives"},
                          {"rawgravel", "Raw gravel"},
                          {"coal", "Coal"},
                          {"rawcoal", "Raw coal"},
                          {"iron", "Iron"},
                          {"rawiron", "Raw iron"},
                          {"bauxite", "Bauxite"},
                          {"rawbauxite", "Raw bauxite"},
                          {"uranium", "Uranium ore"}};
// Parts of a bill and of a building that are not cargo.
constexpr std::string_view reserved[]{"workdays", "workers", "eletric", "heat", "vehicles", "trains"};
const Label* find_label(std::string_view name) {
    const auto it =
        std::find_if(std::begin(vanilla), std::end(vanilla), [&](const Label& l) { return l.name == name; });
    return it == std::end(vanilla) ? nullptr : it;
}
bool material_name(std::string_view name) {
    constexpr std::string_view allowed = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-";
    return !name.empty() && name.size() <= 31 && name.find_first_not_of(allowed) == name.npos &&
           std::find(std::begin(reserved), std::end(reserved), name) == std::end(reserved);
}
void require(bool ok) {
    if (!ok)
        throw std::invalid_argument("Invalid installation recipe");
}
void validate(const Recipe& r) {
    require(std::isfinite(r.days) && r.days > 0 && r.days <= 1000000 && r.materials.size() <= maxMaterials);
    for (auto item = r.materials.begin(); item != r.materials.end(); ++item) {
        require(material_name(item->name) && std::isfinite(item->tonnes) && item->tonnes > 0 &&
                item->tonnes <= 1000000);
        require(
            std::none_of(r.materials.begin(), item, [&](const Material& m) { return m.name == item->name; }));
    }
}
std::string number(float value) {
    char buf[40]{};
    auto r = std::to_chars(buf, buf + sizeof(buf), value, std::chars_format::general);
    require(r.ec == std::errc{});
    return {buf, r.ptr};
}
} // namespace
bool is_native_material(std::string_view name) {
    const auto* found = find_label(name);
    return found && found < vanilla + maxMaterials;
}
bool is_vanilla_material(std::string_view name) {
    return find_label(name) != nullptr;
}
void check_recipe(const Recipe& recipe) {
    validate(recipe);
}
Recipe recipe_from_api(const MbfConstructionBill& bill) {
    require(bill.materialCount <= maxMaterials && (!bill.materialCount || bill.materials));
    Recipe recipe{bill.workdays, {}};
    for (uint32_t i = 0; i < bill.materialCount; ++i) {
        auto m = bill.materials[i];
        require(m.resource && strnlen(m.resource, 32) < 32);
        recipe.materials.push_back({m.resource, m.tonnes});
    }
    validate(recipe);
    return recipe;
}
Recipe parse_recipe(std::string_view text) {
    require(!text.empty() && text.size() < 511 && text.back() != ',');
    Recipe recipe{};
    while (!text.empty()) {
        const auto comma = text.find(',');
        const auto pair = text.substr(0, comma);
        const auto colon = pair.find(':');
        require(colon != std::string_view::npos && colon && colon + 1 < pair.size());
        const auto key = pair.substr(0, colon);
        float value{};
        auto end = pair.data() + pair.size();
        auto parsed = std::from_chars(pair.data() + colon + 1, end, value);
        require(parsed.ec == std::errc{} && parsed.ptr == end && value > 0);
        if (key == "workdays") {
            require(recipe.days == 0);
            recipe.days = value;
        } else
            recipe.materials.push_back({std::string(key), value});
        if (comma == std::string_view::npos)
            break;
        text.remove_prefix(comma + 1);
    }
    validate(recipe);
    return recipe;
}
std::string encode_recipe(const Recipe& recipe) {
    validate(recipe);
    auto text = "workdays:" + number(recipe.days);
    for (const auto& item : recipe.materials)
        text += "," + item.name + ":" + number(item.tonnes);
    return text;
}
std::vector<std::wstring> describe(const Recipe& recipe) {
    validate(recipe);
    std::vector<std::wstring> lines;
    auto add = [&](const std::string& line) { lines.emplace_back(line.begin(), line.end()); };
    add(number(recipe.days) + " workdays");
    for (const auto& item : recipe.materials) {
        const auto* found = find_label(item.name);
        add(std::string(found ? found->label : std::string_view(item.name)) + " " + number(item.tonnes) +
            " t");
    }
    return lines;
}
} // namespace mbf::grid
