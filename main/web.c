#include <stdlib.h>
#include <string.h>
#include "cJSON.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_app_desc.h"
#include "esp_app_format.h"
#include "esp_netif.h"
#include "esp_ota_ops.h"
#include "esp_wifi.h"
#include "config.h"
#include "logbuf.h"
#include "albums.h"
#include "control.h"
#include "settings.h"
#include "sr_line.h"
#include "web.h"

#define MAX_BODY 8192
#define MAX_ALBUM_BODY 12288
#define MAX_RESTORE_BODY 49152

static const char *TAG = "web";

extern const char index_html_start[] asm("_binary_index_html_start");
extern const char index_html_end[] asm("_binary_index_html_end");

static esp_err_t send_json(httpd_req_t *req, const char *status, const char *json)
{
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, json);
}

static esp_err_t send_cjson(httpd_req_t *req, const char *status, cJSON *obj)
{
    char *s = cJSON_PrintUnformatted(obj);
    cJSON_Delete(obj);
    esp_err_t r = send_json(req, status, s ? s : "{}");
    free(s);
    return r;
}

static esp_err_t send_error(httpd_req_t *req, const char *status, const char *msg)
{
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "error", msg);
    return send_cjson(req, status, o);
}

/* Reads the request body into a malloc'd NUL-terminated string.
 * On failure the response has already been sent and NULL is returned. */
static char *read_body(httpd_req_t *req, size_t max)
{
    size_t len = req->content_len;
    if (len > max) {
        char sink[256];
        while (len > 0) {
            int r = httpd_req_recv(req, sink, len < sizeof sink ? len : sizeof sink);
            if (r <= 0) break;
            len -= r;
        }
        send_error(req, "413 Payload Too Large", "body too large");
        return NULL;
    }
    char *buf = malloc(len + 1);
    if (!buf) {
        send_error(req, "500 Internal Server Error", "out of memory");
        return NULL;
    }
    size_t got = 0;
    while (got < len) {
        int r = httpd_req_recv(req, buf + got, len - got);
        if (r <= 0) {
            free(buf);
            send_error(req, HTTPD_400, "body read failed");
            return NULL;
        }
        got += r;
    }
    buf[len] = 0;
    return buf;
}

/* Parses the body as a JSON object. Sends 400 and returns NULL if it isn't one. */
static cJSON *read_json_max(httpd_req_t *req, size_t max)
{
    char *body = read_body(req, max);
    if (!body) return NULL;
    cJSON *j = cJSON_Parse(body);
    free(body);
    if (!cJSON_IsObject(j)) {
        cJSON_Delete(j);
        send_error(req, HTTPD_400, "invalid JSON");
        return NULL;
    }
    return j;
}

static cJSON *read_json(httpd_req_t *req)
{
    return read_json_max(req, MAX_BODY);
}

static bool json_int(const cJSON *o, const char *name, int lo, int hi, int *out)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, name);
    if (!cJSON_IsNumber(v) || v->valuedouble != (double)(int)v->valuedouble) return false;
    if (v->valueint < lo || v->valueint > hi) return false;
    *out = v->valueint;
    return true;
}

/* Maps a control_* result to an HTTP response. */
static esp_err_t send_submit_result(httpd_req_t *req, esp_err_t err)
{
    if (err == ESP_OK) return send_json(req, "202 Accepted", "{\"ok\":true}");
    if (err == ESP_ERR_INVALID_STATE) return send_error(req, "409 Conflict", "busy");
    return send_error(req, HTTPD_400, "invalid request");
}

static const char *result_name(esp_err_t e)
{
    if (e == ESP_OK) return "ok";
    if (e == ESP_ERR_TIMEOUT) return "busy";
    return "error";
}

static esp_err_t h_index(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_send(req, index_html_start, index_html_end - index_html_start);
}

