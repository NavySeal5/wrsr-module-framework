#include "install_recipe.hpp"
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace mbf::grid {
namespace {
constexpr std::array<std::string_view, maxMaterials> names{"steel",        "bricks",      "boards",
                                                           "prefabpanels", "concrete",    "gravel",
                                                           "asphalt",      "mcomponents", "ecomponents"};
constexpr std::array<std::string_view, maxMaterials> labels{
    "Steel", "Bricks", "Boards", "Panels", "Concrete", "Gravel", "Asphalt", "Mechanical", "Electronic"};
void require(bool ok) {
    if (!ok)
        throw std::invalid_argument("Invalid installation recipe");
}
void validate(const Recipe& r) {
    require(std::isfinite(r.days) && r.days > 0 && r.days <= 1000000 && r.materials.size() <= names.size());
    std::array<bool, maxMaterials> used{};
    for (const auto& item : r.materials) {
        const auto it = std::find(names.begin(), names.end(), item.name);
        require(it != names.end() && std::isfinite(item.tonnes) && item.tonnes > 0 && item.tonnes <= 1000000);
        const auto i = static_cast<size_t>(it - names.begin());
        require(!used[i]);
        used[i] = true;
    }
}
std::string number(float value) {
    char buf[40]{};
    auto r = std::to_chars(buf, buf + sizeof(buf), value, std::chars_format::general);
    require(r.ec == std::errc{});
    return {buf, r.ptr};
}
} // namespace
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
        auto it = std::find(names.begin(), names.end(), item.name);
        add(std::string(labels[static_cast<size_t>(it - names.begin())]) + " " + number(item.tonnes) + " t");
    }
    return lines;
}
} // namespace mbf::grid
