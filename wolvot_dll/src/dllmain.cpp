// ============================================================
// dllmain.cpp — Wolvot v4 DLL Entry Point
//
// This DLL is injected into RocketLeague.exe by ChairFBI.
// On DLL_PROCESS_ATTACH:
//   1. Spawn worker thread
//   2. Init logger
//   3. Load neural network weights
//   4. Find game objects via pattern scanning
//   5. Enter main bot loop: read state → build obs → infer → write controls
// ============================================================

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>

#include "logger.h"
#include "neural_net.h"
#include "obs_builder.h"
#include "action_table.h"
#include "game_reader.h"
#include "input_writer.h"
#include "game_state.h"
#include "constants.h"
#include "diagnostics.h"
#include "reflection.h"
#include "console.h"

#include <cstdio>
#include <string>
#include <thread>
#include <atomic>
#include <chrono>

namespace wolvot {

static std::atomic<bool> g_running{false};
static HANDLE g_thread = nullptr;

// Get the directory where the DLL is loaded from
static std::string get_dll_dir() {
    char path[MAX_PATH] = {};
    HMODULE hmod = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                       GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCSTR)&get_dll_dir, &hmod);
    GetModuleFileNameA(hmod, path, MAX_PATH);
    std::string dir(path);
    size_t pos = dir.find_last_of("\\/");
    if (pos != std::string::npos) dir = dir.substr(0, pos + 1);
    return dir;
}

// Main bot thread
static DWORD WINAPI bot_thread(LPVOID) {
    // Give the game a moment to fully load
    Sleep(3000);

    std::string dll_dir = get_dll_dir();
    std::string log_path = dll_dir + "wolvot_log.txt";
    std::string weights_path = dll_dir + "wolvot_weights.bin";

    // Open a console window so the user can watch progress live.
    // Safe to call here (off the loader-lock path, on our worker thread).
    attach_console();

    Logger::get().init(log_path.c_str());
    LOG("=== Wolvot v4 DLL Loaded ===");
    LOG("DLL directory: %s", dll_dir.c_str());

    // One-shot diagnostic dump. Confirms GNames/GObjects RVAs from
    // offsets.h are valid on this RL build and exposes UObject /
    // FNameEntry byte layout for verification.
    run_diagnostics();

    // Reflection smoke test: locate game objects by class name.
    reflection_probe();

    // ---- Load neural network ----
    NeuralNet net;
    if (!net.load(weights_path)) {
        LOG("FATAL: Failed to load weights from %s", weights_path.c_str());
        LOG("Make sure wolvot_weights.bin is in the same directory as the DLL");

        // Also try common fallback paths
        const char* fallback_paths[] = {
            "C:\\wolvot\\wolvot_weights.bin",
            "wolvot_weights.bin",
        };
        bool loaded = false;
        for (auto fp : fallback_paths) {
            LOG("Trying fallback: %s", fp);
            if (net.load(fp)) {
                loaded = true;
                break;
            }
        }
        if (!loaded) {
            // Don't exit the thread — we still want the diagnostic
            // and reflection output to be visible, and the user may
            // drop the weights file in later. Idle but keep dumping
            // a live status so the user can see when the car/ball/
            // game event actually spawn.
            LOG("Weights not found. Live-probing every 2s until weights appear.");
            while (g_running.load()) {
                log_live_status();
                Sleep(2000);
            }
            return 0;
        }
    }

    LOG("Neural network loaded: %d actions", net.get_num_actions());

    // ---- Init game reader ----
    GameReader reader;
    if (!reader.init()) {
        LOG("WARNING: GameReader init incomplete — some features may not work");
    }

    // ---- Init input writer ----
    InputWriter writer;
    if (!writer.init()) {
        LOG("WARNING: InputWriter init incomplete — controls won't be injected");
    }

    // ---- Init obs builder ----
    ObsBuilder obs_builder;

    // ---- Bot state ----
    GameState game_state = {};
    float prev_action[ACTION_DIM] = {};
    float obs[OBS_SIZE + 32] = {};  // +32 padding for safety
    int obs_len = 0;

    int tick_counter = 0;
    bool update_action = true;
    ControllerState controls = {};

    LOG("Entering main bot loop...");

    // Track when we last logged the live status while idle.
    auto last_live_log = std::chrono::steady_clock::now() - std::chrono::seconds(60);

    // ---- Main loop ----
    while (g_running.load()) {
        // Tick at ~120 Hz to match game tick rate
        auto frame_start = std::chrono::high_resolution_clock::now();

        // Read game state
        if (!reader.read(game_state)) {
            // Not in a match (or offsets unknown). Print a live
            // reflection status every 2 seconds so the user can see
            // when the ball / car / game event appear.
            auto now = std::chrono::steady_clock::now();
            if (now - last_live_log >= std::chrono::seconds(2)) {
                log_live_status();
                last_live_log = now;
            }
            Sleep(500);
            continue;
        }

        int bot_idx = reader.get_bot_index();
        if (bot_idx < 0 || bot_idx >= game_state.num_players) {
            Sleep(100);
            continue;
        }

        // Tick skip logic (matches Python bot: tick_skip=8)
        tick_counter++;

        if (update_action) {
            update_action = false;

            // Build observation vector
            obs_builder.build_obs(game_state, bot_idx, prev_action, obs, obs_len);

            // Run neural network inference
            int action_idx = net.infer(obs, obs_len);

            // Get action from lookup table (prefer weights file LUT if available)
            const float* action = net.get_action(action_idx);
            if (action) {
                for (int i = 0; i < ACTION_DIM; ++i)
                    prev_action[i] = action[i];
            }
        }

        // Update controls from action
        if (tick_counter >= TICK_SKIP - 1) {
            controls.from_action(prev_action);
        }

        if (tick_counter >= TICK_SKIP) {
            tick_counter = 0;
            update_action = true;
        }

        // Write controls to game
        writer.write(controls);

        // Frame timing: target ~8.33ms (120 Hz)
        auto frame_end = std::chrono::high_resolution_clock::now();
        auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(frame_end - frame_start);
        int sleep_us = 8333 - (int)elapsed.count();
        if (sleep_us > 0) {
            // Use Sleep for rough timing (1ms granularity on Windows)
            Sleep(sleep_us / 1000);
        }
    }

    LOG("Bot thread exiting.");
    Logger::get().close();
    return 0;
}

} // namespace wolvot

