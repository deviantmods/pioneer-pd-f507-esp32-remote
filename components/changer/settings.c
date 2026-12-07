#include <stdlib.h>
#include <string.h>
#include "cJSON.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "settings.h"

static const char *TAG = "settings";
static const char *NVS_NS = "cdc";
static const char *NVS_KEY = "cfg";

static settings_t g_settings;
static SemaphoreHandle_t g_mutex;

void settings_defaults(settings_t *s)
{
    memset(s, 0, sizeof *s);
    s->slot_count = 25;
    for (int k = 0; k < CK_COUNT; k++) s->override[k] = OVERRIDE_NONE;
    s->timing = NEC_TIMING_DEFAULT;
    s->repeat = 2;
    s->key_gap_ms = 150;
    strcpy(s->disc_template, "{digits} DISC_SET");
    strcpy(s->track_template, "{digits} TRACK_SET");
    s->disc_load_ms = 8000;
}

void settings_set_name(settings_t *s, int slot, const char *utf8)
{
    if (slot < 1 || slot > SLOTS_MAX) return;
    size_t len = strlen(utf8);
    if (len > NAME_MAX_BYTES) {
        len = NAME_MAX_BYTES;
        /* back off so we never keep a partial multi-byte character */
        while (len > 0 && ((unsigned char)utf8[len] & 0xC0) == 0x80) len--;
    }
    memcpy(s->names[slot - 1], utf8, len);
    s->names[slot - 1][len] = 0;
}

void settings_key_code(const settings_t *s, key_id_t k, uint8_t *addr, uint8_t *cmd)
{
    if (s->override[k] != OVERRIDE_NONE) {
        *addr = s->override[k] >> 8;
        *cmd = s->override[k] & 0xFF;
    } else {
        *addr = PIONEER_CD_ADDR;
        *cmd = key_default_cmd(k);
    }
}

char *settings_to_json(const settings_t *s)
{
    cJSON *root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "version", 1);
    cJSON_AddNumberToObject(root, "slot_count", s->slot_count);
    cJSON *names = cJSON_AddArrayToObject(root, "names");
    for (int i = 0; i < SLOTS_MAX; i++) cJSON_AddItemToArray(names, cJSON_CreateString(s->names[i]));
    cJSON *ov = cJSON_AddObjectToObject(root, "overrides");
    for (int k = 0; k < CK_COUNT; k++) {
        if (s->override[k] == OVERRIDE_NONE) continue;
        cJSON *o = cJSON_AddObjectToObject(ov, key_name((key_id_t)k));
        cJSON_AddNumberToObject(o, "addr", s->override[k] >> 8);
        cJSON_AddNumberToObject(o, "cmd", s->override[k] & 0xFF);
    }
    cJSON *t = cJSON_AddObjectToObject(root, "timing");
    cJSON_AddNumberToObject(t, "hdr_mark", s->timing.hdr_mark);
    cJSON_AddNumberToObject(t, "hdr_space", s->timing.hdr_space);
    cJSON_AddNumberToObject(t, "bit_mark", s->timing.bit_mark);
    cJSON_AddNumberToObject(t, "zero_space", s->timing.zero_space);
    cJSON_AddNumberToObject(t, "one_space", s->timing.one_space);
    cJSON_AddNumberToObject(t, "trail_mark", s->timing.trail_mark);
    cJSON_AddNumberToObject(root, "repeat", s->repeat);
    cJSON_AddNumberToObject(root, "key_gap_ms", s->key_gap_ms);
    cJSON_AddStringToObject(root, "disc_template", s->disc_template);
    cJSON_AddStringToObject(root, "track_template", s->track_template);
    cJSON_AddNumberToObject(root, "disc_load_ms", s->disc_load_ms);
    char *out = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    return out;
}

