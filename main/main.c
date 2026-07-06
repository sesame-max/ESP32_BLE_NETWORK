#include "app_ble.h"
#include "app_housekeeping.h"
#include "app_wifi.h"
#include "esp_err.h"
#include "esp_log.h"

static const char *TAG = "main";

void app_main(void)
{
    /* WiFi + BLE init (WiFi creates event group for connectivity) */
    app_wifi_start();
    app_ble_init();

    /* Unified housekeeping task — handles LED and KEY
     * on one stack (~4 KB instead of separate tasks). */
    ESP_ERROR_CHECK(app_housekeeping_start());
}
