#pragma once
/* Pioneer SR (CONTROL) line driver: RMT TX (open-drain) and RX on one GPIO.
 * Line idles high, active low. Mark = pull low, space = release. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

typedef struct {
    int gpio;
    bool ignore_own_tx;   /* product: true */
    bool internal_pullup; /* product: false (level shifter has pull-ups); tests: true */
} sr_line_config_t;

typedef struct {
    bool valid;
    bool is_nec;
    uint8_t addr, cmd;
    uint16_t n;      /* number of durations in the frame */
    uint32_t at_ms;  /* esp_timer time in ms when the frame ended */
} sr_heard_t;

typedef void (*sr_frame_cb_t)(const sr_heard_t *frame);

esp_err_t sr_line_init(const sr_line_config_t *cfg);

/* Blocking. Listen-before-talk: waits for >=50 ms idle; ESP_ERR_TIMEOUT
 * after 1000 ms busy. Sends the frame `repeat` times with repeat_gap_ms
 * between. Thread-safe. */
esp_err_t sr_line_send(const uint16_t *dur, size_t n, int repeat, uint32_t repeat_gap_ms);

/* Next completed RX frame (queue depth 8). */
bool sr_line_wait_frame(sr_heard_t *out, uint32_t timeout_ms);
void sr_line_last_heard(sr_heard_t *out);

/* Additional subscriber for every received frame (used by control).
 * Called from the RX task; must not block. */
void sr_line_set_frame_cb(sr_frame_cb_t cb);

bool sr_line_level_high(void);
void sr_line_set_ignore_own_tx(bool ignore);
