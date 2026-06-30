#pragma once
// ============================================================
// mem_util.h — Safe in-process memory reads.
//
// We're inside RocketLeague.exe; any wild dereference crashes the
// whole game. Every read of game memory MUST go through safe_read.
// ============================================================

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <cstdint>
#include <cstring>

namespace wolvot {

// Query the page containing [addr, addr+size) and confirm it is
// committed and readable. Returns false on any uncommitted, guarded,
// or no-access region, or if the region ends before addr+size.
inline bool is_readable(uintptr_t addr, size_t size) {
    if (addr == 0) return false;
    MEMORY_BASIC_INFORMATION mbi = {};
    if (VirtualQuery((LPCVOID)addr, &mbi, sizeof(mbi)) == 0) return false;
    if (mbi.State != MEM_COMMIT) return false;
    if (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) return false;
    const DWORD readable =
        PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY |
        PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    if ((mbi.Protect & readable) == 0) return false;
    const uintptr_t region_end = (uintptr_t)mbi.BaseAddress + mbi.RegionSize;
    return (addr + size) <= region_end;
}

// Read T from process memory; returns fallback if the page is not
// readable. NEVER crashes the host process.
template <typename T>
inline T safe_read(uintptr_t addr, T fallback = T{}) {
    if (!is_readable(addr, sizeof(T))) return fallback;
    T out;
    std::memcpy(&out, (const void*)addr, sizeof(T));
    return out;
}

// Read a pointer; returns 0 on failure.
inline uintptr_t safe_read_ptr(uintptr_t addr) {
    return safe_read<uintptr_t>(addr, 0);
}

} // namespace wolvot
