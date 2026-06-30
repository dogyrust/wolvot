#pragma once
// ============================================================
// game_reader.h — Read Rocket League game state from process memory
// ============================================================

#include "game_state.h"
#include <cstdint>

namespace wolvot {

class GameReader {
public:
    // Initialize: find game objects via pattern scanning
    bool init();

    // Read full game state from memory
    bool read(GameState& state);

    // Check if game is in a match
    bool is_in_match() const { return in_match_; }

    // Our car index (which player are we)
    int get_bot_index() const { return bot_index_; }
    int get_bot_team() const { return bot_team_; }

private:
    // ---- UE3 Globals ----
    uintptr_t g_objects_  = 0;
    uintptr_t g_names_    = 0;
    uintptr_t g_engine_   = 0;

    // ---- Cached object pointers ----
    uintptr_t game_event_ = 0;   // TAGame.GameEvent_Soccar_TA
    uintptr_t ball_       = 0;   // TAGame.Ball_TA
    uintptr_t local_car_  = 0;   // Our car

    // ---- Property offsets within objects ----
    // These are UE3 UProperty offsets, found at runtime or hardcoded

    // Ball_TA (inherits AActor -> has RootComponent with position/rotation/velocity)
    struct ActorOffsets {
        int root_component   = 0x0;   // Pointer to USceneComponent
        int location         = 0x0;   // Within component: FVector Location
        int rotation         = 0x0;   // FRotator
        int velocity         = 0x0;   // FVector Velocity  (RBState)
        int angular_velocity = 0x0;   // FVector AngularVelocity (RBState)
    };

    struct CarOffsets {
        int boost_component  = 0x0;   // Pointer to BoostComponent
        int boost_amount     = 0x0;   // Within BoostComponent: float
        int jumped           = 0x0;   // bool bJumped
        int double_jumped    = 0x0;   // bool bDoubleJumped
        int on_ground        = 0x0;   // bool bOnGround
        int demolished       = 0x0;   // bool bDemolished
        int team_index       = 0x0;   // int TeamIndex (or PRI->Team)
    };

    struct GameEventOffsets {
        int cars_array       = 0x0;   // TArray<ACar_TA*>
        int ball             = 0x0;   // ABall_TA*
        int boost_pads_array = 0x0;   // TArray<ABoostPickup_TA*>
        int game_active      = 0x0;   // bool bGameActive
        int match_ended      = 0x0;   // bool bMatchEnded
        int blue_score       = 0x0;
        int orange_score     = 0x0;
    };

    struct BoostPadOffsets {
        int is_active        = 0x0;   // bool bIsActive
        int timer            = 0x0;   // float RespawnDelay
    };

    ActorOffsets    actor_off_;
    CarOffsets      car_off_;
    GameEventOffsets event_off_;
    BoostPadOffsets pad_off_;

    bool in_match_  = false;
    int  bot_index_ = 0;
    int  bot_team_  = 0;

    // Find game objects via pattern scanning
    bool find_globals();
    bool find_game_event();
    bool find_offsets();

    // Read helpers
    PhysicsState read_actor_physics(uintptr_t actor);
    PlayerState  read_car(uintptr_t car_ptr, int index);
    BallState    read_ball(uintptr_t ball_ptr);

    // True only when struct offsets have been verified via RE. Until
    // this is set, GameReader::read() refuses to dereference anything
    // and the bot stays idle. This is what prevents RL crashes.
    bool offsets_known_ = false;

    template<typename T>
    T read(uintptr_t addr) const;
};

} // namespace wolvot
