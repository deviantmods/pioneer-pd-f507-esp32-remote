#include <string.h>
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "mdns.h"
#include "config.h"
#include "control.h"
#include "settings.h"
#include "sr_line.h"
#include "web.h"

static const char *TAG = "cdchanger";
static esp_timer_handle_t s_retry_timer;

static void retry_connect(void *arg)
{
    esp_wifi_connect();
}

static void on_wifi(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        ESP_LOGW(TAG, "Wi-Fi disconnected; retrying in %d ms", WIFI_RETRY_MS);
        esp_timer_stop(s_retry_timer);
        esp_timer_start_once(s_retry_timer, (uint64_t)WIFI_RETRY_MS * 1000);
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *e = data;
        ESP_LOGI(TAG, "got ip: " IPSTR "  ->  http://" IPSTR "/  or  http://%s.local/",
                 IP2STR(&e->ip_info.ip), IP2STR(&e->ip_info.ip), CDC_HOSTNAME);
    }
}

/* Returns false when no Wi-Fi is configured (nothing network-related started). */
static bool wifi_start(void)
{
    if (strlen(CONFIG_CDC_WIFI_SSID) == 0) {
        ESP_LOGE(TAG, "No Wi-Fi configured: run tools/menuconfig.ps1 and set it under 'CD Changer'");
        return false;
    }
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_t *netif = esp_netif_create_default_wifi_sta();
    esp_netif_set_hostname(netif, CDC_HOSTNAME);

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    esp_timer_create_args_t ta = {.callback = retry_connect, .name = "wifi_retry"};
    ESP_ERROR_CHECK(esp_timer_create(&ta, &s_retry_timer));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_wifi, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_wifi, NULL));

    wifi_config_t wc = {0};
    strlcpy((char *)wc.sta.ssid, CONFIG_CDC_WIFI_SSID, sizeof wc.sta.ssid);
    strlcpy((char *)wc.sta.password, CONFIG_CDC_WIFI_PASSWORD, sizeof wc.sta.password);
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wc));
    ESP_ERROR_CHECK(esp_wifi_start());
    esp_wifi_set_ps(WIFI_PS_NONE); /* mains powered: favour responsiveness */

    ESP_ERROR_CHECK(mdns_init());
    mdns_hostname_set(CDC_HOSTNAME);
    mdns_instance_name_set("CD Changer");
    mdns_service_add(NULL, "_http", "_tcp", 80, NULL, 0);
    return true;
}

void app_main(void)
{
    ESP_LOGI(TAG, "cdchanger boot");
    ESP_ERROR_CHECK(settings_init());
    sr_line_config_t sr = {.gpio = GPIO_SR, .ignore_own_tx = true, .internal_pullup = false,
#ifdef CONFIG_CDC_SR_DRIVER_NPN
                           .driver = SR_DRIVER_NPN,
#endif
    };
    ESP_ERROR_CHECK(sr_line_init(&sr));
    if (sr_line_can_listen() && !sr_line_level_high()) ESP_LOGW(TAG, "SR line idle LOW - check wiring (sends will report busy)");
    ESP_ERROR_CHECK(control_init());
    /* Without Wi-Fi the network stack isn't up, so the web server can't start. */
    if (wifi_start()) ESP_ERROR_CHECK(web_start());
}
