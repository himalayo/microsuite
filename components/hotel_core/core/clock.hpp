#pragma once

#include <atomic>
#include <cmath>
#include <cstdint>

#include "platform/platform.hpp"

namespace core {

// Microseconds, monotonic.
inline int64_t now_us() { return platform::now_us(); }

namespace detail {
// now_us()'s clock to Unix time, in microseconds: kept, and taken again only when the wall clock has moved by more than a second (set,
// as SNTP sets the board's after it starts).
inline int64_t unix_offset_us() {
    static std::atomic<int64_t> kept{INT64_MIN};
    const int64_t now = platform::wall_us() - now_us();
    const int64_t was = kept.load(std::memory_order_relaxed);
    if (was != INT64_MIN && now - was <= 1'000'000 && was - now <= 1'000'000) return was;
    kept.store(now, std::memory_order_relaxed);
    return now;
}
}  // namespace detail

// What to add to a time in seconds on now_us()'s clock to make it Unix time. The same from one call to the next, so a time written
// twice is written the same and one saved reads back as it was: the offset in microseconds, kept, rounded to whole seconds, as the
// whole seconds of each clock, taken apart, would differ by one either way as their fractions fall.
inline int64_t unix_offset_s() { return int64_t(std::llround(double(detail::unix_offset_us()) / 1e6)); }

// The Unix time now, in whole seconds, as the wall clock has it (Arcturus's getIntUnixTimestamp): for what is counted against now,
// a date's seconds to come. A time on now_us()'s clock in seconds plus unix_offset_s() may be a second off it either way.
inline int64_t unix_now_s() {
    const int64_t us = now_us() + detail::unix_offset_us();
    return us >= 0 ? us / 1'000'000 : -((-us + 999'999) / 1'000'000);
}

}  // namespace core
