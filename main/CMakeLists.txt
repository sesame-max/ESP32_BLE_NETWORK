idf_component_register(SRCS "app_housekeeping.c" "app_key.c" "main.c"
                            "app_wifi.c"
                            "app_led.c"
                            "app_ble.c"
                    INCLUDE_DIRS "."
                    REQUIRES esp_driver_gpio
                             esp_event
                             esp_netif
                             esp_wifi
                             lwip
                             bt
                             nvs_flash)
