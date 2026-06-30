#pragma once
// ============================================================
// game_state.h — Struct definitions for game state
// ============================================================

#include "math_util.h"
#include "constants.h"
#include <array>

namespace wolvot {

struct PhysicsState {
    Vec3    position;
    Vec3    linear_velocity;
    Vec3    angular_velocity;
    float   pitch, yaw, roll;
    RotMat  rot;           // computed from euler angles
    bool    rot_valid = false;

    void compute_rotation() {
        rot = euler_to_rotmat(pitch, yaw, roll);
        rot_valid = true;
    }

    const RotMat& rotation() {
        if (!rot_valid) compute_rotation();
        return rot;
    }

    // Invert for orange team perspective
    PhysicsState inverted() const {
        PhysicsState inv;
        inv.position = {-position.x, -position.y, position.z};
        inv.linear_velocity = {-linear_velocity.x, -linear_velocity.y, linear_velocity.z};
        inv.angular_velocity = {-angular_velocity.x, -angular_velocity.y, angular_velocity.z};
        inv.pitch = pitch;
        inv.yaw = yaw + 3.14159265f;
        inv.roll = roll;
        inv.rot_valid = false;
        return inv;
    }
};

struct PlayerState {
    PhysicsState physics;
    int          car_id      = -1;
    int          team_num    = -1;
    float        boost_amount = 0.f; // 0..1 (already divided by 100)
    bool         on_ground   = false;
    bool         is_demoed   = false;
    bool         has_flip    = false;
    bool         has_jump    = false;
    bool         has_jumped  = false;
    bool         ball_touched = false;
};

struct BallState {
    PhysicsState physics;
};

struct BoostPadState {
    bool  is_active = false;
    float timer     = 0.f;   // seconds until respawn (0 if active)
};

struct GameState {
    BallState   ball;
    PlayerState players[8];  // max 8 players (4v4)
    int         num_players = 0;

    BoostPadState boost_pads[BOOST_LOCATIONS_AMOUNT];

    int  blue_score  = 0;
    int  orange_score = 0;

    // On-ground tick tracking per car
    int  on_ground_ticks[8] = {};
};

// Controller output (8 floats matching the action table)
struct ControllerState {
    float throttle  = 0.f;
    float steer     = 0.f;
    float pitch     = 0.f;
    float yaw       = 0.f;
    float roll      = 0.f;
    bool  jump      = false;
    bool  boost     = false;
    bool  handbrake = false;

    void from_action(const float* action) {
        throttle  = action[0];
        steer     = action[1];
        pitch     = action[2];
        yaw       = action[3];
        roll      = action[4];
        jump      = action[5] > 0.f;
        boost     = action[6] > 0.f;
        handbrake = action[7] > 0.f;
    }
};

} // namespace wolvot