namespace wolvot {

// Idempotent — starts the bot thread on first call, no-op afterwards.
// Exposed for loaders that skip DllMain (some kernel/manual-mappers).
static void start_bot_once() {
    bool expected = false;
    if (!g_running.compare_exchange_strong(expected, true)) {
        OutputDebugStringA("[wolvot] start_bot_once: already running\n");
        return;
    }
    OutputDebugStringA("[wolvot] start_bot_once: launching worker thread\n");
    g_thread = CreateThread(nullptr, 0, bot_thread, nullptr, 0, nullptr);
    if (!g_thread) {
        OutputDebugStringA("[wolvot] CreateThread failed\n");
        g_running.store(false);
    }
}

} // namespace wolvot

// ============================================================
// DLL Entry Point
// ============================================================
BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID lpReserved) {
    switch (reason) {
    case DLL_PROCESS_ATTACH:
        OutputDebugStringA("[wolvot] DllMain DLL_PROCESS_ATTACH\n");
        DisableThreadLibraryCalls(hModule);
        wolvot::start_bot_once();
        break;

    case DLL_PROCESS_DETACH:
        OutputDebugStringA("[wolvot] DllMain DLL_PROCESS_DETACH\n");
        wolvot::g_running.store(false);
        if (wolvot::g_thread) {
            WaitForSingleObject(wolvot::g_thread, 5000);
            CloseHandle(wolvot::g_thread);
        }
        break;
    }
    return TRUE;
}

// ============================================================
// Manual init export for loaders that skip DllMain
// ============================================================
extern "C" __declspec(dllexport) void WolvotInit() {
    OutputDebugStringA("[wolvot] WolvotInit() called\n");
    wolvot::start_bot_once();
}
