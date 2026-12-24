#pragma once
#include "native_chain.hpp"
#include <tesmio_api.h>
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
namespace mbf::native {
template <size_t N>
bool install_chain(const TsmHost* host, unsigned rva, const unsigned char (&original)[N], void* detour,
                   void** previous, const char* name) {
    if (rva > host->exeSize || N > host->exeSize - rva || !host->installInlineHook)
        return false;
    auto* entry = host->exeBase + rva;
    unsigned char expected[N]{};
    std::memcpy(expected, entry, N);
    const auto stolen = chain_size(expected, original);
    if (!stolen)
        return false;
    void* target = entry;
    if (stolen == 14)
        std::memcpy(&target, expected + 6, sizeof(target));
    HMODULE module{};
    MEMORY_BASIC_INFORMATION info{};
    char path[MAX_PATH]{};
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            static_cast<const char*>(target), &module) ||
        !VirtualQuery(target, &info, sizeof(info)) || info.Type != MEM_IMAGE ||
        !(info.Protect &
          (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) ||
        !GetModuleFileNameA(module, path, MAX_PATH))
        return false;
    host->log("ModularFramework %s chain %s at %p", name, path, target);
    return host->installInlineHook(entry, detour, previous, expected, stolen, name) != 0;
}
} // namespace mbf::native
