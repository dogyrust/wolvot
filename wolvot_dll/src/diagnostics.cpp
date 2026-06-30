#include "diagnostics.h"
#include "offsets.h"
#include "mem_util.h"
#include "logger.h"

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <Psapi.h>

#include <cstdint>
#include <cstdio>
#include <cstring>

namespace wolvot {

// Get base address of RocketLeague.exe (the main module we're injected into).
static uintptr_t get_rl_base() {
    HMODULE hmod = GetModuleHandleA(nullptr);
    return (uintptr_t)hmod;
}

// Hex+ASCII dump of `len` bytes at `addr` to the logger, one 16-byte
// line at a time. Safely handles unreadable pages.
static void hex_dump(uintptr_t addr, size_t len, const char* label) {
    LOG("--- %s @ 0x%p (%zu bytes) ---", label, (void*)addr, len);
    for (size_t row = 0; row < len; row += 16) {
        char hex[16 * 3 + 1] = {};
        char asc[17] = {};
        size_t take = (len - row) >= 16 ? 16 : (len - row);
        for (size_t i = 0; i < take; ++i) {
            uint8_t b = safe_read<uint8_t>(addr + row + i, 0xCC);
            std::snprintf(hex + i * 3, 4, "%02X ", b);
            asc[i] = (b >= 0x20 && b < 0x7F) ? (char)b : '.';
        }
        LOG("  +0x%03zX  %-48s  %s", row, hex, asc);
    }
}

bool run_diagnostics() {
    LOG("=== Wolvot Diagnostics ===");

    if (!OFFSETS_VALID) {
        LOG("OFFSETS_VALID is false. Edit src/offsets.h and rebuild.");
        return false;
    }

    const uintptr_t base = get_rl_base();
    const uintptr_t gnames_addr   = base + RVA_GNAMES;
    const uintptr_t gobjects_addr = base + RVA_GOBJECTS;

    LOG("Module base   = 0x%p", (void*)base);
    LOG("GNames   addr = 0x%p  (RVA 0x%llX)", (void*)gnames_addr,   (unsigned long long)RVA_GNAMES);
    LOG("GObjects addr = 0x%p  (RVA 0x%llX)", (void*)gobjects_addr, (unsigned long long)RVA_GOBJECTS);

    // --- TArray layout: { void* Data; int32 Count; int32 Max; } ---
    // We log Data, Count, Max for both arrays. If Data is null or
    // Count is wildly wrong, RVAs are stale.

    uintptr_t gobj_data  = safe_read<uintptr_t>(gobjects_addr + 0,  0);
    int32_t   gobj_count = safe_read<int32_t>  (gobjects_addr + 8,  0);
    int32_t   gobj_max   = safe_read<int32_t>  (gobjects_addr + 12, 0);
    LOG("GObjects TArray: Data=0x%p  Count=%d  Max=%d",
        (void*)gobj_data, gobj_count, gobj_max);

    uintptr_t gnames_data  = safe_read<uintptr_t>(gnames_addr + 0,  0);
    int32_t   gnames_count = safe_read<int32_t>  (gnames_addr + 8,  0);
    int32_t   gnames_max   = safe_read<int32_t>  (gnames_addr + 12, 0);
    LOG("GNames   TArray: Data=0x%p  Count=%d  Max=%d",
        (void*)gnames_data, gnames_count, gnames_max);

    if (gobj_data == 0 || gobj_count <= 0 || gobj_count > 5'000'000) {
        LOG("GObjects looks invalid. RVAs may be stale.");
    }
    if (gnames_data == 0 || gnames_count <= 0 || gnames_count > 5'000'000) {
        LOG("GNames looks invalid. RVAs may be stale.");
    }

    // --- Dump first few GNames entries ---
    // FNameEntry layout varies by UE3 build. Common RL form:
    //   +0x00 ..  flags/hash padding
    //   +0x10  int32 Index
    //   +0x18  char  Name[..]   (or +0x10, depends on build)
    // We dump raw bytes so the layout can be read off directly.
    if (gnames_data) {
        LOG("");
        LOG("=== First 16 GNames entries ===");
        for (int i = 0; i < 16; ++i) {
            uintptr_t entry_ptr = safe_read<uintptr_t>(gnames_data + i * sizeof(uintptr_t), 0);
            if (entry_ptr == 0) {
                LOG("[%d] (null entry)", i);
                continue;
            }
            char label[64];
            std::snprintf(label, sizeof(label), "GNames[%d] entry", i);
            hex_dump(entry_ptr, 0x40, label);
        }
    }

    // --- Dump first few GObjects entries ---
    if (gobj_data) {
        LOG("");
        LOG("=== First 8 GObjects entries (0x80 bytes each) ===");
        int dumped = 0;
        for (int i = 0; i < 32 && dumped < 8; ++i) {
            uintptr_t obj_ptr = safe_read<uintptr_t>(gobj_data + i * sizeof(uintptr_t), 0);
            if (obj_ptr == 0) continue;  // null slots are normal
            char label[64];
            std::snprintf(label, sizeof(label), "GObjects[%d] object", i);
            hex_dump(obj_ptr, 0x80, label);
            dumped++;
        }
    }

    LOG("=== Diagnostics complete ===");
    return true;
}

} // namespace wolvot