static esp_err_t h_manifest(httpd_req_t *req)
{
    static const char manifest[] =
        "{\"name\":\"CD Changer\",\"short_name\":\"CD Changer\",\"start_url\":\"/\",\"display\":\"standalone\","
        "\"background_color\":\"#121317\",\"theme_color\":\"#1b1d22\",\"icons\":[{\"src\":\"data:image/svg+xml,"
        "%3Csvg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 64 64'%3E%3Crect width='64' height='64' fill='%231b1d22'/%3E"
        "%3Ccircle cx='32' cy='32' r='26' fill='%23d9a441'/%3E%3Ccircle cx='32' cy='32' r='7' fill='%231b1d22'/%3E%3C/svg%3E\","
        "\"sizes\":\"any\",\"type\":\"image/svg+xml\"}]}";
    httpd_resp_set_type(req, "application/manifest+json");
    return httpd_resp_sendstr(req, manifest);
}

static esp_err_t h_state(httpd_req_t *req)
{
    cJSON *o = cJSON_CreateObject();
    settings_t *s = settings_lock();
    cJSON_AddNumberToObject(o, "slot_count", s->slot_count);
    cJSON *names = cJSON_AddArrayToObject(o, "names");
    for (int i = 0; i < s->slot_count; i++) cJSON_AddItemToArray(names, cJSON_CreateString(s->names[i]));
    cJSON *codes = cJSON_AddObjectToObject(o, "codes");
    for (int k = 0; k < CK_COUNT; k++) {
        uint8_t a, c;
        settings_key_code(s, (key_id_t)k, &a, &c);
        cJSON *e = cJSON_AddObjectToObject(codes, key_name((key_id_t)k));
        cJSON_AddNumberToObject(e, "addr", a);
        cJSON_AddNumberToObject(e, "cmd", c);
        cJSON_AddBoolToObject(e, "overridden", s->override[k] != OVERRIDE_NONE);
    }
    settings_unlock(false);

    cJSON_AddNumberToObject(o, "last_disc", control_last_disc());
    cJSON_AddNumberToObject(o, "last_track", control_last_track());
    cJSON_AddBoolToObject(o, "busy", control_busy());
    cJSON_AddStringToObject(o, "last_result", result_name(control_last_result()));
    cJSON_AddBoolToObject(o, "can_listen", sr_line_can_listen());
    if (sr_line_can_listen()) cJSON_AddBoolToObject(o, "line_high", sr_line_level_high());
    else cJSON_AddNullToObject(o, "line_high"); /* transistor wiring: unknown */
    cJSON_AddNumberToObject(o, "free_heap", esp_get_free_heap_size());

    sr_heard_t f;
    sr_line_last_heard(&f);
    cJSON *h = cJSON_AddObjectToObject(o, "heard");
    cJSON_AddBoolToObject(h, "valid", f.valid);
    if (f.valid) {
        cJSON_AddBoolToObject(h, "is_nec", f.is_nec);
        cJSON_AddNumberToObject(h, "addr", f.addr);
        cJSON_AddNumberToObject(h, "cmd", f.cmd);
        cJSON_AddNumberToObject(h, "n", f.n);
        cJSON_AddNumberToObject(h, "age_ms", (double)(esp_timer_get_time() / 1000 - f.at_ms));
    }
    return send_cjson(req, "200 OK", o);
}

static esp_err_t h_key(httpd_req_t *req)
{
    cJSON *j = read_json(req);
    if (!j) return ESP_OK;
    const cJSON *k = cJSON_GetObjectItemCaseSensitive(j, "key");
    key_id_t key;
    bool ok = cJSON_IsString(k) && key_from_name(k->valuestring, &key);
    cJSON_Delete(j);
    if (!ok) return send_error(req, HTTPD_400, "unknown key");
    return send_submit_result(req, control_key(key));
}

static esp_err_t h_raw(httpd_req_t *req)
{
    cJSON *j = read_json(req);
    if (!j) return ESP_OK;
    int addr, cmd;
    bool ok = json_int(j, "addr", 0, 255, &addr) && json_int(j, "cmd", 0, 255, &cmd);
    cJSON_Delete(j);
    if (!ok) return send_error(req, HTTPD_400, "addr and cmd must be 0..255");
    return send_submit_result(req, control_raw((uint8_t)addr, (uint8_t)cmd));
}

