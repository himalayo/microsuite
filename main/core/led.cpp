#include "core/led.hpp"

#if CONFIG_ACTIVITY_LED_GPIO >= 0

#include <cstdint>

#include "driver/gpio.h"
#include "esp_timer.h"

namespace core {

namespace {

constexpr gpio_num_t PIN = gpio_num_t(CONFIG_ACTIVITY_LED_GPIO);
#ifdef CONFIG_ACTIVITY_LED_ACTIVE_LOW
constexpr uint32_t ON = 0;
#else
constexpr uint32_t ON = 1;
#endif
constexpr uint64_t PULSE_US = 40'000;

esp_timer_handle_t g_off = nullptr;

void turn_off(void*) { gpio_set_level(PIN, !ON); }

}  // namespace

void led_start() {
    gpio_reset_pin(PIN);
    gpio_set_direction(PIN, GPIO_MODE_OUTPUT);
    turn_off(nullptr);
    esp_timer_create_args_t args{};
    args.callback = turn_off;
    args.name = "led_off";
    if (esp_timer_create(&args, &g_off) != ESP_OK) g_off = nullptr;
}

void led_pulse() {
    if (!g_off) return;
    esp_timer_stop(g_off);  // fails harmlessly when it is not running
    gpio_set_level(PIN, ON);
    esp_timer_start_once(g_off, PULSE_US);
}

}  // namespace core

#endif
