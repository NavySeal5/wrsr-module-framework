#include "definitions.hpp"
#include "builtin_properties.hpp"
#include "jsonc_reader.hpp"
#include "waste_names.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <iterator>
#include <limits>
#include <optional>
#include <utility>

namespace mbf {
DefinitionError::DefinitionError(std::string_view source, std::size_t row, std::size_t col,
                                 std::string_view reason)
    : std::invalid_argument(std::string(source) + ":" + std::to_string(row) + ":" + std::to_string(col) +
                            ": " + std::string(reason)),
      file(source), line(row), column(col) {}

namespace {
constexpr auto maximum = std::numeric_limits<std::uint32_t>::max();

using jsonc::Reader;

Requirement requirement(Reader& reader) {
    const auto start = reader.position();
    std::string message, property, equipment;
    double low = 0, high = 0;
    bool has_low = false, has_high = false, low_exact = true, high_exact = true;
    reader.object([&](const std::string& field, std::size_t key) {
        if (field == "message")
            message = reader.label();
        else if (field == "property")
            property = reader.id();
        else if (field == "equipment")
            equipment = reader.id();
        else if (field == "min") {
            low = reader.number(&low_exact);
            has_low = true;
        } else if (field == "max") {
            high = reader.number(&high_exact);
            has_high = true;
        } else
            reader.error_at(key, "Unknown requirement property");
    });
    if (message.empty() || property.empty() == equipment.empty() || (!has_low && !has_high))
        reader.error_at(start, "Supply a message, one property or equipment ID and at least one bound");
    if (has_low && has_high && low > high)
        reader.error_at(start, "Minimum exceeds maximum");
    if (!property.empty()) {
        constexpr auto largest = std::numeric_limits<double>::max();
        return {message, property_in(property, has_low ? low : -largest, has_high ? high : largest), true};
    }
    const auto quantity = [](double n) { return n >= 0 && n <= maximum && std::trunc(n) == n; };
    if (!low_exact || !high_exact || !quantity(low) || !quantity(high))
        reader.error_at(start, "Equipment bounds must be unsigned 32-bit integers");
    return {message, quantity_in(equipment, static_cast<std::uint32_t>(low),
                                 has_high ? static_cast<std::uint32_t>(high) : maximum)};
}

DataEffect effect(Reader& reader, std::string_view owner) {
    auto start = reader.position();
    DataEffect e;
    bool value = false;
    std::optional<std::size_t> electricity;
    reader.object([&](const std::string& field, std::size_t key) {
        if (field == "id")
            e.id = reader.id();
        else if (field == "property")
            e.property = reader.id();
        else if (field == "group")
            e.group = reader.id();
        else if (field == "value") {
            e.value = reader.number();
            value = true;
        } else if (field == "resource")
            e.filter.resource = reader.label();
        else if (field == "family")
            e.filter.family = reader.label();
        else if (field == "component")
            e.filter.component = reader.label();
        else if (field == "category")
            e.filter.category = reader.id();
        else if (field == "electricity") {
            const auto text = reader.label();
            if (text != "scale" && text != "keep")
                reader.error_at(key, "Electricity must be scale or keep");
            e.scales_electricity = text == "scale";
            electricity = key;
        } else
            reader.error_at(key, "Unknown effect field");
    });
    if (!value || e.id.empty() || e.id.substr(0, e.id.find(':')) != owner || e.property.empty() ||
        e.group.empty())
        reader.error_at(start, "Supply an owned effect ID, property, group and value");
    if (e.property == "mbf:storage_capacity")
        reader.error_at(start, "The game controls goods storage capacity. Remove this effect");
    if (!valid_filter(e.property, e.filter))
        reader.error_at(start, "Invalid filter for this property");
    if (e.property == "mbf:module_slots" &&
        (e.group != "mbf:flat" || e.value < 1 || e.value > 4096 || std::floor(e.value) != e.value))
        reader.error_at(start, "Supply a positive whole number of additional slots in mbf:flat");
    const bool production = e.property == "mbf:production_rate";
    if (!production && electricity)
        reader.error_at(*electricity, "Electricity applies to mbf:production_rate only");
    if (production && !electricity)
        reader.error_at(start, "Supply electricity: scale or keep");
    return e;
}
RepairRule repair_rule(Reader& reader) {
    const auto start = reader.position();
    RepairRule rule;
    bool input = false;
    reader.object([&](const std::string& field, std::size_t key) {
        if (field == "input") {
            const auto text = reader.label();
            if (text != "machine" && text != "building")
                reader.error_at(key, "Wear input must be machine or building");
            rule.source = text == "machine" ? WearSource::native : WearSource::building;
            input = true;
        } else if (field == "repairShare") {
            rule.share = reader.number();
            if (!(rule.share >= 0 && rule.share <= 1))
                reader.error_at(key, "Repair share must be from 0 to 1");
        } else
            reader.error_at(key, "Unknown wear field");
    });
    if (!input)
        reader.error_at(start, "Supply input: machine or building");
    return rule;
}
std::string removal_waste(Reader& reader) {
    const auto start = reader.position();
    std::string result;
    reader.object([&](const std::string& field, std::size_t key) {
        if (std::ranges::find(waste_types::names, field) == std::end(waste_types::names))
            reader.error_at(key, "Unknown waste resource");
        const auto mass = reader.number();
        if (mass < std::numeric_limits<float>::min() || mass > std::numeric_limits<float>::max())
            reader.error_at(key, "Expected a positive waste mass in tonnes");
        // Use the same locale-independent format as the INI reader.
        char buffer[32];
        const auto converted = std::to_chars(buffer, std::end(buffer), static_cast<float>(mass));
        if (converted.ec != std::errc{})
            reader.error_at(key, "Cannot encode waste mass");
        if (!result.empty())
            result += ',';
        result += field + ':';
        result.append(buffer, converted.ptr);
    });
    if (result.empty())
        reader.error_at(start, "Empty removal waste");
    return result;
}

void definition(Reader& reader, std::string_view owner, Catalog& result) {
    const auto start = reader.position();
    std::string id, category;
    std::uint32_t slots = 0;
    Rules rules;
    reader.object([&](const std::string& field, std::size_t key) {
        if (field == "id") {
            id = reader.id();
            if (std::string_view(id).substr(0, id.find(':')) != owner)
                reader.error_at(key, "Equipment belongs to another namespace");
            if (result.find(id))
                reader.error_at(key, "Duplicate equipment ID");
        } else if (field == "category")
            category = reader.id();
        else if (field == "slots")
            slots = reader.count();
        else if (field == "behaviours") {
            Names bindings;
            reader.array([&] {
                BehaviourBinding b;
                reader.object([&](const std::string& name, std::size_t at) {
                    if (name == "id")
                        b.id = reader.id();
                    else if (name == "binding")
                        b.binding = reader.label();
                    else if (name == "schedule") {
                        reader.object([&](const std::string& unit, std::size_t pos) {
                            if (b.schedule)
                                reader.error_at(pos, "Supply one behaviour schedule");
                            if (unit == "ticks")
                                b.schedule = MbfUpdateSchedule{MBF_UPDATE_TICKS, reader.count(), 0};
                            else if (unit == "minutes")
                                b.schedule = MbfUpdateSchedule{MBF_UPDATE_MINUTES, reader.count(), 0};
                            else if (unit == "eventsOnly" && reader.boolean())
                                b.schedule = MbfUpdateSchedule{MBF_UPDATE_EVENTS_ONLY, 0, 0};
                            else
                                reader.error_at(pos, "Invalid behaviour schedule");
                        });
                        if (!b.schedule)
                            reader.error_at(at, "Empty behaviour schedule");
                    } else if (name == "parameters")
                        reader.object([&](const std::string& parameter, std::size_t pos) {
                            if (parameter.empty() || parameter.size() > 127 ||
                                parameter.find('\0') != std::string::npos)
                                reader.error_at(pos, "Invalid behaviour parameter");
                            if (reader.at_string()) {
                                auto value = reader.string();
                                if (value.find('\0') != std::string::npos)
                                    reader.error_at(pos, "Invalid string parameter");
                                b.parameters.emplace(parameter, std::move(value));
                            } else if (reader.at('t') || reader.at('f'))
                                b.parameters.emplace(parameter, reader.boolean());
                            else
                                b.parameters.emplace(parameter, reader.number());
                        });
                    else
                        reader.error_at(at, "Unknown behaviour property");
                });
                if (b.id.empty() || b.binding.empty() || b.binding.size() > 63 ||
                    b.binding.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789._-") !=
                        std::string::npos ||
                    !bindings.insert(b.binding).second)
                    reader.error_at(key, "Supply a behaviour ID and unique local binding");
                rules.behaviours.push_back(std::move(b));
            });
            if (bindings.empty())
                reader.error_at(key, "Empty behaviours");
        } else if (field == "effects") {
            reader.array([&] { rules.effects.push_back(effect(reader, owner)); });
            if (rules.effects.empty())
                reader.error_at(key, "Empty effects");
        } else if (field == "limit")
            rules.limit = reader.count();
        else if (field == "name")
            rules.display_name = reader.label();
        else if (field == "subgroup")
            rules.subgroup = reader.label();
        else if (field == "removalWaste")
            rules.removal_waste = removal_waste(reader);
        else if (field == "wear")
            rules.repair = repair_rule(reader);
        else if (field == "exclusiveGroup")
            rules.exclusive_group = reader.id();
        else if (field == "excludes") {
            reader.array([&] {
                const auto at = reader.position();
                if (!rules.excludes.insert(reader.id()).second)
                    reader.error_at(at, "Duplicate exclusion");
            });
        } else if (field == "installation" || field == "operation") {
            auto& target = field == "installation" ? rules.installation : rules.operation;
            reader.array([&] { target.push_back(requirement(reader)); });
        } else
            reader.error_at(key, "Unknown equipment property");
    });
    if (id.empty() || category.empty() || !slots)
        reader.error_at(start, "Equipment requires id, category and slots");
    if (!result.add({sizeof(MbfEquipment), id.c_str(), category.c_str(), slots}, std::move(rules)))
        reader.error_at(start, "Cannot register this equipment");
}
} // namespace

Catalog read_definitions(std::string_view file, std::string_view utf8, std::string_view owner,
                         const Catalog& existing) {
    Reader reader(file, utf8);
    reader.skip();
    const auto start = reader.position();
    Catalog next = existing;
    bool version = false;
    reader.object([&](const std::string& field, std::size_t key) {
        if (field == "$schema") {
            (void)reader.label();
        } else if (field == "version") {
            if (reader.count() != 1)
                reader.error_at(key, "Unsupported equipment version");
            version = true;
        } else if (field == "equipment") {
            reader.array([&] { definition(reader, owner, next); });
        } else
            reader.error_at(key, "Unknown package property");
    });
    reader.end();
    if (!version || next.definitions().size() == existing.definitions().size())
        reader.error_at(start, "Supply version 1 and at least one equipment definition");
    Names ids;
    for (const auto& [id, d] : next.definitions())
        for (const auto& e : d.rules.effects)
            if (!ids.insert(e.id).second)
                reader.error_at(start, "Duplicate modifier ID");
    return next;
}
} // namespace mbf
