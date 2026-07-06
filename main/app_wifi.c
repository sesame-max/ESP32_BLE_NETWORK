#include "app_wifi.h"

#include "app_ble.h"
#include "app_led.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "nvs_flash.h"
#include <stdlib.h>
#include <string.h>

static const char *TAG = "app_wifi";
static const int MAX_WIFI_RETRY = 5;
static int s_wifi_retry_count;
static int s_scan_retry_count;
#define MAX_SCAN_RETRY 3

/* WiFi event group — created by app_wifi_start(), used by web & MQTT tasks */
static EventGroupHandle_t s_wifi_evg;

/* Periodic scan for auto-reconnect after max retries */
static esp_timer_handle_t s_scan_timer;
static bool s_periodic_scan;

static void scan_repeat_cb(void *arg)
{
    (void)arg;
    esp_wifi_scan_start(NULL, false);
}

EventGroupHandle_t app_wifi_get_evg(void)
{
    return s_wifi_evg;
}

/* ---- Shared scan result buffer (written first, read by BLE) ---- */
static wifi_ap_record_t s_scan_aps[MAX_SCAN_APS];
static uint16_t s_scan_count;

int app_wifi_get_scan_results(wifi_ap_record_t *records, int max_count)
{
    if (!records || max_count < 1)
        return 0;
    uint16_t n = s_scan_count;
    if (n > (uint16_t)max_count)
        n = (uint16_t)max_count;
    memcpy(records, s_scan_aps, n * sizeof(wifi_ap_record_t));
    return n;
}

/* ---------------------------------------------------------------- */

static bool has_stored_wifi_config(void)
{
    wifi_config_t wifi_config = {0};

    if (esp_wifi_get_config(WIFI_IF_STA, &wifi_config) != ESP_OK)
    {
        return false;
    }

    return wifi_config.sta.ssid[0] != '\0';
}

/* Scan all channels, then connect to the stored SSID at its strongest BSSID. */
static void start_wifi_scan(void)
{
    wifi_scan_config_t scan_conf = {
        .ssid = NULL, /* scan all SSIDs */
        .bssid = NULL,
        .channel = 0, /* all channels */
        .show_hidden = false,
    };
    s_scan_retry_count = 0;
    ESP_LOGI(TAG, "Scanning Wi-Fi networks...");
    esp_wifi_scan_start(&scan_conf, false);
}

/* Called when a scan finishes — find the strongest AP matching the stored
 * SSID and connect; if not found, wait for BLE provisioning. */
static void handle_scan_done(void)
{
    if (s_scan_count == 0)
    {
        if (s_scan_retry_count < MAX_SCAN_RETRY)
        {
            s_scan_retry_count++;
            ESP_LOGI(TAG, "No networks found, retrying scan (%d/%d)",
                     s_scan_retry_count, MAX_SCAN_RETRY);
            esp_wifi_scan_start(NULL, false);
        }
        else
        {
            ESP_LOGW(TAG, "Scan found no networks after %d attempts, periodic scan + BLE", MAX_SCAN_RETRY);
            s_periodic_scan = true;
            esp_timer_start_once(s_scan_timer, 15 * 1000 * 1000);
            app_ble_advertise(true);
        }
        return;
    }

    /* The only SSID we know about is the one in the WiFi driver's store. */
    wifi_config_t stored = {0};
    if (esp_wifi_get_config(WIFI_IF_STA, &stored) != ESP_OK)
        return;

    int best_rssi = -128;
    int best_idx = -1;
    for (uint16_t i = 0; i < s_scan_count; i++)
    {
        if (strcmp((const char *)s_scan_aps[i].ssid, (const char *)stored.sta.ssid) == 0)
        {
            if (s_scan_aps[i].rssi > best_rssi)
            {
                best_rssi = s_scan_aps[i].rssi;
                best_idx = i;
            }
        }
    }

    if (best_idx >= 0)
    {
        ESP_LOGI(TAG, "Found '%s' at RSSI=%d dBm, connecting to " MACSTR, stored.sta.ssid, best_rssi,
                 MAC2STR(s_scan_aps[best_idx].bssid));

        /* Cancel periodic scan so it doesn't interrupt association */
        if (s_scan_timer)
            esp_timer_stop(s_scan_timer);
        s_periodic_scan = false;

        /* Stop BLE advertising if active — WiFi will take over */
        app_ble_advertise(false);

        /* Set BSSID so the WiFi driver connects to the specific AP
         * we selected (best RSSI) instead of picking its own. */
        memcpy(stored.sta.bssid, s_scan_aps[best_idx].bssid, 6);
        stored.sta.bssid_set = true;
        esp_wifi_set_config(WIFI_IF_STA, &stored);
        esp_wifi_connect();
    }
    else
    {
        if (s_periodic_scan) {
            /* Already in periodic mode — schedule another scan later */
            ESP_LOGI(TAG, "SSID '%s' not in range, will re-scan in 15 s",
                     stored.sta.ssid);
            esp_timer_start_once(s_scan_timer, 15 * 1000 * 1000);
        } else {
            /* Initial scan didn't find the SSID — start periodic
             * scanning + BLE for manual setup. */
            ESP_LOGW(TAG, "SSID '%s' not in range, periodic scan + BLE",
                     stored.sta.ssid);
            s_periodic_scan = true;
            esp_timer_start_once(s_scan_timer, 15 * 1000 * 1000);
            app_ble_advertise(true);
        }
    }
}

