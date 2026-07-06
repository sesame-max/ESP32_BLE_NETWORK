#include "app_led.h"

#include "driver/gpio.h"
#include "esp_err.h"

#define LED_GPIO GPIO_NUM_12

/* Owned by the driver — housekeeping calls app_led_tick(). */
static uint32_t s_blink_period_ms;   /* 0 = off */
static uint32_t s_last_toggle;
static bool     s_led_state;

void app_led_init(void)
{
    gpio_config_t io_conf = {
        .pin_bit_mask = BIT64(LED_GPIO),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };

    ESP_ERROR_CHECK(gpio_config(&io_conf));
    gpio_set_level(LED_GPIO, 0);
}

void app_led_set(bool on)
{
    gpio_set_level(LED_GPIO, on ? 1 : 0);
}

void app_led_start_blink(uint32_t period_ms)
{
    s_blink_period_ms = period_ms;
}

void app_led_stop_blink(bool led_on)
{
    s_blink_period_ms = 0;
    app_led_set(led_on);
}

/* Called periodically by the housekeeping task. */
void app_led_tick(uint32_t now_ms)
{
    if (s_blink_period_ms == 0)
        return;

    if (now_ms - s_last_toggle >= s_blink_period_ms / 2) {
        s_led_state = !s_led_state;
        gpio_set_level(LED_GPIO, s_led_state ? 1 : 0);
        s_last_toggle = now_ms;
    }
}
