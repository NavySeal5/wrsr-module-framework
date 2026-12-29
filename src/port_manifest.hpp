#pragma once

#include "grid.hpp"
#include "transformer.hpp"
#include <bit>
#include <map>
#include <stdexcept>

namespace mbf::transformer {
// Spot indices are local to the current definition. Orders refer to the ID.
inline std::vector<Waiting> waiting(const std::vector<grid::Installation>& orders,
                                    const Building& definition) {
    std::vector<Waiting> out;
    for (const auto& order : orders) {
        Waiting w{order.slot, none, 0};
        while (w.type < typeCount && order.module != types[w.type].id)
            ++w.type;
        for (unsigned p = 0; p < definition.spots.size(); ++p)
            if (definition.spots[p].id == order.spot)
                w.spot = p;
        out.push_back(w);
    }
    return out;
}

// The game saves port indices, geometry and network links. MBF saves the binding to the spot.
// Compare the entire canonical record before permitting changes. Never rebuild a missing port.
class PortManifest {
  public:
    void add(std::string_view anchor, const Building& definition, const Slots& ports,
             const std::vector<grid::Installation>& orders) {
        if (!ports.valid() || ports.profile.size() != definition.spots.size() ||
            ports.limit != definition.moduleSlots ||
            orders.size() > ports.limit - (ports.size() - ports.base))
            throw std::invalid_argument("Invalid connection slots");
        const auto split = anchor.rfind('#');
        const std::string key(split == anchor.npos ? anchor : anchor.substr(split + 1));
        if (key.empty() || key.find('\n') != key.npos)
            throw std::invalid_argument("Invalid connection building ID");

        const auto queue = waiting(orders, definition);
        const auto after = project(ports, Layout::restore(ports), queue);
        if (std::find(after.cells.begin(), after.cells.end(), none) != after.cells.end())
            throw std::invalid_argument("Cannot reserve a saved connection spot");
        if (after.slots.size() == ports.base)
            return;
        auto [building, fresh] = rows.try_emplace(key);
        if (!fresh)
            throw std::invalid_argument("Duplicate connection building ID");
        const auto record = [&](unsigned p, unsigned t, std::string data) {
            const auto& spot = definition.spots.at(p);
            if (spot.id.empty() || !has(spot.accepts, t))
                throw std::invalid_argument("Invalid saved connection type");
            const auto& type = types[t];
            data += " " + std::string(type.id) + " " + std::to_string(type.kind) + " " +
                    std::to_string(type.input) + " " + std::to_string(type.output);
            point(data, spot.position);
            point(data, spot.direction);
            if (t < spot.contacts.size())
                for (const auto& contact : spot.contacts[t])
                    point(data, contact);
            if (!building->second.emplace(spot.id, std::move(data)).second)
                throw std::invalid_argument("Duplicate saved connection spot");
        };
        for (unsigned p = 0; p < ports.index.size(); ++p)
            if (ports.index[p] != none)
                record(p, ports.typeCode[p] - 1,
                       "port " + std::to_string(ports.index[p]) + (ports.occupied[p] ? " wired" : " free"));
        for (size_t i = 0; i < orders.size(); ++i)
            record(queue[i].spot, queue[i].type,
                   "order " + std::to_string(i) + " " +
                       std::to_string(static_cast<unsigned>(orders[i].phase)));
    }

    std::string encode() const {
        std::string data = "MBFP1\n";
        for (const auto& [key, spots] : rows)
            for (const auto& [id, row] : spots)
                data += std::to_string(key.size()) + " " + key + " " + id + " " + row + "\n";
        return data;
    }

    void verify(std::string_view saved) const {
        // Old saves have no manifest. The native checks and the order checks still apply.
        if (!saved.empty() && saved != encode())
            throw std::invalid_argument("Saved connection spots do not match the buildings or orders");
    }

  private:
    std::map<std::string, std::map<std::string, std::string>> rows;
    // Use the exact local coordinates, including the height before terrain adjustment.
    static void point(std::string& data, Point point) {
        for (float value : {point.x, point.y, point.z}) {
            if (!std::isfinite(value))
                throw std::invalid_argument("Invalid saved connection geometry");
            data += " " + std::to_string(std::bit_cast<uint32_t>(value == 0 ? 0.F : value));
        }
    }
};
} // namespace mbf::transformer