static esp_err_t h_disc(httpd_req_t *req)
{
    cJSON *j = read_json(req);
    if (!j) return ESP_OK;
    int slot, track = 0;
    bool ok = json_int(j, "slot", -1000, 1000, &slot);
    bool has_track = cJSON_GetObjectItemCaseSensitive(j, "track") != NULL;
    bool track_ok = !has_track || json_int(j, "track", 1, 99, &track);
    cJSON_Delete(j);
    if (!ok) return send_error(req, HTTPD_400, "slot must be a number");
    if (!track_ok) return send_error(req, HTTPD_400, "track must be 1..99");
    esp_err_t err = control_disc_track(slot, track);
    if (err == ESP_ERR_INVALID_ARG) return send_error(req, HTTPD_400, "slot out of range");
    return send_submit_result(req, err);
}

static esp_err_t h_track(httpd_req_t *req)
{
    cJSON *j = read_json(req);
    if (!j) return ESP_OK;
    int track;
    bool ok = json_int(j, "track", 1, 99, &track);
    cJSON_Delete(j);
    if (!ok) return send_error(req, HTTPD_400, "track must be 1..99");
    return send_submit_result(req, control_track(track));
}

/* ---- album info: /api/albums (summary), /api/album/<n> GET|PUT|DELETE ---- */

static int album_slot_from_uri(httpd_req_t *req)
{
    const char *p = req->uri + strlen("/api/album/");
    char *end;
    long n = strtol(p, &end, 10);
    if (end == p || (*end && *end != '?')) return 0;
    settings_t *s = settings_lock();
    int count = s->slot_count;
    settings_unlock(false);
    return (n >= 1 && n <= count) ? (int)n : 0;
}

static esp_err_t h_albums(httpd_req_t *req)
{
    char *j = albums_summary();
    esp_err_t r = send_json(req, "200 OK", j ? j : "{}");
    free(j);
    return r;
}

static esp_err_t h_album_get(httpd_req_t *req)
{
    int slot = album_slot_from_uri(req);
    if (!slot) return send_error(req, HTTPD_400, "slot out of range");
    char *j = albums_get(slot);
    if (!j) return send_error(req, "404 Not Found", "no album info for this slot");
    esp_err_t r = send_json(req, "200 OK", j);
    free(j);
    return r;
}

static esp_err_t h_album_put(httpd_req_t *req)
{
    int slot = album_slot_from_uri(req);
    char *body = read_body(req, MAX_ALBUM_BODY);
    if (!body) return ESP_OK;
    esp_err_t err = slot ? albums_set(slot, body) : ESP_ERR_INVALID_ARG;
    free(body);
    if (!slot) return send_error(req, HTTPD_400, "slot out of range");
    if (err == ESP_ERR_INVALID_ARG) return send_error(req, HTTPD_400, "invalid album info");
    if (err != ESP_OK) return send_error(req, "500 Internal Server Error", "couldn't save (storage full?)");
    return send_json(req, "200 OK", "{\"ok\":true}");
}

static esp_err_t h_album_delete(httpd_req_t *req)
{
    int slot = album_slot_from_uri(req);
    if (!slot) return send_error(req, HTTPD_400, "slot out of range");
    if (albums_clear(slot) != ESP_OK) return send_error(req, "500 Internal Server Error", "couldn't clear");
    return send_json(req, "200 OK", "{\"ok\":true}");
}

static esp_err_t h_slot(httpd_req_t *req)
{
    const char *p = req->uri + strlen("/api/slot/");
    char *end;
    long n = strtol(p, &end, 10);
    if (end == p || (*end && *end != '?')) {
        char *body = read_body(req, MAX_BODY); /* drain; NULL means a response was already sent */
        if (!body) return ESP_OK;
        free(body);
        return send_error(req, HTTPD_400, "bad slot number");
    }
    cJSON *j = read_json(req);
    if (!j) return ESP_OK;
    const cJSON *name = cJSON_GetObjectItemCaseSensitive(j, "name");
    if (!cJSON_IsString(name)) {
        cJSON_Delete(j);
        return send_error(req, HTTPD_400, "name must be a string");
    }
    settings_t *s = settings_lock();
    bool in_range = n >= 1 && n <= s->slot_count;
    if (in_range) settings_set_name(s, (int)n, name->valuestring);
    settings_unlock(in_range);
    cJSON_Delete(j);
    if (!in_range) return send_error(req, HTTPD_400, "slot out of range");
    return send_json(req, "200 OK", "{\"ok\":true}");
}

