#pragma once
// ============================================================
// offsets.h — RL-build-specific constants
//
// Re-generate this file after every Rocket League update by running:
//     python tools/find_offsets.py
// with RocketLeague.exe open. Paste the script output here.
//
// As long as GNames and GObjects are correct, the DLL discovers
// everything else (game event, ball, cars, field offsets) via UE3
// reflection at runtime.
// ============================================================
#include <cstdint>

namespace wolvot {

// ---- Set to true once the values below have been generated for the
// current Rocket League build. While false, the DLL idles and never
// dereferences game memory (so it cannot crash RL).
constexpr bool OFFSETS_VALID = true;

// Module-relative virtual addresses (RVAs). Get these from
// tools/find_offsets.py.
// Verified: RL build current as of 18/06/2025
constexpr uintptr_t RVA_GNAMES   = 0x24170E8;
constexpr uintptr_t RVA_GOBJECTS = 0x2417130;

} // namespace wolvot
