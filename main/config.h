#pragma once
/* Board and network defaults. Wi-Fi credentials come from menuconfig
 * ("CD Changer" menu) and live only in sdkconfig (git-ignored). */

#define GPIO_SR 4                 /* SR line via BSS138 level shifter (LV1) */
#define CDC_HOSTNAME "cdchanger"  /* http://cdchanger.local */
#define WIFI_RETRY_MS 5000
#define OTA_CONFIRM_TIMEOUT_S 90  /* new firmware must reach the network within this, or it rolls back */
#define LOG_BUFFER_BYTES 8192     /* recent log kept for GET /api/log */
