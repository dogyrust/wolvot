#include "obs_builder.h"
#include "constants.h"
#include "logger.h"

#include <cstring>

namespace wolvot {

void ObsBuilder::add_player_to_obs(std::vector<float>& obs,
                                    const PlayerState& player, bool inverted,
                                    const PhysicsState& ball_phys) const {
    // Get the appropriate physics (inverted if orange)
    PhysicsState phys = inverted ? player.physics.inverted() : player.physics;
    RotMat rot = phys.rotation();

    // Position (3)
    obs.push_back(phys.position.x * POS_COEF);
    obs.push_back(phys.position.y * POS_COEF);
    obs.push_back(phys.position.z * POS_COEF);

    // Forward direction (3)
    obs.push_back(rot.forward.x);
    obs.push_back(rot.forward.y);
    obs.push_back(rot.forward.z);

    // Up direction (3)
    obs.push_back(rot.up.x);
    obs.push_back(rot.up.y);
    obs.push_back(rot.up.z);

    // Linear velocity (3)
    obs.push_back(phys.linear_velocity.x * VEL_COEF);
    obs.push_back(phys.linear_velocity.y * VEL_COEF);
    obs.push_back(phys.linear_velocity.z * VEL_COEF);

    // Angular velocity (3)
    obs.push_back(phys.angular_velocity.x * ANG_VEL_COEF);
    obs.push_back(phys.angular_velocity.y * ANG_VEL_COEF);
    obs.push_back(phys.angular_velocity.z * ANG_VEL_COEF);

    // Local angular velocity = R^T * angVel (3)
    Vec3 local_ang = rot.dot(phys.angular_velocity);
    obs.push_back(local_ang.x * ANG_VEL_COEF);
    obs.push_back(local_ang.y * ANG_VEL_COEF);
    obs.push_back(local_ang.z * ANG_VEL_COEF);

    // Local ball position relative to car (3)
    Vec3 rel_pos = ball_phys.position - phys.position;
    Vec3 local_rel_pos = rot.dot(rel_pos);
    obs.push_back(local_rel_pos.x * POS_COEF);
    obs.push_back(local_rel_pos.y * POS_COEF);
    obs.push_back(local_rel_pos.z * POS_COEF);

    // Local ball velocity relative to car (3)
    Vec3 rel_vel = ball_phys.linear_velocity - phys.linear_velocity;
    Vec3 local_rel_vel = rot.dot(rel_vel);
    obs.push_back(local_rel_vel.x * VEL_COEF);
    obs.push_back(local_rel_vel.y * VEL_COEF);
    obs.push_back(local_rel_vel.z * VEL_COEF);

    // Discrete flags (5)
    obs.push_back(player.boost_amount);
    obs.push_back(player.on_ground ? 1.f : 0.f);
    obs.push_back((player.has_flip || player.has_jump) ? 1.f : 0.f);
    obs.push_back(player.is_demoed ? 1.f : 0.f);
    obs.push_back(player.has_jumped ? 1.f : 0.f);
    // Total per player: 3+3+3+3+3+3+3+3+5 = 29
}


void ObsBuilder::build_obs(const GameState& state, int player_index,
                            const float* prev_action, float* obs_out, int& obs_len) const {
    std::vector<float> obs;
    obs.reserve(OBS_SIZE);

    const PlayerState& player = state.players[player_index];
    bool inverted = (player.team_num == ORANGE_TEAM);

    // Ball physics (inverted if orange)
    PhysicsState ball_phys = inverted ? state.ball.physics.inverted() : state.ball.physics;

    // Ball global features (9)
    obs.push_back(ball_phys.position.x * POS_COEF);
    obs.push_back(ball_phys.position.y * POS_COEF);
    obs.push_back(ball_phys.position.z * POS_COEF);
    obs.push_back(ball_phys.linear_velocity.x * VEL_COEF);
    obs.push_back(ball_phys.linear_velocity.y * VEL_COEF);
    obs.push_back(ball_phys.linear_velocity.z * VEL_COEF);
    obs.push_back(ball_phys.angular_velocity.x * ANG_VEL_COEF);
    obs.push_back(ball_phys.angular_velocity.y * ANG_VEL_COEF);
    obs.push_back(ball_phys.angular_velocity.z * ANG_VEL_COEF);

    // Previous action (8)
    for (int i = 0; i < 8; ++i) {
        obs.push_back(prev_action ? prev_action[i] : 0.f);
    }

    // Boost pads (34)
    // For orange, boost pad order is reversed (inverted)
    for (int i = 0; i < BOOST_LOCATIONS_AMOUNT; ++i) {
        int idx = inverted ? (BOOST_LOCATIONS_AMOUNT - 1 - i) : i;
        if (state.boost_pads[idx].is_active) {
            obs.push_back(1.f);
        } else {
            obs.push_back(0.f);
        }
    }

    // Self (29)
    add_player_to_obs(obs, player, inverted, ball_phys);

    // First opponent (29) — 1v1 mode
    bool opponent_added = false;
    for (int i = 0; i < state.num_players; ++i) {
        if (i == player_index) continue;
        if (state.players[i].team_num != player.team_num) {
            add_player_to_obs(obs, state.players[i], inverted, ball_phys);
            opponent_added = true;
            break;
        }
    }
    if (!opponent_added) {
        // Pad with zeros for missing opponent (29 features)
        for (int i = 0; i < 29; ++i)
            obs.push_back(0.f);
    }

    // Total: 9 + 8 + 34 + 29 + 29 = 109
    obs_len = (int)obs.size();
    std::memcpy(obs_out, obs.data(), obs_len * sizeof(float));
}

} // namespace wolvot
