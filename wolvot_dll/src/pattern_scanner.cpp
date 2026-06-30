#include "pattern_scanner.h"
#include "logger.h"

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <Psapi.h>
#include <cstring>

namespace wolvot {

bool get_module_info(const char* module_name, uintptr_t& base, size_t& size) {
    HMODULE hmod = nullptr;

    if (module_name == nullptr || module_name[0] == '\0') {
        // Get main module
        hmod = GetModuleHandleA(nullptr);
    } else {
        hmod = GetModuleHandleA(module_name);
    }

    if (!hmod) {
        LOG("Module not found: %s", module_name ? module_name : "(main)");
        return false;
    }

    MODULEINFO mi = {};
    if (!GetModuleInformation(GetCurrentProcess(), hmod, &mi, sizeof(mi))) {
        LOG("GetModuleInformation failed for %s", module_name ? module_name : "(main)");
        return false;
    }

    base = (uintptr_t)mi.lpBaseOfDll;
    size = mi.SizeOfImage;
    LOG("Module %s: base=0x%p size=0x%zX",
        module_name ? module_name : "(main)", (void*)base, size);
    return true;
}

uintptr_t pattern_scan(uintptr_t module_base, size_t module_size,
                        const uint8_t* pattern, const char* mask) {
    size_t pattern_len = strlen(mask);

    for (size_t i = 0; i <= module_size - pattern_len; ++i) {
        bool found = true;
        for (size_t j = 0; j < pattern_len; ++j) {
            if (mask[j] == 'x' && ((uint8_t*)(module_base + i))[j] != pattern[j]) {
                found = false;
                break;
            }
        }
        if (found) {
            uintptr_t result = module_base + i;
            LOG("Pattern found at 0x%p", (void*)result);
            return result;
        }
    }

    LOG("Pattern not found!");
    return 0;
}

uintptr_t pattern_scan_str(uintptr_t module_base, size_t module_size,
                            const char* pattern_str) {
    // Parse "48 8B 05 ?? ?? ?? ?? 48 85 C0" format
    std::vector<uint8_t> pattern;
    std::string mask;

    const char* p = pattern_str;
    while (*p) {
        while (*p == ' ') ++p;
        if (*p == '\0') break;

        if (*p == '?') {
            pattern.push_back(0);
            mask += '?';
            ++p;
            if (*p == '?') ++p; // skip second '?'
        } else {
            char hex[3] = {p[0], p[1], 0};
            pattern.push_back((uint8_t)strtol(hex, nullptr, 16));
            mask += 'x';
            p += 2;
        }
    }

    LOG("Scanning for pattern (%zu bytes): %s", pattern.size(), pattern_str);
    return pattern_scan(module_base, module_size, pattern.data(), mask.c_str());
}

} // namespace wolvot
