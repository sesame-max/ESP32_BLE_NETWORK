#include "app_key.h"

#include "driver/gpio.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define KEY_GPIO GPIO_NUM_9
#define LONG_PRESS_MS 3000
#define POLL_INTERVAL_MS 50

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

bool app_key_is_long_pressed(void)
{
    if (gpio_get_level(KEY_GPIO) != 0)
    {
        return false;
    }

    /* Debounce + hold check */
    vTaskDelay(pdMS_TO_TICKS(20));
    if (gpio_get_level(KEY_GPIO) != 0)
    {
        return false;
    }

    /* Wait for LONG_PRESS_MS hold time */
    TickType_t start = xTaskGetTickCount();
    while ((xTaskGetTickCount() - start) < pdMS_TO_TICKS(LONG_PRESS_MS))
    {
        vTaskDelay(pdMS_TO_TICKS(POLL_INTERVAL_MS));
        if (gpio_get_level(KEY_GPIO) != 0)
        {
            return false; /* released too early */
        }
    }

    return true; /* held long enough */
}
