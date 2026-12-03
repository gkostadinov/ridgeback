// SPDX-License-Identifier: Apache-2.0
// See rb_net.h. The same bring-up order as Glimdock's Wi-Fi; power save stays
// off (the S31 dropped connections with it on).
#include "rb_net.h"

#include <stdatomic.h>
#include <string.h>

#include "app_config.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "mbedtls/platform_util.h"

static const char *TAG = "rb_net";
static atomic_bool up;
static esp_timer_handle_t retry;

static void rejoin(void *arg)
{
    (void)arg;
    esp_wifi_connect();
}

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg, (void)data;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        atomic_store(&up, false);
        esp_timer_stop(retry);
        esp_timer_start_once(retry, 2000 * 1000);  // try again in a moment
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        atomic_store(&up, true);
        ESP_LOGI(TAG, "on the network");
        static bool clock_started;
        if (!clock_started) {  // the date (the game's trail of the day): from the time servers, kept up from now on
            const esp_sntp_config_t sntp = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
            clock_started = esp_netif_sntp_init(&sntp) == ESP_OK;
        }
    }
}

esp_err_t rb_net_start(void)
{
    app_config_wifi_t wifi;
    esp_err_t err = app_config_load_wifi(&wifi);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "no Vibe Mode network (%s): ESP-Iris over USB only", esp_err_to_name(err));
        return ESP_ERR_NOT_FOUND;
    }
    err = esp_netif_init();
    if (err == ESP_OK || err == ESP_ERR_INVALID_STATE) {
        err = esp_event_loop_create_default();
    }
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        mbedtls_platform_zeroize(&wifi, sizeof(wifi));
        return err;
    }
    esp_netif_create_default_wifi_sta();
    const esp_timer_create_args_t timer = {.callback = rejoin, .name = "rb_net"};
    const wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    wifi_config_t config = {0};
    memcpy(config.sta.ssid, wifi.ssid, strnlen(wifi.ssid, sizeof(config.sta.ssid)));
    memcpy(config.sta.password, wifi.password, strnlen(wifi.password, sizeof(config.sta.password)));
    mbedtls_platform_zeroize(&wifi, sizeof(wifi));
    err = esp_timer_create(&timer, &retry);
    if (err == ESP_OK) {
        err = esp_wifi_init(&init);
    }
    if (err == ESP_OK) {
        esp_wifi_set_storage(WIFI_STORAGE_RAM);
        esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, on_event, NULL);
        esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, NULL);
        err = esp_wifi_set_mode(WIFI_MODE_STA);
    }
    if (err == ESP_OK) {
        err = esp_wifi_set_config(WIFI_IF_STA, &config);
    }
    mbedtls_platform_zeroize(&config, sizeof(config));
    if (err == ESP_OK) {
        err = esp_wifi_start();
    }
    if (err == ESP_OK) {
        esp_wifi_set_ps(WIFI_PS_NONE);
        err = esp_wifi_connect();
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Wi-Fi start failed: %s", esp_err_to_name(err));
    }
    return err;
}

bool rb_net_up(void)
{
    return atomic_load(&up);
}
