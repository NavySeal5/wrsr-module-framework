#pragma once
#include <Windows.h>
#include <bit>
#include <cstdint>
#include <cstring>
#include <span>
#include <tesmio_api.h>

namespace mbf::native::calls {
using Byte = unsigned char;
struct Chain {
    std::uintptr_t target{};      // Call this after the replacement.
    std::uintptr_t destination{}; // Final code, for the log.
};
inline HMODULE module_at(std::uintptr_t address) noexcept {
    HMODULE module{};
    return GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                  GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                              std::bit_cast<LPCWSTR>(address), &module)
               ? module
               : nullptr;
}
inline bool executable(std::uintptr_t address, std::size_t size) noexcept {
    MEMORY_BASIC_INFORMATION m{};
    constexpr DWORD allowed = PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    return VirtualQuery(std::bit_cast<const void*>(address), &m, sizeof(m)) == sizeof(m) &&
           m.State == MEM_COMMIT && (m.Protect & allowed) && !(m.Protect & PAGE_GUARD) &&
           address >= reinterpret_cast<std::uintptr_t>(m.BaseAddress) &&
           address - reinterpret_cast<std::uintptr_t>(m.BaseAddress) <= m.RegionSize &&
           size <= m.RegionSize - (address - reinterpret_cast<std::uintptr_t>(m.BaseAddress));
}
// Accept the original target, a loaded module or a relay to the game or a module.
inline bool chain(const TsmHost& host, unsigned site, unsigned original, Chain& out) noexcept {
    if (!host.exeBase || !host.readablePtr || site > host.exeSize || 5 > host.exeSize - site ||
        original >= host.exeSize)
        return false;
    const auto base = reinterpret_cast<std::uintptr_t>(host.exeBase);
    const auto* code = host.exeBase + site;
    if (!host.readablePtr(code, 5) || code[0] != 0xE8)
        return false;
    std::int32_t relative{};
    std::memcpy(&relative, code + 1, sizeof(relative));
    const auto target = base + site + 5 + static_cast<std::intptr_t>(relative);
    const auto in_game = [&](std::uintptr_t address) {
        return address >= base && address - base < host.exeSize;
    };
    out = {target, target};
    if (target == base + original)
        return true;
    if (in_game(target))
        return false;
    if (module_at(target) && executable(target, 1))
        return true;
    constexpr Byte jump[]{0xFF, 0x25, 0, 0, 0, 0};
    constexpr std::size_t relaySize = sizeof(jump) + sizeof(std::uintptr_t);
    const auto* relay = std::bit_cast<const Byte*>(target);
    if (!executable(target, relaySize) || std::memcmp(relay, jump, sizeof(jump)) != 0)
        return false;
    std::memcpy(&out.destination, relay + sizeof(jump), sizeof(out.destination));
    return in_game(out.destination) ? out.destination == base + original
                                    : module_at(out.destination) != nullptr && executable(out.destination, 1);
}

inline void log_chain(const TsmHost& host, const char* label, unsigned site, const Chain& found) noexcept {
    char path[MAX_PATH]{};
    GetModuleFileNameA(module_at(found.destination), path, MAX_PATH);
    host.log("ModularFramework %s chain %X %s at %p", label, site, path,
             std::bit_cast<void*>(found.destination));
}

struct Patch {
    unsigned site, original;
    const void* callback;
    std::uintptr_t* previous;
    Chain found{};
    Byte* relay{};
    DWORD protection{};
};
inline bool install_calls(const TsmHost& host, std::span<Patch> patches, const char* label) noexcept {
    if (!host.allocNear || !host.log || patches.empty())
        return false;
    for (auto& p : patches) {
        if (!p.callback || !p.previous || !chain(host, p.site, p.original, p.found)) {
            host.log("ModularFramework %s: unknown call at %X", label, p.site);
            return false;
        }
        auto* site = host.exeBase + p.site;
        p.relay = host.allocNear(site, 14);
        const auto distance =
            reinterpret_cast<std::intptr_t>(p.relay) - reinterpret_cast<std::intptr_t>(site + 5);
        if (!p.relay || distance < INT32_MIN || distance > INT32_MAX)
            return false;
        constexpr Byte jump[]{0xFF, 0x25, 0, 0, 0, 0};
        std::memcpy(p.relay, jump, sizeof(jump));
        std::memcpy(p.relay + sizeof(jump), &p.callback, sizeof(p.callback));
        FlushInstructionCache(GetCurrentProcess(), p.relay, 14);
    }
    std::size_t open = 0;
    while (open < patches.size() && VirtualProtect(host.exeBase + patches[open].site, 5,
                                                   PAGE_EXECUTE_READWRITE, &patches[open].protection))
        ++open;
    const bool all = open == patches.size();
    for (auto& p : patches) {
        if (!all)
            break;
        auto* site = host.exeBase + p.site;
        *p.previous = p.found.target; // Store the target before the call goes live.
        const auto relative = static_cast<std::int32_t>(reinterpret_cast<std::intptr_t>(p.relay) -
                                                        reinterpret_cast<std::intptr_t>(site + 5));
        std::memcpy(site + 1, &relative, sizeof(relative));
        FlushInstructionCache(GetCurrentProcess(), site, 5);
        log_chain(host, label, p.site, p.found);
    }
    while (open > 0) {
        --open;
        DWORD ignored{};
        VirtualProtect(host.exeBase + patches[open].site, 5, patches[open].protection, &ignored);
    }
    return all;
}
} // namespace mbf::native::calls
