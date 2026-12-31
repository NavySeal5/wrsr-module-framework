#include <array>
#include <cstring>
#include <span>
#include <tesmio_api.h>

namespace mbf::native::staff_roles {
extern "C" {
void* mbf_role_resume[4]{};
void* mbf_role_finish{};
void* mbf_role_bias{};
void mbf_role_gate();
void mbf_role_available();
void mbf_role_worker();
void mbf_role_ratio();
}
namespace {
using Byte = unsigned char;
constexpr Byte signature0[]{0x4C, 0x8B, 0x9F, 0x80, 0x00, 0x00, 0x00,
                            0x45, 0x39, 0xA3, 0xF0, 0x0D, 0x00, 0x00};
constexpr Byte signature1[]{0x41, 0x8B, 0x83, 0xF0, 0x0D, 0x00, 0x00,
                            0x41, 0x2B, 0xC0, 0x85, 0xC0, 0x7E, 0x50};
constexpr Byte signature2[]{0x41, 0x8B, 0x83, 0xEC, 0x0D, 0x00, 0x00, 0x85,
                            0xC0, 0x7E, 0x43, 0x66, 0x41, 0x0F, 0x6E, 0xD1};
constexpr Byte signature3[]{0x66, 0x41, 0x0F, 0x6E, 0x83, 0xF0, 0x0D, 0x00, 0x00,
                            0xF3, 0x0F, 0x58, 0x15, 0xFA, 0x1C, 0x0E, 0x00};
struct Read {
    unsigned rva;
    std::span<const Byte> bytes;
    void (*entry)();
    const char* name;
};
constexpr Read reads[]{
    {0x86f481, signature0, mbf_role_gate, "role 86f481"},
    {0x86f500, signature1, mbf_role_available, "role 86f500"},
    {0x86f55e, signature2, mbf_role_worker, "role 86f55e"},
    {0x86f581, signature3, mbf_role_ratio, "role 86f581"},
};
static_assert(std::size(reads) == std::size(mbf_role_resume));
} // namespace
bool install(const TsmHost& host) noexcept {
    if (!host.exeBase || host.exeSize != 0xae9000 || !host.installInlineHook || !host.log ||
        mbf_role_resume[0])
        return false;
    for (const auto& site : reads) {
        if (std::memcmp(host.exeBase + site.rva, site.bytes.data(), site.bytes.size()) != 0) {
            host.log("ModularFramework unexpected bytes at %s", site.name);
            return false;
        }
    }
    mbf_role_finish = host.exeBase + 0x86f5ac;
    mbf_role_bias = host.exeBase + 0x95128c;
    // The vacancy branch can enter the worker stub before its own hook is in place.
    for (size_t i = 0; i < std::size(reads); ++i)
        mbf_role_resume[i] = host.exeBase + reads[i].rva + reads[i].bytes.size();
    static void* trampolines[std::size(reads)]{};
    for (size_t i = 0; i < std::size(reads); ++i) {
        const auto& site = reads[i];
        auto* entry = host.exeBase + site.rva;
        if (!host.installInlineHook(entry, reinterpret_cast<void*>(site.entry), &trampolines[i],
                                    site.bytes.data(), site.bytes.size(), site.name)) {
            host.log("ModularFramework could not install %s", site.name);
            return false;
        }
    }
    return true;
}
} // namespace mbf::native::staff_roles
