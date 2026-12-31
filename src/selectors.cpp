#include "selectors.hpp"
#include "jsonc_reader.hpp"
#include "resource_families.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <sstream>
#include <stdexcept>

namespace mbf {
namespace {
using jsonc::Reader;
std::map<std::string, MbfMatchBuilding, std::less<>> callbacks;
NamedSelectors published;
Designs designs;
std::map<std::string, Names, std::less<>> eligible;
const Names numeric{"workers",          "educatedWorkers",  "productionCapacity", "storageCapacity",
                    "residentCapacity", "powerConsumption", "footprint"};
const Names strings{"type",         "subtype",     "asset",          "workshop",       "source",
                    "produces",     "consumes",    "producesFamily", "consumesFamily", "stores",
                    "storesFamily", "hasProperty", "hasConnection",  "hasCategory",    "hasStorage"};
const Names flags{"usesElectricity", "usesHeating", "usesWater"};
std::string lower(std::string s) {
    for (auto& c : s)
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
    return s;
}
std::string family(std::string name) {
    name = lower(std::move(name));
    if (name.starts_with("resource_transport_"))
        name.erase(0, 19);
    if (name == "gravel")
        return "aggregate";
    if (name == "passanger")
        return "passenger";
    return name;
}
uint32_t register_selector(const char* id, MbfMatchBuilding fn) noexcept {
    try {
        if (identifier(id).empty() || !fn)
            return MBF_INVALID;
        if (published.contains(id) || !callbacks.emplace(id, fn).second)
            return MBF_DUPLICATE;
        // A DLL can register after the design scan during startup. Refresh the
        // cached predicates before the first provider callback.
        if (!designs.empty()) {
            try {
                publish_selectors(published, designs);
            } catch (...) {
                callbacks.erase(id);
                throw;
            }
        }
        return MBF_OK;
    } catch (...) {
        return MBF_ERROR;
    }
}
const char* first(const BuildingFacts& facts, const char* key) {
    const auto it = facts.values.find(key);
    return it == facts.values.end() || it->second.empty() ? "" : it->second.begin()->c_str();
}
uint32_t staff(const BuildingFacts& facts, const char* key) {
    const auto it = facts.numbers.find(key);
    return it == facts.numbers.end() ? 0 : static_cast<uint32_t>(std::clamp(it->second, 0., 4294967295.));
}
bool custom(const std::string& id, const BuildingFacts& f) {
    const auto it = callbacks.find(id);
    if (it == callbacks.end())
        throw std::invalid_argument("Unknown selector " + id);
    const MbfBuildingFacts data{sizeof(MbfBuildingFacts),   f.asset.c_str(),     first(f, "source"),
                                first(f, "type"),           first(f, "subtype"), staff(f, "workers"),
                                staff(f, "educatedWorkers")};
    const auto match = it->second(&data);
    if (match > 1)
        throw std::invalid_argument("Invalid selector result " + id);
    return match == 1;
}
SelectorResult evaluate(const Selector& s, const BuildingFacts& f, const NamedSelectors& names,
                        const Names& possible, unsigned depth) {
    if (depth > 32)
        throw std::invalid_argument("Circular or too deep selector reference");
    if (!s.ref.empty()) {
        const auto n = names.find(s.ref);
        return n == names.end() ? SelectorResult{custom(s.ref, f), {}}
                                : evaluate(n->second, f, names, possible, depth + 1);
    }
    Names waiting;
    if (!s.any.empty()) {
        bool yes = false;
        for (const auto& child : s.any) {
            auto result = evaluate(child, f, names, possible, depth + 1);
            if (result.matched) {
                waiting.clear();
                yes = true;
                break;
            }
            waiting.merge(result.waiting);
        }
        if (!yes && waiting.empty())
            return {};
    }
    for (const auto& [key, allowed] : s.values) {
        const auto actual = f.values.find(key);
        if (actual != f.values.end() && std::any_of(allowed.begin(), allowed.end(), [&](const auto& value) {
                return actual->second.contains(value);
            }))
            continue;
        if (key != "hasCategory")
            return {};
        bool pending = false;
        for (const auto& id : allowed) {
            if (possible.contains(id)) {
                waiting.insert(id);
                pending = true;
            }
        }
        if (!pending)
            return {};
    }
    for (const auto& [key, bounds] : s.limits) {
        const auto actual = f.numbers.find(key);
        if (actual == f.numbers.end() || actual->second < bounds.low || actual->second > bounds.high)
            return {};
    }
    for (const auto& child : s.exclude) {
        auto result = evaluate(child, f, names, possible, depth + 1);
        if (result.matched)
            return {};
        waiting.merge(result.waiting);
    }
    return {waiting.empty(), std::move(waiting)};
}
void validate(const Selector& s, const NamedSelectors& names, std::string_view owner, const Names& deps,
              Names& path, unsigned depth, const Names& declarations) {
    if (depth > 32)
        throw std::invalid_argument("Selector depth exceeds 32");
    if (!s.ref.empty()) {
        const auto space = s.ref.substr(0, s.ref.find(':'));
        if (!owner.empty() && space != owner && !deps.contains(space))
            throw std::invalid_argument("Missing required selector provider " + space);
        const auto item = names.find(s.ref);
        if (item == names.end()) {
            if (!callbacks.contains(s.ref) && !declarations.contains(space))
                throw std::invalid_argument("Unknown selector " + s.ref);
            return;
        }
        if (!path.insert(s.ref).second)
            throw std::invalid_argument("Circular selector " + s.ref);
        validate(item->second, names, space == owner ? owner : std::string_view{}, deps, path, depth + 1,
                 declarations);
        path.erase(s.ref);
    }
    for (const auto& child : s.any)
        validate(child, names, owner, deps, path, depth + 1, declarations);
    for (const auto& child : s.exclude)
        validate(child, names, owner, deps, path, depth + 1, declarations);
}
} // namespace
Selector read_selector(Reader& r, unsigned depth) {
    if (depth > 16)
        r.fail("Selector nesting exceeds 16");
    Selector result;
    if (r.at_string()) {
        result.ref = r.id();
        return result;
    }
    bool set = false;
    r.object([&](const std::string& field, std::size_t key) {
        set = true;
        if (field == "anyOf") {
            r.array([&] { result.any.push_back(read_selector(r, depth + 1)); });
            if (result.any.empty())
                r.error_at(key, "Empty alternatives");
        } else if (field == "exclude")
            result.exclude.push_back(read_selector(r, depth + 1));
        else if (numeric.contains(field)) {
            auto& range = result.limits[field];
            bool bound = false;
            r.object([&](const std::string& name, std::size_t at) {
                if (name == "min")
                    range.low = r.number();
                else if (name == "max")
                    range.high = r.number();
                else
                    r.error_at(at, "Expected min or max");
                bound = true;
            });
            if (!bound || range.low < 0 || range.low > range.high)
                r.error_at(key, "Invalid selector bounds");
        } else if (flags.contains(field))
            result.values[field].insert(r.boolean() ? "true" : "false");
        else if (strings.contains(field)) {
            auto& allowed = result.values[field];
            const auto one = [&] {
                auto value = (field == "hasCategory" || field == "hasProperty") ? r.id() : r.label();
                if (field != "asset" && field != "workshop")
                    value = lower(std::move(value));
                if (!allowed.insert(value).second)
                    r.error_at(key, "Duplicate selector value");
            };
            if (r.at('['))
                r.array(one);
            else
                one();
            if (allowed.empty())
                r.error_at(key, "Empty selector list");
        } else
            r.error_at(key, "Unknown selector field");
    });
    if (!set)
        r.fail("Empty selector");
    return result;
}
CapacityFormula read_formula(Reader& r) {
    CapacityFormula f;
    r.object([&](const std::string& field, std::size_t key) {
        if (field == "basedOn")
            f.basedOn = r.label();
        else if (field == "per")
            f.per = r.count();
        else if (field == "min")
            f.minimum = r.count();
        else if (field == "max")
            f.maximum = r.count();
        else
            r.error_at(key, "Unknown capacity field");
    });
    if (!numeric.contains(f.basedOn) || !f.per || f.maximum > 128 || f.minimum > f.maximum)
        r.fail("Invalid capacity formula");
    return f;
}
uint32_t CapacityFormula::evaluate(const BuildingFacts& facts) const {
    const auto value = facts.numbers.find(basedOn);
    if (!per || value == facts.numbers.end())
        return 0;
    return static_cast<uint32_t>(
        std::clamp(std::floor(value->second / per), double(minimum), double(maximum)));
}
void validate_selector(const Selector& s, const NamedSelectors& names, std::string_view owner,
                       const Names& required, const Names& pluginDeclarations) {
    Names path;
    validate(s, names, owner, required, path, 0, pluginDeclarations);
}
bool matches(const Selector& s, const BuildingFacts& f, const NamedSelectors& names) {
    return evaluate(s, f, names, {}, 0).matched;
}
SelectorResult match_pending(const Selector& s, const BuildingFacts& f, const NamedSelectors& names,
                             const Names& possible) {
    return evaluate(s, f, names, possible, 0);
}
const MbfSelectorApi& selector_service() noexcept {
    static const MbfSelectorApi service{sizeof(MbfSelectorApi), MBF_SELECTOR_VERSION, register_selector};
    return service;
}
bool selector_registered(std::string_view owner) {
    return std::any_of(callbacks.begin(), callbacks.end(),
                       [&](const auto& item) { return item.first.substr(0, item.first.find(':')) == owner; });
}
void publish_selectors(NamedSelectors names, Designs facts) {
    // Run external selectors before any simulation callback can hold a grid lock.
    std::map<std::string, Names, std::less<>> results;
    const auto cache = [&](const std::string& id) {
        auto& accepted = results[id];
        Selector selector;
        selector.ref = id;
        for (const auto& [asset, f] : facts) {
            try {
                if (matches(selector, f, names))
                    accepted.insert(asset);
            } catch (...) {
                // A failed selector cannot grant eligibility.
            }
        }
    };
    for (const auto& entry : callbacks)
        cache(entry.first);
    for (const auto& entry : names)
        cache(entry.first);
    eligible = std::move(results);
    published = std::move(names);
    designs = std::move(facts);
}
namespace {
const BuildingFacts* lookup_design(std::string_view asset) noexcept {
    auto found = designs.find(asset);
    if (found == designs.end() && asset.starts_with("MIRRORZ_"))
        found = designs.find(asset.substr(8));
    return found == designs.end() ? nullptr : &found->second;
}
} // namespace
const BuildingFacts* building_facts(std::string_view asset) noexcept {
    return lookup_design(asset);
}
const RecipeCoefficient* recipe_coefficient(const BuildingFacts* design, std::string_view resource,
                                            std::size_t kind) noexcept {
    if (!design || kind >= design->coefficients.size())
        return nullptr;
    const auto& rows = design->coefficients[kind];
    const auto it = rows.find(resource);
    return it == rows.end() ? nullptr : &it->second;
}
int recipe_input_kind(std::string_view asset, std::string_view resource) noexcept {
    return recipe_input_kind(lookup_design(asset), resource);
}
int recipe_input_kind(const BuildingFacts* design, std::string_view resource) noexcept {
    if (!design)
        return 0;
    const auto& values = design->values;
    const auto has = [&](std::string_view kind) {
        const auto row = values.find(kind);
        return row != values.end() && row->second.contains(resource);
    };
    const bool recipe = has("consumption"), timed = has("consumption_per_second");
    return recipe == timed ? 0 : (recipe ? 1 : 2);
}
bool matches_provider(std::string_view id, std::string_view asset) noexcept {
    try {
        if (id.empty())
            return true;
        auto found = designs.find(asset);
        if (found == designs.end() && asset.starts_with("MIRRORZ_"))
            found = designs.find(asset.substr(8));
        if (found == designs.end())
            return false;
        const auto result = eligible.find(id);
        return result != eligible.end() && result->second.contains(found->first);
    } catch (...) {
        return false;
    }
}
// The WRSR .bbox record stores a name, a field and min/max XYZ.
// Footprint is the horizontal bounding rectangle in square metres.
std::optional<double> design_footprint(std::string_view bounds) {
    constexpr std::size_t stride = 540;
    if (bounds.size() < 4)
        return {};
    std::uint32_t count{};
    std::memcpy(&count, bounds.data(), 4);
    if (!count || count > 4096 || bounds.size() != 4 + count * stride)
        return {};
    double left = 10000, right = -10000, front = 10000, back = -10000;
    for (std::size_t pos = 4; pos < bounds.size(); pos += stride) {
        std::array<float, 6> values{};
        std::memcpy(values.data(), bounds.data() + pos + 516, sizeof(values));
        if (!std::all_of(values.begin(), values.end(), [](float x) { return std::abs(x) <= 10000; }) ||
            values[0] > values[3] || values[1] > values[4] || values[2] > values[5])
            return {};
        left = std::min(left, double(values[0]));
        front = std::min(front, double(values[2]));
        right = std::max(right, double(values[3]));
        back = std::max(back, double(values[5]));
    }
    return (right - left) * (back - front);
}
namespace {
// These are design declarations and default rules. They say nothing about
// the active republic settings, enabled native hooks or a building's state.
void design_capabilities(BuildingFacts& f, const Names& tags) {
    auto& v = f.values;
    auto& properties = v["hasProperty"];
    const auto positive = [&](std::string_view key) {
        const auto it = f.numbers.find(key);
        return it != f.numbers.end() && it->second > 0;
    };
    const bool staff = positive("workers") || positive("educatedWorkers");
    const bool customers = positive("serviceSlots");
    const bool residents = properties.contains("mbf:resident_capacity");
    const bool occupied = staff || customers || residents;

    const bool electric = !tags.contains("electric_disable") && !tags.contains("eletric_disable");
    const bool water = !tags.contains("watersewage_disable");
    const bool heat = !tags.contains("heating_disable");
    v["usesElectricity"].insert(electric ? "true" : "false");
    v["usesHeating"].insert(heat ? "true" : "false");
    v["usesWater"].insert(water ? "true" : "false");

    const auto& inputs = v["consumes"];
    const auto& outputs = v["produces"];
    // Vanilla sorting plants and incinerators have input recipes without
    // an ordinary output. Do not invent output rows for their waste rules.
    const bool production = !outputs.empty() || (v["type"].contains("factory") && !inputs.empty());
    if (production)
        properties.insert("mbf:production_rate");
    // A standard station can transfer cargo with the default rate and no
    // explicit loading factor. Detect declared terminals independently.
    const bool cargo = v["type"].contains("cargo_station") ||
                       (v["type"].contains("storage") && tags.contains("vehicle_station"));
    if (cargo) {
        if (!tags.contains("vehicle_loading_factor"))
            properties.insert("mbf:loading_speed");
        if (!tags.contains("vehicle_unloading_factor"))
            properties.insert("mbf:unloading_speed");
    }
    const bool component = std::any_of(tags.begin(), tags.end(), [](const auto& tag) {
        return tag.starts_with("eletric_consumption_") || tag.starts_with("eletric_without_");
    });
    if (electric && (occupied || cargo || inputs.contains("eletric") || component))
        properties.insert("mbf:electricity_consumption");
    if (heat &&
        (occupied || tags.contains("heating_enable") || tags.contains("heating_without_working_factor")))
        properties.insert("mbf:heating_consumption");
    const bool industrialWater = inputs.contains("water") || inputs.contains("usagewater");
    if (water && (occupied || industrialWater || tags.contains("water_storage_fill_full_substation")))
        properties.insert("mbf:water_consumption");
    if (water && !tags.contains("sewage_disable") &&
        (occupied || ((industrialWater || tags.contains("production_sewage_pollution")) &&
                      !tags.contains("water_not_produce_sewage_from_production"))))
        properties.insert("mbf:sewage_production");

    const bool waste = residents || (staff && !tags.contains("waste_workers_disable")) ||
                       (customers && !tags.contains("waste_customers_disable")) ||
                       (production && !tags.contains("waste_production_disable")) ||
                       tags.contains("waste_production_ash");
    if (waste && !tags.contains("waste_disable"))
        properties.insert("mbf:waste_production");
}
} // namespace
bool independent_row(const BuildingFacts& design, std::string_view resource, bool input) noexcept {
    const auto type = first(design, "type");
    const std::string_view name = type;
    if (name == "water_treatment" || name == "sewage_treatment")
        return input && resource != "water" && resource != "usagewater";
    return name != "mine_wood" && name != "mine_water" && name != "mine_water_surface";
}
BuildingFacts design_facts(std::string asset, const std::string& source, std::string_view ini) {
    BuildingFacts f;
    f.asset = std::move(asset);
    auto& v = f.values;
    auto& n = f.numbers;
    v["asset"].insert(f.asset);
    v["source"].insert(source);
    if (source == "workshop")
        v["workshop"].insert(f.asset.substr(0, f.asset.find('/')));
    if (ini.starts_with("\xef\xbb\xbf"))
        ini.remove_prefix(3);
    std::istringstream input{std::string(ini)};
    input.imbue(std::locale::classic());
    std::string line;
    struct Storage {
        std::string tag, group, resource;
    };
    std::vector<Storage> stores;
    Names tags;
    while (std::getline(input, line)) {
        auto at = line.find_first_not_of(" \t\r");
        if (at == std::string::npos || line[at] != '$')
            continue;
        std::istringstream fields(line.substr(at + 1));
        fields.imbue(std::locale::classic());
        std::string tag, resource, group;
        fields >> tag;
        tag = lower(std::move(tag));
        if (tag == "end")
            break;
        tags.insert(tag);
        double amount{};
        if (tag.starts_with("type_"))
            v["type"].insert(tag.substr(5));
        else if (tag.starts_with("subtype_"))
            v["subtype"].insert(tag.substr(8));
        else if (tag.starts_with("connection_"))
            v["hasConnection"].insert(tag.substr(11));
        else if (tag == "workers_needed" && fields >> amount && amount >= 0) {
            n["workers"] = amount;
            v["hasProperty"].insert("mbf:worker_slots");
        } else if (tag == "profesors_needed" && fields >> amount && amount >= 0) {
            n["educatedWorkers"] = amount;
            v["hasProperty"].insert("mbf:educated_worker_slots");
        } else if (tag == "citizen_able_serve" && fields >> amount && amount >= 0) {
            v["hasProperty"].insert("mbf:service_slots");
            n["serviceSlots"] = amount;
        } else if (tag == "quality_of_living" && fields >> amount && amount >= 0) {
            v["hasProperty"].insert("mbf:living_quality");
            n["livingQuality"] = amount;
        } else if (tag == "pollution_small" || tag == "pollution_medium" || tag == "pollution_high")
            v["hasProperty"].insert("mbf:pollution_production");
        else if (tag == "vehicle_loading_factor" && fields >> amount && amount > 0)
            v["hasProperty"].insert("mbf:loading_speed");
        else if (tag == "vehicle_unloading_factor" && fields >> amount && amount > 0)
            v["hasProperty"].insert("mbf:unloading_speed");
        else if ((tag == "production" || tag == "consumption" || tag == "consumption_per_second") &&
                 fields >> resource) {
            resource = lower(std::move(resource));
            const auto kind = tag == "production" ? 0 : tag == "consumption" ? 1 : 2;
            auto [entry, firstDeclaration] = f.coefficients[kind].try_emplace(resource);
            auto& base = entry->second.amount;
            base = 0;
            if (!(fields >> amount) || !std::isfinite(amount))
                continue;
            // Flat adjustments require one complete, positive native coefficient.
            std::string trailing;
            if (firstDeclaration && amount > 0 && amount <= (std::numeric_limits<float>::max)() &&
                static_cast<float>(amount) > 0 && (!(fields >> trailing) || trailing.starts_with("//")))
                base = amount;
            v[tag == "production" ? "produces" : "consumes"].insert(resource);
            if (tag != "production")
                v[tag].insert(resource);
            v["hasProperty"].insert("mbf:" + tag);
            if (tag == "production")
                n["productionCapacity"] += amount;
            if (resource == "eletric" && tag == "consumption_per_second")
                n["powerConsumption"] += amount;
        } else if (tag == "storage_living_auto" && fields >> resource) {
            v["hasProperty"].insert("mbf:resident_capacity");
            v["storesFamily"].insert("passenger");
            v["hasStorage"].insert("general");
        } else if ((tag == "storage" || tag.starts_with("storage_")) && fields >> group >> amount) {
            if (!group.starts_with("RESOURCE_TRANSPORT_"))
                continue;
            const auto groupName = family(group);
            v["storesFamily"].insert(groupName);
            if (goods_family(groupName)) {
                n["storageCapacity"] += amount;
            }
            if (groupName == "passenger") {
                if (v["type"].contains("living")) {
                    n["residentCapacity"] += amount;
                    v["hasProperty"].insert("mbf:resident_capacity");
                } else {
                    n["passengerCapacity"] += amount;
                    v["hasProperty"].insert("mbf:passenger_capacity");
                }
            }
            const std::string role = tag.starts_with("storage_import")   ? "import"
                                     : tag.starts_with("storage_export") ? "export"
                                     : tag.starts_with("storage_demand") ? "demand"
                                     : tag.starts_with("storage_fuel")   ? "fuel"
                                     : tag.starts_with("storage_trash")  ? "waste"
                                                                         : "general";
            v["hasStorage"].insert(role);
            if (tag.find("special") != std::string::npos && !(fields >> resource))
                continue;
            stores.push_back({tag, groupName, lower(std::move(resource))});
        }
    }
    // The recipe can follow its store. Resolve generic stores after the complete design is available.
    const std::string_view type = first(f, "type");
    const bool recipe = type == "factory" || type.starts_with("mine_") || type == "farm" ||
                        type == "powerplant" || type == "heating_plant";
    for (const auto& store : stores) {
        const auto& tag = store.tag;
        const auto& group = store.group;
        if (!store.resource.empty()) {
            v["stores"].insert(store.resource);
            continue;
        }
        if (tag == "storage_fuel") {
            v["stores"].insert(group == "covered" ? "plants" : "fuel");
            continue;
        }
        if (tag != "storage" && tag != "storage_import" && tag != "storage_export")
            continue;
        // Generic store restrictions at 12FF1E..13018C. Water stores use both water components.
        for (auto id : family_resources(group)) {
            if (recipe && group != "water" && group != "sewage" && group != "waste") {
                if ((tag == "storage_export" || !v["consumes"].contains(id)) &&
                    (tag == "storage_import" || !v["produces"].contains(id)))
                    continue;
            } else if (id == "asphalt" ||
                       (type == "construction_office_rail" &&
                        (id == "wood" || id == "yellowcake" || id == "aluminium" || id == "waste_plastic")))
                continue;
            v["stores"].emplace(id);
        }
    }
    for (const std::string key : {"produces", "consumes"}) {
        const auto opposite = key == "produces" ? "storage_import" : "storage_export";
        for (const auto& resource : v[key]) {
            Names special, generic;
            for (const auto& store : stores) {
                if (store.tag.starts_with(opposite))
                    continue;
                if (store.resource == resource)
                    special.insert(store.group);
                else if (store.resource.empty() && resource_in_family(resource, store.group))
                    generic.insert(store.group);
            }
            const auto& matches = special.empty() ? generic : special;
            std::string_view resolved;
            if (!matches.empty()) {
                v[key + "Family"].insert(matches.begin(), matches.end());
                if (matches.size() == 1)
                    resolved = *matches.begin();
            } else if (const auto fallback = resource_family(resource); !fallback.empty()) {
                v[key + "Family"].emplace(fallback);
                resolved = fallback;
            }
            // A recipe result identifies the direction and resource but not the store.
            for (std::size_t i = 0; i < f.coefficients.size(); ++i) {
                if ((i == 0) != (key == "produces"))
                    continue;
                auto row = f.coefficients[i].find(resource);
                if (row != f.coefficients[i].end())
                    row->second.family = resolved;
            }
        }
    }
    design_capabilities(f, tags);
    return f;
}
} // namespace mbf
