#include <string.h>
#include "driver/gpio.h"
#include "driver/rmt_rx.h"
#include "driver/rmt_tx.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nec.h"
#include "sr_line.h"

#define RES_HZ 1000000           /* 1 tick = 1 us */
#define MEM_SYMBOLS 64
#define MAX_DURATIONS 128
#define FRAME_END_NS (20 * 1000 * 1000)
#define GLITCH_NS 1000
#define LBT_IDLE_US (50 * 1000)
#define LBT_GIVEUP_US (1000 * 1000)
#define OWN_TX_TAIL_US (30 * 1000)

static const char *TAG = "sr_line";

static int s_gpio = -1;
static sr_driver_t s_driver;
static TaskHandle_t s_rx_task;
#define RX_TASK_STOP ((size_t)-1)
static rmt_channel_handle_t s_tx, s_rx;
static rmt_encoder_handle_t s_copy;
static rmt_symbol_word_t s_rx_buf[MEM_SYMBOLS];
static QueueHandle_t s_rx_evt;   /* size_t num_symbols, from ISR */
static QueueHandle_t s_frames;   /* sr_heard_t */
static SemaphoreHandle_t s_tx_lock;
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static sr_heard_t s_last;
static sr_frame_cb_t s_cb;
static volatile bool s_ignore_own;
static volatile int64_t s_own_until_us;   /* frames ending before this are ours */
static volatile int64_t s_last_edge_us;

static const rmt_receive_config_t RX_CFG = {
    .signal_range_min_ns = GLITCH_NS,
    .signal_range_max_ns = FRAME_END_NS,
};

static bool IRAM_ATTR on_rx_done(rmt_channel_handle_t ch, const rmt_rx_done_event_data_t *e, void *ctx)
{
    BaseType_t woken = pdFALSE;
    size_t n = e->num_symbols;
    xQueueSendFromISR(s_rx_evt, &n, &woken);
    return woken == pdTRUE;
}

static void IRAM_ATTR on_edge(void *arg)
{
    s_last_edge_us = esp_timer_get_time();
}

/* RMT symbols -> alternating mark/space durations starting with a mark. */
static size_t symbols_to_durations(const rmt_symbol_word_t *sym, size_t ns, uint16_t *out, size_t cap)
{
    size_t n = 0;
    int last_level = 1; /* idle is high: leading high time is dropped */
    for (size_t i = 0; i < ns; i++) {
        const uint16_t dur[2] = {sym[i].duration0, sym[i].duration1};
        const int lvl[2] = {sym[i].level0, sym[i].level1};
        for (int h = 0; h < 2; h++) {
            if (dur[h] == 0) continue;
            if (n == 0 && lvl[h] == 1) continue;
            if (n > 0 && lvl[h] == last_level) {
                uint32_t sum = (uint32_t)out[n - 1] + dur[h];
                out[n - 1] = sum > 0xFFFF ? 0xFFFF : (uint16_t)sum;
            } else {
                if (n >= cap) return cap + 1; /* too long */
                out[n++] = dur[h];
            }
            last_level = lvl[h];
        }
    }
    return n;
}

static void rx_task(void *arg)
{
    static rmt_symbol_word_t copy[MEM_SYMBOLS];
    static uint16_t dur[MAX_DURATIONS];
    for (;;) {
        size_t ns;
        xQueueReceive(s_rx_evt, &ns, portMAX_DELAY);
        if (ns == RX_TASK_STOP) {
            s_rx_task = NULL;
            vTaskDelete(NULL);
        }
        if (ns > MEM_SYMBOLS) ns = MEM_SYMBOLS;
        memcpy(copy, s_rx_buf, ns * sizeof copy[0]);
        rmt_receive(s_rx, s_rx_buf, sizeof s_rx_buf, &RX_CFG);

        int64_t now = esp_timer_get_time();
        if (s_ignore_own && now <= s_own_until_us) continue;

        size_t n = symbols_to_durations(copy, ns, dur, MAX_DURATIONS);
        if (n == 0 || n > MAX_DURATIONS) continue;

        sr_heard_t f = {.valid = true, .n = (uint16_t)n, .at_ms = (uint32_t)(now / 1000)};
        f.is_nec = nec_decode(dur, n, &f.addr, &f.cmd);

        portENTER_CRITICAL(&s_mux);
        s_last = f;
        portEXIT_CRITICAL(&s_mux);
        xQueueSend(s_frames, &f, 0);
        sr_frame_cb_t cb = s_cb;
        if (cb) cb(&f);
    }
}

