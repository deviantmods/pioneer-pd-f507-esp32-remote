#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "mdns.h"
#include "config.h"
#include "control.h"
#include "logbuf.h"
#include "settings.h"
#include "sr_line.h"
#include "web.h"

static const char *TAG = "cdchanger";
static esp_timer_handle_t s_retry_timer;
static esp_timer_handle_t s_rollback_timer;
static vprintf_like_t s_prev_vprintf;

/* ---- log capture: everything logged also goes to the ring for /api/log ---- */
static int log_hook(const char *fmt, va_list ap)
{
    char line[256];
    va_list copy;
    va_copy(copy, ap);
    int n = vsnprintf(line, sizeof line, fmt, copy);
    va_end(copy);
    if (n > 0) logbuf_write(line, n < (int)sizeof line ? (size_t)n : sizeof line - 1);
    return s_prev_vprintf(fmt, ap);
}

/* ---- OTA rollback: a new image must reach the network to be kept ---- */
static bool running_image_pending(void)
{
    esp_ota_img_states_t st;
    const esp_partition_t *p = esp_ota_get_running_partition();
    return p && esp_ota_get_state_partition(p, &st) == ESP_OK && st == ESP_OTA_IMG_PENDING_VERIFY;
}

static void confirm_new_firmware(void)
{
    if (!running_image_pending()) return;
    if (esp_ota_mark_app_valid_cancel_rollback() == ESP_OK) {
        esp_timer_stop(s_rollback_timer);
        ESP_LOGI(TAG, "new firmware confirmed (on the network)");
    }
}

static void rollback_timeout(void *arg)
{
    if (!running_image_pending()) return;
    ESP_LOGE(TAG, "new firmware didn't reach the network within %d s; restarting into the previous one",
             OTA_CONFIRM_TIMEOUT_S);
    esp_restart(); /* bootloader marks this image aborted and boots the previous one */
}

static void start_rollback_guard(void)
{
    if (!running_image_pending()) return;
    ESP_LOGW(TAG, "running new firmware for the first time; it will roll back unless it reaches the network");
    esp_timer_create_args_t ta = {.callback = rollback_timeout, .name = "ota_guard"};
    if (esp_timer_create(&ta, &s_rollback_timer) == ESP_OK)
        esp_timer_start_once(s_rollback_timer, (uint64_t)OTA_CONFIRM_TIMEOUT_S * 1000000);
}

/* ---- Wi-Fi ---- */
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
        ESP_LOGI(TAG, "got ip: " IPSTR "  ->  http://" IPSTR "/", IP2STR(&e->ip_info.ip), IP2STR(&e->ip_info.ip));
        confirm_new_firmware();
    }
}

#if CONFIG_CDC_STATIC_IP
/* Returns false (and leaves DHCP on) if any configured address is invalid. */
static bool apply_static_ip(esp_netif_t *netif)
{
    esp_netif_ip_info_t ip = {
        .ip.addr = esp_ip4addr_aton(CONFIG_CDC_STATIC_IP_ADDR),
        .gw.addr = esp_ip4addr_aton(CONFIG_CDC_STATIC_IP_GATEWAY),
        .netmask.addr = esp_ip4addr_aton(CONFIG_CDC_STATIC_IP_NETMASK),
    };
    uint32_t dns_addr = esp_ip4addr_aton(CONFIG_CDC_STATIC_IP_DNS);
    if (ip.ip.addr == 0 || ip.gw.addr == 0 || ip.netmask.addr == 0) {
        ESP_LOGE(TAG, "fixed IP settings are invalid; using DHCP");
        return false;
    }
    esp_netif_dhcpc_stop(netif);
    if (esp_netif_set_ip_info(netif, &ip) != ESP_OK) {
        ESP_LOGE(TAG, "couldn't set fixed IP; using DHCP");
        esp_netif_dhcpc_start(netif);
        return false;
    }
    if (dns_addr) {
        esp_netif_dns_info_t dns = {.ip.type = ESP_IPADDR_TYPE_V4, .ip.u_addr.ip4.addr = dns_addr};
        esp_netif_set_dns_info(netif, ESP_NETIF_DNS_MAIN, &dns);
    }
    ESP_LOGI(TAG, "fixed IP %s (gateway %s)", CONFIG_CDC_STATIC_IP_ADDR, CONFIG_CDC_STATIC_IP_GATEWAY);
    return true;
}
#endif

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
#if CONFIG_CDC_STATIC_IP
    apply_static_ip(netif);
#endif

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
    if (logbuf_init(LOG_BUFFER_BYTES) == ESP_OK) s_prev_vprintf = esp_log_set_vprintf(log_hook);
    const esp_app_desc_t *app = esp_app_get_description();
    const esp_partition_t *part = esp_ota_get_running_partition();
    ESP_LOGI(TAG, "cdchanger boot: version %s, slot %s, reset reason %d", app->version,
             part ? part->label : "?", (int)esp_reset_reason());
    start_rollback_guard();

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
