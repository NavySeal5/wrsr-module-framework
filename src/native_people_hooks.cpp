#include "native_people_hooks.hpp"
#include "native_identity.hpp"
#include "native_status.hpp"
#include <array>
#include <atomic>
#include <cmath>
#include <limits>
#include <tesmio_api.h>

namespace mbf::native {
namespace service_staff {
bool install(const TsmHost&) noexcept;
}
namespace service_capacity {
bool install(const TsmHost&) noexcept;
}
namespace station_warning {
bool install(const TsmHost&) noexcept;
}
namespace housing {
bool install(const TsmHost&) noexcept;
}
namespace staff_recipe {
bool install(const TsmHost&) noexcept;
}
namespace staff_controls {
bool install(const TsmHost&) noexcept;
}
namespace staff_roles {
bool install(const TsmHost&) noexcept;
}

namespace {

using Kind = people::Kind;
using Byte = unsigned char;
std::uintptr_t image_base{};
bool active(Route route) noexcept {
    return status(route) == Availability::ready;
}
bool active(Kind kind) noexcept {
    switch (kind) {
    case Kind::worker:
    case Kind::educated:
        return active(Route::workforce);
    case Kind::residence:
        return active(Route::housing);
    case Kind::passenger:
        return active(Route::passengers);
    case Kind::service:
        return active(Route::services);
    }
    return false;
}
// Keep the selection, caption and actual work on the same limit if a
// site-specific contribution hook failed. Call inside the guarded read.
bool staff_supported(const Identity& id) noexcept {
    const auto* definition = id.definition;
    const auto type = id.type;
    int ratio{};
    std::memcpy(&ratio, definition + 0xa24, 4);
    if (ratio > 0 && !active(Route::services))
        return false;
    if (active(Route::factory_staff))
        return true;
    // Keep this check aligned with staff_recipe::production_site.
    if (type == 7 || type == 0x5C) {
        int subtype{};
        std::memcpy(&subtype, definition + 0x370, sizeof(subtype));
        return type == 7 ? subtype == 4 : subtype != 8 && subtype != 9;
    }
    return type != 6 && type != 0x11 && type != 0x46 && type != 0x61 && type != 0x62;
}
const Byte* caption_site(const Byte* window) noexcept {
    __try {
        const Byte* site{};
        std::memcpy(&site, window + 0x240, sizeof site);
        return site;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}
std::optional<Kind> caption_kind(const Byte* site, const Identity& id, int selected, int maximum,
                                 std::uintptr_t caller) noexcept {
    __try {
        if (!staff_supported(id))
            return {};
        std::array<int, 2> counts{}, limits{};
        std::memcpy(counts.data(), site + 0xDEC, 2 * sizeof(int));
        std::memcpy(limits.data(), id.definition + 0xA1C, 2 * sizeof(int));
        const bool worker = selected == counts[0] && maximum == limits[0];
        const bool educated = selected == counts[1] && maximum == limits[1];
        return people::caption_role(caller - image_base, worker, educated);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return {};
    }
}
bool metadata(const void* building, const Identity& id, Kind kind, int& maximum, int& staff) noexcept {
    __try {
        if (kind == Kind::residence || kind == Kind::passenger)
            return id.type == (kind == Kind::residence ? 2u : 1u);
        if (kind == Kind::service)
            std::memcpy(&staff, static_cast<const Byte*>(building) + 0xDEC, 4);
        else {
            if (!staff_supported(id))
                return false;
            std::memcpy(&maximum, id.definition + (kind == Kind::worker ? 0xA1C : 0xA20), 4);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
} // namespace
int people::staff_design(const Identity& id, Kind kind) noexcept {
    int maximum{}, unused{};
    return active(Route::workforce) && metadata(nullptr, id, kind, maximum, unused) ? maximum : 0;
}
// Resolve both limits against the same inventory revision for one click.
people::StaffLimits people::staff_limits(const void* building, int workers, int educated) noexcept {
    const StaffLimits design{workers, educated};
    if (!active(Route::workforce))
        return design;
    Identity id;
    const auto requestMask = (workers > 0 ? queries::workers : 0u) | (educated > 0 ? queries::educated : 0u);
    const auto effects = site_effects(building, requestMask, &id);
    if (!effects || (workers > 0 && staff_design(id, Kind::worker) != workers) ||
        (educated > 0 && staff_design(id, Kind::educated) != educated))
        return design;
    return {limit(*effects, Kind::worker, workers, workers, 0),
            limit(*effects, Kind::educated, educated, educated, 0)};
}
extern "C" {
void* mbf_people_resume[34]{};
void* mbf_people_constant{};
void* mbf_people_ui{};
void mbf_people_sim();
void mbf_people_display();
void mbf_people_home_a();
void mbf_people_home_b();
void mbf_people_service();
void mbf_people_workers();
void mbf_people_educated();
void mbf_people_ratio();
void mbf_people_station_a();
void mbf_people_station_b();
void mbf_people_station_c();
void mbf_people_station_d();
void mbf_people_18abd4();
void mbf_people_1982f7();
void mbf_people_19918a();
void mbf_people_199a2f();
void mbf_people_19d7ed();
void mbf_people_19e59d();
void mbf_people_1eda05();
void mbf_people_19cc8f();
void mbf_people_19c4ef();
void mbf_people_18b8c3();
void mbf_people_1965e3();
void mbf_people_196ea6();
void mbf_people_1978b1();
void mbf_people_8769cb();
void mbf_people_876a24();
void mbf_people_876b8e();
void mbf_people_876d03();
void mbf_people_876e13();
void mbf_people_877037();
void mbf_people_7a0e64();
void mbf_people_label();
void mbf_teacher_label();

float mbf_people_quality(const void* building, float original) noexcept {
    if (!active(Route::quality))
        return original;
    Identity id;
    if (auto effects = site_effects(building, queries::quality, &id); effects && id.type == 2)
        return people::quality(*effects, original);
    return original;
}
int mbf_people_limit(const void* building, int original, Kind kind) noexcept {
    if (original <= 0 || !active(kind))
        return original;
    Identity id;
    int maximum{}, staff{};
    if (auto effects = site_effects(building, people::request(kind), &id);
        effects && metadata(building, id, kind, maximum, staff))
        return people::limit(*effects, kind, original, maximum, staff);
    return original;
}
int mbf_service_staff_limit(const void* building, int original, Kind kind) noexcept {
    return active(Route::services) ? mbf_people_limit(building, original, kind) : original;
}
// The school formats the teacher row itself. R14 is the building, even when both roles
// have identical limits. Only replace the two values sent to the formatter.
uint64_t mbf_teacher_caption(const void* building, int selected, int maximum) noexcept {
    Identity id;
    if (active(Route::teachers) && active(Route::workforce) && selected >= 0 && selected <= maximum &&
        maximum > 0) {
        if (const auto effects = site_effects(building, queries::educated, &id);
            effects && people::staff_design(id, Kind::educated) == maximum) {
            const auto design = maximum;
            maximum = people::limit(*effects, Kind::educated, design, design, 0);
            selected = people::project_staff(selected, design, maximum);
        }
    }
    return static_cast<uint32_t>(selected) | (static_cast<uint64_t>(static_cast<uint32_t>(maximum)) << 32);
}
uint64_t mbf_people_caption(const Byte* window, int selected, int maximum, std::uintptr_t caller) noexcept {
    constexpr auto staff = queries::workers | queries::educated;
    if (active(Route::workforce) && window && selected >= 0 && selected <= maximum && maximum > 0 &&
        grid::may_have_effects(staff)) {
        const auto* site = caption_site(window);
        Identity id;
        if (auto effects = site_effects(site, staff, &id))
            if (const auto kind = caption_kind(site, id, selected, maximum, caller)) {
                const auto design = maximum;
                maximum = people::limit(*effects, *kind, design, design, 0);
                selected = people::project_staff(selected, design, maximum);
            }
    }
    return static_cast<uint32_t>(selected) | (static_cast<uint64_t>(static_cast<uint32_t>(maximum)) << 32);
}
float mbf_people_residence(const void* building, float original) noexcept {
    constexpr int exactLimit = 1 << std::numeric_limits<float>::digits;
    if (!active(Route::housing) || !(original >= 1 && original <= exactLimit) ||
        std::floor(original) != original)
        return original;
    const int count = mbf_people_limit(building, static_cast<int>(original), Kind::residence);
    return count <= exactLimit ? static_cast<float>(count) : original;
}
}
namespace {
constexpr Byte home8769cb[]{0x49, 0x8B, 0x80, 0x70, 0x09, 0x00, 0x00, 0x66, 0x0F, 0x6E, 0xCA,
                            0x0F, 0x5B, 0xC9, 0xF3, 0x0F, 0x10, 0x80, 0x8C, 0x00, 0x00, 0x00};
constexpr Byte home876a24[]{0x49, 0x8B, 0x86, 0x70, 0x09, 0x00, 0x00, 0x66, 0x0F, 0x6E, 0xCD,
                            0x0F, 0x5B, 0xC9, 0xF3, 0x0F, 0x10, 0x80, 0x8C, 0x00, 0x00, 0x00};
constexpr Byte home876b8e[]{0x48, 0x8B, 0x82, 0x70, 0x09, 0x00, 0x00, 0x66, 0x41, 0x0F, 0x6E, 0xC8,
                            0x0F, 0x5B, 0xC9, 0xF3, 0x0F, 0x10, 0x80, 0x8C, 0x00, 0x00, 0x00};
constexpr Byte home876d03[]{0x49, 0x8B, 0x80, 0x70, 0x09, 0x00, 0x00, 0x66, 0x41, 0x0F, 0x6E, 0xD9,
                            0x0F, 0x5B, 0xDB, 0xF3, 0x0F, 0x10, 0x88, 0x8C, 0x00, 0x00, 0x00};
constexpr Byte home876e13[]{0x48, 0x8B, 0x82, 0x70, 0x09, 0x00, 0x00, 0x66, 0x0F, 0x6E,
                            0xD9, 0xF3, 0x0F, 0x10, 0x88, 0x8C, 0x00, 0x00, 0x00};
constexpr Byte home877037[]{0x49, 0x8B, 0x83, 0x70, 0x09, 0x00, 0x00, 0x66, 0x0F, 0x6E, 0xD3,
                            0x0F, 0x5B, 0xD2, 0xF3, 0x0F, 0x10, 0x88, 0x8C, 0x00, 0x00, 0x00};
constexpr Byte home7a0e64[]{0x48, 0x8B, 0x86, 0x70, 0x09, 0x00, 0x00, 0xF3,
                            0x0F, 0x2C, 0x88, 0x8C, 0x00, 0x00, 0x00};
constexpr Byte staffLabel[]{0x89, 0x6C, 0x24, 0x48, 0x41, 0x0F, 0x28, 0xD2, 0x48, 0x89, 0x44,
                            0x24, 0x40, 0x48, 0x8B, 0xD7, 0x44, 0x89, 0x74, 0x24, 0x38};
constexpr Byte sim[]{0xf3, 0x0f, 0x10, 0x82, 0xb4, 0x0e, 0, 0, 0xf2, 0x0f, 0x10, 0x1d, 0x8a, 0x93, 0x0d, 0};
constexpr Byte display[]{0xf3, 0x0f, 0x10, 0x86, 0xb4, 0x0e, 0, 0, 0x48, 0x8d, 0x0d, 0xa9, 0xea, 0x23, 0};
constexpr Byte home[]{0x49, 0x8b, 0x82, 0x70, 9, 0, 0, 0xf3, 0x0f, 0x2c, 0x88, 0x8c, 0, 0, 0};
constexpr Byte service[]{0x8b, 0x88, 0x24, 0x0a, 0,    0,    0x0f, 0xaf, 0x8f,
                         0xec, 0x0d, 0,    0,    0x66, 0x0f, 0x6e, 0xc1};
constexpr Byte workers[]{0x44, 0x8b, 0xa3, 0xec, 0x0d, 0,    0, 0x44, 0x2b,
                         0xe0, 0x44, 0x2b, 0xa3, 0x44, 0x0c, 0, 0};
constexpr Byte educated[]{0x44, 0x8b, 0xbb, 0xf0, 0x0d, 0,    0, 0x44, 0x2b,
                          0xf8, 0x44, 0x2b, 0xbb, 0x5c, 0x0c, 0, 0};
constexpr Byte ratio[]{0x66, 0x0f, 0x6e, 0x83, 0xec, 0x0d, 0, 0, 0x0f, 0x5b, 0xc0, 0xf3, 0x0f, 0x5e, 0xf0};
constexpr Byte stationA[]{0x48, 0x8B, 0x80, 0xA8, 3, 0, 0, 0xF3, 0x44, 0x0F, 0x2C, 0xA0, 0x8C, 0, 0, 0};
constexpr Byte stationB[]{0x48, 0x8B, 0x80, 0xA8, 3, 0, 0, 0xF3, 0x44, 0x0F, 0x2C, 0xB8, 0x8C, 0, 0, 0};
constexpr Byte stationC[]{0x48, 0x8B, 0x80, 0xA8, 3, 0, 0, 0xF3, 0x0F, 0x2C, 0x88, 0x8C, 0, 0, 0};
constexpr Byte serviceR14[]{0x49, 0x8B, 0x86, 0x18, 0x03, 0x00, 0x00, 0x66,
                            0x0F, 0x6E, 0xA8, 0x24, 0x0A, 0x00, 0x00};
constexpr Byte serviceRsi[]{0x48, 0x8B, 0x86, 0x18, 0x03, 0x00, 0x00, 0x66,
                            0x0F, 0x6E, 0xA8, 0x24, 0x0A, 0x00, 0x00};
constexpr Byte serviceRbx[]{0x48, 0x8B, 0x83, 0x18, 0x03, 0x00, 0x00, 0x66,
                            0x0F, 0x6E, 0xA8, 0x24, 0x0A, 0x00, 0x00};
constexpr Byte serviceRbx0[]{0x48, 0x8B, 0x83, 0x18, 0x03, 0x00, 0x00, 0x66,
                             0x0F, 0x6E, 0x80, 0x24, 0x0A, 0x00, 0x00};
constexpr Byte serviceRdi[]{0x48, 0x8B, 0xBB, 0x18, 0x03, 0x00, 0x00, 0x66,
                            0x0F, 0x6E, 0xAF, 0x24, 0x0A, 0x00, 0x00};
constexpr Byte serviceWater[]{0x66, 0x0F, 0x6E, 0xAF, 0x24, 0x0A, 0x00, 0x00,
                              0xF3, 0x0F, 0x10, 0x97, 0xC0, 0x09, 0x00, 0x00};
constexpr Byte serviceSchoolA[]{0x66, 0x0F, 0x6E, 0x80, 0x24, 0x0A, 0x00, 0x00,
                                0xF3, 0x44, 0x0F, 0x5E, 0xE1, 0x0F, 0x5B, 0xC0};
constexpr Byte serviceSchoolB[]{0x66, 0x0F, 0x6E, 0x80, 0x24, 0x0A, 0x00, 0x00,
                                0xF3, 0x0F, 0x5E, 0xD1, 0x0F, 0x5B, 0xC0};
constexpr Byte serviceSchoolC[]{0x66, 0x0F, 0x6E, 0x80, 0x24, 0x0A, 0x00, 0x00,
                                0xF3, 0x44, 0x0F, 0x5E, 0xD1, 0x0F, 0x5B, 0xC0};
constexpr Byte teacherLabel[]{0x89, 0x5C, 0x24, 0x48, 0x48, 0x89, 0x44, 0x24, 0x40,
                              0x89, 0x74, 0x24, 0x38, 0x8B, 0x44, 0x24, 0x68};
struct Read {
    Route route;
    unsigned rva;
    std::span<const Byte> bytes;
    void (*entry)();
    const char* name;
};
constexpr Read reads[]{{Route::quality, 0x878406, sim, mbf_people_sim, "residential quality"},
                       {Route::quality, 0x7a2508, display, mbf_people_display, "quality display"},
                       {Route::housing, 0x8718c1, home, mbf_people_home_a, "residential vacancy A"},
                       {Route::housing, 0x871ea1, home, mbf_people_home_b, "residential vacancy B"},
                       {Route::services, 0x19f06d, service, mbf_people_service, "staff service"},
                       {Route::workforce, 0x86752a, workers, mbf_people_workers, "worker vacancies"},
                       {Route::workforce, 0x8670c0, educated, mbf_people_educated, "educated vacancies"},
                       {Route::workforce, 0x867655, ratio, mbf_people_ratio, "worker vacancy ratio"},
                       {Route::passengers, 0x867da9, stationA, mbf_people_station_a, "station arrivals A"},
                       {Route::passengers, 0x869099, stationA, mbf_people_station_b, "station arrivals B"},
                       {Route::passengers, 0x86abea, stationB, mbf_people_station_c, "station arrivals C"},
                       {Route::passengers, 0x86db1e, stationC, mbf_people_station_d, "station arrivals D"},
                       {Route::services, 0x18abd4, serviceR14, mbf_people_18abd4, "service 18abd4"},
                       {Route::services, 0x1982f7, serviceRsi, mbf_people_1982f7, "service 1982f7"},
                       {Route::services, 0x19918a, serviceR14, mbf_people_19918a, "service 19918a"},
                       {Route::services, 0x199a2f, serviceRsi, mbf_people_199a2f, "service 199a2f"},
                       {Route::services, 0x19d7ed, serviceRbx, mbf_people_19d7ed, "service 19d7ed"},
                       {Route::services, 0x19e59d, serviceRbx, mbf_people_19e59d, "service 19e59d"},
                       {Route::services, 0x1eda05, serviceR14, mbf_people_1eda05, "service 1eda05"},
                       {Route::services, 0x19cc8f, serviceRdi, mbf_people_19cc8f, "service 19cc8f"},
                       {Route::services, 0x19c4ef, serviceWater, mbf_people_19c4ef, "service 19c4ef"},
                       {Route::services, 0x18b8c3, serviceRbx0, mbf_people_18b8c3, "service 18b8c3"},
                       {Route::services, 0x1965e3, serviceSchoolA, mbf_people_1965e3, "service 1965e3"},
                       {Route::services, 0x196ea6, serviceSchoolB, mbf_people_196ea6, "service 196ea6"},
                       {Route::services, 0x1978b1, serviceSchoolC, mbf_people_1978b1, "service 1978b1"},
                       {Route::housing, 0x8769cb, home8769cb, mbf_people_8769cb, "housing 8769cb"},
                       {Route::housing, 0x876a24, home876a24, mbf_people_876a24, "housing 876a24"},
                       {Route::housing, 0x876b8e, home876b8e, mbf_people_876b8e, "housing 876b8e"},
                       {Route::housing, 0x876d03, home876d03, mbf_people_876d03, "housing 876d03"},
                       {Route::housing, 0x876e13, home876e13, mbf_people_876e13, "housing 876e13"},
                       {Route::housing, 0x877037, home877037, mbf_people_877037, "housing 877037"},
                       {Route::housing, 0x7a0e64, home7a0e64, mbf_people_7a0e64, "housing 7a0e64"},
                       {Route::workforce, 0x7a61a7, staffLabel, mbf_people_label, "staff caption"},
                       {Route::teachers, 0x766a46, teacherLabel, mbf_teacher_label, "teacher caption"}};
static_assert(std::size(reads) == std::size(mbf_people_resume));

bool install_reads(const TsmHost& host, Route route) noexcept {
    // Preflight each group separately. The stubs keep the native values
    // until every required hook in the group has succeeded.
    for (const auto& site : reads) {
        if (site.route == route &&
            std::memcmp(host.exeBase + site.rva, site.bytes.data(), site.bytes.size()) != 0) {
            host.log("ModularFramework unexpected instructions at %s", site.name);
            return false;
        }
    }
    static void* trampolines[std::size(reads)]{};
    for (size_t i = 0; i < std::size(reads); ++i) {
        const auto& site = reads[i];
        if (site.route != route)
            continue;
        auto* entry = host.exeBase + site.rva;
        mbf_people_resume[i] = entry + site.bytes.size();
        if (!host.installInlineHook(entry, reinterpret_cast<void*>(site.entry), &trampolines[i],
                                    site.bytes.data(), site.bytes.size(), site.name)) {
            host.log("ModularFramework could not install %s", site.name);
            return false;
        }
    }
    return true;
}
void result(const TsmHost& host, Route route, bool ok, const char* label) noexcept {
    report(route, ok);
    if (host.log)
        host.log("ModularFramework %s %s", label, ok ? "enabled" : "disabled");
}
} // namespace

void start_people(const TsmHost& host) noexcept {
    static std::atomic_flag started{};
    if (started.test_and_set())
        return;
    const bool ready = host.log && host.exeBase && host.exeSize == 0xae9000 && host.installInlineHook;
    if (ready) {
        image_base = reinterpret_cast<std::uintptr_t>(host.exeBase);
        mbf_people_constant = host.exeBase + 0x9517a0;
        mbf_people_ui = host.exeBase + 0x9e0fc0;
    }
    const auto bind = [&](Route route) { return ready && install_reads(host, route); };
    result(host, Route::teachers, bind(Route::teachers), "teacher caption");
    const bool quality = bind(Route::quality);
    const bool homes = bind(Route::housing) && housing::install(host);
    const bool passengers = bind(Route::passengers);
    const bool warning = passengers && station_warning::install(host);
    const bool services =
        bind(Route::services) && service_staff::install(host) && service_capacity::install(host);
    const bool staff = bind(Route::workforce) && staff_controls::install(host) && staff_roles::install(host);
    const bool factories = staff && staff_recipe::install(host);

    // Publish the dependencies before activating shared staff reads.
    result(host, Route::quality, quality, "living quality");
    result(host, Route::housing, homes, "housing");
    result(host, Route::passengers, passengers, "passenger admission");
    result(host, Route::passenger_warning, warning, "passenger warning");
    result(host, Route::services, services, "services");
    result(host, Route::factory_staff, factories, "factory staff");
    result(host, Route::workforce, staff, "workforce");
}
} // namespace mbf::native
