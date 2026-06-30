#pragma once
// ============================================================
// diagnostics.h — One-shot diagnostic dump.
//
// Reads GObjects and GNames using the RVAs from offsets.h and writes
// a hex+ASCII dump of the first several entries to the log. Used to
// confirm UObject and FNameEntry layout on the current RL build
// before committing to a reflection walker.
// ============================================================

namespace wolvot {

// Returns true if GObjects/GNames look plausible (non-zero data ptr,
// reasonable count). Side effect: writes a full dump to the logger.
bool run_diagnostics();

} // namespace wolvot
