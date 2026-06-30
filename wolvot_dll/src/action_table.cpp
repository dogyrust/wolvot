#include "action_table.h"
#include "logger.h"

namespace wolvot {

// Exact port of your_act.py LookupAction.make_lookup_table
// bins = [(-1, 0, 1)] * 5  (throttle, steer, pitch, yaw, roll)
ActionTable::ActionTable() {
    const float bins[] = {-1.f, 0.f, 1.f};
    const int nbins = 3;
    int idx = 0;

    // Ground actions
    for (int ti = 0; ti < nbins; ++ti) {
        float throttle = bins[ti];
        for (int si = 0; si < nbins; ++si) {
            float steer = bins[si];
            for (int boost = 0; boost <= 1; ++boost) {
                for (int handbrake = 0; handbrake <= 1; ++handbrake) {
                    // Skip: boost=1 and throttle!=1
                    if (boost == 1 && throttle != 1.f) continue;

                    float t = (throttle != 0.f) ? throttle : (float)boost;
                    table_[idx][0] = t;        // throttle (or boost)
                    table_[idx][1] = steer;    // steer
                    table_[idx][2] = 0.f;      // pitch
                    table_[idx][3] = steer;    // yaw = steer for ground
                    table_[idx][4] = 0.f;      // roll
                    table_[idx][5] = 0.f;      // jump
                    table_[idx][6] = (float)boost;
                    table_[idx][7] = (float)handbrake;
                    idx++;
                }
            }
        }
    }

    // Aerial actions
    for (int pi = 0; pi < nbins; ++pi) {
        float pitch = bins[pi];
        for (int yi = 0; yi < nbins; ++yi) {
            float yaw = bins[yi];
            for (int ri = 0; ri < nbins; ++ri) {
                float roll = bins[ri];
                for (int jump = 0; jump <= 1; ++jump) {
                    for (int boost = 0; boost <= 1; ++boost) {
                        // Skip: jump=1 and yaw!=0 (only need roll for sideflip)
                        if (jump == 1 && yaw != 0.f) continue;

                        // Skip: pitch=roll=jump=0 (duplicate with ground)
                        if (pitch == 0.f && roll == 0.f && jump == 0) continue;

                        // handbrake for potential wavedashes
                        int handbrake = (jump == 1 && (pitch != 0.f || yaw != 0.f || roll != 0.f)) ? 1 : 0;

                        table_[idx][0] = (float)boost;   // throttle = boost
                        table_[idx][1] = yaw;            // steer = yaw
                        table_[idx][2] = pitch;
                        table_[idx][3] = yaw;
                        table_[idx][4] = roll;
                        table_[idx][5] = (float)jump;
                        table_[idx][6] = (float)boost;
                        table_[idx][7] = (float)handbrake;
                        idx++;
                    }
                }
            }
        }
    }

    num_actions_ = idx;
    LOG("ActionTable built: %d actions", num_actions_);
}

const float* ActionTable::get_action(int index) const {
    if (index < 0 || index >= num_actions_) return table_[0];
    return table_[index];
}

} // namespace wolvot
