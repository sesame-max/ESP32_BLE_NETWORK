#include "app_ble.h"

#include <string.h>
#include <stdio.h>

#include "app_key.h"
#include "app_led.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_wifi.h"
#include "esp_netif.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

/* NimBLE stack */
#include "host/ble_hs.h"
#include "host/ble_uuid.h"
#include "host/ble_gap.h"
#include "host/ble_gatt.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

static const char *TAG = "app_ble";

/* NimBLE internal store init (no public header) */
void ble_store_config_init(void);

/* ---- UUIDs (base: 6E400001-B5A3-F393-E0A9-E50E24DCCA9E) ---- */
#define WIFI_CFG_SVC_UUID_VAL \
    {.u = {.type = BLE_UUID_TYPE_128}, .value = {0x9E, 0xCA, 0xDC, 0x24, 0x0E, 0xE5, 0xA9, 0xE0, 0x93, 0xF3, 0xA3, 0xB5, 0x01, 0x00, 0x40, 0x6E}}
#define WIFI_SSID_CHR_UUID_VAL \
    {.u = {.type = BLE_UUID_TYPE_128}, .value = {0x9E, 0xCA, 0xDC, 0x24, 0x0E, 0xE5, 0xA9, 0xE0, 0x93, 0xF3, 0xA3, 0xB5, 0x02, 0x00, 0x40, 0x6E}}
#define WIFI_PASSWORD_CHR_UUID_VAL \
    {.u = {.type = BLE_UUID_TYPE_128}, .value = {0x9E, 0xCA, 0xDC, 0x24, 0x0E, 0xE5, 0xA9, 0xE0, 0x93, 0xF3, 0xA3, 0xB5, 0x03, 0x00, 0x40, 0x6E}}
#define WIFI_COMMAND_CHR_UUID_VAL \
    {.u = {.type = BLE_UUID_TYPE_128}, .value = {0x9E, 0xCA, 0xDC, 0x24, 0x0E, 0xE5, 0xA9, 0xE0, 0x93, 0xF3, 0xA3, 0xB5, 0x04, 0x00, 0x40, 0x6E}}
#define WIFI_STATUS_CHR_UUID_VAL \
    {.u = {.type = BLE_UUID_TYPE_128}, .value = {0x9E, 0xCA, 0xDC, 0x24, 0x0E, 0xE5, 0xA9, 0xE0, 0x93, 0xF3, 0xA3, 0xB5, 0x05, 0x00, 0x40, 0x6E}}
#define WIFI_SCAN_CMD_CHR_UUID_VAL \
    {.u = {.type = BLE_UUID_TYPE_128}, .value = {0x9E, 0xCA, 0xDC, 0x24, 0x0E, 0xE5, 0xA9, 0xE0, 0x93, 0xF3, 0xA3, 0xB5, 0x06, 0x00, 0x40, 0x6E}}
#define WIFI_SCAN_RESULTS_CHR_UUID_VAL \
    {.u = {.type = BLE_UUID_TYPE_128}, .value = {0x9E, 0xCA, 0xDC, 0x24, 0x0E, 0xE5, 0xA9, 0xE0, 0x93, 0xF3, 0xA3, 0xB5, 0x07, 0x00, 0x40, 0x6E}}
#define WIFI_SELECT_SSID_CHR_UUID_VAL \
    {.u = {.type = BLE_UUID_TYPE_128}, .value = {0x9E, 0xCA, 0xDC, 0x24, 0x0E, 0xE5, 0xA9, 0xE0, 0x93, 0xF3, 0xA3, 0xB5, 0x08, 0x00, 0x40, 0x6E}}

