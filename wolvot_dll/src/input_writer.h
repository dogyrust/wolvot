#pragma once
// ============================================================
// input_writer.h — Write controller inputs to Rocket League
// ============================================================

#include "game_state.h"
#include <cstdint>

namespace wolvot {

class InputWriter {
public:
    bool init();

    // Write controller state to the game's input buffer
    bool write(const ControllerState& controls);

private:
    // Address of the local player's input struct in game memory
    uintptr_t input_addr_ = 0;

    // Offset of each control value within the input struct
    struct InputOffsets {
        int throttle  = 0x00;  // float
        int steer     = 0x04;  // float
        int pitch     = 0x08;  // float
        int yaw       = 0x0C;  // float
        int roll      = 0x10;  // float
        int jump      = 0x14;  // bool/uint8
        int boost     = 0x15;  // bool/uint8
        int handbrake = 0x16;  // bool/uint8
    } offsets_;
};

} // namespace wolvot
