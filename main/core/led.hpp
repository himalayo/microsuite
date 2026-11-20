// The activity LED (CONFIG_ACTIVITY_LED_GPIO, set with menuconfig or sdkconfig.defaults). Without one, both functions are empty.
#pragma once

#include "sdkconfig.h"

namespace core {

#if CONFIG_ACTIVITY_LED_GPIO >= 0
void led_start();
// Lights the LED for a moment. Pulses close together run into one, so a burst of packets keeps it lit instead of flickering.
// Never blocks, so it is safe on the server task.
void led_pulse();
#else
inline void led_start() {}
inline void led_pulse() {}
#endif

}  // namespace core
