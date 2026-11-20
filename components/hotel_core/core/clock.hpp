#pragma once

#include <cstdint>

#include "platform/platform.hpp"

namespace core {

// Microseconds, monotonic.
inline int64_t now_us() { return platform::now_us(); }

}  // namespace core
