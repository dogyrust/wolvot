#include "game_reader.h"
#include "pattern_scanner.h"
#include "mem_util.h"
#include "logger.h"

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>

namespace wolvot {

// All game memory reads go through this template, which never
// dereferences an unreadable page. Without this guard, a single bad
// offset would access-violate and take Rocket League down with it.
template<typename T>
T GameReader::read(uintptr_t addr) const {
    return safe_read<T>(addr, T{});
}

// Force instantiation for the types we use.
template uint8_t  GameReader::read<uint8_t>(uintptr_t) const;
template int32_t  GameReader::read<int32_t>(uintptr_t) const;
template float    GameReader::read<float>(uintptr_t) const;
template uintptr_t GameReader::read<uintptr_t>(uintptr_t) const;

// ============================================================
// AOB Patterns for Rocket League (UE3)
//
// These patterns need to be updated when the game updates.
// Run the game in x64dbg/IDA and search for these signatures.
//
// The current patterns are PLACEHOLDERS and must be verified
// against your specific game version.
// ============================================================

// GObjects pattern — typically a LEA instruction referencing the global array
static const char* PAT_GOBJECTS = "48 8B 05 ?? ?? ?? ?? 48 8B 0C C8 48 8D 04 D1";

// GNames pattern
static const char* PAT_GNAMES  = "48 8B 05 ?? ?? ?? ?? 48 85 C0 75 ?? B9 ?? ?? ?? ?? E8";

// GEngine pattern
static const char* PAT_GENGINE = "48 8B 05 ?? ?? ?? ?? 48 8B 88 ?? ?? ?? ?? 48 85 C9 74";

// GameEvent_Soccar_TA — pattern near where the game event is assigned/used
static const char* PAT_GAME_EVENT = "48 89 05 ?? ?? ?? ?? 48 8B 07 48 8B CF FF 90";


bool GameReader::find_globals() {
    uintptr_t base = 0;
    size_t size = 0;

    if (!get_module_info(nullptr, base, size)) {
        LOG("Failed to get main module info");
        return false;
    }

    LOG("Main module: 0x%p - 0x%p (size: 0x%zX)", (void*)base, (void*)(base + size), size);

    // Find GObjects
    uintptr_t addr = pattern_scan_str(base, size, PAT_GOBJECTS);
    if (addr) {
        g_objects_ = resolve_rip(addr, 3, 7);
        LOG("GObjects: 0x%p", (void*)g_objects_);
    } else {
        LOG("GObjects pattern not found — offsets may need updating");
    }

    // Find GNames
    addr = pattern_scan_str(base, size, PAT_GNAMES);
    if (addr) {
        g_names_ = resolve_rip(addr, 3, 7);
        LOG("GNames: 0x%p", (void*)g_names_);
    }

    // Find GEngine
    addr = pattern_scan_str(base, size, PAT_GENGINE);
    if (addr) {
        g_engine_ = resolve_rip(addr, 3, 7);
        LOG("GEngine: 0x%p", (void*)g_engine_);
    }

    return true; // We continue even with missing patterns - will use fallbacks
}

bool GameReader::find_game_event() {
    uintptr_t base = 0;
    size_t size = 0;
    get_module_info(nullptr, base, size);

    uintptr_t addr = pattern_scan_str(base, size, PAT_GAME_EVENT);
    if (addr) {
        game_event_ = resolve_rip(addr, 3, 7);
        LOG("GameEvent ptr at: 0x%p", (void*)game_event_);

        // Dereference to get actual GameEvent object
        uintptr_t event = read<uintptr_t>(game_event_);
        if (event) {
            LOG("GameEvent object: 0x%p", (void*)event);
            game_event_ = event;
        }
    }

    return game_event_ != 0;
}

bool GameReader::find_offsets() {
    // ================================================================
    // Offsets remain ZERO until verified against the running RL build
    // via ReClass.NET / Cheat Engine / x64dbg. See RE_NOTES.md.
    //
    // While offsets_known_ is false, GameReader::read() bails out
    // immediately and the bot loop idles — this prevents the wild
    // dereferences that were crashing RocketLeague.exe.
    // ================================================================
    offsets_known_ = false;
    LOG("Struct offsets unknown — bot will idle until RE_NOTES.md is followed.");
    LOG("See wolvot_dll/RE_NOTES.md for the procedure.");
    return true;
}

bool GameReader::init() {
    LOG("GameReader::init()");

    if (!find_globals()) {
        LOG("Warning: Some global patterns not found");
    }

    if (!find_offsets()) {
        LOG("Failed to resolve offsets");
        return false;
    }

    return true;
}

PhysicsState GameReader::read_actor_physics(uintptr_t actor) {
    PhysicsState phys = {};

    if (!actor) return phys;

    // Try reading through RootComponent
    uintptr_t root_comp = read<uintptr_t>(actor + actor_off_.root_component);
    if (root_comp) {
        // Read location from component
        phys.position.x = read<float>(root_comp + actor_off_.location);
        phys.position.y = read<float>(root_comp + actor_off_.location + 4);
        phys.position.z = read<float>(root_comp + actor_off_.location + 8);

        // Rotation (UE3 uses pitch/yaw/roll as int32 in FRotator, scaled by 65536/360)
        // Some builds store as floats though, need to verify
        int32_t rot_pitch = read<int32_t>(root_comp + actor_off_.rotation);
        int32_t rot_yaw   = read<int32_t>(root_comp + actor_off_.rotation + 4);
        int32_t rot_roll  = read<int32_t>(root_comp + actor_off_.rotation + 8);

        // Convert UE3 rotator units to radians
        // UE3: 65536 = full rotation (360 degrees)
        constexpr float ROT_TO_RAD = 3.14159265f / 32768.f;
        phys.pitch = (float)rot_pitch * ROT_TO_RAD;
        phys.yaw   = (float)rot_yaw   * ROT_TO_RAD;
        phys.roll  = (float)rot_roll  * ROT_TO_RAD;
    }

    // Velocity and angular velocity from RB state
    phys.linear_velocity.x  = read<float>(actor + actor_off_.velocity);
    phys.linear_velocity.y  = read<float>(actor + actor_off_.velocity + 4);
    phys.linear_velocity.z  = read<float>(actor + actor_off_.velocity + 8);

    phys.angular_velocity.x = read<float>(actor + actor_off_.angular_velocity);
    phys.angular_velocity.y = read<float>(actor + actor_off_.angular_velocity + 4);
    phys.angular_velocity.z = read<float>(actor + actor_off_.angular_velocity + 8);

    phys.rot_valid = false;
    return phys;
}

PlayerState GameReader::read_car(uintptr_t car_ptr, int index) {
    PlayerState player = {};
    player.car_id = index;

    if (!car_ptr) return player;

    // Physics
    player.physics = read_actor_physics(car_ptr);

    // Team
    player.team_num = read<int32_t>(car_ptr + car_off_.team_index);

    // On ground
    player.on_ground = read<uint8_t>(car_ptr + car_off_.on_ground) != 0;

    // Demolished
    player.is_demoed = read<uint8_t>(car_ptr + car_off_.demolished) != 0;

    // Jump state
    bool jumped = read<uint8_t>(car_ptr + car_off_.jumped) != 0;
    bool double_jumped = read<uint8_t>(car_ptr + car_off_.double_jumped) != 0;
    player.has_jumped = jumped;
    player.has_flip = !double_jumped;
    player.has_jump = !jumped;

    // Boost
    uintptr_t boost_comp = read<uintptr_t>(car_ptr + car_off_.boost_component);
    if (boost_comp) {
        float boost_pct = read<float>(boost_comp + car_off_.boost_amount);
        player.boost_amount = boost_pct / 100.f; // Normalize to 0..1
        // Some versions already store 0..1, check if value > 1
        if (player.boost_amount > 1.5f) {
            player.boost_amount = boost_pct; // Already normalized
        }
    }

    return player;
}

BallState GameReader::read_ball(uintptr_t ball_ptr) {
    BallState ball = {};
    if (!ball_ptr) return ball;
    ball.physics = read_actor_physics(ball_ptr);
    return ball;
}

bool GameReader::read(GameState& state) {
    // Offsets must be verified before we touch game memory. Until
    // RE_NOTES.md is followed and offsets_known_ is set, return false
    // so the main loop idles cleanly without dereferencing anything.
    if (!offsets_known_) {
        in_match_ = false;
        return false;
    }

    // Re-find game event if not cached or stale
    if (!game_event_) {
        if (!find_game_event()) {
            in_match_ = false;
            return false;
        }
    }

    // Check if game event pointer is still valid (safe_read returns 0
    // on bad pages instead of access-violating)
    if (!is_readable(game_event_, sizeof(uintptr_t))) {
        LOG("GameEvent pointer invalid, re-scanning...");
        game_event_ = 0;
        in_match_ = false;
        return false;
    }

    // Check if match is active
    bool game_active = read<uint8_t>(game_event_ + event_off_.game_active) != 0;
    bool match_ended = read<uint8_t>(game_event_ + event_off_.match_ended) != 0;
    in_match_ = game_active && !match_ended;
    if (!in_match_) return false;

    // Scores
    state.blue_score   = read<int32_t>(game_event_ + event_off_.blue_score);
    state.orange_score = read<int32_t>(game_event_ + event_off_.orange_score);

    // Ball
    uintptr_t ball_ptr = read<uintptr_t>(game_event_ + event_off_.ball);
    state.ball = read_ball(ball_ptr);

    // Cars (TArray: Data pointer at +0, Count at +8)
    uintptr_t cars_data = read<uintptr_t>(game_event_ + event_off_.cars_array);
    int cars_count = read<int32_t>(game_event_ + event_off_.cars_array + 8);

    if (cars_count < 0 || cars_count > 8) cars_count = 0;
    state.num_players = cars_count;

    for (int i = 0; i < cars_count; ++i) {
        uintptr_t car_ptr = read<uintptr_t>(cars_data + i * sizeof(uintptr_t));
        state.players[i] = read_car(car_ptr, i);

        // On-ground tick tracking
        if (state.players[i].on_ground) {
            state.on_ground_ticks[i] = 0;
        } else {
            state.on_ground_ticks[i]++;
        }
        // Match Python logic: on_ground if has_wheel_contact OR ticks <= 6
        if (state.on_ground_ticks[i] <= 6) {
            state.players[i].on_ground = true;
        }
    }

    // Boost pads (TArray)
    uintptr_t pads_data = read<uintptr_t>(game_event_ + event_off_.boost_pads_array);
    int pads_count = read<int32_t>(game_event_ + event_off_.boost_pads_array + 8);

    // Clamp to our expected count
    if (pads_count > BOOST_LOCATIONS_AMOUNT) pads_count = BOOST_LOCATIONS_AMOUNT;
    if (pads_count < 0) pads_count = 0;

    for (int i = 0; i < pads_count; ++i) {
        uintptr_t pad_ptr = read<uintptr_t>(pads_data + i * sizeof(uintptr_t));
        if (pad_ptr) {
            state.boost_pads[i].is_active = read<uint8_t>(pad_ptr + pad_off_.is_active) != 0;
            state.boost_pads[i].timer = read<float>(pad_ptr + pad_off_.timer);
        }
    }

    // Identify our bot car (local player = first car on our team, or index 0)
    // For a proper implementation, find the local PlayerController -> Pawn
    bot_index_ = 0;
    if (state.num_players > 0) {
        bot_team_ = state.players[0].team_num;
    }

    return true;
}

} // namespace wolvot
