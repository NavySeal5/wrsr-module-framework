#include "providers.hpp"
#include "effects.hpp"
#include "identifier.hpp"
#include "selectors.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <tuple>

namespace mbf::providers {
namespace {
constexpr uint32_t maxBytes = 65536;
constexpr uint32_t maxEntries = 256;
constexpr std::string_view magic = "MBFB1";

void require(bool ok) {
    if (!ok)
        throw std::invalid_argument("Invalid behaviour state");
}
bool name(const char* key) {
    return key && key[0] && strnlen(key, 128) < 128;
}
struct Value {
    uint32_t type{};
    double number{};
    int64_t integer{};
    std::string data;
    // Payload position in the installed module's current frame. Zero means unindexed.
    uint32_t offset{};
    MbfValue view() const {
        return {type, static_cast<uint32_t>(data.size()), number, integer, data.data()};
    }
    static Value copy(const MbfValue& input) {
        Value out;
        out.type = input.type;
        switch (input.type) {
        case MBF_VALUE_NUMBER:
            require(std::isfinite(input.number));
            out.number = input.number;
            break;
        case MBF_VALUE_BOOL:
            require(input.integer == 0 || input.integer == 1);
            [[fallthrough]];
        case MBF_VALUE_INTEGER:
            out.integer = input.integer;
            break;
        case MBF_VALUE_STRING:
        case MBF_VALUE_BYTES:
            require(input.bytes <= maxBytes && (!input.bytes || input.data));
            if (input.bytes)
                out.data.assign(static_cast<const char*>(input.data), input.bytes);
            break;
        default:
            require(false);
        }
        return out;
    }
};
using Values = std::map<std::string, Value, std::less<>>;
// Time is relative to the snapshot. A load can start with a new tick count.
struct Timing {
    uint32_t mode{}, interval{};
    double accrued{}, remaining{};
};
struct State {
    uint32_t version{};
    Timing timing;
    Values values;
};
using States = std::map<std::pair<std::string, std::string>, std::shared_ptr<State>>;
struct Bounds {
    double minimum, maximum;
    bool contains(double value) const noexcept {
        return value >= minimum && value <= maximum;
    }
};
bool valid_schedule(const MbfUpdateSchedule& schedule) noexcept {
    return schedule.allowOverride <= 1 &&
           (schedule.mode == MBF_UPDATE_EVENTS_ONLY
                ? schedule.interval == 0
                : (schedule.mode == MBF_UPDATE_TICKS || schedule.mode == MBF_UPDATE_MINUTES) &&
                      schedule.interval > 0);
}
struct Definition {
    std::string selector;
    MbfBehaviourCallback call{};
    uint32_t version{};
    MbfUpdateSchedule schedule;
    Values defaults;
    Names required;
    std::map<std::string, Bounds, std::less<>> bounds;
    Values parameters(const BehaviourBinding& binding) const {
        require(!binding.schedule || (schedule.allowOverride && valid_schedule(*binding.schedule)));
        auto result = defaults;
        for (const auto& k : required)
            require(binding.parameters.contains(k));
        for (const auto& [key, v] : binding.parameters) {
            auto& out = result.at(key);
            if (auto* d = std::get_if<double>(&v)) {
                require(out.type == MBF_VALUE_NUMBER && std::isfinite(*d));
                if (auto limit = bounds.find(key); limit != bounds.end())
                    require(limit->second.contains(*d));
                out.number = *d;
            } else if (auto* b = std::get_if<bool>(&v)) {
                require(out.type == MBF_VALUE_BOOL);
                out.integer = *b;
            } else {
                require(out.type == MBF_VALUE_STRING);
                out.data = std::get<std::string>(v);
                require(out.data.size() <= maxBytes);
            }
        }
        return result;
    }
};
struct Provider {
    std::string consumer, selector;
    decltype(MbfPropertyProvider::apply) apply{};
    decltype(MbfPropertyProvider::base) base{};
};
std::map<std::string, Definition, std::less<>> behaviours;
std::map<std::string, std::vector<Provider>, std::less<>> providersByProperty;
std::map<std::string, MbfFormatEffect, std::less<>> formatters;
thread_local bool busy{};
struct Lock {
    bool previous = busy;
    Lock() {
        busy = true;
    }
    ~Lock() {
        busy = previous;
    }
};
uint32_t addBoundedBehaviour(const MbfBehaviour* spec, uint32_t count,
                             const MbfParameterBounds* bounds) noexcept {
    if (busy || !spec || spec->structSize != sizeof(*spec) || !spec->callback || !spec->stateVersion ||
        !valid_schedule(spec->schedule) || identifier(spec->id).empty() ||
        (spec->selector && identifier(spec->selector).empty()) || spec->parameterCount > maxEntries ||
        (spec->parameterCount && !spec->parameters) || count > spec->parameterCount || (count && !bounds))
        return MBF_INVALID;
    try {
        Definition def{spec->selector ? spec->selector : "", spec->callback, spec->stateVersion,
                       spec->schedule};
        for (uint32_t i = 0; i < spec->parameterCount; ++i) {
            const auto& p = spec->parameters[i];
            if (!name(p.name) || p.required > 1 || p.fallback.type > MBF_VALUE_STRING ||
                !def.defaults.emplace(p.name, Value::copy(p.fallback)).second)
                return MBF_INVALID;
            if (p.required)
                def.required.emplace(p.name);
        }
        for (uint32_t i = 0; i < count; ++i) {
            const auto& row = bounds[i];
            if (!name(row.name) || !std::isfinite(row.minimum) || !std::isfinite(row.maximum) ||
                row.minimum > row.maximum)
                return MBF_INVALID;
            const auto it = def.defaults.find(row.name);
            const Bounds limit{row.minimum, row.maximum};
            if (it == def.defaults.end() || it->second.type != MBF_VALUE_NUMBER ||
                !limit.contains(it->second.number) || !def.bounds.emplace(it->first, limit).second)
                return MBF_INVALID;
        }
        return behaviours.emplace(spec->id, std::move(def)).second ? MBF_OK : MBF_DUPLICATE;
    } catch (...) {
        return MBF_INVALID;
    }
}
uint32_t addBehaviour(const MbfBehaviour* spec) noexcept {
    return addBoundedBehaviour(spec, 0, nullptr);
}
uint32_t addProvider(const MbfPropertyProvider* spec) noexcept {
    if (busy || !spec || spec->structSize < sizeof(*spec) || !spec->apply ||
        identifier(spec->consumer).empty() || identifier(spec->property).empty() ||
        (spec->selector && identifier(spec->selector).empty()))
        return MBF_INVALID;
    // Framework properties have native adapters. Keep their explicit v2 claim contract.
    if (identifier(spec->property).starts_with("mbf:"))
        return MBF_DENIED;
    try {
        auto& list = providersByProperty[spec->property];
        for (const auto& p : list)
            if (p.consumer == spec->consumer)
                return MBF_DUPLICATE;
        list.push_back({spec->consumer, spec->selector ? spec->selector : "", spec->apply, spec->base});
        return MBF_OK;
    } catch (...) {
        return MBF_ERROR;
    }
}

uint32_t addFormatter(const char* property, MbfFormatEffect format) noexcept {
    const auto id = identifier(property);
    if (busy || id.empty() || !format)
        return MBF_INVALID;
    if (id.starts_with("mbf:"))
        return MBF_DENIED;
    try {
        return formatters.emplace(property, format).second ? MBF_OK : MBF_DUPLICATE;
    } catch (...) {
        return MBF_ERROR;
    }
}

std::wstring display_text(std::string_view text) {
    if (text.empty() || text.find_first_not_of(' ') == std::string_view::npos ||
        std::any_of(text.begin(), text.end(), [](unsigned char c) { return c < 32 || c == 127; }))
        return {};
    const std::u8string bytes(text.begin(), text.end());
    const std::filesystem::path decoded(bytes);
    if (decoded.u8string() != bytes)
        return {};
    auto line = decoded.wstring();
    if (line.find_first_of(L"\u0085\u2028\u2029") != std::wstring::npos)
        return {};
    return line;
}

std::wstring format_change(const std::string& id, const MbfEffectResult& before,
                           const MbfEffectResult& after) {
    if (auto it = formatters.find(id); it != formatters.end()) {
        try {
            std::array<char, 256> buffer;
            buffer.fill(127);
            const auto oldValue = before, newValue = after;
            if (it->second(id.c_str(), &oldValue, &newValue, buffer.data(),
                           static_cast<uint32_t>(buffer.size())) == MBF_OK) {
                const auto n = strnlen(buffer.data(), buffer.size());
                if (n < buffer.size()) {
                    auto line = display_text({buffer.data(), n});
                    if (!line.empty())
                        return line;
                }
            }
        } catch (...) {
            // A formatter cannot prevent the default comparison.
        }
    }
    std::wostringstream out;
    out.imbue(std::locale::classic());
    out << std::wstring(id.begin(), id.end()) << L" " << std::setprecision(6) << before.value << L" to "
        << after.value;
    try {
        const auto unit = display_text(after.unit);
        if (!unit.empty())
            out << L" " << unit;
    } catch (...) {
        // Keep both numbers when a provider supplies an invalid unit.
    }
    return out.str();
}

struct Access {
    const Values& params;
    Values& state;
    // Stage a single same-size write without cloning a map. More complex edits
    // use a private copy. Neither path publishes anything during the callback.
    Values::value_type* field{};
    Value pending;
    std::optional<Values> draft;
    const Value* get(bool parameter, const char* key) const {
        const auto& values = parameter ? params : draft ? *draft : state;
        auto it = values.find(key);
        if (it == values.end())
            return nullptr;
        return &*it == field ? &pending : &it->second;
    }
    void set(const char* key, const MbfValue* input) {
        auto validated = input ? Value::copy(*input) : Value{};
        if (input && !draft) {
            const auto it = state.find(key);
            if (it != state.end() && (!field || field == &*it)) {
                const auto& old = it->second;
                if (old.offset && old.type == input->type &&
                    ((old.type != MBF_VALUE_STRING && old.type != MBF_VALUE_BYTES) ||
                     old.data.size() == input->bytes)) {
                    pending = std::move(validated);
                    pending.offset = old.offset;
                    field = &*it;
                    return;
                }
            }
        }
        if (!draft) {
            draft.emplace(state);
            if (field) {
                draft->at(field->first) = std::move(pending);
                field = nullptr;
            }
        }
        if (input)
            draft->insert_or_assign(key, std::move(validated));
        else
            draft->erase(key);
    }
    void patch(std::string& raw) {
        const auto at = pending.offset;
        const bool blob = pending.type == MBF_VALUE_STRING || pending.type == MBF_VALUE_BYTES;
        const auto size = blob ? pending.data.size() : sizeof(int64_t);
        require(at <= raw.size() && size <= raw.size() - at);
        if (blob)
            std::memcpy(raw.data() + at, pending.data.data(), size);
        else if (pending.type == MBF_VALUE_NUMBER)
            std::memcpy(raw.data() + at, &pending.number, sizeof(double));
        else
            std::memcpy(raw.data() + at, &pending.integer, sizeof(int64_t));
        field->second = std::move(pending);
    }
};
uint32_t read(void* opaque, uint32_t parameter, const char* key, MbfValue* result) noexcept {
    if (!opaque || !name(key) || !result || parameter > 1)
        return MBF_INVALID;
    const auto& access = *static_cast<Access*>(opaque);
    const auto* value = access.get(parameter != 0, key);
    if (!value)
        return MBF_NOT_FOUND;
    *result = value->view();
    return MBF_OK;
}
uint32_t write(void* opaque, const char* key, const MbfValue* value) noexcept {
    if (!opaque || !name(key))
        return MBF_INVALID;
    auto& access = *static_cast<Access*>(opaque);
    try {
        const auto& values = access.draft ? *access.draft : access.state;
        if (value && values.size() >= maxEntries && !values.contains(key))
            return MBF_NO_SPACE;
        access.set(key, value);
        return MBF_OK;
    } catch (...) {
        return MBF_INVALID;
    }
}

// The inventory already stores a length-prefixed byte string per installed module.
// This inner frame owns independent versions, including absent providers' entries.
struct Writer {
    std::string data{magic};
    template <class T> void put(T v) {
        data.append(reinterpret_cast<const char*>(&v), sizeof(T));
        require(data.size() <= maxBytes);
    }
    void text(std::string_view v) {
        require(v.size() <= maxBytes);
        put(static_cast<uint32_t>(v.size()));
        data.append(v);
        require(data.size() <= maxBytes);
    }
    std::string encode(const States& states) {
        require(states.size() <= maxEntries);
        put(static_cast<uint32_t>(states.size()));
        // Publish offsets only after the whole frame passes its size checks.
        std::vector<std::pair<Value*, uint32_t>> offsets;
        for (const auto& [key, entry] : states) {
            auto& state = *entry;
            text(key.first);
            text(key.second);
            put(state.version);
            put(state.timing.mode);
            put(state.timing.interval);
            put(state.timing.accrued);
            put(state.timing.remaining);
            put(static_cast<uint32_t>(state.values.size()));
            for (auto& [k, v] : state.values) {
                text(k);
                put(v.type);
                const auto prefix = v.type == MBF_VALUE_STRING || v.type == MBF_VALUE_BYTES ? 4u : 0u;
                offsets.emplace_back(&v, static_cast<uint32_t>(data.size()) + prefix);
                if (v.type == MBF_VALUE_NUMBER)
                    put(v.number);
                else if (v.type == MBF_VALUE_STRING || v.type == MBF_VALUE_BYTES)
                    text(v.data);
                else
                    put(v.integer);
            }
        }
        for (const auto& [value, offset] : offsets)
            value->offset = offset;
        return std::move(data);
    }
};
struct Reader {
    std::string_view input;
    template <class T> T get() {
        require(input.size() >= sizeof(T));
        T v;
        std::memcpy(&v, input.data(), sizeof(T));
        input.remove_prefix(sizeof(T));
        return v;
    }
    std::string text(bool key = true) {
        const auto n = get<uint32_t>();
        require(n <= input.size());
        auto v = input.substr(0, n);
        input.remove_prefix(n);
        if (key)
            require(n && n < 128 && v.find('\0') == std::string_view::npos);
        return std::string(v);
    }
    States decode() {
        States states;
        if (input.empty())
            return states;
        require(input.size() <= maxBytes && input.starts_with(magic));
        const auto frameSize = input.size();
        input.remove_prefix(magic.size());
        auto count = get<uint32_t>();
        require(count <= maxEntries);
        for (uint32_t i = 0; i < count; ++i) {
            auto id = text();
            auto binding = text();
            auto [entry, added] = states.try_emplace(std::make_pair(id, binding));
            require(added);
            entry->second = std::make_shared<State>();
            auto& state = *entry->second;
            state.version = get<uint32_t>();
            state.timing = {get<uint32_t>(), get<uint32_t>(), get<double>(), get<double>()};
            const auto& t = state.timing;
            require(std::isfinite(t.accrued) && t.accrued >= 0 && std::isfinite(t.remaining) &&
                    t.remaining >= 0);
            if (t.mode == MBF_UPDATE_TICKS)
                require(t.interval && t.remaining <= t.interval && std::trunc(t.remaining) == t.remaining);
            else if (t.mode == MBF_UPDATE_MINUTES)
                require(t.interval && t.remaining <= t.interval / 1440. + 1e-8);
            else
                require(!t.mode && !t.interval && t.accrued == 0 && t.remaining == 0);
            auto items = get<uint32_t>();
            require(state.version && items <= maxEntries);
            for (uint32_t k = 0; k < items; ++k) {
                auto key = text();
                Value v;
                v.type = get<uint32_t>();
                if (v.type == MBF_VALUE_NUMBER)
                    v.number = get<double>();
                else if (v.type == MBF_VALUE_STRING || v.type == MBF_VALUE_BYTES)
                    v.data = text(false);
                else
                    v.integer = get<int64_t>();
                auto value = Value::copy(v.view());
                const auto bytes =
                    v.type == MBF_VALUE_STRING || v.type == MBF_VALUE_BYTES ? v.data.size() : sizeof(int64_t);
                value.offset = static_cast<uint32_t>(frameSize - input.size() - bytes);
                require(state.values.emplace(key, std::move(value)).second);
            }
        }
        require(input.empty());
        return states;
    }
};

struct Live {
    std::string module, id, binding;
    uint64_t serial{};
    MbfBehaviourCallback call{};
    uint32_t version{};
    Values params;
    std::shared_ptr<State> saved;
    MbfUpdateSchedule schedule;
    bool active{}, failed{};
    Deadline next;
    double last{}, credit{};
    bool periodic() const noexcept {
        return schedule.mode != MBF_UPDATE_EVENTS_ONLY;
    }
    void start(double date, Step step, bool fresh) {
        next = {};
        last = date;
        if (!periodic())
            return;
        const auto& t = saved->timing;
        const bool resume = fresh && t.mode == schedule.mode && t.interval == schedule.interval;
        if (resume)
            credit = t.accrued;
        if (schedule.mode == MBF_UPDATE_TICKS) {
            const uint64_t offset = resume && t.remaining > 0 ? static_cast<uint64_t>(t.remaining)
                                                              : 1 + step.phase % schedule.interval;
            next.tick = step.tick + offset;
        } else {
            // Fixed phases distribute the first deadline across a game-time period.
            constexpr uint64_t phases = 1024;
            const double offset = resume && t.remaining > 0
                                      ? t.remaining
                                      : schedule.interval / 1440. *
                                            static_cast<double>(1 + (step.phase * 633) % phases) / phases;
            next.date = date + offset;
        }
    }
    Timing timing(double date, uint64_t tick) const {
        Timing t{schedule.mode, schedule.interval, credit, 0};
        if (active) {
            t.accrued += std::max(0., date - last);
            if (schedule.mode == MBF_UPDATE_TICKS)
                t.remaining = static_cast<double>(next.tick > tick ? next.tick - tick : 0);
            else
                t.remaining = std::max(0., next.date - date);
        }
        return t;
    }
    bool advance(const MbfProviderSite& site, double date, uint64_t tick, States& all, std::string& raw) {
        if (date <= last || (tick < next.tick && date < next.date))
            return true;
        if (!dispatch(site, MBF_BEHAVIOUR_UPDATE, credit + (date - last), all, raw))
            return false;
        last = date;
        credit = 0;
        if (schedule.mode == MBF_UPDATE_TICKS)
            next.tick = tick + schedule.interval;
        else {
            const double period = schedule.interval / 1440.;
            // Coalesce a jump in game time into one call and preserve the original phase.
            next.date += (std::floor((date - next.date) / period) + 1) * period;
            if (next.date <= date)
                next.date += period;
        }
        return true;
    }
    bool invoke(const MbfProviderSite& site, uint32_t event, double elapsed, States* all = nullptr,
                std::string* raw = nullptr) noexcept {
        try {
            Access access{params, saved->values, nullptr, {}, {}};
            const MbfBehaviourContext ctx{&site,   module.c_str(), id.c_str(),     binding.c_str(),
                                          serial,  elapsed,        saved->version, version,
                                          &access, read,           write};
            if (call(&ctx, event) != MBF_OK)
                return false;
            if (!all || !raw)
                return true;
            if (access.field && saved->version == version) {
                access.patch(*raw);
            } else if (access.draft || saved->version != version) {
                auto draftState = std::make_shared<State>();
                draftState->version = version;
                draftState->timing = saved->timing;
                draftState->values = access.draft ? std::move(*access.draft) : saved->values;
                if (access.field)
                    draftState->values.at(access.field->first) = std::move(access.pending);
                auto staged = *all;
                staged[{id, binding}] = draftState;
                auto encoded = Writer{}.encode(staged);
                *all = std::move(staged);
                *raw = std::move(encoded);
                saved = std::move(draftState);
            }
            return true;
        } catch (...) {
            return false;
        }
    }
    bool dispatch(const MbfProviderSite& site, uint32_t event, double elapsed, States& all,
                  std::string& raw) noexcept {
        if (invoke(site, event, event == MBF_BEHAVIOUR_UPDATE ? elapsed : 0, &all, &raw))
            return true;
        if (active && event != MBF_BEHAVIOUR_DEACTIVATE)
            (void)invoke(site, MBF_BEHAVIOUR_DEACTIVATE, 0);
        failed = true;
        active = false;
        return false;
    }
    void stop(const MbfProviderSite& site, uint32_t event) noexcept {
        if (active)
            (void)invoke(site, MBF_BEHAVIOUR_DEACTIVATE, 0);
        active = false;
        (void)invoke(site, event, 0);
    }
};
using Key = std::tuple<uint64_t, std::string, std::string>;
using Apply = decltype(MbfPropertyProvider::apply);
void release(Apply apply, const MbfProviderSite& site, const std::string& id) noexcept {
    try {
        (void)apply(&site, id.c_str(), nullptr);
    } catch (...) {
    }
}
} // namespace

bool enabled() noexcept {
    return !behaviours.empty() || !providersByProperty.empty();
}
bool registered(std::string_view owner) noexcept {
    for (const auto& [id, def] : behaviours)
        if (std::string_view(id).substr(0, id.find(':')) == owner)
            return true;
    return false;
}
bool valid(const BehaviourBinding& spec) noexcept {
    try {
        auto it = behaviours.find(spec.id);
        if (it == behaviours.end() || !name(spec.binding.c_str()))
            return false;
        (void)it->second.parameters(spec);
        return true;
    } catch (...) {
        return false;
    }
}
const MbfProvidersApi& service() noexcept {
    static constexpr MbfProvidersApi api{
        sizeof(MbfProvidersApi), MBF_PROVIDERS_VERSION, addBehaviour, addProvider,
        addBoundedBehaviour,     addFormatter};
    return api;
}

std::vector<std::wstring> preview(const Catalog& catalog, const Quantities& before, const Quantities& after,
                                  std::string_view asset, const DeliveryState* snapshot) noexcept {
    if (busy || providersByProperty.empty() || before == after)
        return {};
    Lock locked;
    std::vector<std::wstring> rows;
    for (const auto& [id, candidates] : providersByProperty) {
        try {
            const Provider* selected = nullptr;
            for (const auto& p : candidates) {
                if (!matches_provider(p.selector, asset))
                    continue;
                if (selected) {
                    selected = nullptr;
                    break;
                }
                selected = &p;
            }
            if (!selected || (snapshot && snapshot->failed.contains(id)))
                continue;
            std::optional<double> base;
            if (selected->base) {
                if (!snapshot)
                    continue;
                auto it = snapshot->bases.find(id);
                if (it == snapshot->bases.end())
                    continue;
                base = it->second;
            }
            auto oldValue = provider_result(catalog, id, before, 0, base);
            auto newValue = provider_result(catalog, id, after, 0, base);
            if (!oldValue && !newValue)
                continue;
            // A first installation or last removal has no result on one side.
            auto baseline = [](MbfEffectResult value) {
                value.value = value.base;
                value.limited = 0;
                value.groupCount = 0;
                return value;
            };
            if (!oldValue)
                oldValue = baseline(*newValue);
            if (!newValue)
                newValue = baseline(*oldValue);
            if (oldValue->value != newValue->value)
                rows.push_back(format_change(id, *oldValue, *newValue));
        } catch (...) {
            // An invalid effect must not hide an unrelated preview.
        }
    }
    return rows;
}

struct Runtime::Data {
    std::string asset, anchor;
    MbfProviderSite site{};
    double date{};
    uint64_t tick{};
    Deadline next;
    std::map<Key, Live> live;
    // The full map includes absent behaviours. Keep them intact on a write.
    std::map<uint64_t, States> decoded;
    // Map nodes stay valid until the next inventory revision. Keep the module
    // index, not its address, because the inventory can relocate its records.
    struct Running {
        size_t index;
        Live* binding;
        States* states;
    };
    std::vector<Running> running;
    std::map<std::string, Apply> delivered;
    DeliveryState state;
    Data(const std::string& a, float x, float z, const std::string& key, double now)
        : asset(a), anchor(key), site{asset.c_str(), anchor.c_str(), x, z, 0}, date(now) {}
    ~Data() {
        if (live.empty() && delivered.empty())
            return;
        Lock locked;
        for (auto& [key, entry] : live)
            entry.stop(site, MBF_BEHAVIOUR_RELEASE);
        for (auto& [id, apply] : delivered)
            release(apply, site, id);
    }
    void updateProperties(const Catalog& catalog, const Quantities& units) {
        auto& failed = state.failed;
        state.bases.clear();
        state.delivered.clear();
        for (const auto& [id, candidates] : providersByProperty) {
            if (failed.contains(id))
                continue;
            const Provider* selected = nullptr;
            for (const auto& p : candidates) {
                if (!p.selector.empty() && !matches_provider(p.selector, asset))
                    continue;
                if (selected) {
                    selected = nullptr;
                    failed.insert(id);
                    break;
                }
                selected = &p;
            }
            try {
                double base{};
                const bool external = selected && selected->base && !units.empty();
                if (external && (selected->base(&site, id.c_str(), &base) != MBF_OK || !std::isfinite(base)))
                    failed.insert(id);
                const auto result = selected && !failed.contains(id)
                                        ? provider_result(catalog, id, units, site.revision,
                                                          external ? std::optional(base) : std::nullopt)
                                        : std::nullopt;
                if (result) {
                    delivered[id] = selected->apply;
                    if (selected->apply(&site, id.c_str(), &*result) == MBF_OK) {
                        state.delivered.insert(id);
                        if (external)
                            state.bases.emplace(id, base);
                        continue;
                    }
                    failed.insert(id);
                }
            } catch (...) {
                failed.insert(id);
            }
            if (auto it = delivered.find(id); it != delivered.end()) {
                release(it->second, site, id);
                delivered.erase(it);
            }
        }
    }
};
Runtime::Runtime() noexcept = default;
Runtime::Runtime(Runtime&&) noexcept = default;
Runtime& Runtime::operator=(Runtime&&) noexcept = default;
Runtime::~Runtime() = default;
const DeliveryState* Runtime::delivery(uint64_t revision) const noexcept {
    return data_ && data_->site.revision == revision ? &data_->state : nullptr;
}
bool Runtime::active() const noexcept {
    return data_ && !data_->running.empty();
}
bool Runtime::bound() const noexcept {
    return data_ && (!data_->live.empty() || !data_->delivered.empty());
}
Deadline Runtime::next_update() const noexcept {
    return data_ ? data_->next : Deadline{};
}
void Runtime::checkpoint(Inventory& snapshot, double date, uint64_t tick) const {
    if (!data_)
        return;
    // Serialize the outstanding part of the interval only in the save copy.
    // Saving must neither issue callbacks nor change the live deadlines.
    for (auto& m : snapshot.records_) {
        auto it = data_->live.lower_bound(Key{m.serial, {}, {}});
        std::optional<States> copy;
        for (; it != data_->live.end() && std::get<0>(it->first) == m.serial; ++it) {
            const auto& b = it->second;
            if (b.module != m.id || b.failed || !b.periodic() ||
                (b.schedule.mode == MBF_UPDATE_TICKS && b.schedule.interval == 1))
                continue;
            if (!copy)
                copy = Reader{m.state}.decode();
            const auto found = copy->find({b.id, b.binding});
            if (found != copy->end())
                found->second->timing = b.timing(date, tick);
        }
        if (copy)
            m.state = Writer{}.encode(*copy);
    }
}
void Runtime::reset() noexcept {
    data_.reset();
}
void Runtime::abandon() noexcept {
    if (!data_)
        return;
    data_->live.clear();
    data_->delivered.clear();
    data_.reset();
}
void Runtime::update(const std::string& asset, float x, float z, const std::string& anchor, uint64_t revision,
                     const SlotProfile& slots, const Catalog& catalog, Inventory& inv,
                     const Properties& conditions, double date, std::optional<Step> clock) noexcept {
    if (busy || !enabled() || !std::isfinite(date))
        return;
    Lock locked;
    try {
        if (data_ && (data_->anchor != anchor || data_->asset != asset || date < data_->date))
            reset();
        if (!data_ && inv.records_.empty())
            return;
        const bool changed = !data_ || data_->site.revision != revision;
        if (!data_)
            data_ = std::make_unique<Data>(asset, x, z, anchor, date);
        auto& d = *data_;
        auto& site = d.site;
        site.revision = revision;
        const auto step = clock.value_or(Step{d.tick + (date > d.date ? 1u : 0u), 0});
        d.tick = step.tick;
        d.date = date;
        d.next = {};
        if (!changed) {
            std::erase_if(d.running, [&](const Data::Running& task) {
                auto& b = *task.binding;
                if (step.tick >= b.next.tick || date >= b.next.date) {
                    auto& m = inv.records_.at(task.index);
                    require(b.serial == m.serial && b.module == m.id);
                    if (!b.advance(site, date, step.tick, *task.states, m.state))
                        return true;
                }
                d.next.include(b.next);
                return false;
            });
            return;
        }
        d.running.clear();
        d.decoded.clear();
        for (auto it = d.live.begin(); it != d.live.end();) {
            auto& b = it->second;
            if (std::ranges::any_of(inv.records_, [&](const Installed& m) {
                    return m.serial == b.serial && m.id == b.module;
                })) {
                ++it;
            } else {
                b.stop(site, MBF_BEHAVIOUR_REMOVE);
                it = d.live.erase(it);
            }
        }
        if (!providersByProperty.empty())
            d.updateProperties(catalog, active_equipment(inv, slots, catalog, conditions));
        for (size_t index = 0; index < inv.records_.size(); ++index) {
            auto& m = inv.records_[index];
            auto* def = catalog.find(m.id);
            if (!def || def->rules.behaviours.empty())
                continue;
            auto cached = d.decoded.find(m.serial);
            if (cached == d.decoded.end()) {
                try {
                    cached = d.decoded.emplace(m.serial, Reader{m.state}.decode()).first;
                } catch (...) {
                    continue;
                }
            }
            auto& all = cached->second;
            const bool operating = inv.operation(slots, catalog, conditions, m.serial).allowed();
            for (const auto& spec : def->rules.behaviours) {
                const Key key{m.serial, spec.id, spec.binding};
                auto it = d.live.find(key);
                bool fresh = it == d.live.end();
                if (fresh) {
                    if (!valid(spec))
                        continue;
                    const auto& provider = behaviours.at(spec.id);
                    if (!provider.selector.empty() && !matches_provider(provider.selector, asset))
                        continue;
                    auto state = all.find({spec.id, spec.binding});
                    Live value{m.id,
                               spec.id,
                               spec.binding,
                               m.serial,
                               provider.call,
                               provider.version,
                               provider.parameters(spec),
                               state == all.end() ? std::make_shared<State>() : state->second,
                               spec.schedule.value_or(provider.schedule)};
                    it = d.live.emplace(key, std::move(value)).first;
                }
                auto& b = it->second;
                if (b.failed)
                    continue;
                if (!fresh) {
                    const auto restored = all.find({spec.id, spec.binding});
                    if (restored == all.end())
                        continue;
                    b.saved = restored->second;
                }
                auto call = [&](uint32_t event) { return b.dispatch(site, event, 0, all, m.state); };
                if (fresh) {
                    const bool loaded = b.saved->version != 0;
                    if (!operating && b.saved->timing.mode == b.schedule.mode &&
                        b.saved->timing.interval == b.schedule.interval)
                        b.credit = b.saved->timing.accrued;
                    if (loaded && b.saved->version != b.version && !call(MBF_BEHAVIOUR_MIGRATE))
                        continue;
                    if (!call(loaded ? MBF_BEHAVIOUR_LOAD : MBF_BEHAVIOUR_INSTALL))
                        continue;
                }
                if (b.active != operating) {
                    if (call(operating ? MBF_BEHAVIOUR_ACTIVATE : MBF_BEHAVIOUR_DEACTIVATE)) {
                        b.active = operating;
                        if (operating)
                            b.start(date, step, fresh);
                        else if (b.periodic() &&
                                 !(b.schedule.mode == MBF_UPDATE_TICKS && b.schedule.interval == 1))
                            b.credit += date - b.last;
                    }
                } else if (b.active && b.periodic())
                    (void)b.advance(site, date, step.tick, all, m.state);
                if (b.active && b.periodic()) {
                    d.running.push_back({index, &b, &all});
                    d.next.include(b.next);
                }
            }
        }
    } catch (...) {
        reset();
    }
}
} // namespace mbf::providers
