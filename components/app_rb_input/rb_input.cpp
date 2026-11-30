// SPDX-License-Identifier: Apache-2.0
// See rb_input.h. One task owns the touch panel and the IMU; snapshots go out
// under a spinlock. A scripted touch (ESP-Iris RPC 0x4744/48, the format
// Glimdock's shell uses) replaces the panel's fingers while it plays.
#include "rb_input.h"

#include <math.h>
#include <string.h>

#include <algorithm>
#include <atomic>

#include "bsp/esp_mosaico.h"
#include "bsp/imu.h"
#include "esp_iris.h"
#include "esp_lcd_touch.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace {
const char *TAG = "rb_input";
constexpr int PERIOD_MS = 10;

struct Key {
    int ms, n;
    int16_t x[2], y[2];
};

struct {
    esp_lcd_touch_handle_t touch = nullptr;
    bool imu = false;
    portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
    rb_touch_t fingers = {};
    rb_motion_t motion = {};
    // the scripted touch
    Key keys[32];
    int count = 0;
    std::atomic<bool> pending{false}, running{false};
    int64_t start = 0;
} I;

esp_err_t script_rpc(const esp_iris_rpc_request_t *request, uint8_t *, size_t, size_t *size, void *)
{
    *size = 0;
    const size_t n = request->payload_size / 11;
    if (!n || n > 32 || request->payload_size % 11) {
        return ESP_ERR_INVALID_ARG;
    }
    if (I.pending || I.running) {
        return ESP_ERR_INVALID_STATE;
    }
    const auto u16 = [](const uint8_t *b) {
        return int(b[0] | b[1] << 8);
    };
    for (size_t i = 0; i < n; ++i) {
        const uint8_t *b = request->payload + i * 11;
        Key &k = I.keys[i];
        k.ms = u16(b), k.n = std::min<int>(b[2], 2);
        for (int f = 0; f < 2; ++f) {
            k.x[f] = int16_t(u16(b + 3 + f * 4)), k.y[f] = int16_t(u16(b + 5 + f * 4));
        }
    }
    I.count = int(n);
    I.pending = true;
    return ESP_OK;
}

void play_script(rb_touch_t *t)  // the script's fingers at this moment
{
    if (I.pending) {
        I.pending = false, I.running = true;
        I.start = esp_timer_get_time();
    }
    const int ms = int((esp_timer_get_time() - I.start) / 1000);
    int k = 0;
    while (k + 1 < I.count && I.keys[k + 1].ms <= ms) {
        ++k;
    }
    const Key &a = I.keys[k];
    t->n = a.n;
    for (int f = 0; f < 2; ++f) {
        t->x[f] = a.x[f], t->y[f] = a.y[f];
    }
    if (k + 1 < I.count && I.keys[k + 1].n == a.n) {  // between keyframes: a straight line
        const Key &b = I.keys[k + 1];
        const float u = float(ms - a.ms) / float(std::max(1, b.ms - a.ms));
        for (int f = 0; f < 2; ++f) {
            t->x[f] = int16_t(lroundf(a.x[f] + (b.x[f] - a.x[f]) * u)), t->y[f] = int16_t(lroundf(a.y[f] + (b.y[f] - a.y[f]) * u));
        }
    }
    if (k + 1 >= I.count) {
        I.running = false;
    }
}

void reader(void *)
{
    TickType_t wake = xTaskGetTickCount();
    for (;;) {
        rb_touch_t t = {};
        if (I.touch && esp_lcd_touch_read_data(I.touch) == ESP_OK) {
            esp_lcd_touch_point_data_t p[2] = {};
            uint8_t n = 0;
            if (esp_lcd_touch_get_data(I.touch, p, &n, 2) == ESP_OK) {
                t.n = std::min<int>(n, 2);
                for (int f = 0; f < t.n; ++f) {
                    t.x[f] = int16_t(p[f].x), t.y[f] = int16_t(p[f].y);
                }
            }
        }
        if (I.pending || I.running) {
            play_script(&t);
        }
        rb_motion_t m = {};
        if (I.imu) {
            m.ok = bsp_imu_get_accel(&m.accel[0], &m.accel[1], &m.accel[2]) == ESP_OK &&
                   bsp_imu_get_gyro(&m.gyro[0], &m.gyro[1], &m.gyro[2]) == ESP_OK;
        }
        taskENTER_CRITICAL(&I.lock);
        I.fingers = t;
        I.motion = m;
        taskEXIT_CRITICAL(&I.lock);
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(PERIOD_MS));
    }
}
}  // namespace

esp_err_t rb_input_start(void)
{
    if (bsp_touch_new(BSP_LCD_ROTATION_DEFAULT, &I.touch) != ESP_OK) {
        ESP_LOGW(TAG, "touch unavailable");
        I.touch = nullptr;
    }
    if (bsp_imu_init() == ESP_OK) {
        bsp_imu_config_t config = BSP_IMU_CONFIG_DEFAULT();
        I.imu = bsp_imu_start(&config) == ESP_OK;
    }
    if (!I.imu) {
        ESP_LOGW(TAG, "IMU unavailable");
    }
    if (esp_iris_rpc_register(0x4744, 48, script_rpc, nullptr) != ESP_OK) {
        ESP_LOGW(TAG, "scripted touch unavailable");
    }
    if (xTaskCreatePinnedToCoreWithCaps(reader, "rb_input", 4096, nullptr, 6, nullptr, 0, MALLOC_CAP_SPIRAM) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

void rb_input_touch(rb_touch_t *out)
{
    taskENTER_CRITICAL(&I.lock);
    *out = I.fingers;
    taskEXIT_CRITICAL(&I.lock);
}

void rb_input_motion(rb_motion_t *out)
{
    taskENTER_CRITICAL(&I.lock);
    *out = I.motion;
    taskEXIT_CRITICAL(&I.lock);
}
