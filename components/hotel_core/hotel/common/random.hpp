// Random numbers for the hotel's game rules (dice, wheels, suggestions), from the platform's random source.
#pragma once

#include <cstdint>

#include "platform/platform.hpp"

namespace hotel {

// A number from 0 to n - 1 (n > 0).
inline int32_t random_below(int32_t n) {
    uint32_t pick = 0;
    platform::random_bytes({reinterpret_cast<uint8_t*>(&pick), sizeof pick});
    return int32_t(pick % uint32_t(n));
}

}  // namespace hotel
