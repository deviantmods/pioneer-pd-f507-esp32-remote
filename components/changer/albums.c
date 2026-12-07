#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nvs.h"
#include "albums.h"
#include "settings.h"

static const char *NS = "cdca";

static void key_for(int slot, char key[8])
{
    snprintf(key, 8, "alb%02d", slot);
}

static bool valid_uuid_or_empty(const char *s)
{
    size_t n = strlen(s);
    if (n == 0) return true;
    if (n != 36) return false;
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (c != '-') return false;
        } else if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) {
            return false;
        }
    }
    return true;
}

/* Copies at most max bytes, never splitting a UTF-8 character. */
static void copy_utf8(char *dst, const char *src, size_t max)
{
    size_t len = strlen(src);
    if (len > max) {
        len = max;
        while (len > 0 && ((unsigned char)src[len] & 0xC0) == 0x80) len--;
    }
    memcpy(dst, src, len);
    dst[len] = 0;
}

static bool get_id(const cJSON *obj, const char *name, const char **out)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(obj, name);
    if (!v) {
        *out = "";
        return true;
    }
    if (!cJSON_IsString(v) || !valid_uuid_or_empty(v->valuestring)) return false;
    *out = v->valuestring;
    return true;
}

esp_err_t album_normalize(const cJSON *obj, char **out)
{
    *out = NULL;
    if (!cJSON_IsObject(obj)) return ESP_ERR_INVALID_ARG;
    const char *mbid, *rg;
    if (!get_id(obj, "mbid", &mbid) || !get_id(obj, "rg", &rg)) return ESP_ERR_INVALID_ARG;
    const cJSON *tracks = cJSON_GetObjectItemCaseSensitive(obj, "tracks");
    if (!cJSON_IsArray(tracks) || cJSON_GetArraySize(tracks) > ALBUM_MAX_TRACKS) return ESP_ERR_INVALID_ARG;

    cJSON *n = cJSON_CreateObject();
    cJSON_AddStringToObject(n, "mbid", mbid);
    cJSON_AddStringToObject(n, "rg", rg);
    cJSON *nt = cJSON_AddArrayToObject(n, "tracks");
    const cJSON *t;
    char title[ALBUM_TITLE_MAX + 1];
    cJSON_ArrayForEach(t, tracks) {
        const cJSON *tt = cJSON_GetObjectItemCaseSensitive(t, "t");
        const cJSON *ts = cJSON_GetObjectItemCaseSensitive(t, "s");
        bool ok = cJSON_IsObject(t) && cJSON_IsString(tt) && cJSON_IsNumber(ts) &&
                  ts->valuedouble >= 0 && ts->valuedouble <= ALBUM_MAX_SECONDS &&
                  ts->valuedouble == (double)(int)ts->valuedouble;
        if (!ok) {
            cJSON_Delete(n);
            return ESP_ERR_INVALID_ARG;
        }
        copy_utf8(title, tt->valuestring, ALBUM_TITLE_MAX);
        cJSON *e = cJSON_CreateObject();
        cJSON_AddStringToObject(e, "t", title);
        cJSON_AddNumberToObject(e, "s", (int)ts->valuedouble);
        cJSON_AddItemToArray(nt, e);
    }
    *out = cJSON_PrintUnformatted(n);
    cJSON_Delete(n);
    return *out ? ESP_OK : ESP_ERR_NO_MEM;
}

static esp_err_t write_slot(nvs_handle_t h, int slot, const char *json)
{
    char key[8];
    key_for(slot, key);
    if (!json) {
        esp_err_t e = nvs_erase_key(h, key);
        return e == ESP_ERR_NVS_NOT_FOUND ? ESP_OK : e;
    }
    return nvs_set_blob(h, key, json, strlen(json));
}

