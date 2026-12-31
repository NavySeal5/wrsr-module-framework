#include "native_hook.hpp"
#include <array>
#include <atomic>
#include <bit>
#include <cstdint>
#include <intrin.h>
#include <string_view>

#include "native_status.hpp"

namespace mbf::native {
namespace {
using A = uintptr_t;
using Byte = unsigned char;
const TsmHost* host{};
char filter[64]{};
std::atomic<unsigned> events{};
void *priorStart{}, *priorAssign{}, *priorRemove{};
constexpr unsigned limit = 1024;
A world() {
    return reinterpret_cast<A>(host->exeBase) + 0xa1ef20;
}
template <class T> bool read(A p, size_t offset, T& value) {
    SIZE_T n{};
    return p && p <= UINTPTR_MAX - offset &&
           ReadProcessMemory(GetCurrentProcess(), std::bit_cast<LPCVOID>(p + offset), &value, sizeof(value),
                             &n) &&
           n == sizeof(value);
}
template <class T> T field(A p, size_t offset, T fallback = {}) {
    T value{};
    return read(p, offset, value) ? value : fallback;
}
struct Range {
    A first, last;
    int count(size_t stride = 8, size_t max = 65536) const {
        if (last < first || (!first && last) || (last - first) % stride || (last - first) / stride > max)
            return -1;
        return static_cast<int>((last - first) / stride);
    }
    int find(A target) const {
        const int n = count();
        std::array<A, 64> block{};
        for (int i = 0; i < n; i += 64) {
            const auto size = static_cast<size_t>(std::min(n - i, 64)) * 8;
            SIZE_T bytes{};
            if (!ReadProcessMemory(GetCurrentProcess(),
                                   std::bit_cast<LPCVOID>(first + 8ULL * static_cast<unsigned>(i)),
                                   block.data(), size, &bytes) ||
                bytes != size)
                return -2;
            for (size_t j = 0; j < size / 8; ++j)
                if (block[j] == target)
                    return i + static_cast<int>(j);
        }
        return n < 0 ? -2 : -1;
    }
};
Range list(A p, size_t offset) {
    return field<Range>(p, offset, {1, 0});
}
struct Item {
    A resource;
    float supplied, required;
    bool operator==(const Item&) const = default;
};
struct State {
    int id{}, active{}, jobs{}, kind{}, offices{}, workers{}, crew{}, items{};
    std::array<Item, 32> bill{};
    bool operator==(const State&) const = default;
};
State snapshot(A b) {
    State s{};
    s.id = field<int>(b, 0, -1);
    s.active = field<Byte>(b, 0x879, 255);
    s.offices = list(b, 0x880).count();
    s.workers = list(b, 0xbc0).count();
    s.crew = list(b, 0xc20).count();
    auto jobs = list(b, 0x610);
    s.jobs = jobs.count(0x21b8);
    if (s.jobs > 0) {
        s.kind = field<int>(jobs.first, 4, -1);
        auto bill = list(jobs.first, 8);
        s.items = bill.count(sizeof(Item), s.bill.size());
        for (int i = 0; i < s.items; ++i)
            if (!read(bill.first, static_cast<size_t>(i) * sizeof(Item), s.bill[i])) {
                s.items = -1;
                break;
            }
    }
    return s;
}
void report(unsigned seq, const char* stage, A b, A office, const State& s) {
    auto def = field<A>(b, 0x318);
    auto asset = field<std::array<char, 64>>(def, 0);
    asset.back() = 0;
    host->log("MBF construction #%u %s id=%d asset=%s mode=%d built=%g EB2=%u wear=%.17g active=%d E04=%d "
              "jobs=%d kind=%d offices=%d BC0=%d C20=%d items=%d",
              seq, stage, s.id, asset.data(), field<int>(world(), 0x5e4, -1), field<float>(b, 0x604, -1),
              unsigned(field<Byte>(b, 0xeb2, 255)), field<double>(b, 0xec8, -1), s.active,
              field<int>(b, 0xe04, -1), s.jobs, s.kind, s.offices, s.workers, s.crew, s.items);
    if (office) {
        auto targets = list(office, 0xf90), values = list(office, 0xfa8);
        int index = targets.find(b);
        int count = values.count(4);
        float value =
            index >= 0 && index < count ? field<float>(values.first, static_cast<size_t>(index) * 4, -1) : -1;
        host->log("MBF construction #%u %s office=%d targets=%d values=%d forward=%d reverse=%d value=%g "
                  "E50=%g E54=%g 11BD=%u 11BC=%u",
                  seq, stage, field<int>(office, 0, -1), targets.count(), count, index,
                  list(b, 0x880).find(office), value, field<float>(office, 0xe50, -1),
                  field<float>(office, 0xe54, -1), unsigned(field<Byte>(office, 0x11bd, 255)),
                  unsigned(field<Byte>(office, 0x11bc, 255)));
    }
    const A work = field<A>(world(), 0xc368);
    for (int i = 0; i < s.items; ++i) {
        const auto& item = s.bill[i];
        host->log(
            "MBF construction #%u %s item=%d resource=%llx workCandidate=%d supplied=%.8g required=%.8g", seq,
            stage, i, item.resource, int(work && item.resource == work), item.supplied, item.required);
    }
}
bool all_assets() {
    return filter[0] == '*' && !filter[1];
}
bool matches(A b) {
    if (all_assets())
        return true;
    auto name = field<std::array<char, 64>>(field<A>(b, 0x318), 0);
    return std::strncmp(filter, name.data(), 64) == 0;
}
unsigned begin(const char* label, A caller, A w, A b, A office, float value, unsigned a, unsigned c) {
    if (w != world() || events.load() >= limit)
        return 0;
    int id = field<int>(b, 0, -1);
    if (id < 0 || !matches(b))
        return 0;
    unsigned seq = ++events;
    if (seq > limit)
        return 0;
    if (seq == limit)
        host->log("MBF construction call limit reached");
    A base = reinterpret_cast<A>(host->exeBase);
    host->log("MBF construction #%u %s returnRVA=%llx value=%g flags=%u,%u", seq, label,
              caller >= base && caller - base < host->exeSize ? caller - base : 0, value, a, c);
    report(seq, "before", b, office, snapshot(b));
    return seq;
}
using Start = void (*)(A, A, Byte, Byte);
using Assign = void (*)(A, A, A, float, Byte, Byte);
using Remove = void (*)(A, A, A);
void start_job(A w, A b, Byte kind, Byte search) {
    auto seq = begin("start", reinterpret_cast<A>(_ReturnAddress()), w, b, 0, 0, kind, search);
    reinterpret_cast<Start>(priorStart)(w, b, kind, search);
    if (seq)
        report(seq, "after", b, 0, snapshot(b));
}
void assign(A w, A o, A b, float value, Byte a, Byte c) {
    auto seq = begin("assign", reinterpret_cast<A>(_ReturnAddress()), w, b, o, value, a, c);
    reinterpret_cast<Assign>(priorAssign)(w, o, b, value, a, c);
    if (seq)
        report(seq, "after", b, o, snapshot(b));
}
void release(A w, A o, A b) {
    auto seq = begin("release", reinterpret_cast<A>(_ReturnAddress()), w, b, o, 0, 0, 0);
    reinterpret_cast<Remove>(priorRemove)(w, o, b);
    if (seq)
        report(seq, "after", b, o, snapshot(b));
}
} // namespace
void sample_construction(uint64_t now) noexcept {
    if (!host)
        return;
    // Resolve each slot again on every sample. Never cache native object pointers.
    struct Track {
        bool valid{};
        State state{};
    };
    static std::array<Track, 64> tracks{};
    static unsigned samples{};
    static int cursor{};
    static uint64_t next{}, scan{};
    static bool warned{};
    if (samples >= 4096 || (now < next && now < scan))
        return;
    auto buildings = list(world(), 0x11bb8);
    const int count = buildings.count(8, 1000000);
    auto resolve = [&](int i) {
        A b = i >= 0 && i < count ? field<A>(buildings.first, static_cast<size_t>(i) * 8) : 0;
        return b && field<int>(b, 0, -1) == i ? b : A{};
    };
    if (now >= next) {
        next = now + 250;
        for (auto& t : tracks) {
            if (!t.valid)
                continue;
            A b = resolve(t.state.id);
            if (!b || !matches(b)) {
                t.valid = false;
                continue;
            }
            auto s = snapshot(b);
            if (s != t.state) {
                report(++samples, "sample", b, 0, s);
                t.state = s;
                if (samples == 4096) {
                    host->log("MBF construction sample limit reached");
                    return;
                }
            }
            if (all_assets() && !s.active && s.jobs == 0)
                t.valid = false;
        }
    }
    if (now < scan)
        return;
    // Spread discovery over frames, including jobs restored from a save.
    for (int i = 0; i < 128 && cursor < count; ++i, ++cursor) {
        A b = resolve(cursor);
        if (!b || (all_assets() && !field<Byte>(b, 0x879)) || !matches(b))
            continue;
        Track* freeSlot = nullptr;
        bool found = false;
        for (auto& t : tracks) {
            if (!t.valid)
                freeSlot = &t;
            else if (t.state.id == cursor)
                found = true;
        }
        if (found)
            continue;
        if (!freeSlot) {
            if (!warned)
                host->log("MBF construction 64 targets. Sampling capacity reached.");
            warned = true;
            continue;
        }
        *freeSlot = {true, snapshot(b)};
        report(++samples, "discovered", b, 0, freeSlot->state);
        if (samples == 4096) {
            host->log("MBF construction sample limit reached");
            return;
        }
    }
    if (cursor >= count) {
        cursor = 0;
        scan = now + 500;
    }
}
bool tracing_construction(std::string_view asset) noexcept {
    return filter[0] && (all_assets() || asset == filter);
}
void start_construction_probe(const TsmHost& loader, const char* asset) noexcept {
    if (!asset || !*asset || std::strlen(asset) >= sizeof(filter) || host || !loader.exeBase ||
        loader.exeSize != 0xae9000)
        return;
    std::memcpy(filter, asset, std::strlen(asset) + 1);
    host = &loader;
    constexpr Byte startBytes[]{0x48, 0x8B, 0xC4, 0x48, 0x89, 0x50, 0x10, 0x48,
                                0x89, 0x48, 0x08, 0x55, 0x56, 0x57, 0x41, 0x54};
    constexpr Byte assignBytes[]{0x48, 0x8B, 0xC4, 0xF3, 0x0F, 0x11, 0x58, 0x20,
                                 0x4C, 0x89, 0x40, 0x18, 0x48, 0x89, 0x50, 0x10};
    constexpr Byte removeBytes[]{0x40, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55,
                                 0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xEC, 0x50};
    bool start = install_chain(host, 0x1c1a50, startBytes, reinterpret_cast<void*>(&start_job), &priorStart,
                               "MBF construction start");
    bool add = install_chain(host, 0x17a5e0, assignBytes, reinterpret_cast<void*>(&assign), &priorAssign,
                             "MBF construction assign");
    bool drop = install_chain(host, 0x17acb0, removeBytes, reinterpret_cast<void*>(&release), &priorRemove,
                              "MBF construction release");
    report(Route::construction_probe, start && add && drop);
    host->log("MBF construction asset=%s start=%d assign=%d release=%d (0 means binding or hook failed)",
              filter, int(start), int(add), int(drop));
}
} // namespace mbf::native