static const ble_uuid128_t WIFI_CFG_SVC_UUID = WIFI_CFG_SVC_UUID_VAL;
static const ble_uuid128_t WIFI_SSID_CHR_UUID = WIFI_SSID_CHR_UUID_VAL;
static const ble_uuid128_t WIFI_PASSWORD_CHR_UUID = WIFI_PASSWORD_CHR_UUID_VAL;
static const ble_uuid128_t WIFI_COMMAND_CHR_UUID = WIFI_COMMAND_CHR_UUID_VAL;
static const ble_uuid128_t WIFI_STATUS_CHR_UUID = WIFI_STATUS_CHR_UUID_VAL;
static const ble_uuid128_t WIFI_SCAN_CMD_CHR_UUID = WIFI_SCAN_CMD_CHR_UUID_VAL;
static const ble_uuid128_t WIFI_SCAN_RESULTS_CHR_UUID = WIFI_SCAN_RESULTS_CHR_UUID_VAL;
static const ble_uuid128_t WIFI_SELECT_SSID_CHR_UUID = WIFI_SELECT_SSID_CHR_UUID_VAL;

/* ---- Static state ---- */
static bool s_ble_ready;
static uint16_t s_conn_handle;
static bool s_connected;
static bool s_notify_subscribed;

static uint16_t s_ssid_val_handle;
static uint16_t s_password_val_handle;
static uint16_t s_command_val_handle;
static uint16_t s_status_val_handle;
static uint16_t s_scan_cmd_handle;
static uint16_t s_scan_results_handle;
static uint16_t s_select_ssid_handle;

static char s_ssid_buf[33];
static char s_password_buf[65];
static char s_status_buf[128];

static bool s_wifi_connected;
static char s_ip_str[16];
static int8_t s_rssi;
static char s_connected_ssid[33];

static uint8_t s_own_addr_type;
static bool s_advertising;
static bool s_suppress_adv;

/* ---- WiFi scan state ---- */
#define MAX_SCAN_APS 20
#define SCAN_RESULTS_BUF_SIZE 1024
static bool s_scanning;
static uint16_t s_ap_count;
static wifi_ap_record_t s_ap_records[MAX_SCAN_APS];
static char s_scan_results_buf[SCAN_RESULTS_BUF_SIZE];

/* ---- Forward declarations ---- */
static int gap_event_handler(struct ble_gap_event *event, void *arg);
static void start_advertising(void);
static void delayed_adv_task(void *arg);

/* ---- Helper: update status string and notify ---- */
static void update_status(void)
{
    if (s_wifi_connected)
    {
        snprintf(s_status_buf, sizeof(s_status_buf),
                 "CONNECTED|%s|%d|%s", s_ip_str, s_rssi, s_connected_ssid);
    }
    else
    {
        snprintf(s_status_buf, sizeof(s_status_buf),
                 "DISCONNECTED|0.0.0.0|0");
    }
    ESP_LOGI(TAG, "Status: %s", s_status_buf);

    if (s_notify_subscribed && s_connected)
    {
        ble_gatts_notify(s_conn_handle, s_status_val_handle);
    }
}

/* ---- WiFi event handlers (registered by BLE module) ---- */
static void on_got_ip(void *arg, esp_event_base_t base,
                      int32_t id, void *data)
{
    ip_event_got_ip_t *evt = (ip_event_got_ip_t *)data;
    snprintf(s_ip_str, sizeof(s_ip_str), IPSTR, IP2STR(&evt->ip_info.ip));
    s_wifi_connected = true;

    wifi_ap_record_t ap;
    if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK)
    {
        s_rssi = ap.rssi;
        strncpy(s_connected_ssid, (const char *)ap.ssid,
                sizeof(s_connected_ssid) - 1);
        s_connected_ssid[sizeof(s_connected_ssid) - 1] = '\0';
    }

    /* Save credentials for reconnection to same SSID on different BSSID */
    wifi_config_t wifi_cfg;
    if (esp_wifi_get_config(WIFI_IF_STA, &wifi_cfg) == ESP_OK)
    {
        if (wifi_cfg.sta.ssid[0] != '\0')
        {
            strncpy(s_ssid_buf, (const char *)wifi_cfg.sta.ssid,
                    sizeof(s_ssid_buf) - 1);
            strncpy(s_password_buf, (const char *)wifi_cfg.sta.password,
                    sizeof(s_password_buf) - 1);
        }
    }

    update_status();

    /* WiFi connected → stop BLE advertising */
    if (s_ble_ready)
    {
        app_ble_advertise(false);
    }
}

