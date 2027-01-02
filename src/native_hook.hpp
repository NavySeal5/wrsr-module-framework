#pragma once
#include "native_chain.hpp"
#include <tesmio_api.h>
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "grml_chain.hpp"
#include <windows.h>
namespace mbf::native {
inline bool check_chain_target(const TsmHost* host, void* target, unsigned rva, const char* name) {
    HMODULE module{};
    MEMORY_BASIC_INFORMATION info{};
    char path[MAX_PATH]{};
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            static_cast<const char*>(target), &module) ||
        !VirtualQuery(target, &info, sizeof(info)) || info.Type != MEM_IMAGE ||
        !(info.Protect &
          (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) ||
        !GetModuleFileNameA(module, path, MAX_PATH)) {
        host->log("ModularFramework %s invalid hook target %p at RVA %X", name, target, rva);
        return false;
    }
    host->log("ModularFramework %s chain %s at %p", name, path, target);
    return true;
}
template <size_t N>
bool install_chain(const TsmHost* host, unsigned rva, const unsigned char (&original)[N], void* detour,
                   void** previous, const char* name) {
    if (!host || !host->exeBase || !host->log || rva > host->exeSize || N > host->exeSize - rva ||
        !host->installInlineHook)
        return false;
    auto* entry = host->exeBase + rva;
    unsigned char expected[N]{};
    std::memcpy(expected, entry, N);
    auto chain = inspect_chain(expected, original);
    void* target = entry;
    if (chain.redirected)
        std::memcpy(&target, expected + 6, sizeof(target));
    if (!chain.length && expected[0] == 0xe9 &&
        grml_chain::bridge(reinterpret_cast<const void*>(host->installInlineHook))) {
        target = grml_chain::destination(entry, expected, original);
        if (target && target != detour)
            chain.length = N;
    }
    if (!chain.length) {
        host->log("ModularFramework %s unexpected instructions at RVA %X", name, rva);
        return false;
    }
    if (!check_chain_target(host, target, rva, name))
        return false;
    return host->installInlineHook(entry, detour, previous, expected, chain.length, name) != 0;
}
} // namespace mbf::native
