#pragma once
#include "esp_err.h"

/* Start the HTTP server: the page at / and the JSON API under /api/. */
esp_err_t web_start(void);
