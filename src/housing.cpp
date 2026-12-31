#include <array>
#include <cstring>
#include <span>
#include <tesmio_api.h>

namespace mbf::native::housing {
extern "C" {
void* mbf_housing_resume[16]{};

void mbf_housing_usd();
void mbf_housing_usd_confirm();
void mbf_housing_rub();
void mbf_housing_rub_a();
void mbf_housing_rub_b();
void mbf_housing_expert();
void mbf_housing_expert_confirm();
void mbf_housing_local_a();
void mbf_housing_local_b();
void mbf_housing_world_a();
void mbf_housing_world_b();
void mbf_housing_gate();
void mbf_housing_move();
void mbf_housing_demolish();
void mbf_housing_display();
void mbf_housing_create();
}
namespace {
using Byte = unsigned char;
constexpr Byte signature0[]{0x48, 0x8B, 0x80, 0xA8, 0x03, 0x00, 0x00, 0xF3,
                            0x0F, 0x2C, 0x88, 0x8C, 0x00, 0x00, 0x00};
constexpr Byte signature1[]{0x48, 0x8B, 0x86, 0xA8, 0x03, 0x00, 0x00, 0xF3,
                            0x0F, 0x2C, 0x88, 0x8C, 0x00, 0x00, 0x00};
constexpr Byte signature2[]{0x48, 0x8B, 0x87, 0xA8, 0x03, 0x00, 0x00, 0xF3,
                            0x0F, 0x2C, 0x88, 0x8C, 0x00, 0x00, 0x00};
constexpr Byte signature3[]{0x48, 0x8B, 0x80, 0x70, 0x09, 0x00, 0x00, 0xF3,
                            0x0F, 0x2C, 0x88, 0x8C, 0x00, 0x00, 0x00};
constexpr Byte signature4[]{0x48, 0x8B, 0x82, 0x70, 0x09, 0x00, 0x00, 0x66, 0x0F, 0x6E, 0xC3,
                            0x0F, 0x5B, 0xC0, 0x0F, 0x2F, 0x80, 0x8C, 0x00, 0x00, 0x00};
constexpr Byte signature5[]{0x48, 0x8B, 0xCF, 0xC6, 0x44, 0x24, 0x20, 0x01,
                            0xF3, 0x0F, 0x10, 0x88, 0x8C, 0x00, 0x00, 0x00};
constexpr Byte signature6[]{0x49, 0x8B, 0x80, 0x70, 0x09, 0x00, 0x00, 0x66, 0x0F, 0x6E, 0xC2,
                            0x0F, 0x5B, 0xC0, 0xF3, 0x0F, 0x10, 0x88, 0x8C, 0x00, 0x00, 0x00};
constexpr Byte signature7[]{0x49, 0x8B, 0x82, 0x70, 0x09, 0x00, 0x00, 0x66, 0x41, 0x0F, 0x6E, 0xC0,
                            0x0F, 0x5B, 0xC0, 0xF3, 0x0F, 0x10, 0x88, 0x8C, 0x00, 0x00, 0x00};
constexpr Byte signature8[]{0x48, 0x8B, 0x87, 0x70, 0x09, 0x00, 0x00, 0xF3,
                            0x0F, 0x59, 0x80, 0x8C, 0x00, 0x00, 0x00};
struct Read {
    unsigned rva;
    std::span<const Byte> bytes;
    void (*entry)();
    const char* name;
};
constexpr Read reads[]{
    {0x734e82, signature0, mbf_housing_usd, "housing 734e82"},
    {0x735018, signature1, mbf_housing_usd_confirm, "housing 735018"},
    {0x735376, signature2, mbf_housing_rub, "housing 735376"},
    {0x735503, signature2, mbf_housing_rub_a, "housing 735503"},
    {0x73571f, signature2, mbf_housing_rub_b, "housing 73571f"},
    {0x735ab5, signature2, mbf_housing_expert, "housing 735ab5"},
    {0x735c4d, signature2, mbf_housing_expert_confirm, "housing 735c4d"},
    {0x181ddd, signature3, mbf_housing_local_a, "housing 181ddd"},
    {0x181fa8, signature3, mbf_housing_local_b, "housing 181fa8"},
    {0x1821e5, signature3, mbf_housing_world_a, "housing 1821e5"},
    {0x1823c3, signature3, mbf_housing_world_b, "housing 1823c3"},
    {0x2d5ab4, signature4, mbf_housing_gate, "housing 2d5ab4"},
    {0x2d5b2b, signature5, mbf_housing_move, "housing 2d5b2b"},
    {0x178e21, signature6, mbf_housing_demolish, "housing 178e21"},
    {0x4cb53f, signature7, mbf_housing_display, "housing 4cb53f"},
    {0x17539c, signature8, mbf_housing_create, "housing 17539c"},
};
static_assert(std::size(reads) == std::size(mbf_housing_resume));
} // namespace
bool install(const TsmHost& host) noexcept {
    if (!host.exeBase || host.exeSize != 0xae9000 || !host.installInlineHook || !host.log ||
        mbf_housing_resume[0])
        return false;
    for (const auto& site : reads) {
        if (std::memcmp(host.exeBase + site.rva, site.bytes.data(), site.bytes.size()) != 0) {
            host.log("ModularFramework unexpected bytes at %s", site.name);
            return false;
        }
    }

    static void* trampolines[std::size(reads)]{};
    for (size_t i = 0; i < std::size(reads); ++i) {
        const auto& site = reads[i];
        auto* entry = host.exeBase + site.rva;
        mbf_housing_resume[i] = entry + site.bytes.size();
        if (!host.installInlineHook(entry, reinterpret_cast<void*>(site.entry), &trampolines[i],
                                    site.bytes.data(), site.bytes.size(), site.name)) {
            host.log("ModularFramework could not install %s", site.name);
            return false;
        }
    }
    return true;
}
} // namespace mbf::native::housing
