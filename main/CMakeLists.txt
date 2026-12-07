idf_component_register(SRCS "main.c" "web.c"
                       INCLUDE_DIRS "."
                       REQUIRES changer esp_wifi esp_netif esp_event esp_http_server esp_timer nvs_flash espressif__cjson app_update esp_app_format
                       EMBED_TXTFILES "web/index.html")
