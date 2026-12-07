#include <stdlib.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "logbuf.h"

static char *s_buf;
static size_t s_size, s_head, s_used; /* s_head: next write position */
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;

esp_err_t logbuf_init(size_t size)
{
    if (size == 0) return ESP_ERR_INVALID_ARG;
    char *buf = s_buf;
    if (!buf || size != s_size) {
        buf = malloc(size);
        if (!buf) return ESP_ERR_NO_MEM;
    }
    portENTER_CRITICAL(&s_mux);
    char *old = (s_buf != buf) ? s_buf : NULL;
    s_buf = buf;
    s_size = size;
    s_head = 0;
    s_used = 0;
    portEXIT_CRITICAL(&s_mux);
    free(old);
    return ESP_OK;
}

void logbuf_write(const char *s, size_t n)
{
    if (!s_buf || n == 0) return;
    portENTER_CRITICAL(&s_mux);
    if (n > s_size) { /* only the tail fits */
        s += n - s_size;
        n = s_size;
    }
    size_t first = s_size - s_head;
    if (first > n) first = n;
    memcpy(s_buf + s_head, s, first);
    memcpy(s_buf, s + first, n - first);
    s_head = (s_head + n) % s_size;
    s_used = (s_used + n > s_size) ? s_size : s_used + n;
    portEXIT_CRITICAL(&s_mux);
}

size_t logbuf_read(char *out, size_t cap)
{
    if (cap == 0) return 0;
    out[0] = 0;
    if (!s_buf) return 0;
    portENTER_CRITICAL(&s_mux);
    size_t n = s_used < cap - 1 ? s_used : cap - 1;
    size_t start = (s_head + s_size - n) % s_size; /* the newest n bytes */
    size_t first = s_size - start;
    if (first > n) first = n;
    memcpy(out, s_buf + start, first);
    memcpy(out + first, s_buf, n - first);
    portEXIT_CRITICAL(&s_mux);
    out[n] = 0;
    return n;
}