static void on_disconnect(void *arg, esp_event_base_t base,
                          int32_t id, void *data)
{
    s_wifi_connected = false;
    s_ip_str[0] = '\0';
    s_rssi = 0;
    s_connected_ssid[0] = '\0';
    update_status();

    /* WiFi disconnected → start BLE advertising for provisioning */
    if (s_ble_ready)
    {
        app_ble_advertise(true);
    }
}

/* ---- WiFi scan handler ---- */
static const char *auth_mode_str(wifi_auth_mode_t auth)
{
    switch (auth)
    {
    case WIFI_AUTH_OPEN:
        return "OPEN";
    case WIFI_AUTH_WEP:
        return "WEP";
    case WIFI_AUTH_WPA_PSK:
        return "WPA";
    case WIFI_AUTH_WPA2_PSK:
        return "WPA2";
    case WIFI_AUTH_WPA_WPA2_PSK:
        return "WPA/WPA2";
    case WIFI_AUTH_WPA2_ENTERPRISE:
        return "WPA2_ENT";
    case WIFI_AUTH_WPA3_PSK:
        return "WPA3";
    case WIFI_AUTH_WPA2_WPA3_PSK:
        return "WPA2/WPA3";
    case WIFI_AUTH_WAPI_PSK:
        return "WAPI";
    default:
        return "UNKNOWN";
    }
}

static void on_scan_done(void *arg, esp_event_base_t base,
                         int32_t id, void *data)
{
    uint16_t count = MAX_SCAN_APS;
    uint16_t i, j;
    int len;

    s_scanning = false;

    esp_wifi_scan_get_ap_records(&count, s_ap_records);

    /* Dedup: for same SSID, keep only the one with best RSSI */
    uint16_t dedup = 0;
    for (i = 0; i < count; i++)
    {
        bool found = false;
        for (j = 0; j < dedup; j++)
        {
            if (strcmp((const char *)s_ap_records[i].ssid,
                       (const char *)s_ap_records[j].ssid) == 0)
            {
                found = true;
                if (s_ap_records[i].rssi > s_ap_records[j].rssi)
                {
                    s_ap_records[j] = s_ap_records[i];
                }
                break;
            }
        }
        if (!found)
        {
            s_ap_records[dedup++] = s_ap_records[i];
        }
    }
    count = dedup;
    s_ap_count = count;

    len = snprintf(s_scan_results_buf, sizeof(s_scan_results_buf),
                   "%d AP(s) found\n", count);
    for (i = 0; i < count; i++)
    {
        int remaining = sizeof(s_scan_results_buf) - len;
        if (remaining < 48)
            break;
        len += snprintf(s_scan_results_buf + len, remaining,
                        "%d|%s|%d|%s\n",
                        i,
                        s_ap_records[i].ssid,
                        s_ap_records[i].rssi,
                        auth_mode_str(s_ap_records[i].authmode));
    }

    ESP_LOGI(TAG, "Scan done: %d AP(s) (after dedup)\n%s", count, s_scan_results_buf);

    if (s_notify_subscribed && s_connected)
    {
        ble_gatts_notify(s_conn_handle, s_scan_results_handle);
    }
}

