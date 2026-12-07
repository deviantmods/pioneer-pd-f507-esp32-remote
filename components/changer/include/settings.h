#pragma once
/* Persistent settings: slot names, code overrides, timing, disc template.
 * Stored in NVS as the same JSON used for backup/restore. */
#include <stdbool.h>
#include <stdint.h>
#include "cJSON.h"
#include "esp_err.h"
#include "keys.h"
#include "nec.h"

#define SLOTS_MAX 50
#define NAME_MAX_BYTES 48
#define OVERRIDE_NONE 0xFFFF

typedef struct {
    uint8_t slot_count;                        /* 1..50, default 25 */
    char names[SLOTS_MAX][NAME_MAX_BYTES + 1]; /* all kept even if slot_count is lower */
    uint16_t override[CK_COUNT];               /* OVERRIDE_NONE or (addr<<8)|cmd */
    nec_timing_t timing;
    uint8_t repeat;                            /* 1..4, default 2 */
    uint16_t key_gap_ms;                       /* 20..2000, default 150 */
    char disc_template[64];                    /* default "{digits} DISC_SET" */
    char track_template[64];                   /* default "{digits} TRACK_SET" */
    uint16_t disc_load_ms;                     /* wait after choosing a disc before choosing a track; 0..30000, default 8000 */
} settings_t;

void settings_defaults(settings_t *s);

/* slot is 1-based (1..SLOTS_MAX); truncates to <= 48 bytes on a UTF-8 boundary. */
void settings_set_name(settings_t *s, int slot, const char *utf8);

void settings_key_code(const settings_t *s, key_id_t k, uint8_t *addr, uint8_t *cmd);

/* malloc'd JSON; caller frees. */
char *settings_to_json(const settings_t *s);

/* Partial update allowed. All-or-nothing: on error *s is unchanged and
 * ESP_ERR_INVALID_ARG is returned. */
esp_err_t settings_from_json(const char *json, settings_t *s);

/* Full restore from a backup file: requires "version":1 and a "names"
 * array; applied onto defaults (fields absent from the file are reset).
 * All-or-nothing like settings_from_json. */
esp_err_t settings_restore_json(const char *json, settings_t *s);
esp_err_t settings_restore_obj(const cJSON *root, settings_t *s); /* same, already parsed */

/* NVS-backed global instance. */
esp_err_t settings_init(void);     /* nvs_flash_init (erase+retry if needed), load or defaults, mutex */
esp_err_t settings_reload(void);   /* re-read from NVS (tests) */
settings_t *settings_lock(void);
void settings_unlock(bool save);
