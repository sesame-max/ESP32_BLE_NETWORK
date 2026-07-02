#include "app_wifi.h"

#include "app_led.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "nvs_flash.h"

static const char *TAG = "app_wifi";
static const int MAX_WIFI_RETRY = 5;
static int s_wifi_retry_count;

static bool has_stored_wifi_config(void)
{
    wifi_config_t wifi_config = {0};

    if (esp_wifi_get_config(WIFI_IF_STA, &wifi_config) != ESP_OK)
    {
        return false;
    }

    return wifi_config.sta.ssid[0] != '\0';
}

static void handle_wifi_event(void *arg, esp_event_base_t event_base,
                               int32_t event_id, void *event_data)
{
    if (event_id == WIFI_EVENT_STA_START)
    {
        if (has_stored_wifi_config())
        {
            ESP_LOGI(TAG, "Connecting with stored Wi-Fi config");
            esp_wifi_connect();
        }
        else
        {
            ESP_LOGI(TAG, "No stored Wi-Fi config, waiting for BLE provisioning");
        }
    }
    else if (event_id == WIFI_EVENT_STA_DISCONNECTED)
    {
        app_led_start_blink(1000);

        if (s_wifi_retry_count < MAX_WIFI_RETRY)
        {
            s_wifi_retry_count++;
            ESP_LOGI(TAG, "Wi-Fi disconnected, retrying (%d/%d)",
                     s_wifi_retry_count, MAX_WIFI_RETRY);
            esp_wifi_connect();
        }
        else
        {
            ESP_LOGW(TAG, "Max retries reached, use BLE to reconfigure");
            s_wifi_retry_count = 0;
        }
    }
}

static void handle_ip_event(void *arg, esp_event_base_t event_base,
                             int32_t event_id, void *event_data)
{
    ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;

    ESP_LOGI(TAG, "Got IP: " IPSTR, IP2STR(&event->ip_info.ip));
    s_wifi_retry_count = 0;
    app_led_stop_blink(true);
}

static void init_nvs(void)
{
    esp_err_t ret = nvs_flash_init();

    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND)
    {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }

    ESP_ERROR_CHECK(ret);
}

void app_wifi_start(void)
{
    init_nvs();
    app_led_init();

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    ESP_ERROR_CHECK(esp_event_handler_register(
        WIFI_EVENT, ESP_EVENT_ANY_ID, &handle_wifi_event, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(
        IP_EVENT, IP_EVENT_STA_GOT_IP, &handle_ip_event, NULL));

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());
}
