#pragma once
/* Command task: sends keys / disc sequences one job at a time, and tracks
 * the last selected disc (own sends and remote-sent sequences). */
#include "esp_err.h"
#include "keys.h"

esp_err_t control_init(void);          /* requires settings_init and sr_line_init first */
esp_err_t control_key(key_id_t k);     /* ESP_ERR_INVALID_STATE if a job is queued or running */
esp_err_t control_raw(uint8_t addr, uint8_t cmd);
esp_err_t control_disc(int slot);      /* ESP_ERR_INVALID_ARG if slot outside 1..slot_count */
int control_last_disc(void);           /* 0 = unknown */
esp_err_t control_last_result(void);   /* ESP_OK / ESP_ERR_TIMEOUT of the latest finished job */
bool control_busy(void);               /* a job is queued or running */