/* ---- GATT access callback ---- */
static int svc_access(uint16_t conn_handle, uint16_t attr_handle,
                      struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    switch (ctxt->op)
    {

    case BLE_GATT_ACCESS_OP_READ_CHR:
        if (attr_handle == s_status_val_handle)
        {
            int rc = os_mbuf_append(ctxt->om, s_status_buf,
                                    strlen(s_status_buf));
            return rc == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
        }
        if (attr_handle == s_scan_results_handle)
        {
            int rc = os_mbuf_append(ctxt->om, s_scan_results_buf,
                                    strlen(s_scan_results_buf));
            return rc == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
        }
        return BLE_ATT_ERR_READ_NOT_PERMITTED;

    case BLE_GATT_ACCESS_OP_WRITE_CHR:
    {
        size_t len = OS_MBUF_PKTLEN(ctxt->om);

        if (attr_handle == s_ssid_val_handle)
        {
            if (len > 32)
                return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
            memset(s_ssid_buf, 0, sizeof(s_ssid_buf));
            ble_hs_mbuf_to_flat(ctxt->om, s_ssid_buf, len, NULL);
            ESP_LOGI(TAG, "SSID: %s", s_ssid_buf);
            return 0;
        }

        if (attr_handle == s_password_val_handle)
        {
            if (len > 64)
                return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
            memset(s_password_buf, 0, sizeof(s_password_buf));
            ble_hs_mbuf_to_flat(ctxt->om, s_password_buf, len, NULL);
            ESP_LOGI(TAG, "Password set (%d bytes)", len);
            return 0;
        }

        if (attr_handle == s_command_val_handle)
        {
            if (len != 1)
                return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
            uint8_t cmd;
            ble_hs_mbuf_to_flat(ctxt->om, &cmd, 1, NULL);

            if (cmd == 0x01)
            {
                if (s_ssid_buf[0] == '\0')
                {
                    ESP_LOGE(TAG, "No SSID set");
                    return BLE_ATT_ERR_UNLIKELY;
                }
                wifi_config_t wifi_cfg = {0};
                memcpy(wifi_cfg.sta.ssid, s_ssid_buf,
                       sizeof(wifi_cfg.sta.ssid));
                memcpy(wifi_cfg.sta.password, s_password_buf,
                       sizeof(wifi_cfg.sta.password));
                /* Fully stop WiFi to reset state, then set config and restart */
                ESP_LOGI(TAG, "Reconfiguring WiFi for %s", s_ssid_buf);
                esp_wifi_disconnect();
                esp_wifi_stop();
                vTaskDelay(pdMS_TO_TICKS(10));
                ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
                ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_cfg));
                app_led_start_blink(300);
                ESP_ERROR_CHECK(esp_wifi_start());
                ESP_LOGI(TAG, "Connecting to %s", s_ssid_buf);
            }
            return 0;
        }

        if (attr_handle == s_scan_cmd_handle)
        {
            if (len != 1)
                return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
            uint8_t cmd;
            ble_hs_mbuf_to_flat(ctxt->om, &cmd, 1, NULL);
            if (cmd == 0x01 && !s_scanning)
            {
                s_scanning = true;
                s_scan_results_buf[0] = '\0';
                ESP_LOGI(TAG, "Starting WiFi scan");
                wifi_scan_config_t scan_cfg = {
                    .ssid = NULL,
                    .bssid = NULL,
                    .channel = 0,
                    .show_hidden = false,
                    .scan_type = WIFI_SCAN_TYPE_ACTIVE,
                };
                ESP_ERROR_CHECK(esp_wifi_scan_start(&scan_cfg, false));
            }
            return 0;
        }

        if (attr_handle == s_select_ssid_handle)
        {
            if (len != 1)
                return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
            uint8_t idx;
            ble_hs_mbuf_to_flat(ctxt->om, &idx, 1, NULL);
            if (idx < s_ap_count && s_ap_records[idx].ssid[0] != '\0')
            {
                strncpy(s_ssid_buf, (const char *)s_ap_records[idx].ssid,
                        sizeof(s_ssid_buf) - 1);
                s_ssid_buf[sizeof(s_ssid_buf) - 1] = '\0';
                ESP_LOGI(TAG, "Selected SSID[%d]: %s", idx, s_ssid_buf);
            }
            else
            {
                ESP_LOGW(TAG, "Invalid SSID index: %d (count=%d)",
                         idx, s_ap_count);
                return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
            }
            return 0;
        }
        return BLE_ATT_ERR_WRITE_NOT_PERMITTED;
    }

    default:
        return BLE_ATT_ERR_UNLIKELY;
    }
}

