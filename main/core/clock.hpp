#pragma once

#include <cstdint>

#include "esp_timer.h"

namespace core {

// Microseconds since boot.
inline int64_t now_us() { return esp_timer_get_time(); }

}  // namespace core
