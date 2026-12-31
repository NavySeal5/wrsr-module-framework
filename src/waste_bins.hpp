#pragma once
#include "waste_names.hpp"
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace mbf::native::waste {
using Address = std::uintptr_t;
inline float scale_request(float requested, double ratio) noexcept {
    const auto value = requested * ratio;
    if (!(requested > 0) || !std::isfinite(value) || value < 0 || value > (std::numeric_limits<float>::max)())
        return requested;
    return static_cast<float>(value);
}
// Return addresses in the direct generation routine. Only the last call
// passes a fresh mixture with a sentinel instead of a positive multiplier.
constexpr std::array<unsigned, 7> directReturns{0x196731, 0x19693c, 0x1971e6, 0x197bc5,
                                                0x8648ce, 0x864a19, 0x87cf7d};
inline bool generation_request(Address caller, float original) noexcept {
    if (caller == directReturns.back())
        return original == -1.f;
    if (!(original > 0) || !std::isfinite(original))
        return false;
    for (size_t i = 0; i < directReturns.size() - 1; ++i)
        if (directReturns[i] == caller)
            return true;
    return false;
}
// A zero multiplier in the game would deposit the full unscaled mixture.
// The high word requests the native release path for zero generation.
inline std::uint64_t direct_request(Address caller, float original, double ratio) noexcept {
    const auto unchanged = std::bit_cast<std::uint32_t>(original);
    if (!generation_request(caller, original) || ratio == 1 || !std::isfinite(ratio) || ratio < 0)
        return unchanged;
    const auto base = original == -1.f ? 1.f : original;
    const auto adjusted = scale_request(base, ratio);
    if (adjusted == base)
        return unchanged;
    if (adjusted == 0)
        return 1ull << 32;
    return std::bit_cast<std::uint32_t>(adjusted);
}
inline thread_local Address observedCaller{};
// RDI holds a pointer to the placement matrix in the waste path.
inline Address air_source(Address caller, Address rbx, Address r14, Address rdi) noexcept {
    switch (caller) {
    case 0x15dd53:
        return r14;
    case 0x181829:
        return rdi > 0x320 ? rdi - 0x320 : 0;
    case 0x1c9fa1:
    case 0x1e9bca:
    case 0x1e9d0c:
        return rbx;
    default:
        return 0;
    }
}
constexpr unsigned worldRva = 0xa1ef20;
inline constexpr unsigned depositRva = 0x1b1d80;
inline constexpr unsigned char depositEntry[]{0x48, 0x8b, 0xc4, 0x4c, 0x89, 0x40, 0x18, 0x48,
                                              0x89, 0x50, 0x10, 0x55, 0x56, 0x57, 0x41, 0x54};

// Copy only while the native call owns the records. Never retain a game object.
template <class T> bool copy_at(Address base, size_t offset, T& out) noexcept {
    SIZE_T size{};
    return base && base <= UINTPTR_MAX - offset &&
           ReadProcessMemory(GetCurrentProcess(), std::bit_cast<LPCVOID>(base + offset), &out, sizeof(out),
                             &size) &&
           size == sizeof(out);
}
struct Range {
    Address first, last;
    bool valid(size_t stride, size_t maximum) const {
        return last >= first && (first || !last) && (last - first) % stride == 0 &&
               (last - first) / stride <= maximum;
    }
};
struct Entry {
    Address resource;
    float tonnes;
    unsigned reserved;
};
static_assert(sizeof(Entry) == 16);
using Table = std::array<Entry, 10>;
using Mass = std::array<float, std::size(waste_types::names)>;
using waste_types::names;

inline bool table(Address base, size_t offset, Table& out) {
    Range range{};
    if (!copy_at(base, offset, range) || !range.valid(sizeof(Entry), out.size()) ||
        range.last - range.first != sizeof(out) || !copy_at(range.first, 0, out))
        return false;
    return true;
}
inline bool composition(Address address, const Table& reference, Mass& mass) {
    Table entries{};
    if (!table(address, 0, entries))
        return false;
    for (size_t i = 0; i < entries.size(); ++i) {
        if (entries[i].resource != reference[i].resource || !std::isfinite(entries[i].tonnes))
            return false;
        mass[i] = entries[i].tonnes;
    }
    return true;
}
struct Bin {
    Address storage;
    unsigned id, index, kind;
    float capacity;
    Mass mass;
};
struct Sample {
    std::array<Bin, 32> bins{};
    size_t count{};
    bool collect(Address object, const Table& reference) {
        Range stores{};
        unsigned id{};
        if (!copy_at(object, 0, id) || !copy_at(object, 0x970, stores) || !stores.valid(0xe0, 64))
            return false;
        for (auto at = stores.first; at < stores.last; at += 0xe0) {
            struct Metadata {
                unsigned kind;
                float capacity;
                unsigned type;
            } meta{};
            if (!copy_at(at, 0x88, meta))
                return false;
            if (meta.type != 17 || (meta.kind != 5 && meta.kind != 6))
                continue;
            if (count == bins.size() || !std::isfinite(meta.capacity) || meta.capacity < 0)
                return false;
            auto& bin = bins[count++];
            bin.storage = at;
            bin.id = id;
            bin.index = static_cast<unsigned>((at - stores.first) / 0xe0);
            bin.kind = meta.kind;
            bin.capacity = meta.capacity;
            if (!composition(at, reference, bin.mass))
                return false;
        }
        return true;
    }
};
inline bool reference_table(Address world, Table& reference) {
    if (!table(world, 0x12130, reference))
        return false;
    for (size_t i = 0; i < reference.size(); ++i) {
        char label[24]{};
        if (!copy_at(reference[i].resource, 0, label) || std::strncmp(label, names[i], sizeof(label)) != 0)
            return false;
    }
    return true;
}
} // namespace mbf::native::waste