/* Dedicated WIFI_EVENT_SCAN_DONE handler — runs FIRST (registered before
 * app_ble's handler) so it consumes the raw scan results into s_scan_aps.
 * Both our auto-connect logic and BLE's notification path then read from
 * the shared buffer rather than calling esp_wifi_scan_get_ap_records again. */
static void on_scan_done_wifi(void *arg, esp_event_base_t base,
                              int32_t id, void *data)
{
    uint16_t count = MAX_SCAN_APS;
    esp_err_t err = esp_wifi_scan_get_ap_records(&count, s_scan_aps);
    if (err != ESP_OK)
    {
        s_scan_count = 0;
        return;
    }

    /* Dedup by SSID — keep only the strongest AP for each SSID */
    uint16_t dedup = 0;
    for (uint16_t i = 0; i < count; i++)
    {
        bool found = false;
        for (uint16_t j = 0; j < dedup; j++)
        {
            if (memcmp(s_scan_aps[i].ssid, s_scan_aps[j].ssid,
                       sizeof(s_scan_aps[i].ssid)) == 0)
            {
                found = true;
                if (s_scan_aps[i].rssi > s_scan_aps[j].rssi)
                    s_scan_aps[j] = s_scan_aps[i];
                break;
            }
        }
        if (!found)
            s_scan_aps[dedup++] = s_scan_aps[i];
    }
    s_scan_count = dedup;

    /* Auto-connect logic (find stored SSID, connect) */
    handle_scan_done();
}

static void handle_wifi_event(void *arg, esp_event_base_t event_base,
                              int32_t event_id, void *event_data)
{
    if (event_id == WIFI_EVENT_STA_START)
    {
        if (has_stored_wifi_config())
        {
            ESP_LOGI(TAG, "Stored Wi-Fi config found, scanning…");
            start_wifi_scan();
        }
        else
        {
            ESP_LOGI(TAG, "No stored Wi-Fi config, waiting for BLE provisioning");
        }
    }
    else if (event_id == WIFI_EVENT_STA_DISCONNECTED)
    {
        if (s_wifi_evg)
            xEventGroupSetBits(s_wifi_evg, WIFI_DISCONNECTED_BIT);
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
            ESP_LOGW(TAG, "Max retries reached, periodic scan + BLE");
            s_wifi_retry_count = 0;
            s_periodic_scan = true;
            /* Start scanning periodically + BLE for manual setup */
            app_ble_advertise(true);
            esp_wifi_scan_start(NULL, false);
        }
    }
}

static void handle_ip_event(void *arg, esp_event_base_t event_base,
                            int32_t event_id, void *event_data)
{
    ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;

    ESP_LOGI(TAG, "Got IP: " IPSTR, IP2STR(&event->ip_info.ip));
    s_wifi_retry_count = 0;
    s_periodic_scan = false;
    if (s_scan_timer)
        esp_timer_stop(s_scan_timer);
    app_led_stop_blink(true);
    if (s_wifi_evg)
        xEventGroupSetBits(s_wifi_evg, WIFI_CONNECTED_BIT);
}

static void init_nvs(void)
{
    esp_err_t ret = nvs_flash_init();

    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND)
    {
        ESP_LOGW(TAG, "nvs_flash_init: %s, erasing...", esp_err_to_name(ret));
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }

    if (ret != ESP_OK)
    {
        ESP_LOGE(TAG, "nvs_flash_init failed: %s", esp_err_to_name(ret));
    }
    ESP_ERROR_CHECK(ret);
}

void app_wifi_start(void)
{
    s_wifi_evg = xEventGroupCreate();

    init_nvs();

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    /* Register SCAN_DONE FIRST so this handler runs before app_ble's.
     * It consumes the raw scan results into the shared buffer so both
     * our auto-connect logic and BLE's notification can read from it. */
    ESP_ERROR_CHECK(esp_event_handler_register(
        WIFI_EVENT, WIFI_EVENT_SCAN_DONE, &on_scan_done_wifi, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(
        WIFI_EVENT, ESP_EVENT_ANY_ID, &handle_wifi_event, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(
        IP_EVENT, IP_EVENT_STA_GOT_IP, &handle_ip_event, NULL));

    /* Create periodic scan timer (one-shot, re-armed as needed) */
    esp_timer_create_args_t timer_args = {
        .callback = &scan_repeat_cb,
        .name = "wifi_scan_rpt"
    };
    ESP_ERROR_CHECK(esp_timer_create(&timer_args, &s_scan_timer));

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());
}
