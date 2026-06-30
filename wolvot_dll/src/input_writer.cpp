#include "input_writer.h"
#include "pattern_scanner.h"
#include "logger.h"

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>

namespace wolvot {

// ============================================================
// IMPORTANT: Finding the input write address
//
// In Rocket League (UE3), controller input flows through:
//   PlayerController -> PlayerInput -> process input
//
// To inject our controls, we need to find where the game reads
// the controller state for our car and overwrite it.
//
// Approaches:
// 1. Hook APlayerController::PlayerTick and override the input
// 2. Find the FCarInput struct pointer and write directly
// 3. Hook the function that processes input each tick
//
// For now, this uses direct memory writes to the car's input struct.
// The address must be found via RE.
// ============================================================

// AOB to find the input processing function
static const char* PAT_PROCESS_INPUT = "F3 0F 11 ?? ?? ?? ?? ?? F3 0F 11 ?? ?? ?? ?? ?? F3 0F 10 ?? ?? ?? ?? ??";

bool InputWriter::init() {
    uintptr_t base = 0;
    size_t size = 0;

    if (!get_module_info(nullptr, base, size)) {
        LOG("InputWriter: Failed to get module info");
        return false;
    }

    // Try to find input struct address
    // This is version-specific and will need manual RE
    uintptr_t addr = pattern_scan_str(base, size, PAT_PROCESS_INPUT);
    if (addr) {
        LOG("InputWriter: Found input processing at 0x%p", (void*)addr);
        // The actual input address needs further analysis from this point
    } else {
        LOG("InputWriter: Input pattern not found — input injection disabled");
        LOG("InputWriter: You'll need to find the input struct manually");
    }

    // Default offsets within FVehicleInputs or equivalent struct
    offsets_.throttle  = 0x00;
    offsets_.steer     = 0x04;
    offsets_.pitch     = 0x08;
    offsets_.yaw       = 0x0C;
    offsets_.roll      = 0x10;
    offsets_.jump      = 0x14;
    offsets_.boost     = 0x15;
    offsets_.handbrake = 0x16;

    return true;
}

bool InputWriter::write(const ControllerState& controls) {
    if (!input_addr_) {
        // No input address found yet — can't write
        return false;
    }

    __try {
        *(float*)(input_addr_ + offsets_.throttle)  = controls.throttle;
        *(float*)(input_addr_ + offsets_.steer)     = controls.steer;
        *(float*)(input_addr_ + offsets_.pitch)     = controls.pitch;
        *(float*)(input_addr_ + offsets_.yaw)       = controls.yaw;
        *(float*)(input_addr_ + offsets_.roll)      = controls.roll;
        *(uint8_t*)(input_addr_ + offsets_.jump)     = controls.jump ? 1 : 0;
        *(uint8_t*)(input_addr_ + offsets_.boost)    = controls.boost ? 1 : 0;
        *(uint8_t*)(input_addr_ + offsets_.handbrake) = controls.handbrake ? 1 : 0;
        return true;
    } __except(EXCEPTION_EXECUTE_HANDLER) {
        LOG("InputWriter: Exception writing controls at 0x%p", (void*)input_addr_);
        input_addr_ = 0;
        return false;
    }
}

} // namespace wolvot