esp_err_t sr_line_init(const sr_line_config_t *cfg)
{
    if (s_tx) return ESP_ERR_INVALID_STATE;
    s_gpio = cfg->gpio;
    s_ignore_own = cfg->ignore_own_tx;
    s_rx_evt = xQueueCreate(4, sizeof(size_t));
    s_frames = xQueueCreate(8, sizeof(sr_heard_t));
    s_tx_lock = xSemaphoreCreateMutex();

    s_driver = cfg->driver;
    bool npn = s_driver == SR_DRIVER_NPN;

    rmt_tx_channel_config_t txc = {
        .gpio_num = cfg->gpio,
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = RES_HZ,
        .mem_block_symbols = MEM_SYMBOLS,
        .trans_queue_depth = 4,
        .flags.init_level = 1,
        /* NPN: pin HIGH turns the transistor on and pulls the line low, so
         * the RMT signal (mark = 0, idle = 1) is inverted at the pad. */
        .flags.invert_out = npn,
    };
    /* Open-drain: set before the TX channel claims the pin, so it is never
     * a push-pull output driving high, not even during init. Re-applied
     * after rmt_enable below. NPN: the pin must drive the base push-pull;
     * the transistor itself can only ever pull the line low. */
    if (npn) {
        /* Explicitly push-pull: the pad may still be open-drain from an
         * earlier configuration (gpio_reset_pin does not clear it), which
         * would make "high" merely release the base. Pull-down keeps the
         * transistor off while the ESP32 resets. */
        gpio_od_disable(cfg->gpio);
        gpio_set_pull_mode(cfg->gpio, GPIO_PULLDOWN_ONLY);
    } else {
        gpio_od_enable(cfg->gpio);
    }
    esp_err_t err = rmt_new_tx_channel(&txc, &s_tx);
    if (err != ESP_OK) return err;

    rmt_copy_encoder_config_t cc = {};
    if ((err = rmt_new_copy_encoder(&cc, &s_copy)) != ESP_OK) return err;
    if ((err = rmt_enable(s_tx)) != ESP_OK) return err;

    if (npn) {
        ESP_LOGI(TAG, "SR line on GPIO %d via NPN transistor (send only)", cfg->gpio);
        return ESP_OK;
    }

    rmt_rx_channel_config_t rxc = {
        .gpio_num = cfg->gpio,
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = RES_HZ,
        .mem_block_symbols = MEM_SYMBOLS,
    };
    if ((err = rmt_new_rx_channel(&rxc, &s_rx)) != ESP_OK) return err;

    rmt_rx_event_callbacks_t cbs = {.on_recv_done = on_rx_done};
    if ((err = rmt_rx_register_event_callbacks(s_rx, &cbs, NULL)) != ESP_OK) return err;

    if ((err = rmt_enable(s_rx)) != ESP_OK) return err;

    /* Never drive the line high: open-drain, and keep the input path on. */
    gpio_od_enable(cfg->gpio);
    gpio_input_enable(cfg->gpio);
    gpio_set_pull_mode(cfg->gpio, cfg->internal_pullup ? GPIO_PULLUP_ONLY : GPIO_FLOATING);

    s_last_edge_us = esp_timer_get_time();
    static bool isr_service_installed;
    if (!isr_service_installed) {
        err = gpio_install_isr_service(0);
        if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;
        isr_service_installed = true;
    }
    gpio_set_intr_type(cfg->gpio, GPIO_INTR_ANYEDGE);
    if ((err = gpio_isr_handler_add(cfg->gpio, on_edge, NULL)) != ESP_OK) return err;
    gpio_intr_enable(cfg->gpio);

    xTaskCreate(rx_task, "sr_rx", 4096, NULL, 10, &s_rx_task);
    if ((err = rmt_receive(s_rx, s_rx_buf, sizeof s_rx_buf, &RX_CFG)) != ESP_OK) return err;
    ESP_LOGI(TAG, "SR line on GPIO %d, idle %s", cfg->gpio, sr_line_level_high() ? "HIGH" : "LOW");
    return ESP_OK;
}

