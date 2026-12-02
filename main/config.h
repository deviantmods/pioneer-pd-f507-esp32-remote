#pragma once
/* Board and network defaults. Wi-Fi credentials come from menuconfig
 * ("CD Changer" menu) and live only in sdkconfig (git-ignored). */

#define GPIO_SR 4                 /* SR line via BSS138 level shifter (LV1) */
#define CDC_HOSTNAME "cdchanger"  /* http://cdchanger.local */
#define WIFI_RETRY_MS 5000
