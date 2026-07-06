#include "app_housekeeping.h"

#include "app_key.h"
#include "app_led.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "housekeeping";

/* ===================================================================
 *  Unified housekeeping task
 * =================================================================== */
static void housekeeping_task(void *arg)
{
    (void)arg;

    ESP_LOGI(TAG, "starting unified housekeeping task");

    /* Initialise drivers */
    app_led_init();
    app_key_init();

    const uint32_t TICK_MS = 50;
    uint32_t tick = 0;

    while (1) {
        uint32_t now = tick * TICK_MS;

        /* LED / KEY tick (driver owns all timing + state) */
        app_led_tick(now);
        app_key_tick(now);

        vTaskDelay(pdMS_TO_TICKS(TICK_MS));
        tick++;
    }
}

/* ===================================================================
 *  Public API
 * =================================================================== */

esp_err_t app_housekeeping_start(void)
{
    BaseType_t ret = xTaskCreate(housekeeping_task, "hk", 4096, NULL, 3, NULL);
    if (ret != pdPASS) {
        ESP_LOGE(TAG, "failed to create housekeeping task");
        return ESP_ERR_NO_MEM;
    }
    ESP_LOGI(TAG, "housekeeping task started (stack=4096)");
    return ESP_OK;
}
