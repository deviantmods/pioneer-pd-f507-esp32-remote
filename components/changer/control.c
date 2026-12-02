#include <string.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "nec.h"
#include "settings.h"
#include "sr_line.h"
#include "control.h"

#define REPEAT_GAP_MS 25
#define REMOTE_SEQ_WINDOW_MS 3000
#define DUP_FRAME_MS 150 /* same code again within this = a repeat frame */
#define MAX_SEQ_KEYS 8

typedef enum { JOB_KEY, JOB_RAW, JOB_DISC } job_type_t;
typedef struct {
    job_type_t type;
    key_id_t key;
    uint8_t addr, cmd;
    int slot;
} job_t;

static const char *TAG = "control";
static QueueHandle_t s_jobs;
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static bool s_busy;
static volatile int s_last_disc;
static volatile esp_err_t s_last_result = ESP_OK;

/* remote-sequence tracking (listener, RX task context) */
static int s_seq_num, s_seq_digits;
static uint32_t s_seq_start_ms, s_prev_ms;
static uint8_t s_prev_addr, s_prev_cmd;

static esp_err_t send_code(uint8_t addr, uint8_t cmd, const nec_timing_t *t, int repeat)
{
    uint16_t d[NEC_FRAME_LEN];
    nec_encode(t, addr, cmd, d, NEC_FRAME_LEN);
    return sr_line_send(d, NEC_FRAME_LEN, repeat, REPEAT_GAP_MS);
}

static esp_err_t run_job(const job_t *j)
{
    settings_t *s = settings_lock();
    nec_timing_t t = s->timing;
    int repeat = s->repeat;
    int gap = s->key_gap_ms;
    uint8_t addr[MAX_SEQ_KEYS], cmd[MAX_SEQ_KEYS];
    int n = 0;
    if (j->type == JOB_RAW) {
        addr[0] = j->addr;
        cmd[0] = j->cmd;
        n = 1;
    } else if (j->type == JOB_KEY) {
        settings_key_code(s, j->key, &addr[0], &cmd[0]);
        n = 1;
    } else {
        key_id_t keys[MAX_SEQ_KEYS];
        n = template_expand(s->disc_template, j->slot, keys, MAX_SEQ_KEYS);
        for (int i = 0; i < n; i++) settings_key_code(s, keys[i], &addr[i], &cmd[i]);
    }
    settings_unlock(false);
    if (n <= 0) return ESP_ERR_INVALID_ARG;

    esp_err_t err = ESP_OK;
    for (int i = 0; i < n && err == ESP_OK; i++) {
        if (i > 0) vTaskDelay(pdMS_TO_TICKS(gap) + 1); /* +1 tick: never shorter than gap */
        err = send_code(addr[i], cmd[i], &t, repeat);
    }
    if (err == ESP_OK && j->type == JOB_DISC) s_last_disc = j->slot;
    return err;
}

static void sender_task(void *arg)
{
    job_t j;
    for (;;) {
        xQueueReceive(s_jobs, &j, portMAX_DELAY);
        esp_err_t err = run_job(&j);
        if (err != ESP_OK) ESP_LOGW(TAG, "job failed: %s", esp_err_to_name(err));
        s_last_result = err;
        portENTER_CRITICAL(&s_mux);
        s_busy = false;
        portEXIT_CRITICAL(&s_mux);
    }
}

/* Called from the SR RX task for every received frame. */
static void on_frame(const sr_heard_t *f)
{
    if (!f->is_nec) return;
    uint32_t now = f->at_ms;
    bool dup = f->addr == s_prev_addr && f->cmd == s_prev_cmd && now - s_prev_ms < DUP_FRAME_MS;
    s_prev_addr = f->addr;
    s_prev_cmd = f->cmd;
    s_prev_ms = now;
    if (dup) return;

    settings_t *s = settings_lock();
    int slot_count = s->slot_count;
    int digit = -1;
    bool disc_set = false, disc_plus = false;
    uint8_t a, c;
    for (int k = CK_0; k <= CK_9; k++) {
        settings_key_code(s, (key_id_t)k, &a, &c);
        if (a == f->addr && c == f->cmd) digit = k - CK_0;
    }
    settings_key_code(s, CK_DISC_SET, &a, &c);
    disc_set = (a == f->addr && c == f->cmd);
    settings_key_code(s, CK_DISC_PLUS, &a, &c);
    disc_plus = (a == f->addr && c == f->cmd);
    settings_unlock(false);

    bool seq_live = s_seq_digits > 0 && now - s_seq_start_ms <= REMOTE_SEQ_WINDOW_MS;
    if (digit >= 0) {
        if (!seq_live) {
            s_seq_num = 0;
            s_seq_digits = 0;
            s_seq_start_ms = now;
        }
        s_seq_num = (s_seq_num * 10 + digit) % 100;
        s_seq_digits++;
    } else if (disc_set) {
        if (seq_live && s_seq_num >= 1 && s_seq_num <= slot_count) s_last_disc = s_seq_num;
        s_seq_digits = 0;
    } else if (disc_plus) {
        if (s_last_disc > 0) s_last_disc = s_last_disc % slot_count + 1;
    }
}

esp_err_t control_init(void)
{
    if (s_jobs) return ESP_OK;
    s_jobs = xQueueCreate(1, sizeof(job_t));
    if (!s_jobs) return ESP_ERR_NO_MEM;
    xTaskCreate(sender_task, "control", 4096, NULL, 5, NULL);
    sr_line_set_frame_cb(on_frame);
    return ESP_OK;
}

/* Busy is checked before arguments, so callers can probe idleness. */
static esp_err_t submit(const job_t *j, bool args_ok)
{
    portENTER_CRITICAL(&s_mux);
    if (s_busy) {
        portEXIT_CRITICAL(&s_mux);
        return ESP_ERR_INVALID_STATE;
    }
    if (!args_ok) {
        portEXIT_CRITICAL(&s_mux);
        return ESP_ERR_INVALID_ARG;
    }
    s_busy = true;
    portEXIT_CRITICAL(&s_mux);
    xQueueSend(s_jobs, j, portMAX_DELAY);
    return ESP_OK;
}

esp_err_t control_key(key_id_t k)
{
    job_t j = {.type = JOB_KEY, .key = k};
    return submit(&j, k >= 0 && k < CK_COUNT);
}

esp_err_t control_raw(uint8_t addr, uint8_t cmd)
{
    job_t j = {.type = JOB_RAW, .addr = addr, .cmd = cmd};
    return submit(&j, true);
}

esp_err_t control_disc(int slot)
{
    settings_t *s = settings_lock();
    int count = s->slot_count;
    settings_unlock(false);
    job_t j = {.type = JOB_DISC, .slot = slot};
    return submit(&j, slot >= 1 && slot <= count);
}

int control_last_disc(void)
{
    return s_last_disc;
}

esp_err_t control_last_result(void)
{
    return s_last_result;
}

bool control_busy(void)
{
    portENTER_CRITICAL(&s_mux);
    bool b = s_busy;
    portEXIT_CRITICAL(&s_mux);
    return b;
}
