"""
find_offsets.py — Locate GNames and GObjects in a running RocketLeague.exe.

Run this once with Rocket League open (in any mode — main menu is fine).
It prints two values: GNames_RVA and GObjects_RVA, relative to the
RocketLeague.exe module base. Paste both into:

    wolvot_dll/src/offsets.h

then rebuild the DLL. Re-run after every RL update.

Dependencies:
    pip install pymem

Source patterns are dated 18/06/2025 and may need refreshing on future
RL builds. If both patterns miss, the script will still try several
legacy fallbacks.
"""

import pymem
import pymem.process
import struct
from typing import Tuple, Optional


# Memory patterns for finding GNames and GObjects.
# Wildcards in patterns are 0x00 bytes; see _pattern_matches.
PATTERNS = {
    # Legacy patterns (fallback)
    'GNames_Legacy1':   b"\x75\x05\xE8\x00\x00\x00\x00\x85\xDB\x75\x31",
    'GObjects_Legacy1': b"\xE8\x00\x00\x00\x00\x8B\x5D\xBF\x48",
    'GNames_Legacy2':   b"\x48\x8B\x05\x6E\xDC\xFC\x01",
    'GObjects_Legacy2': b"\x48\x8B\x05\x33\xF2\x03\x02",
    'GObjects_Legacy3': b"\x48\x89\x05\x00\x00\x00\x00\x4C\x8D\x05\x00\x00\x00\x00\xBA\xFA\x02",

    # Current patterns as of 18/06/2025
    'GObjects_Current': b"\x48\x8B\xC8\x48\x8B\x05\x00\x00\x00\x00\x48\x8B\x0C\xC8",
    'GNames_Current1':  b"\x48\x8B\x0D\x00\x00\x00\x00\x48\x8B\x0C\xC1",
    'GNames_Current2':  b"\x49\x63\x06\x48\x8D\x55\xE8\x48\x8B\x0D\x00\x00\x00\x00\x48\x8B\x0C\xC1",
}

# Expected offset between GNames and GObjects on most RL builds.
EXPECTED_OFFSET = 0x48


def scan_memory_pattern(pm, module_base, module_size, pattern, name="?"):
    try:
        print(f"[*] Scanning for {name} at {hex(module_base)}...")
        dump = pm.read_bytes(module_base, module_size)
        for i in range(len(dump) - len(pattern)):
            if _pattern_matches(dump, i, pattern):
                addr = module_base + i
                print(f"[+] Found {name} at {hex(addr)}")
                return addr
        print(f"[-] Pattern {name} not found")
        return None
    except Exception as e:
        print(f"[!] Scan failed for {name}: {e}")
        return None


def _pattern_matches(dump, start, pattern):
    for j in range(len(pattern)):
        if pattern[j] != 0x00 and dump[start + j] != pattern[j]:
            return False
    return True


def extract_gobjects_address(pm, pat_addr):
    """Current GObjects pattern: 48 8B C8 48 8B 05 ?? ?? ?? ?? 48 8B 0C C8"""
    try:
        off_addr = pat_addr + 6
        rel = struct.unpack("i", pm.read_bytes(off_addr, 4))[0]
        return off_addr + rel + 4
    except Exception as e:
        print(f"[!] Failed to extract GObjects: {e}")
        return None


def extract_gnames_address_method1(pm, pat_addr):
    """Pattern: 48 8B 0D ?? ?? ?? ?? 48 8B 0C C1"""
    try:
        off_addr = pat_addr + 3
        rel = struct.unpack("i", pm.read_bytes(off_addr, 4))[0]
        return off_addr + rel + 4
    except Exception as e:
        print(f"[!] Failed to extract GNames (method 1): {e}")
        return None


def extract_gnames_address_method2(pm, pat_addr):
    """Pattern: 49 63 06 48 8D 55 E8 48 8B 0D ?? ?? ?? ?? 48 8B 0C C1"""
    try:
        off_addr = pat_addr + 10
        rel = struct.unpack("i", pm.read_bytes(off_addr, 4))[0]
        return off_addr + rel + 4
    except Exception as e:
        print(f"[!] Failed to extract GNames (method 2): {e}")
        return None


def extract_gnames_address_legacy(pm, pat_addr):
    try:
        off = pat_addr + 3
        rel = struct.unpack("i", pm.read_bytes(off, 4))[0]
        addr = off + rel + 4 + 0x27
        off = addr + 3
        rel = struct.unpack("i", pm.read_bytes(off, 4))[0]
        return off + rel + 4
    except Exception as e:
        print(f"[!] Legacy GNames extraction failed: {e}")
        return None


def extract_gobjects_address_legacy(pm, pat_addr):
    try:
        off = pat_addr + 1
        rel = struct.unpack("i", pm.read_bytes(off, 4))[0]
        addr = off + rel + 4 + 0x65
        off = addr + 3
        rel = struct.unpack("i", pm.read_bytes(off, 4))[0]
        return off + rel + 4
    except Exception as e:
        print(f"[!] Legacy GObjects extraction failed: {e}")
        return None


