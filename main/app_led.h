#pragma once

#include <stdbool.h>
#include <stdint.h>

void app_led_init(void);
void app_led_set(bool on);
void app_led_start_blink(uint32_t period_ms);
void app_led_stop_blink(bool led_on);
void app_led_tick(uint32_t now_ms);
