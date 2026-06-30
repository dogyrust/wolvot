#include "logger.h"

// Logger implementation is header-only (all in logger.h)
// This .cpp exists to ensure the compilation unit is linked.

namespace wolvot {
    // Force singleton instantiation
    static auto& logger_instance = Logger::get();
}
