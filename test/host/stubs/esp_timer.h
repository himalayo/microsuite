// Host stand-in for ESP-IDF's esp_timer.h: the tests set the time by hand.
#pragma once

#include <cstdint>

inline int64_t g_fake_time_us = 0;

inline int64_t esp_timer_get_time() { return g_fake_time_us; }
