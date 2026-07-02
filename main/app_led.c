#include "app_led.h"

#include "driver/gpio.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define LED_GPIO GPIO_NUM_12

static TaskHandle_t s_led_blink_task_handle;
static uint32_t s_blink_period_ms;

static void led_set(bool on)
{
    gpio_set_level(LED_GPIO, on ? 1 : 0);
}

static void led_blink_task(void *arg)
{
    bool led_on = false;

    while (true)
    {
        led_on = !led_on;
        led_set(led_on);
        vTaskDelay(pdMS_TO_TICKS(s_blink_period_ms / 2));
    }
}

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
    led_set(false);
}

void app_led_start_blink(uint32_t period_ms)
{
    if (s_led_blink_task_handle != NULL)
    {
        /* Already blinking — update period if changed */
        s_blink_period_ms = period_ms;
        return;
    }

    s_blink_period_ms = period_ms;
    xTaskCreate(led_blink_task, "led_blink", 2048, NULL, 2, &s_led_blink_task_handle);
}

void app_led_stop_blink(bool led_on)
{
    if (s_led_blink_task_handle != NULL)
    {
        vTaskDelete(s_led_blink_task_handle);
        s_led_blink_task_handle = NULL;
    }

    led_set(led_on);
}