/* ---- GATT service table ---- */
static const struct ble_gatt_svc_def gatt_svcs[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &WIFI_CFG_SVC_UUID.u,
        .characteristics = (struct ble_gatt_chr_def[]){
            {
                .uuid = &WIFI_SSID_CHR_UUID.u,
                .access_cb = svc_access,
                .flags = BLE_GATT_CHR_F_WRITE,
                .val_handle = &s_ssid_val_handle,
            },
            {
                .uuid = &WIFI_PASSWORD_CHR_UUID.u,
                .access_cb = svc_access,
                .flags = BLE_GATT_CHR_F_WRITE,
                .val_handle = &s_password_val_handle,
            },
            {
                .uuid = &WIFI_COMMAND_CHR_UUID.u,
                .access_cb = svc_access,
                .flags = BLE_GATT_CHR_F_WRITE,
                .val_handle = &s_command_val_handle,
            },
            {
                .uuid = &WIFI_STATUS_CHR_UUID.u,
                .access_cb = svc_access,
                .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY,
                .val_handle = &s_status_val_handle,
            },
            {
                .uuid = &WIFI_SCAN_CMD_CHR_UUID.u,
                .access_cb = svc_access,
                .flags = BLE_GATT_CHR_F_WRITE,
                .val_handle = &s_scan_cmd_handle,
            },
            {
                .uuid = &WIFI_SCAN_RESULTS_CHR_UUID.u,
                .access_cb = svc_access,
                .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY,
                .val_handle = &s_scan_results_handle,
            },
            {
                .uuid = &WIFI_SELECT_SSID_CHR_UUID.u,
                .access_cb = svc_access,
                .flags = BLE_GATT_CHR_F_WRITE,
                .val_handle = &s_select_ssid_handle,
            },
            {0},
        },
    },
    {0},
};

/* ---- GAP event handler ---- */
static int gap_event_handler(struct ble_gap_event *event, void *arg)
{
    switch (event->type)
    {

    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status == 0)
        {
            s_conn_handle = event->connect.conn_handle;
            s_connected = true;
            s_advertising = false;
            ESP_LOGI(TAG, "BLE connected");
        }
        else
        {
            start_advertising();
        }
        return 0;

    case BLE_GAP_EVENT_DISCONNECT:
        ESP_LOGI(TAG, "BLE disconnected, reason=%d",
                 event->disconnect.reason);
        s_connected = false;
        s_notify_subscribed = false;
        s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
        if (!s_wifi_connected && !s_suppress_adv)
        {
            start_advertising();
        }
        s_suppress_adv = false;
        return 0;

    case BLE_GAP_EVENT_ADV_COMPLETE:
        if (!s_wifi_connected)
        {
            start_advertising();
        }
        return 0;

    case BLE_GAP_EVENT_SUBSCRIBE:
        if (event->subscribe.attr_handle == s_status_val_handle)
        {
            s_notify_subscribed = event->subscribe.cur_notify;
            ESP_LOGI(TAG, "Status notify %s",
                     s_notify_subscribed ? "ON" : "OFF");
        }
        return 0;

    case BLE_GAP_EVENT_MTU:
        ESP_LOGD(TAG, "MTU=%d on conn=%d",
                 event->mtu.value, event->mtu.conn_handle);
        return 0;

    default:
        return 0;
    }
}

