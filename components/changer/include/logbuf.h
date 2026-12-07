#pragma once
/* Ring buffer holding the most recent log output, for reading over the
 * network (GET /api/log). Thread-safe; not for use from ISRs. */
#include <stddef.h>
#include "esp_err.h"

esp_err_t logbuf_init(size_t size);              /* allocates once; later calls clear it */
void logbuf_write(const char *s, size_t n);      /* oldest bytes are overwritten when full */
size_t logbuf_read(char *out, size_t cap);       /* newest min(cap-1, stored) bytes, oldest first, NUL-terminated */