def find_gnames_gobjects_offsets() -> Tuple[Optional[int], Optional[int], Optional[int]]:
    """Returns (gnames_rva, gobjects_rva, module_base)."""
    try:
        print("[*] Attaching to RocketLeague.exe...")
        pm = pymem.Pymem("RocketLeague.exe")
        module = pymem.process.module_from_name(pm.process_handle, "RocketLeague.exe")
        base = module.lpBaseOfDll
        size = module.SizeOfImage
        print(f"[*] Module base: {hex(base)}  size: {hex(size)}")

        gnames_addr = None
        gobjects_addr = None

        # ---- Current patterns ----
        print("\n[*] Attempting current patterns...")
        p = scan_memory_pattern(pm, base, size, PATTERNS['GObjects_Current'], "GObjects (Current)")
        if p:
            gobjects_addr = extract_gobjects_address(pm, p)

        p = scan_memory_pattern(pm, base, size, PATTERNS['GNames_Current1'], "GNames (Current m1)")
        if p:
            gnames_addr = extract_gnames_address_method1(pm, p)

        if not gnames_addr:
            p = scan_memory_pattern(pm, base, size, PATTERNS['GNames_Current2'], "GNames (Current m2)")
            if p:
                gnames_addr = extract_gnames_address_method2(pm, p)

        # ---- Legacy fallbacks ----
        if not gnames_addr or not gobjects_addr:
            print("\n[*] Falling back to legacy patterns...")
            if not gnames_addr:
                p = scan_memory_pattern(pm, base, size, PATTERNS['GNames_Legacy1'], "GNames (Legacy 1)")
                if p:
                    gnames_addr = extract_gnames_address_legacy(pm, p)
            if not gobjects_addr:
                p = scan_memory_pattern(pm, base, size, PATTERNS['GObjects_Legacy1'], "GObjects (Legacy 1)")
                if p:
                    gobjects_addr = extract_gobjects_address_legacy(pm, p)

        if not gnames_addr or not gobjects_addr:
            print("\n[*] Trying secondary legacy patterns...")
            for name, pat in PATTERNS.items():
                if name == 'GNames_Legacy2' and not gnames_addr:
                    a = scan_memory_pattern(pm, base, size, pat, name)
                    if a:
                        rel = struct.unpack("i", pm.read_bytes(a + 3, 4))[0]
                        gnames_addr = a + rel + 7
                if name == 'GObjects_Legacy2' and not gobjects_addr:
                    a = scan_memory_pattern(pm, base, size, pat, name)
                    if a:
                        rel = struct.unpack("i", pm.read_bytes(a + 3, 4))[0]
                        gobjects_addr = a + rel + 7

        # ---- Sanity check: GNames and GObjects are usually 0x48 apart ----
        if gnames_addr and gobjects_addr:
            diff = abs(gobjects_addr - gnames_addr)
            if diff != EXPECTED_OFFSET:
                print(f"[?] Unexpected GNames/GObjects diff {hex(diff)} != {hex(EXPECTED_OFFSET)}")
                # If we trust GObjects more (current pattern is well-anchored), derive GNames
                derived = gobjects_addr - EXPECTED_OFFSET
                print(f"[*] Using derived GNames = {hex(derived)}")
                gnames_addr = derived

            return (gnames_addr - base, gobjects_addr - base, base)

        return (None, None, base)

    except Exception as e:
        print(f"[!] Error: {e}")
        return (None, None, None)


def main():
    print("=" * 60)
    print("Wolvot DLL — Rocket League Offset Finder")
    print("=" * 60)

    gnames_rva, gobjects_rva, base = find_gnames_gobjects_offsets()

    print()
    print("=" * 60)
    if gnames_rva is not None and gobjects_rva is not None:
        print("RESULT: paste this block into wolvot_dll/src/offsets.h")
        print("=" * 60)
        print()
        print("// Generated by tools/find_offsets.py")
        print("// Re-run after every Rocket League update.")
        print("#pragma once")
        print("#include <cstdint>")
        print("namespace wolvot {")
        print(f"constexpr uintptr_t RVA_GNAMES   = 0x{gnames_rva:X};")
        print(f"constexpr uintptr_t RVA_GOBJECTS = 0x{gobjects_rva:X};")
        print("}")
        print()
        print("(Absolute addresses for this session were:")
        print(f"   GNames   = {hex(base + gnames_rva)}")
        print(f"   GObjects = {hex(base + gobjects_rva)})")
    else:
        print("FAILED — no patterns matched.")
        print("=" * 60)
        print("Likely causes:")
        print("  - Rocket League is not running, or you don't have access.")
        print("  - RL has been updated and the patterns need refreshing.")
        print("  - You need to run this script as Administrator.")


if __name__ == "__main__":
    main()