/* Integer field in [lo, hi]. Absent -> true and *out untouched. */
static bool get_int(const cJSON *obj, const char *name, int lo, int hi, int *out)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(obj, name);
    if (!v) return true;
    if (!cJSON_IsNumber(v)) return false;
    double d = v->valuedouble;
    if (d != (double)(int)d || d < lo || d > hi) return false;
    *out = (int)d;
    return true;
}

static bool apply_timing(const cJSON *t, nec_timing_t *tm)
{
    if (!cJSON_IsObject(t)) return false;
    struct { const char *n; uint16_t *f; } f[] = {
        {"hdr_mark", &tm->hdr_mark},     {"hdr_space", &tm->hdr_space},
        {"bit_mark", &tm->bit_mark},     {"zero_space", &tm->zero_space},
        {"one_space", &tm->one_space},   {"trail_mark", &tm->trail_mark},
    };
    for (size_t i = 0; i < sizeof f / sizeof f[0]; i++) {
        int v = *f[i].f;
        if (!get_int(t, f[i].n, 100, 20000, &v)) return false;
        *f[i].f = (uint16_t)v;
    }
    return true;
}

static bool apply_overrides(const cJSON *ov, settings_t *s)
{
    if (!cJSON_IsObject(ov)) return false;
    /* "overrides" replaces the whole override set */
    for (int k = 0; k < CK_COUNT; k++) s->override[k] = OVERRIDE_NONE;
    const cJSON *e;
    cJSON_ArrayForEach(e, ov) {
        key_id_t k;
        if (!key_from_name(e->string, &k)) return false;
        if (cJSON_IsNull(e)) continue;
        if (!cJSON_IsObject(e)) return false;
        int addr = -1, cmd = -1;
        if (!get_int(e, "addr", 0, 255, &addr) || !get_int(e, "cmd", 0, 255, &cmd)) return false;
        if (addr < 0 || cmd < 0) return false;
        s->override[k] = (uint16_t)((addr << 8) | cmd);
    }
    return true;
}

/* A key-sequence template ("{digits} DISC_SET" style). Absent -> true. */
static bool apply_template(const cJSON *root, const char *name, char *dst, size_t cap)
{
    const cJSON *tp = cJSON_GetObjectItemCaseSensitive(root, name);
    if (!tp) return true;
    if (!cJSON_IsString(tp) || strlen(tp->valuestring) >= cap) return false;
    key_id_t buf[8];
    if (template_expand(tp->valuestring, 25, buf, 8) <= 0) return false;
    strcpy(dst, tp->valuestring);
    return true;
}

static bool apply_json(const cJSON *root, settings_t *s)
{
    if (!cJSON_IsObject(root)) return false;
    int v;

    v = s->slot_count;
    if (!get_int(root, "slot_count", 1, SLOTS_MAX, &v)) return false;
    s->slot_count = (uint8_t)v;

    const cJSON *names = cJSON_GetObjectItemCaseSensitive(root, "names");
    if (names) {
        if (!cJSON_IsArray(names) || cJSON_GetArraySize(names) > SLOTS_MAX) return false;
        int i = 0;
        const cJSON *n;
        cJSON_ArrayForEach(n, names) {
            if (!cJSON_IsString(n)) return false;
            settings_set_name(s, ++i, n->valuestring);
        }
    }

    const cJSON *ov = cJSON_GetObjectItemCaseSensitive(root, "overrides");
    if (ov && !apply_overrides(ov, s)) return false;

    const cJSON *t = cJSON_GetObjectItemCaseSensitive(root, "timing");
    if (t && !apply_timing(t, &s->timing)) return false;

    v = s->repeat;
    if (!get_int(root, "repeat", 1, 4, &v)) return false;
    s->repeat = (uint8_t)v;

    v = s->key_gap_ms;
    if (!get_int(root, "key_gap_ms", 20, 2000, &v)) return false;
    s->key_gap_ms = (uint16_t)v;

    v = s->disc_load_ms;
    if (!get_int(root, "disc_load_ms", 0, 30000, &v)) return false;
    s->disc_load_ms = (uint16_t)v;

    if (!apply_template(root, "disc_template", s->disc_template, sizeof s->disc_template)) return false;
    if (!apply_template(root, "track_template", s->track_template, sizeof s->track_template)) return false;
    return true;
}

