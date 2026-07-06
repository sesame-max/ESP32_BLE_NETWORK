#include "app_key.h"

#include "driver/gpio.h"
#include "esp_err.h"

#define KEY_GPIO GPIO_NUM_9
#define LONG_PRESS_MS 3000

/* Owned by the driver — housekeeping calls app_key_tick(). */
static void (*s_long_press_cb)(void);
static bool     s_key_was_down;
static uint32_t s_key_down_since;

void app_key_init(void)
{
    gpio_config_t io_conf = {
        .pin_bit_mask = BIT64(KEY_GPIO),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };

    ESP_ERROR_CHECK(gpio_config(&io_conf));
}

bool app_key_is_pressed(void)
{
    return gpio_get_level(KEY_GPIO) == 0;
}

void app_key_register_long_press_cb(void (*cb)(void))
{
    s_long_press_cb = cb;
}

/* Called periodically (~50ms) by the housekeeping task.
 * Polls GPIO, tracks hold duration, fires callback on 3 s hold. */
void app_key_tick(uint32_t now_ms)
{
    bool down = app_key_is_pressed();

    if (down && !s_key_was_down) {
        s_key_was_down   = true;
        s_key_down_since = now_ms;
    } else if (!down && s_key_was_down) {
        s_key_was_down = false;
    } else if (down && s_key_was_down) {
        if ((now_ms - s_key_down_since) >= LONG_PRESS_MS) {
            if (s_long_press_cb)
                s_long_press_cb();
            s_key_was_down = false;  /* one-shot */
        }
    }
}
