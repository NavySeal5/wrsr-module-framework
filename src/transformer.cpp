#include "transformer.hpp"
#include "bill_reader.hpp"
#include <algorithm>
#include <iterator>
#include <map>
#include <set>
namespace mbf::transformer {
bool workshop_asset(std::string_view asset) noexcept {
    const auto slash = asset.find('/');
    if (!slash || slash == asset.npos || asset.size() > 63 ||
        asset.substr(0, slash).find_first_not_of("0123456789") != asset.npos)
        return false;
    auto folder = asset.substr(slash + 1);
    return !folder.empty() && folder.front() != '.' && folder.back() != '.' && folder.back() != ' ' &&
           folder.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_.- ") ==
               folder.npos;
}
namespace {
using jsonc::Reader;
Point triple(Reader& r) {
    std::array<float, 3> a{};
    size_t i = 0;
    r.array([&] {
        if (i == a.size())
            r.fail("Expected three local coordinates");
        const auto n = r.number();
        if (std::abs(n) > std::numeric_limits<float>::max())
            r.fail("Coordinate exceeds native float range");
        a[i++] = static_cast<float>(n);
    });
    if (i != a.size())
        r.fail("Expected three local coordinates");
    return {a[0], a[1], a[2]};
}
// A power connection has 'voltage'. A general connection has 'accepts'.
Spot spot(Reader& r, bool general) {
    Spot s;
    std::uint32_t mask = 0;
    bool position = false, direction = false;
    r.object([&](const std::string& key, size_t at) {
        if (key == "id") {
            s.id = r.label();
            if (s.id.size() > 64 ||
                s.id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-") !=
                    s.id.npos)
                r.error_at(at, "Invalid connection ID");
        } else if (!general && key == "voltage") {
            auto name = r.string();
            if (name == "MV")
                mask = static_cast<std::uint32_t>(Access::mv);
            else if (name == "HV")
                mask = static_cast<std::uint32_t>(Access::hv);
            else if (name == "ANY")
                mask = static_cast<std::uint32_t>(Access::shared);
            else
                r.error_at(at, "Expected MV, HV or ANY");
        } else if (general && key == "accepts") {
            r.array([&] {
                const auto start = r.position();
                const auto name = r.string();
                unsigned type = 0;
                while (type < typeCount && types[type].name != name)
                    ++type;
                if (type == typeCount)
                    r.error_at(start, "Unknown connection type");
                const auto bit = static_cast<std::uint32_t>(only(type));
                if (mask & bit)
                    r.error_at(start, "Duplicate connection type");
                mask |= bit;
            });
            if (!mask)
                r.error_at(at, "Supply at least one connection type");
        } else if (key == "position") {
            s.position = triple(r);
            position = true;
        } else if (key == "directionPoint") {
            s.direction = triple(r);
            direction = true;
        } else if (key == "mvAttachmentPoints" || key == "hvAttachmentPoints") {
            unsigned v = key == "mvAttachmentPoints" ? 0 : 1;
            const size_t count = v ? 12 : 6;
            auto& points = s.contacts[v];
            r.array([&] {
                if (points.size() == count)
                    r.fail("Too many wire attachment points");
                points.push_back(triple(r));
            });
            if (points.size() != count)
                r.error_at(at, v ? "Expected 12 HV points" : "Expected 6 MV points");
        } else
            r.error_at(at, "Unknown connection field");
    });
    s.accepts = static_cast<Access>(mask);
    if (!position || !direction || s.id.empty() || !mask)
        r.fail(general ? "Supply id, accepts, position and directionPoint"
                       : "Supply id, voltage, position and directionPoint");
    if (s.position.x == s.direction.x && s.position.z == s.direction.z)
        r.fail("Direction must differ from position in X or Z");
    for (unsigned v : {0U, 1U})
        if (!has(s.accepts, v) && !s.contacts[v].empty())
            r.fail("Attachment points do not match voltage");
    return s;
}
// "FREE" or a bill object.
grid::Recipe cost(Reader& r) {
    if (!r.at_string())
        return jsonc::bill(r);
    const auto at = r.position();
    if (r.string() != "FREE")
        r.error_at(at, "Expected FREE or a bill");
    return {};
}
} // namespace
Building mirrored(Building building) {
    for (auto& spot : building.spots) {
        spot.position.z = -spot.position.z;
        spot.direction.z = -spot.direction.z;
        for (auto& points : spot.contacts)
            for (auto& point : points)
                point.z = -point.z;
    }
    return building;
}
Building read_building(std::string_view file, std::string_view text) {
    Reader r(file, text);
    r.skip();
    Building b;
    std::vector<Spot> general;
    Names names;
    std::map<std::pair<double, double>, std::vector<std::pair<Point, bool>>> buckets;
    const auto add = [&](std::vector<Spot>& out, bool isGeneral) {
        r.array([&] {
            const auto start = r.position();
            auto s = spot(r, isGeneral);
            if (!names.insert(s.id).second)
                r.error_at(start, "Duplicate connection ID");
            // Live recognition has a 5 cm tolerance on each axis. Height counts only if both spots keep it.
            const auto p = s.position;
            const bool keeps = keeps_height(s.accepts);
            auto x = std::floor(double(p.x) * 5), z = std::floor(double(p.z) * 5);
            for (int dx = -1; dx <= 1; ++dx)
                for (int dz = -1; dz <= 1; ++dz) {
                    auto it = buckets.find({x + dx, z + dz});
                    if (it == buckets.end())
                        continue;
                    for (const auto& [other, otherKeeps] : it->second) {
                        const auto dy = keeps && otherKeeps ? double(other.y) - p.y : 0.0;
                        if (std::hypot(double(other.x) - p.x, dy, double(other.z) - p.z) < 0.15)
                            r.error_at(start, "Separate connection positions by at least 0.15 m");
                    }
                }
            buckets[{x, z}].emplace_back(p, keeps);
            out.push_back(std::move(s));
        });
    };
    // A spot can follow the costs. Check the accepted types at the end.
    std::array<size_t, typeCount> costAt{};
    r.object([&](const std::string& key, size_t at) {
        if (key == "$schema")
            r.label();
        else if (key == "format") {
            if (r.count() != 1)
                r.error_at(at, "Unsupported building format");
        } else if (key == "moduleSlots") {
            b.moduleSlots = r.count();
            if (b.moduleSlots > 128)
                r.error_at(at, "The module grid supports 1 to 128 slots per group");
        } else if (key == "powerConnections")
            add(b.spots, false);
        else if (key == "connections")
            add(general, true);
        else if (key == "connectionCosts") {
            r.object([&](const std::string& name, size_t start) {
                if (name == "DEFAULT") {
                    b.defaultCost = cost(r);
                    return;
                }
                unsigned type = 0;
                while (type < typeCount && types[type].name != name)
                    ++type;
                if (type == typeCount)
                    r.error_at(start, "Unknown connection cost key");
                costAt[type] = start;
                b.typeCosts[type] = cost(r);
            });
        } else
            r.error_at(at, "Unknown building field");
    });
    r.end();
    // Power connections are first, independent of the key order in the file.
    std::move(general.begin(), general.end(), std::back_inserter(b.spots));
    if (b.spots.empty())
        r.fail("Supply at least one connection");
    for (unsigned type = 0; type < typeCount; ++type)
        if (b.typeCosts[type] &&
            std::none_of(b.spots.begin(), b.spots.end(), [&](const Spot& s) { return has(s.accepts, type); }))
            r.error_at(costAt[type], "No spot accepts this connection type");
    if (!b.moduleSlots)
        b.moduleSlots = static_cast<unsigned>(std::min<size_t>(128, b.spots.size()));
    return b;
}
} // namespace mbf::transformer