esp_err_t settings_from_json(const char *json, settings_t *s)
{
    cJSON *root = cJSON_Parse(json);
    if (!root) return ESP_ERR_INVALID_ARG;
    settings_t *tmp = malloc(sizeof *tmp);
    if (!tmp) {
        cJSON_Delete(root);
        return ESP_ERR_NO_MEM;
    }
    memcpy(tmp, s, sizeof *tmp);
    bool ok = apply_json(root, tmp);
    cJSON_Delete(root);
    if (ok) memcpy(s, tmp, sizeof *s);
    free(tmp);
    return ok ? ESP_OK : ESP_ERR_INVALID_ARG;
}

esp_err_t settings_restore_obj(const cJSON *root, settings_t *s)
{
    if (!cJSON_IsObject(root)) return ESP_ERR_INVALID_ARG;
    const cJSON *ver = cJSON_GetObjectItemCaseSensitive(root, "version");
    const cJSON *names = cJSON_GetObjectItemCaseSensitive(root, "names");
    bool is_backup = cJSON_IsNumber(ver) && ver->valuedouble == 1 && cJSON_IsArray(names);
    settings_t *tmp = is_backup ? malloc(sizeof *tmp) : NULL;
    bool ok = false;
    if (tmp) {
        settings_defaults(tmp); /* full replace: anything absent goes back to default */
        ok = apply_json(root, tmp);
        if (ok) memcpy(s, tmp, sizeof *s);
        free(tmp);
    }
    return ok ? ESP_OK : ESP_ERR_INVALID_ARG;
}

esp_err_t settings_restore_json(const char *json, settings_t *s)
{
    cJSON *root = cJSON_Parse(json);
    esp_err_t err = settings_restore_obj(root, s);
    cJSON_Delete(root);
    return err;
}

static esp_err_t load_locked(void)
{
    settings_defaults(&g_settings);
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK) return ESP_OK; /* nothing saved yet */
    size_t len = 0;
    esp_err_t err = nvs_get_blob(h, NVS_KEY, NULL, &len);
    if (err == ESP_OK && len > 0) {
        char *buf = malloc(len + 1);
        if (buf && nvs_get_blob(h, NVS_KEY, buf, &len) == ESP_OK) {
            buf[len] = 0;
            if (settings_from_json(buf, &g_settings) != ESP_OK) {
                ESP_LOGW(TAG, "stored settings invalid; using defaults");
                settings_defaults(&g_settings);
            }
        }
        free(buf);
    }
    nvs_close(h);
    return ESP_OK;
}

esp_err_t settings_init(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    if (err != ESP_OK) return err;
    if (!g_mutex) g_mutex = xSemaphoreCreateMutex();
    return settings_reload();
}

esp_err_t settings_reload(void)
{
    xSemaphoreTake(g_mutex, portMAX_DELAY);
    esp_err_t err = load_locked();
    xSemaphoreGive(g_mutex);
    return err;
}

settings_t *settings_lock(void)
{
    xSemaphoreTake(g_mutex, portMAX_DELAY);
    return &g_settings;
}

void settings_unlock(bool save)
{
    if (save) {
        char *json = settings_to_json(&g_settings);
        nvs_handle_t h;
        if (json && nvs_open(NVS_NS, NVS_READWRITE, &h) == ESP_OK) {
            if (nvs_set_blob(h, NVS_KEY, json, strlen(json)) != ESP_OK || nvs_commit(h) != ESP_OK) {
                ESP_LOGE(TAG, "saving settings failed");
            }
            nvs_close(h);
        }
        free(json);
    }
    xSemaphoreGive(g_mutex);
}