esp_err_t albums_set(int slot, const char *json)
{
    if (slot < 1 || slot > SLOTS_MAX) return ESP_ERR_INVALID_ARG;
    cJSON *obj = cJSON_Parse(json);
    char *norm = NULL;
    esp_err_t err = album_normalize(obj, &norm);
    cJSON_Delete(obj);
    if (err != ESP_OK) return err;
    nvs_handle_t h;
    if ((err = nvs_open(NS, NVS_READWRITE, &h)) == ESP_OK) {
        err = write_slot(h, slot, norm);
        if (err == ESP_OK) err = nvs_commit(h);
        nvs_close(h);
    }
    free(norm);
    return err;
}

char *albums_get(int slot)
{
    if (slot < 1 || slot > SLOTS_MAX) return NULL;
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READONLY, &h) != ESP_OK) return NULL;
    char key[8];
    key_for(slot, key);
    size_t len = 0;
    char *buf = NULL;
    if (nvs_get_blob(h, key, NULL, &len) == ESP_OK && len > 0 && (buf = malloc(len + 1))) {
        if (nvs_get_blob(h, key, buf, &len) == ESP_OK) {
            buf[len] = 0;
        } else {
            free(buf);
            buf = NULL;
        }
    }
    nvs_close(h);
    return buf;
}

esp_err_t albums_clear(int slot)
{
    if (slot < 1 || slot > SLOTS_MAX) return ESP_ERR_INVALID_ARG;
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    err = write_slot(h, slot, NULL);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}

cJSON *albums_all(void)
{
    cJSON *all = cJSON_CreateObject();
    for (int slot = 1; slot <= SLOTS_MAX; slot++) {
        char *j = albums_get(slot);
        if (!j) continue;
        cJSON *a = cJSON_Parse(j);
        free(j);
        if (!a) continue;
        char key[4];
        snprintf(key, sizeof key, "%d", slot);
        cJSON_AddItemToObject(all, key, a);
    }
    return all;
}

char *albums_summary(void)
{
    cJSON *all = albums_all();
    cJSON *sum = cJSON_CreateObject();
    const cJSON *a;
    cJSON_ArrayForEach(a, all) {
        cJSON *e = cJSON_AddObjectToObject(sum, a->string);
        const cJSON *m = cJSON_GetObjectItemCaseSensitive(a, "mbid");
        const cJSON *rg = cJSON_GetObjectItemCaseSensitive(a, "rg");
        cJSON_AddStringToObject(e, "mbid", cJSON_IsString(m) ? m->valuestring : "");
        cJSON_AddStringToObject(e, "rg", cJSON_IsString(rg) ? rg->valuestring : "");
        cJSON_AddNumberToObject(e, "n", cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(a, "tracks")));
    }
    cJSON_Delete(all);
    char *out = cJSON_PrintUnformatted(sum);
    cJSON_Delete(sum);
    return out;
}

static int slot_from_key(const char *k)
{
    char *end;
    long n = strtol(k, &end, 10);
    return (*k && !*end && n >= 1 && n <= SLOTS_MAX) ? (int)n : 0;
}

esp_err_t albums_replace_all(const cJSON *obj)
{
    if (obj && !cJSON_IsObject(obj)) return ESP_ERR_INVALID_ARG;
    char *norm[SLOTS_MAX + 1] = {0};
    esp_err_t err = ESP_OK;
    const cJSON *a;
    if (obj) {
        cJSON_ArrayForEach(a, obj) {
            int slot = slot_from_key(a->string);
            if (!slot || norm[slot] || album_normalize(a, &norm[slot]) != ESP_OK) {
                err = ESP_ERR_INVALID_ARG;
                break;
            }
        }
    }
    nvs_handle_t h;
    if (err == ESP_OK && (err = nvs_open(NS, NVS_READWRITE, &h)) == ESP_OK) {
        for (int slot = 1; slot <= SLOTS_MAX && err == ESP_OK; slot++) err = write_slot(h, slot, norm[slot]);
        if (err == ESP_OK) err = nvs_commit(h);
        nvs_close(h);
    }
    for (int i = 0; i <= SLOTS_MAX; i++) free(norm[i]);
    return err;
}
