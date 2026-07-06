#pragma once

#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"

#define MAX_SCAN_APS 20

/* Event group bits for WiFi state (used by web & MQTT tasks) */
#define WIFI_CONNECTED_BIT    BIT0
#define WIFI_DISCONNECTED_BIT BIT1

void app_wifi_start(void);
EventGroupHandle_t app_wifi_get_evg(void);

/**
 * @brief Get the latest WiFi scan results (AP records after dedup).
 *
 * Copies up to `max_count` AP records into `records` and returns the
 * actual number of APs found.  Safe to call from any context — the
 * results are captured by the WiFi module's SCAN_DONE handler.
 */
int app_wifi_get_scan_results(wifi_ap_record_t *records, int max_count);
