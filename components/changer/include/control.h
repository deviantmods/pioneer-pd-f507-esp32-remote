#pragma once
/* Command task: sends keys / disc sequences one job at a time, and tracks
 * the last selected disc (own sends and remote-sent sequences). */
#include "esp_err.h"
#include "keys.h"
#include "settings.h"

esp_err_t control_init(void);          /* requires settings_init and sr_line_init first */
esp_err_t control_key(key_id_t k);     /* ESP_ERR_INVALID_STATE if a job is queued or running */
esp_err_t control_raw(uint8_t addr, uint8_t cmd);
esp_err_t control_disc(int slot);      /* ESP_ERR_INVALID_ARG if slot outside 1..slot_count */
int control_last_disc(void);           /* 0 = unknown */
esp_err_t control_last_result(void);   /* ESP_OK / ESP_ERR_TIMEOUT of the latest finished job */
bool control_busy(void);               /* a job is queued or running */

/* Choosing a track. track 1..99. control_disc_track(slot, 0) == control_disc(slot). */
esp_err_t control_track(int track);
esp_err_t control_disc_track(int slot, int track);
int control_last_track(void);          /* 0 = unknown */

/* Pure planning (no I/O), exposed for tests. Each step is one key, sent
 * after waiting wait_ms (0 for the first). slot 0 = no disc change,
 * track 0 = no track. When both are given and slot == last_disc, only the
 * track is chosen; otherwise the disc, then disc_load_ms, then the track.
 * Returns the number of steps, or -1 if a template is invalid or cap is
 * too small. */
typedef struct {
    uint8_t addr, cmd;
    uint16_t wait_ms;
} control_step_t;
#define CONTROL_MAX_STEPS 16
int control_plan(const settings_t *s, int slot, int track, int last_disc, control_step_t *out, int cap);
