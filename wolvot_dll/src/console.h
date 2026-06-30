#pragma once
// ============================================================
// console.h — Allocate a console window for the host process so
// log output is visible live, without needing DebugView.
// ============================================================

namespace wolvot {

// AllocConsole + redirect stdout/stderr to it. Idempotent.
// Returns true if a console is attached afterwards.
bool attach_console();

} // namespace wolvot