static esp_err_t send_settings(httpd_req_t *req, bool attachment)
{
    settings_t *s = settings_lock();
    char *json = settings_to_json(s);
    settings_unlock(false);
    if (attachment && json) { /* the backup also carries the album info */
        cJSON *root = cJSON_Parse(json);
        free(json);
        json = NULL;
        if (root) {
            cJSON_AddItemToObject(root, "albums", albums_all());
            json = cJSON_PrintUnformatted(root);
            cJSON_Delete(root);
        }
    }
    if (attachment) httpd_resp_set_hdr(req, "Content-Disposition", "attachment; filename=\"cdchanger-backup.json\"");
    esp_err_t r = send_json(req, "200 OK", json ? json : "{}");
    free(json);
    return r;
}

static esp_err_t h_settings_get(httpd_req_t *req)
{
    return send_settings(req, false);
}

static esp_err_t h_backup(httpd_req_t *req)
{
    return send_settings(req, true);
}

/* PUT /api/settings (partial update) and POST /api/restore (full replace
 * from a version-1 backup). Both all-or-nothing. */
static esp_err_t update_settings(httpd_req_t *req, bool full_restore)
{
    char *body = read_body(req, full_restore ? MAX_RESTORE_BODY : MAX_BODY);
    if (!body) return ESP_OK;
    esp_err_t err;
    if (!full_restore) {
        settings_t *s = settings_lock();
        err = settings_from_json(body, s);
        settings_unlock(err == ESP_OK);
    } else {
        cJSON *root = cJSON_Parse(body);
        settings_t *tmp = malloc(sizeof *tmp);
        settings_t *s = settings_lock();
        if (tmp) memcpy(tmp, s, sizeof *tmp);
        err = tmp ? settings_restore_obj(root, tmp) : ESP_ERR_NO_MEM;
        /* a backup without "albums" (older) restores to "no album info" */
        if (err == ESP_OK) err = albums_replace_all(cJSON_GetObjectItemCaseSensitive(root, "albums"));
        if (err == ESP_OK) memcpy(s, tmp, sizeof *s);
        settings_unlock(err == ESP_OK);
        free(tmp);
        cJSON_Delete(root);
        if (err != ESP_OK && err != ESP_ERR_INVALID_ARG && err != ESP_ERR_NO_MEM) err = ESP_ERR_INVALID_ARG;
    }
    free(body);
    if (err != ESP_OK) return send_error(req, HTTPD_400, full_restore ? "not a valid backup file" : "invalid settings");
    return send_json(req, "200 OK", "{\"ok\":true}");
}

static esp_err_t h_settings_put(httpd_req_t *req)
{
    return update_settings(req, false);
}

static esp_err_t h_restore(httpd_req_t *req)
{
    return update_settings(req, true);
}

/* ---------------- firmware info, log, and over-the-air update ---------------- */

static const char *reset_reason_name(esp_reset_reason_t r)
{
    switch (r) {
    case ESP_RST_POWERON: return "power on";
    case ESP_RST_SW: return "software restart";
    case ESP_RST_PANIC: return "crash";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT: return "watchdog";
    case ESP_RST_BROWNOUT: return "brownout (power dip)";
    case ESP_RST_EXT: return "reset pin";
    case ESP_RST_DEEPSLEEP: return "deep sleep";
    default: return "other";
    }
}

static const char *ota_state_name(const esp_partition_t *p)
{
    esp_ota_img_states_t st;
    if (!p || esp_ota_get_state_partition(p, &st) != ESP_OK) return "unknown";
    switch (st) {
    case ESP_OTA_IMG_VALID: return "confirmed";
    case ESP_OTA_IMG_PENDING_VERIFY: return "pending (rolls back unless it reaches the network)";
    case ESP_OTA_IMG_NEW: return "new";
    case ESP_OTA_IMG_UNDEFINED: return "installed over USB";
    default: return "other";
    }
}

