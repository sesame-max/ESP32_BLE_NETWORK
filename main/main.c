#include "app_ble.h"
#include "app_wifi.h"

void app_main(void)
{
    app_wifi_start();
    app_ble_init();
}
