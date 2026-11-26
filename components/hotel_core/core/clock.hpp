#pragma once

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>

#include "platform/platform.hpp"

namespace core {

// Microseconds, monotonic.
inline int64_t now_us() { return platform::now_us(); }

// What to add to a time in seconds on now_us()'s clock to make it Unix time. The same from one call to the next, so a time written
// twice is written the same and one saved reads back as it was: the two clocks are compared in microseconds and the offset kept, as
// the whole seconds of each, taken apart, would differ by one either way as their fractions fall. Taken again only when the wall
// clock has moved by more than a second (set, as SNTP sets the board's after it starts).
inline int64_t unix_offset_s() {
    static std::atomic<int64_t> kept{INT64_MIN};
    const int64_t wall_us =
        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    const int64_t now = int64_t(std::llround(double(wall_us - now_us()) / 1e6));
    const int64_t was = kept.load(std::memory_order_relaxed);
    if (was != INT64_MIN && now - was <= 1 && was - now <= 1) return was;
    kept.store(now, std::memory_order_relaxed);
    return now;
}

}  // namespace core
