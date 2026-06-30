#include "console.h"

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <cstdio>

namespace wolvot {

static bool g_attached = false;

bool attach_console() {
    if (g_attached) return true;

    if (!AllocConsole()) {
        // Already have one (rare for a game DLL) — try AttachConsole.
        if (!AttachConsole(ATTACH_PARENT_PROCESS)) {
            return false;
        }
    }
    SetConsoleTitleA("Wolvot DLL Console");

    FILE* dummy = nullptr;
    freopen_s(&dummy, "CONOUT$", "w", stdout);
    freopen_s(&dummy, "CONOUT$", "w", stderr);
    freopen_s(&dummy, "CONIN$",  "r", stdin);
    setvbuf(stdout, nullptr, _IONBF, 0);
    setvbuf(stderr, nullptr, _IONBF, 0);

    // Some games steal focus on launch; make sure the console window
    // is shown after the game finishes its startup splash.
    HWND hwnd = GetConsoleWindow();
    if (hwnd) ShowWindow(hwnd, SW_SHOW);

    g_attached = true;
    std::fputs("=== Wolvot Console attached ===\n", stdout);
    std::fflush(stdout);
    return true;
}

} // namespace wolvot
