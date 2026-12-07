#pragma once
/* Per-slot album info: MusicBrainz release / release-group ids (for the
 * cover) and the track list. Stored in NVS (namespace "cdca", key alb<NN>)
 * as compact JSON:
 *   {"mbid":"<uuid or empty>","rg":"<uuid or empty>",
 *    "tracks":[{"t":"Title","s":245},...]}
 * Requires settings_init() (it initialises NVS). */
#include "cJSON.h"
#include "esp_err.h"

#define ALBUM_MAX_TRACKS 60
#define ALBUM_TITLE_MAX 80     /* bytes, truncated on a UTF-8 boundary */
#define ALBUM_MAX_SECONDS 7200

/* Validates an album object and returns its normalized compact JSON
 * (malloc'd; caller frees). ESP_ERR_INVALID_ARG if invalid. */
esp_err_t album_normalize(const cJSON *obj, char **out);

esp_err_t albums_set(int slot, const char *json);  /* slot 1..SLOTS_MAX; validates first */
char *albums_get(int slot);                         /* malloc'd JSON, or NULL if none */
esp_err_t albums_clear(int slot);

/* {"5":{"mbid":"…","rg":"…","n":12},…} for slots that have info (malloc'd). */
char *albums_summary(void);

/* {"5":{album},…} for backup (caller deletes). */
cJSON *albums_all(void);

/* Restore: validates every entry first; only then replaces all slots
 * (slots not in obj are cleared). obj may be NULL = clear all. */
esp_err_t albums_replace_all(const cJSON *obj);
