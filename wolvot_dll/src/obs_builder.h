#pragma once
// ============================================================
// obs_builder.h — Port of obs.py AdvancedObs to C++
// ============================================================

#include "game_state.h"
#include <vector>

namespace wolvot {

class ObsBuilder {
public:
    // Build 109-dim observation vector for a given player
    // prev_action: previous 8-dim action output (can be null for zeros)
    void build_obs(const GameState& state, int player_index,
                   const float* prev_action, float* obs_out, int& obs_len) const;

private:
    void add_player_to_obs(std::vector<float>& obs,
                           const PlayerState& player, bool inverted,
                           const PhysicsState& ball_phys) const;
};

} // namespace wolvot