static esp_err_t h_info(httpd_req_t *req)
{
    const esp_app_desc_t *app = esp_app_get_description();
    const esp_partition_t *run = esp_ota_get_running_partition();
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "project", app->project_name);
    cJSON_AddStringToObject(o, "version", app->version);
    cJSON_AddStringToObject(o, "built", app->date);
    cJSON_AddStringToObject(o, "built_time", app->time);
    cJSON_AddStringToObject(o, "slot", run ? run->label : "?");
    cJSON_AddStringToObject(o, "slot_state", ota_state_name(run));
    cJSON_AddNumberToObject(o, "uptime_s", (double)(esp_timer_get_time() / 1000000));
    cJSON_AddStringToObject(o, "reset_reason", reset_reason_name(esp_reset_reason()));
    cJSON_AddNumberToObject(o, "free_heap", esp_get_free_heap_size());
    cJSON_AddNumberToObject(o, "min_free_heap", esp_get_minimum_free_heap_size());
    esp_netif_t *netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    esp_netif_ip_info_t ip;
    if (netif && esp_netif_get_ip_info(netif, &ip) == ESP_OK) {
        char s[16];
        snprintf(s, sizeof s, IPSTR, IP2STR(&ip.ip));
        cJSON_AddStringToObject(o, "ip", s);
    }
    cJSON_AddBoolToObject(o, "fixed_ip",
#if CONFIG_CDC_STATIC_IP
                          true
#else
                          false
#endif
    );
    wifi_ap_record_t ap;
    if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) cJSON_AddNumberToObject(o, "rssi_dbm", ap.rssi);
    return send_cjson(req, "200 OK", o);
}

static esp_err_t h_log(httpd_req_t *req)
{
    char *buf = malloc(LOG_BUFFER_BYTES + 1);
    if (!buf) return send_error(req, "500 Internal Server Error", "out of memory");
    size_t n = logbuf_read(buf, LOG_BUFFER_BYTES + 1);
    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    esp_err_t r = httpd_resp_send(req, buf, n);
    free(buf);
    return r;
}

static void restart_cb(void *arg)
{
    esp_restart();
}

static void drain(httpd_req_t *req, size_t remaining)
{
    char sink[256];
    while (remaining > 0) {
        int r = httpd_req_recv(req, sink, remaining < sizeof sink ? remaining : sizeof sink);
        if (r <= 0 && r != HTTPD_SOCK_ERR_TIMEOUT) break;
        if (r > 0) remaining -= r;
    }
}

/* POST /api/ota with the raw .bin as the body and header "X-Confirm: update".
 * The custom header also means a web page on another site can't trigger it
 * (the browser would need a CORS preflight, which this server never grants). */
