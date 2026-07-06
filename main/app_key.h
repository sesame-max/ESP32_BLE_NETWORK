#pragma once

#include <stdbool.h>
#include <stdint.h>

void app_key_init(void);
bool app_key_is_pressed(void);
void app_key_register_long_press_cb(void (*cb)(void));
void app_key_tick(uint32_t now_ms);