esp_err_t sr_line_deinit(void)
{
    if (!s_tx) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(s_tx_lock, portMAX_DELAY); /* no send in progress */
    if (s_rx) {
        gpio_intr_disable(s_gpio);
        gpio_isr_handler_remove(s_gpio);
        rmt_disable(s_rx);
        rmt_del_channel(s_rx);
        s_rx = NULL;
        size_t stop = RX_TASK_STOP;
        xQueueSend(s_rx_evt, &stop, portMAX_DELAY);
        while (s_rx_task) vTaskDelay(1);
    }
    rmt_disable(s_tx);
    rmt_del_channel(s_tx);
    s_tx = NULL;
    rmt_del_encoder(s_copy);
    s_copy = NULL;
    gpio_od_disable(s_gpio);
    gpio_reset_pin(s_gpio);
    vQueueDelete(s_rx_evt);
    vQueueDelete(s_frames);
    SemaphoreHandle_t lock = s_tx_lock;
    s_rx_evt = NULL;
    s_frames = NULL;
    s_tx_lock = NULL;
    xSemaphoreGive(lock);
    vSemaphoreDelete(lock);
    portENTER_CRITICAL(&s_mux);
    memset(&s_last, 0, sizeof s_last);
    portEXIT_CRITICAL(&s_mux);
    s_gpio = -1;
    return ESP_OK;
}

bool sr_line_can_listen(void)
{
    return s_driver != SR_DRIVER_NPN;
}

/* Wait until the line has been high with no edges for 50 ms. */
static esp_err_t listen_before_talk(void)
{
    int64_t start = esp_timer_get_time();
    for (;;) {
        int64_t now = esp_timer_get_time();
        if (gpio_get_level(s_gpio) == 1 && now - s_last_edge_us >= LBT_IDLE_US) return ESP_OK;
        if (now - start >= LBT_GIVEUP_US) return ESP_ERR_TIMEOUT;
        vTaskDelay(1);
    }
}

esp_err_t sr_line_send(const uint16_t *dur, size_t n, int repeat, uint32_t repeat_gap_ms)
{
    if (!s_tx || n == 0 || n > 2 * MEM_SYMBOLS || repeat < 1) return ESP_ERR_INVALID_ARG;
    rmt_symbol_word_t sym[MEM_SYMBOLS];
    size_t ns = 0;
    for (size_t i = 0; i < n; i += 2) {
        sym[ns].level0 = 0; /* mark: pull low */
        sym[ns].duration0 = dur[i];
        sym[ns].level1 = 1; /* space: release */
        sym[ns].duration1 = (i + 1 < n) ? dur[i + 1] : 1;
        ns++;
    }
    rmt_transmit_config_t tc = {.loop_count = 0, .flags.eot_level = 1};

    xSemaphoreTake(s_tx_lock, portMAX_DELAY);
    esp_err_t err = sr_line_can_listen() ? listen_before_talk() : ESP_OK;
    if (err == ESP_OK) {
        s_own_until_us = INT64_MAX;
        for (int r = 0; r < repeat && err == ESP_OK; r++) {
            if (r > 0) esp_rom_delay_us(repeat_gap_ms * 1000);
            err = rmt_transmit(s_tx, s_copy, sym, ns * sizeof sym[0], &tc);
            if (err == ESP_OK) err = rmt_tx_wait_all_done(s_tx, 500);
        }
        s_own_until_us = esp_timer_get_time() + OWN_TX_TAIL_US;
    }
    xSemaphoreGive(s_tx_lock);
    return err;
}

bool sr_line_wait_frame(sr_heard_t *out, uint32_t timeout_ms)
{
    return xQueueReceive(s_frames, out, pdMS_TO_TICKS(timeout_ms)) == pdTRUE;
}

void sr_line_last_heard(sr_heard_t *out)
{
    portENTER_CRITICAL(&s_mux);
    *out = s_last;
    portEXIT_CRITICAL(&s_mux);
}

void sr_line_set_frame_cb(sr_frame_cb_t cb)
{
    s_cb = cb;
}

bool sr_line_level_high(void)
{
    if (!sr_line_can_listen()) return true; /* can't sense the line: assume idle */
    return gpio_get_level(s_gpio) == 1;
}

void sr_line_set_ignore_own_tx(bool ignore)
{
    s_ignore_own = ignore;
}
