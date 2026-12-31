#include "connection_orders.hpp"
#include "inventory_events.hpp"
#include "resource_requests.hpp"
#include <algorithm>
#include <charconv>
#include <map>
#include <mutex>
#include <set>
#include <stdexcept>

namespace mbf::connections {
namespace {
using grid::maximum_orders;
constexpr std::string_view magic = "MBFL1 ";
// Do not call the grid with this lock. grid::clear() also clears this store.
std::mutex guard;
// Each list is in queue order. It is never empty.
std::map<grid::Site, std::vector<grid::Installation>> store;
uint64_t generation{};
void check(bool valid) {
    if (!valid)
        throw std::invalid_argument("Invalid connection orders");
}
bool known(std::string_view module) {
    for (const auto& type : ports::types)
        if (module == type.id)
            return true;
    return false;
}
// Call with the lock.
grid::Installation* find(const grid::Installation& ticket) {
    const auto it = store.find(ticket.site);
    if (it == store.end())
        return nullptr;
    const auto found = std::find(it->second.begin(), it->second.end(), ticket);
    return found == it->second.end() ? nullptr : &*found;
}
} // namespace
grid::Recipe default_cost(unsigned type) {
    const auto& cost = ports::defaultCosts.at(type);
    grid::Recipe recipe{cost.days, {}};
    for (const auto& [name, tonnes] :
         {std::pair{"steel", cost.steel}, std::pair{"concrete", cost.concrete},
          std::pair{"mcomponents", cost.mcomponents}, std::pair{"ecomponents", cost.ecomponents}})
        if (tonnes > 0)
            recipe.materials.push_back({name, tonnes});
    return recipe;
}
grid::Recipe parse_cost(std::string_view text) {
    return text == "free" ? grid::Recipe{} : grid::parse_recipe(text);
}
grid::Recipe setting_cost(std::string_view text) {
    auto recipe = parse_cost(text);
    resources::request(recipe);
    return recipe;
}
grid::Recipe resolve_cost(unsigned type, const std::optional<grid::Recipe>& fileType,
                          const std::optional<grid::Recipe>& fileDefault,
                          const std::optional<grid::Recipe>& setting) {
    if (fileType)
        return *fileType;
    if (fileDefault)
        return *fileDefault;
    return setting ? *setting : default_cost(type);
}
bool add(grid::Installation ticket) {
    return add_all({std::move(ticket)});
}
bool add_all(std::vector<grid::Installation> tickets) {
    if (!grid::usable() || tickets.empty())
        return false;
    const auto& site = tickets.front().site;
    if (grid::servicing(site))
        return false;
    std::set<std::string> spots;
    for (const auto& ticket : tickets)
        if (ticket.site != site || ticket.spot.empty() || ticket.recipe.days <= 0 ||
            resources::has_unknown(ticket.recipe) || !spots.insert(ticket.spot).second)
            return false;
    std::lock_guard lock(guard);
    size_t used{};
    for (const auto& entry : store)
        used += entry.second.size();
    if (!grid::room_for_orders(used, tickets.size()))
        return false;
    const auto found = store.find(site);
    if (found != store.end())
        for (const auto& other : found->second)
            if (spots.contains(other.spot))
                return false;
    for (auto& ticket : tickets) {
        ticket.phase = grid::InstallPhase::queued;
        ticket.generation = ++generation;
        ticket.rank = grid::next_rank();
    }
    auto& queue = store[site];
    const auto start = queue.size();
    queue.insert(queue.end(), std::make_move_iterator(tickets.begin()),
                 std::make_move_iterator(tickets.end()));
    for (auto i = start; i < queue.size(); ++i)
        signals::order(queue[i], MBF_EVENT_ORDER_QUEUED, i + 1 == queue.size());
    return true;
}
std::unique_ptr<grid::Installation> order(const grid::Site& site) {
    if (!grid::usable())
        return {};
    std::lock_guard lock(guard);
    const auto it = store.find(site);
    return it == store.end() ? nullptr : std::make_unique<grid::Installation>(it->second.front());
}
std::vector<grid::Installation> queued(const grid::Site& site) {
    std::lock_guard lock(guard);
    const auto it = store.find(site);
    return it == store.end() ? std::vector<grid::Installation>{} : it->second;
}
std::size_t queue_size(const grid::Site& site) {
    std::lock_guard lock(guard);
    const auto it = store.find(site);
    return it == store.end() ? 0 : it->second.size();
}
void clear() noexcept {
    std::lock_guard lock(guard);
    store.clear();
}
bool cancel(const grid::Site& site, uint64_t wanted, bool connection) {
    if (!grid::usable())
        return false;
    if (!connection)
        return grid::cancel(site, wanted);
    std::lock_guard lock(guard);
    const auto it = store.find(site);
    if (it == store.end())
        return false;
    const auto removed = std::erase_if(it->second, [&](const grid::Installation& t) {
        if (t.generation != wanted || t.phase != grid::InstallPhase::queued)
            return false;
        signals::order(t, MBF_EVENT_ORDER_CANCELLED);
        return true;
    });
    if (it->second.empty())
        store.erase(it);
    return removed != 0;
}
std::unique_ptr<grid::Installation> installation(const grid::Site& site) {
    auto module = grid::installation(site);
    auto connection = order(site);
    if (!module || (connection && grid::before(*connection, *module)))
        return connection;
    return module;
}
std::vector<grid::Installation> installations() {
    if (!grid::usable())
        return {};
    std::map<grid::Site, std::pair<grid::Installation, bool>> heads;
    for (auto& head : grid::heads()) {
        const auto site = head.first.site;
        heads.emplace(site, std::move(head));
    }
    {
        std::lock_guard lock(guard);
        for (const auto& [site, rows] : store) {
            const auto it = heads.find(site);
            if (it == heads.end())
                heads.emplace(site, std::pair{rows.front(), false});
            else if (grid::before(rows.front(), it->second.first))
                it->second = {rows.front(), false};
        }
    }
    std::vector<grid::Installation> result;
    result.reserve(heads.size());
    for (auto& [site, head] : heads)
        if (!head.second)
            result.push_back(std::move(head.first));
    return result;
}
bool transition(const grid::Installation& ticket, grid::InstallPhase phase) {
    using grid::InstallPhase;
    if (ticket.spot.empty())
        return grid::transition(ticket, phase);
    if (!grid::usable())
        return false;
    // Read the grid head first. Do not call the grid with the lock.
    const auto module = grid::installation(ticket.site);
    std::lock_guard lock(guard);
    auto* found = find(ticket);
    if (!found || !((ticket.phase == InstallPhase::queued && phase == InstallPhase::active) ||
                    (ticket.phase == InstallPhase::active && phase == InstallPhase::complete)))
        return false;
    // Only the head can start.
    if (phase == InstallPhase::active &&
        (found != &store.at(ticket.site).front() || (module && grid::before(*module, ticket))))
        return false;
    found->phase = phase;
    if (phase == InstallPhase::active)
        signals::order(ticket, MBF_EVENT_ORDER_STARTED);
    return true;
}
bool abandon(const grid::Installation& ticket, bool writing) {
    if (ticket.spot.empty())
        return grid::abandon(ticket);
    std::lock_guard lock(guard);
    const auto it = store.find(ticket.site);
    if (it == store.end() || !std::erase(it->second, ticket))
        return false;
    if (it->second.empty())
        store.erase(it);
    if (!writing)
        signals::order(ticket, MBF_EVENT_ORDER_FAILED);
    return true;
}
std::string encode(const grid::Anchors& live, const grid::Others& others,
                   const std::map<std::string, std::string>& saved) {
    const auto modules = grid::orders_of_all();
    std::lock_guard lock(guard);
    std::string rows;
    size_t count{};
    for (const auto& [site, orders] : store)
        for (const auto& t : orders) {
            const auto active = live.find(site);
            const auto other = others.find(t.anchor);
            if (!((active != live.end() && active->second == t.anchor) ||
                  (other != others.end() && other->second == site)))
                continue;
            check(t.anchor.find('\n') == std::string::npos);
            const auto earlier = std::count_if(modules.begin(), modules.end(), [&](const auto& module) {
                return module.site == site && grid::before(module, t);
            });
            rows += std::to_string(static_cast<unsigned>(t.phase)) + " " + std::to_string(t.slot) + " " +
                    std::to_string(t.type) + " " + t.module + " " + t.spot + " " +
                    grid::encode_recipe(t.recipe) + " " + std::to_string(earlier) + " " +
                    (saved.empty() ? t.anchor : saved.at(t.anchor)) + "\n";
            check(grid::room_for_orders(count, 1));
            ++count;
        }
    return count ? std::string(magic) + std::to_string(count) + "\n" + rows : std::string{};
}
std::vector<grid::Installation> decode(std::string_view& payload) {
    std::vector<grid::Installation> rows;
    if (!payload.starts_with(magic))
        return rows;
    auto rest = payload.substr(magic.size());
    const auto field = [&](char separator) {
        const auto n = rest.find(separator);
        check(n != std::string_view::npos && n > 0 && n <= 512);
        const auto value = rest.substr(0, n);
        rest.remove_prefix(n + 1);
        return value;
    };
    const auto number = [&](char separator) {
        const auto token = field(separator);
        unsigned value{};
        const auto* end = token.data() + token.size();
        const auto r = std::from_chars(token.data(), end, value);
        check(r.ec == std::errc{} && r.ptr == end);
        return value;
    };
    const auto count = number('\n');
    check(count && count <= maximum_orders);
    for (unsigned i = 0; i < count; ++i) {
        const auto phase = number(' '), slot = number(' '), type = number(' ');
        check(phase <= 2 && slot < 4096);
        const std::string module(field(' ')), spot(field(' '));
        check(known(module) && spot.size() <= 64);
        auto recipe = grid::parse_recipe(field(' '));
        const auto earlier = number(' ');
        check(earlier <= maximum_orders);
        const auto anchor = field('\n');
        rows.push_back({{},
                        std::string(anchor),
                        slot,
                        static_cast<grid::InstallPhase>(phase),
                        0,
                        type,
                        module,
                        std::move(recipe),
                        spot,
                        earlier});
    }
    payload = rest;
    return rows;
}
std::vector<std::string> restore(std::vector<grid::Installation> rows, const grid::Anchors& live,
                                 const grid::Others& others,
                                 const std::function<bool(const grid::Installation&)>& canStart) {
    std::map<std::string_view, const grid::Site*> sites;
    for (const auto& [site, anchor] : live)
        sites.emplace(anchor, &site);
    for (const auto& [anchor, site] : others)
        sites.emplace(anchor, &site);
    std::vector<std::string> dropped;
    std::map<grid::Site, std::vector<grid::Installation>> accepted;
    for (auto& t : rows) {
        const auto found = sites.find(t.anchor);
        const char* why{};
        if (found == sites.end())
            why = "no matching building";
        else {
            t.site = *found->second;
            const auto& list = accepted[t.site];
            const auto started = [](const grid::Installation& other) {
                return other.phase != grid::InstallPhase::queued;
            };
            const auto module = grid::installation(t.site);
            if (t.phase != grid::InstallPhase::queued &&
                ((module && started(*module)) || std::any_of(list.begin(), list.end(), started)))
                why = "the building has a started order";
            else if (t.phase == grid::InstallPhase::queued && !canStart(t))
                why = "the queued order cannot start";
            else if (std::any_of(list.begin(), list.end(),
                                 [&](const auto& other) { return other.spot == t.spot; }))
                why = "the spot has an earlier order";
        }
        if (why)
            dropped.push_back("MBF connection order dropped, " + std::string(why) + ". module=" + t.module +
                              " spot=" + t.spot + " anchor=" + t.anchor.substr(0, 256));
        else
            accepted[t.site].push_back(std::move(t));
    }
    std::erase_if(accepted, [](const auto& entry) { return entry.second.empty(); });
    // Give the queue order of the two stores again.
    for (auto& [site, list] : accepted) {
        std::vector<uint64_t> earlier;
        for (const auto& t : list)
            earlier.push_back(t.rank);
        const auto ranks = grid::merge_ranks(site, earlier);
        for (size_t i = 0; i < list.size(); ++i)
            list[i].rank = ranks[i];
        std::stable_sort(list.begin(), list.end(), grid::before);
    }
    std::lock_guard lock(guard);
    for (auto& [site, list] : accepted)
        for (auto& t : list)
            t.generation = ++generation;
    store.swap(accepted);
    return dropped;
}
} // namespace mbf::connections