/* ---- Advertising ---- */
static void start_advertising(void)
{
    struct ble_hs_adv_fields fields = {0};
    struct ble_gap_adv_params params = {0};
    const char *name;
    int rc;

    /* Flags */
    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;

    /* TX power */
    fields.tx_pwr_lvl_is_present = 1;
    fields.tx_pwr_lvl = BLE_HS_ADV_TX_PWR_LVL_AUTO;

    /* Device name */
    name = ble_svc_gap_device_name();
    fields.name = (uint8_t *)name;
    fields.name_len = strlen(name);
    fields.name_is_complete = 1;

    rc = ble_gap_adv_set_fields(&fields);
    if (rc != 0)
    {
        ESP_LOGE(TAG, "adv set_fields failed: %d", rc);
        return;
    }

    /* Scan response: service UUID for Web Bluetooth discovery */
    struct ble_hs_adv_fields rsp_fields = {0};
    rsp_fields.uuids128 = (ble_uuid128_t *)&WIFI_CFG_SVC_UUID;
    rsp_fields.num_uuids128 = 1;
    rsp_fields.uuids128_is_complete = 1;

    rc = ble_gap_adv_rsp_set_fields(&rsp_fields);
    if (rc != 0)
    {
        ESP_LOGE(TAG, "adv rsp_set_fields failed: %d", rc);
        return;
    }

    params.conn_mode = BLE_GAP_CONN_MODE_UND;
    params.disc_mode = BLE_GAP_DISC_MODE_GEN;
    params.itvl_min = BLE_GAP_ADV_ITVL_MS(100);
    params.itvl_max = BLE_GAP_ADV_ITVL_MS(150);

    rc = ble_gap_adv_start(s_own_addr_type, NULL, BLE_HS_FOREVER,
                           &params, gap_event_handler, NULL);
    if (rc != 0)
    {
        ESP_LOGE(TAG, "adv start failed: %d", rc);
        return;
    }
    s_advertising = true;
    app_led_start_blink(100);
    ESP_LOGI(TAG, "Advertising as '%s'", name);
}

/* ---- BLE advertising control ---- */
void app_ble_advertise(bool on)
{
    if (on)
    {
        if (!s_advertising)
        {
            start_advertising();
        }
    }
    else
    {
        if (s_advertising)
        {
            ble_gap_adv_stop();
            s_advertising = false;
            ESP_LOGI(TAG, "Advertising stopped");
        }
    }
}

/* ---- NimBLE callbacks ---- */
static void on_reset(int reason)
{
    ESP_LOGI(TAG, "NimBLE reset, reason=%d", reason);
}

static void on_sync(void)
{
    int rc;
    rc = ble_hs_util_ensure_addr(0);
    if (rc != 0)
    {
        ESP_LOGE(TAG, "ensure_addr failed: %d", rc);
        return;
    }
    rc = ble_hs_id_infer_auto(0, &s_own_addr_type);
    if (rc != 0)
    {
        ESP_LOGE(TAG, "infer addr type failed: %d", rc);
        return;
    }

    uint8_t addr[6];
    if (ble_hs_id_copy_addr(s_own_addr_type, addr, NULL) == 0)
    {
        ESP_LOGI(TAG, "BT MAC: %02X:%02X:%02X:%02X:%02X:%02X",
                 addr[0], addr[1], addr[2], addr[3], addr[4], addr[5]);
    }

    if (s_wifi_connected)
    {
        ESP_LOGI(TAG, "WiFi connected, BLE advertising disabled");
        return;
    }

    /* Check if saved WiFi config exists */
    wifi_config_t cfg;
    bool has_cfg = (esp_wifi_get_config(WIFI_IF_STA, &cfg) == ESP_OK &&
                    cfg.sta.ssid[0] != '\0');

    if (has_cfg)
    {
        /* Saved config present — give WiFi time to connect before BLE */
        ESP_LOGI(TAG, "WiFi config found, delaying BLE for 5s");
        xTaskCreate(delayed_adv_task, "ble_delay", 2048, NULL, 3, NULL);
    }
    else
    {
        /* No saved config — start BLE immediately for provisioning */
        start_advertising();
    }
}

/* ---- Task: start advertising after delay (for saved-WiFi boot) ---- */
static void delayed_adv_task(void *arg)
{
    vTaskDelay(pdMS_TO_TICKS(5000));

    if (!s_wifi_connected && !s_advertising)
    {
        ESP_LOGI(TAG, "WiFi not connected, starting BLE now");
        start_advertising();
    }
    else
    {
        ESP_LOGI(TAG, "WiFi connected during wait, BLE stays off");
    }

    vTaskDelete(NULL);
}

static void gatts_register_cb(struct ble_gatt_register_ctxt *ctxt, void *arg)
{
    switch (ctxt->op)
    {
    case BLE_GATT_REGISTER_OP_CHR:
        ESP_LOGD(TAG, "chr registered: val_handle=%d", ctxt->chr.val_handle);
        break;
    default:
        break;
    }
}

