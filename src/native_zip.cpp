#include "native_zip.hpp"
#include "native_calls.hpp"
#include <array>
#include <bit>
#include <cstring>

namespace mbf::native {
namespace {
using Byte = unsigned char;
constexpr Byte flagRead[]{0x44, 0x0F, 0xB6, 0x05};
constexpr Byte nameRead[]{0x4C, 0x8D, 0x35};
constexpr Byte packBefore[]{0x48, 0x89, 0x44, 0x24, 0x50};
constexpr Byte packAfter[]{0x4C, 0x8B, 0xF0, 0x48, 0x85, 0xC0};

bool available(const TsmHost& host, unsigned site, std::size_t size) noexcept {
    return host.exeBase && host.readablePtr && site <= host.exeSize && size <= host.exeSize - site &&
           host.readablePtr(host.exeBase + site, size);
}
template <std::size_t N> bool matches(const TsmHost& host, unsigned site, const Byte (&bytes)[N]) noexcept {
    return available(host, site, N) && std::memcmp(host.exeBase + site, bytes, N) == 0;
}
template <std::size_t N>
bool rip_read(const TsmHost& host, unsigned site, const Byte (&opcode)[N], unsigned target) noexcept {
    if (!matches(host, site, opcode) || !available(host, site, N + sizeof(std::int32_t)) ||
        !available(host, target, 1))
        return false;
    std::int32_t displacement{};
    std::memcpy(&displacement, host.exeBase + site + N, sizeof(displacement));
    return static_cast<std::int64_t>(site) + static_cast<std::int64_t>(N) + 4 + displacement == target;
}
bool call_to(const TsmHost& host, unsigned site, unsigned target) noexcept {
    constexpr Byte call[]{0xE8};
    if (!matches(host, site, call) || !available(host, site, 5) || !available(host, target, 1))
        return false;
    std::int32_t displacement{};
    std::memcpy(&displacement, host.exeBase + site + 1, sizeof(displacement));
    return static_cast<std::int64_t>(site) + 5 + displacement == target;
}

// Custom Fields can redirect this call before it invokes the native import.
// Leave the call intact. Our load hook runs at the import function entry.
bool shared_import(const TsmHost& host, unsigned site, unsigned target) noexcept {
    calls::Chain found{};
    if (!available(host, target, 1) || !calls::chain(host, site, target, found)) {
        if (host.log)
            host.log("ModularFramework ZIP import disabled. Unknown call at %X.", site);
        return false;
    }
    if (host.log && found.target != reinterpret_cast<std::uintptr_t>(host.exeBase + target))
        calls::log_chain(host, "ZIP import", site, found);
    return true;
}
} // namespace

bool zip_load_binding(const TsmHost& host) noexcept {
    return host.exeSize == 0xAE9000 && rip_read(host, 0x2a8c21, flagRead, zipLoadFlag) &&
           rip_read(host, 0x2a8497, nameRead, zipLoadName) && call_to(host, 0x2a8ca6, 0x2a81d0) &&
           shared_import(host, 0x2b000b, 0x455300);
}
bool install_zip_packer(const TsmHost& host, void* (*callback)(), std::uintptr_t* previous) noexcept {
    if (host.exeSize != 0xAE9000 || !host.log || !callback || !previous ||
        !matches(host, 0x453274, packBefore) || !matches(host, 0x45327e, packAfter) ||
        !available(host, 0x453279, 5))
        return false;
    std::array<calls::Patch, 1> patches{
        {{0x453279, 0x278530, std::bit_cast<const void*>(callback), previous}}};
    return calls::install_calls(host, patches, "ZIP packer");
}
} // namespace mbf::native
