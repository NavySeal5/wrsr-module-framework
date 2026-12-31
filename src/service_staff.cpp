#include <array>
#include <cstring>
#include <span>
#include <tesmio_api.h>

namespace mbf::native::service_staff {
extern "C" {
void* mbf_service_staff_resume[16]{};
void* mbf_service_staff_skip[16]{};
void* mbf_service_staff_contribution{};
void mbf_service_staff_18aab0();
void mbf_service_staff_18b72d();
void mbf_service_staff_196309();
void mbf_service_staff_196429();
void mbf_service_staff_196b1c();
void mbf_service_staff_196c59();
void mbf_service_staff_19759a();
void mbf_service_staff_19771a();
void mbf_service_staff_198131();
void mbf_service_staff_199032();
void mbf_service_staff_19986c();
void mbf_service_staff_19c3bc();
void mbf_service_staff_19cb6c();
void mbf_service_staff_19d76d();
void mbf_service_staff_19e51d();
void mbf_service_staff_1ed8ae();
}
namespace {
using Byte = unsigned char;
constexpr Byte signature0[]{0x41, 0x3B, 0xBE, 0xEC, 0x0D, 0x00, 0x00, 0x73, 0x31,
                            0x48, 0x8B, 0xD3, 0xE8, 0xDF, 0xAE, 0x6D, 0x00};
constexpr Byte signature1[]{0x3B, 0xBB, 0xEC, 0x0D, 0x00, 0x00, 0x73, 0x48,
                            0x48, 0x8B, 0xD6, 0xE8, 0x63, 0xA2, 0x6D, 0x00};
constexpr Byte signature2[]{0x44, 0x3B, 0xB7, 0xEC, 0x0D, 0x00, 0x00, 0x7D, 0x48,
                            0x48, 0x8B, 0xD3, 0xE8, 0x86, 0xF6, 0x6C, 0x00};
constexpr Byte signature3[]{0x44, 0x3B, 0xBF, 0xF0, 0x0D, 0x00, 0x00, 0x7D, 0x79,
                            0x48, 0x8B, 0xD3, 0xE8, 0x66, 0xF5, 0x6C, 0x00};
constexpr Byte signature4[]{0x44, 0x3B, 0xB7, 0xEC, 0x0D, 0x00, 0x00, 0x7D, 0x34,
                            0x48, 0x8B, 0xD3, 0xE8, 0x73, 0xEE, 0x6C, 0x00};
constexpr Byte signature5[]{0x44, 0x3B, 0xBF, 0xF0, 0x0D, 0x00, 0x00, 0x0F,
                            0x8D, 0xD4, 0x00, 0x00, 0x00, 0x4D, 0x85, 0xED};
constexpr Byte signature6[]{0x3B, 0xAF, 0xEC, 0x0D, 0x00, 0x00, 0x7D, 0x47,
                            0x48, 0x8B, 0xD3, 0xE8, 0xF6, 0xE3, 0x6C, 0x00};
constexpr Byte signature7[]{0x44, 0x3B, 0xB7, 0xF0, 0x0D, 0x00, 0x00, 0x7D, 0x48,
                            0x48, 0x8B, 0xD3, 0xE8, 0x75, 0xE2, 0x6C, 0x00};
constexpr Byte signature8[]{0x44, 0x3B, 0xB6, 0xEC, 0x0D, 0x00, 0x00, 0x0F,
                            0x8D, 0x8F, 0x00, 0x00, 0x00, 0x48, 0x8B, 0xD3};
constexpr Byte signature9[]{0x45, 0x3B, 0xBE, 0xF0, 0x0D, 0x00, 0x00, 0x7D, 0x48,
                            0x48, 0x8B, 0xD3, 0xE8, 0x5D, 0xC9, 0x6C, 0x00};
constexpr Byte signature10[]{0x3B, 0xB3, 0xEC, 0x0D, 0x00, 0x00, 0x73, 0x31,
                             0x48, 0x8B, 0xD7, 0xE8, 0xD4, 0x95, 0x6C, 0x00};
constexpr Byte signature11[]{0x3B, 0xB3, 0xEC, 0x0D, 0x00, 0x00, 0x73, 0x31,
                             0x48, 0x8B, 0xD7, 0xE8, 0x24, 0x8E, 0x6C, 0x00};
constexpr Byte signature12[]{0x3B, 0xB3, 0xEC, 0x0D, 0x00, 0x00, 0x73, 0x30,
                             0x48, 0x8B, 0xD7, 0xE8, 0x23, 0x82, 0x6C, 0x00};
constexpr Byte signature13[]{0x3B, 0xB3, 0xEC, 0x0D, 0x00, 0x00, 0x73, 0x30,
                             0x48, 0x8B, 0xD7, 0xE8, 0x73, 0x74, 0x6C, 0x00};
constexpr Byte signature14[]{0x41, 0x3B, 0xB6, 0xEC, 0x0D, 0x00, 0x00, 0x7D, 0x47,
                             0x48, 0x8B, 0xD3, 0xE8, 0xE1, 0x80, 0x67, 0x00};
struct Read {
    unsigned rva, skip;
    std::span<const Byte> bytes;
    void (*entry)();
    const char* name;
};
constexpr Read reads[]{
    {0x18aab0, 0x18AAEA, signature0, mbf_service_staff_18aab0, "service_staff 18aab0"},
    {0x18b72d, 0x18B77D, signature1, mbf_service_staff_18b72d, "service_staff 18b72d"},
    {0x196309, 0x19635A, signature2, mbf_service_staff_196309, "service_staff 196309"},
    {0x196429, 0x1964AB, signature3, mbf_service_staff_196429, "service_staff 196429"},
    {0x196b1c, 0x196B59, signature4, mbf_service_staff_196b1c, "service_staff 196b1c"},
    {0x196c59, 0x196D3A, signature5, mbf_service_staff_196c59, "service_staff 196c59"},
    {0x19759a, 0x1975E9, signature6, mbf_service_staff_19759a, "service_staff 19759a"},
    {0x19771a, 0x19776B, signature7, mbf_service_staff_19771a, "service_staff 19771a"},
    {0x198131, 0x1981CD, signature8, mbf_service_staff_198131, "service_staff 198131"},
    {0x199032, 0x199083, signature9, mbf_service_staff_199032, "service_staff 199032"},
    {0x19986c, 0x199908, signature8, mbf_service_staff_19986c, "service_staff 19986c"},
    {0x19c3bc, 0x19C3F5, signature10, mbf_service_staff_19c3bc, "service_staff 19c3bc"},
    {0x19cb6c, 0x19CBA5, signature11, mbf_service_staff_19cb6c, "service_staff 19cb6c"},
    {0x19d76d, 0x19D7A5, signature12, mbf_service_staff_19d76d, "service_staff 19d76d"},
    {0x19e51d, 0x19E555, signature13, mbf_service_staff_19e51d, "service_staff 19e51d"},
    {0x1ed8ae, 0x1ED8FE, signature14, mbf_service_staff_1ed8ae, "service_staff 1ed8ae"},
};
static_assert(std::size(reads) == std::size(mbf_service_staff_resume));
} // namespace
bool install(const TsmHost& host) noexcept {
    if (!host.exeBase || host.exeSize != 0xae9000 || !host.installInlineHook || !host.log ||
        mbf_service_staff_resume[0])
        return false;
    for (const auto& site : reads) {
        if (std::memcmp(host.exeBase + site.rva, site.bytes.data(), site.bytes.size()) != 0) {
            host.log("ModularFramework unexpected bytes at %s", site.name);
            return false;
        }
    }
    mbf_service_staff_contribution = host.exeBase + 0x8659a0;
    static void* trampolines[std::size(reads)]{};
    for (size_t i = 0; i < std::size(reads); ++i) {
        const auto& site = reads[i];
        auto* entry = host.exeBase + site.rva;
        mbf_service_staff_resume[i] = entry + site.bytes.size();
        mbf_service_staff_skip[i] = host.exeBase + site.skip;
        if (!host.installInlineHook(entry, reinterpret_cast<void*>(site.entry), &trampolines[i],
                                    site.bytes.data(), site.bytes.size(), site.name)) {
            host.log("ModularFramework could not install %s", site.name);
            return false;
        }
    }
    return true;
}
} // namespace mbf::native::service_staff