/* ---- NimBLE host task ---- */
static void nimble_host_task(void *param)
{
    ESP_LOGI(TAG, "NimBLE host task started");
    nimble_port_run();
    vTaskDelete(NULL);
}

/* ---- Helper: try connecting to saved WiFi ---- */
static void try_connect_saved_wifi(void)
{
    wifi_config_t cfg;
    if (esp_wifi_get_config(WIFI_IF_STA, &cfg) == ESP_OK &&
        cfg.sta.ssid[0] != '\0')
    {
        ESP_LOGI(TAG, "Connecting to saved WiFi: %s", cfg.sta.ssid);
        esp_wifi_disconnect();
        esp_wifi_connect();
        app_led_start_blink(300);
    }
    else
    {
        ESP_LOGW(TAG, "No saved WiFi config to connect");
    }
}

/* ---- Button monitor task ---- */
static void ble_button_task(void *arg)
{
    while (1)
    {
        if (app_key_is_long_pressed())
        {
            if (s_connected)
            {
                /* BLE connected → disconnect + try saved WiFi */
                ESP_LOGI(TAG, "Long press: exit BLE, connect saved WiFi");
                s_suppress_adv = true;
                ble_gap_terminate(s_conn_handle, BLE_ERR_REM_USER_CONN_TERM);
                try_connect_saved_wifi();
            }
            else if (s_advertising)
            {
                /* BLE advertising (no client) → stop + try saved WiFi */
                ESP_LOGI(TAG, "Long press: stop advertising, connect saved WiFi");
                app_ble_advertise(false);
                try_connect_saved_wifi();
            }
            else
            {
                /* BLE off → start BLE advertising */
                ESP_LOGI(TAG, "Long press: enabling BLE");
                app_ble_advertise(true);
            }
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

/* ---- Public API ---- */
void app_ble_init(void)
{
    int rc;

    /* Register WiFi event handlers */
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                               &on_got_ip, NULL);
    esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED,
                               &on_disconnect, NULL);
    esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_SCAN_DONE,
                               &on_scan_done, NULL);

    /* Device name from BT MAC */
    uint8_t mac[6];
    char name[32];
    esp_read_mac(mac, ESP_MAC_BT);
    snprintf(name, sizeof(name), "SmartConfig-%02X%02X", mac[4], mac[5]);
    ESP_LOGI(TAG, "Device name: %s", name);

    rc = nimble_port_init();
    if (rc != ESP_OK)
    {
        ESP_LOGE(TAG, "nimble_port_init failed: %d", rc);
        return;
    }

    /* Init services FIRST, then set device name */
    ble_svc_gap_init();
    ble_svc_gatt_init();

    rc = ble_svc_gap_device_name_set(name);
    if (rc != 0)
    {
        ESP_LOGE(TAG, "device_name_set failed: %d", rc);
    }

    rc = ble_gatts_count_cfg(gatt_svcs);
    if (rc != 0)
    {
        ESP_LOGE(TAG, "gatts_count_cfg failed: %d", rc);
        return;
    }
    rc = ble_gatts_add_svcs(gatt_svcs);
    if (rc != 0)
    {
        ESP_LOGE(TAG, "gatts_add_svcs failed: %d", rc);
        return;
    }

    /* Host config */
    ble_hs_cfg.reset_cb = on_reset;
    ble_hs_cfg.sync_cb = on_sync;
    ble_hs_cfg.gatts_register_cb = gatts_register_cb;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;

    ble_store_config_init();

    /* Start host task */
    if (xTaskCreate(nimble_host_task, "nimble_host", 4096, NULL, 5, NULL) != pdPASS)
    {
        ESP_LOGE(TAG, "failed to create host task");
        return;
    }

    s_status_buf[0] = '\0';
    update_status();
    s_ble_ready = true;
    ESP_LOGI(TAG, "BLE init done");

    /* Start button monitor task for long-press to re-enable BLE */
    app_key_init();
    xTaskCreate(ble_button_task, "ble_btn", 3072, NULL, 3, NULL);
}
