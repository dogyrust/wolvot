#pragma once
// ============================================================
// pattern_scanner.h — AOB pattern scanner for finding game addresses
// ============================================================

#include <cstdint>
#include <vector>
#include <string>

namespace wolvot {

// Scan a module for an AOB pattern with mask
// pattern: byte array
// mask: "x" = match, "?" = wildcard
// Returns address of first match, or 0 if not found
uintptr_t pattern_scan(uintptr_t module_base, size_t module_size,
                        const uint8_t* pattern, const char* mask);

// Convenience: scan from a string like "48 8B 05 ?? ?? ?? ?? 48 85 C0"
uintptr_t pattern_scan_str(uintptr_t module_base, size_t module_size,
                            const char* pattern_str);

// Get module base address and size by name
bool get_module_info(const char* module_name, uintptr_t& base, size_t& size);

// Resolve a RIP-relative address (common in x64 code)
// instruction at 'addr' has a 32-bit relative offset at 'offset' bytes in,
// instruction total length is 'instr_len'
inline uintptr_t resolve_rip(uintptr_t addr, int offset, int instr_len) {
    int32_t rip_offset = *(int32_t*)(addr + offset);
    return addr + instr_len + rip_offset;
}

} // namespace wolvot