static esp_err_t h_ota(httpd_req_t *req)
{
    static bool busy;
    char confirm[16] = "";
    if (httpd_req_get_hdr_value_str(req, "X-Confirm", confirm, sizeof confirm) != ESP_OK ||
        strcmp(confirm, "update") != 0) {
        drain(req, req->content_len);
        return send_error(req, HTTPD_400, "missing X-Confirm: update header");
    }
    const esp_partition_t *next = esp_ota_get_next_update_partition(NULL);
    if (!next) {
        drain(req, req->content_len);
        return send_error(req, "500 Internal Server Error", "no update slot (flash layout has no OTA partitions)");
    }
    if (req->content_len == 0 || req->content_len > next->size) {
        drain(req, req->content_len);
        return send_error(req, req->content_len ? "413 Payload Too Large" : HTTPD_400, "bad firmware size");
    }
    if (busy) {
        drain(req, req->content_len);
        return send_error(req, "409 Conflict", "an update is already in progress");
    }
    busy = true;

    const size_t header_len = sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t) + sizeof(esp_app_desc_t);
    char *buf = malloc(4096);
    esp_ota_handle_t h = 0;
    esp_err_t err = buf ? esp_ota_begin(next, OTA_WITH_SEQUENTIAL_WRITES, &h) : ESP_ERR_NO_MEM;
    size_t remaining = req->content_len, received = 0;
    const char *problem = NULL;
    int timeouts = 0;
    ESP_LOGI(TAG, "OTA: receiving %u bytes into %s", (unsigned)remaining, next->label);

    while (err == ESP_OK && remaining > 0) {
        int r = httpd_req_recv(req, buf, remaining < 4096 ? remaining : 4096);
        if (r == HTTPD_SOCK_ERR_TIMEOUT && ++timeouts < 5) continue;
        if (r <= 0) {
            problem = "upload interrupted";
            err = ESP_FAIL;
            break;
        }
        if (received == 0 && (size_t)r >= header_len) {
            /* refuse other projects (e.g. the test program) before writing anything */
            const esp_app_desc_t *d = (const esp_app_desc_t *)(buf + sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t));
            if (d->magic_word != ESP_APP_DESC_MAGIC_WORD ||
                strncmp(d->project_name, esp_app_get_description()->project_name, sizeof d->project_name) != 0) {
                problem = "not a cdchanger firmware file";
                err = ESP_ERR_INVALID_ARG;
                break;
            }
            ESP_LOGI(TAG, "OTA: new version %s", d->version);
        }
        err = esp_ota_write(h, buf, r);
        if (err != ESP_OK) problem = "write failed";
        received += r;
        remaining -= r;
    }
    if (remaining > 0) drain(req, remaining);
    if (err == ESP_OK) {
        err = esp_ota_end(h);
        h = 0;
        if (err == ESP_ERR_OTA_VALIDATE_FAILED) problem = "firmware image failed verification";
        else if (err != ESP_OK) problem = "couldn't finish the update";
    }
    if (h) esp_ota_abort(h);
    if (err == ESP_OK && (err = esp_ota_set_boot_partition(next)) != ESP_OK) problem = "couldn't switch to the new firmware";
    free(buf);
    busy = false;

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "OTA failed: %s (%s)", problem ? problem : "error", esp_err_to_name(err));
        return send_error(req, HTTPD_400, problem ? problem : "update failed");
    }
    ESP_LOGI(TAG, "OTA: done; restarting into %s", next->label);
    send_json(req, "200 OK", "{\"ok\":true,\"restarting\":true}");
    static esp_timer_handle_t t;
    esp_timer_create_args_t ta = {.callback = restart_cb, .name = "ota_restart"};
    if (!t) esp_timer_create(&ta, &t);
    esp_timer_start_once(t, 1000 * 1000); /* let the response reach the browser first */
    return ESP_OK;
}

esp_err_t web_start(void)
{
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.max_uri_handlers = 24;
    cfg.stack_size = 8192;
    cfg.uri_match_fn = httpd_uri_match_wildcard;
    cfg.lru_purge_enable = true;
    httpd_handle_t srv;
    esp_err_t err = httpd_start(&srv, &cfg);
    if (err != ESP_OK) return err;

    const httpd_uri_t routes[] = {
        {.uri = "/", .method = HTTP_GET, .handler = h_index},
        {.uri = "/manifest.json", .method = HTTP_GET, .handler = h_manifest},
        {.uri = "/api/state", .method = HTTP_GET, .handler = h_state},
        {.uri = "/api/key", .method = HTTP_POST, .handler = h_key},
        {.uri = "/api/raw", .method = HTTP_POST, .handler = h_raw},
        {.uri = "/api/disc", .method = HTTP_POST, .handler = h_disc},
        {.uri = "/api/track", .method = HTTP_POST, .handler = h_track},
        {.uri = "/api/albums", .method = HTTP_GET, .handler = h_albums},
        {.uri = "/api/album/*", .method = HTTP_GET, .handler = h_album_get},
        {.uri = "/api/album/*", .method = HTTP_PUT, .handler = h_album_put},
        {.uri = "/api/album/*", .method = HTTP_DELETE, .handler = h_album_delete},
        {.uri = "/api/slot/*", .method = HTTP_PUT, .handler = h_slot},
        {.uri = "/api/settings", .method = HTTP_GET, .handler = h_settings_get},
        {.uri = "/api/settings", .method = HTTP_PUT, .handler = h_settings_put},
        {.uri = "/api/backup", .method = HTTP_GET, .handler = h_backup},
        {.uri = "/api/restore", .method = HTTP_POST, .handler = h_restore},
        {.uri = "/api/info", .method = HTTP_GET, .handler = h_info},
        {.uri = "/api/log", .method = HTTP_GET, .handler = h_log},
        {.uri = "/api/ota", .method = HTTP_POST, .handler = h_ota},
    };
    for (size_t i = 0; i < sizeof routes / sizeof routes[0]; i++) httpd_register_uri_handler(srv, &routes[i]);
    ESP_LOGI(TAG, "HTTP server started");
    return ESP_OK;
}
