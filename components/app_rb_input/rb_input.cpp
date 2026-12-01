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
#include "mosaico_module_interact.h"
#include "mosaico_module_mgr.h"
#include "nvs.h"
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
    // A press the reader saw that the game has not (a quick tap, down and up between two of its frames): the first
    // sample with more fingers than were down at any moment since the game last read, handed over once in place of
    // the lifted state.
    rb_touch_t pressed = {};
    int floor_n = 0;  // the fewest fingers down since the game last read
    // the panel's last good reading: a poll with no usable report (the driver's ESP_ERR_NOT_FINISHED) keeps it, not a
    // lifted finger (that read as one made a held button fire twice), and how many such polls since the log last asked
    rb_touch_t last = {};
    uint32_t skipped = 0;
    int skip_run = 0;  // such polls in a row (past 150 ms of them the fingers are taken as lifted: a lost release report)
    rb_motion_t motion = {};
    // the scripted touch
    Key keys[32];
    int count = 0;
    std::atomic<bool> pending{false}, running{false};
    int64_t start = 0;
    // the Interaction module (its own task: looking for it takes a while)
    std::atomic<bool> module {
        false
    }, left{false}, right{false};
    // a developer's command (op << 8 | arg; -1: none)
    std::atomic<int> dev{-1};
    // the vibration motor
    bool haptics = false;
    esp_timer_handle_t motor_off = nullptr;
} I;

void module_task(void *)
{
    mosaico_module_mgr_init(nullptr);  // (idempotent)
    mosaico_interact_handle_t board = nullptr;
    mosaico_interact_info_t info = {};
    for (;;) {
        if (!board) {
            mosaico_interact_config_t cfg = MOSAICO_INTERACT_DEFAULT_CONFIG();
            cfg.discovery_timeout_ms = 300;
            cfg.led_brightness = 0;
            if (mosaico_interact_open(&cfg, &board) != ESP_OK || mosaico_interact_get_info(board, &info) != ESP_OK) {
                if (board) {
                    mosaico_interact_close(board);
                }
                board = nullptr;
                vTaskDelay(pdMS_TO_TICKS(5000));  // a short look now and then
                continue;
            }
            ESP_LOGI(TAG, "Interaction module: its buttons are the pedals");
            I.module = true;
        }
        mosaico_module_mgr_info_t m = {};
        if (mosaico_module_mgr_get_info(info.slot, &m) == ESP_OK && m.presence == MOSAICO_MODULE_PRESENCE_ABSENT) {
            mosaico_interact_close(board);
            board = nullptr;
            I.module = false, I.left = false, I.right = false;
            ESP_LOGI(TAG, "Interaction module removed");
            continue;
        }
        mosaico_interact_inputs_t in = {};
        if (mosaico_interact_read_inputs(board, &in) == ESP_OK) {
            I.left = in.left_pressed, I.right = in.right_pressed;
        }
        vTaskDelay(pdMS_TO_TICKS(15));
    }
}

void motor_off(void *)
{
    bsp_motor_set(false);
}

// A developer's command for the game (Game::debug): two bytes, op and arg.
esp_err_t dev_rpc(const esp_iris_rpc_request_t *request, uint8_t *, size_t, size_t *size, void *)
{
    *size = 0;
    if (request->payload_size != 2) {
        return ESP_ERR_INVALID_ARG;
    }
    I.dev.store(int(request->payload[0]) << 8 | int(request->payload[1]));
    return ESP_OK;
}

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
        const esp_err_t got = I.touch ? esp_lcd_touch_read_data(I.touch) : ESP_FAIL;
        if (got == ESP_OK) {
            esp_lcd_touch_point_data_t p[2] = {};
            uint8_t n = 0;
            if (esp_lcd_touch_get_data(I.touch, p, &n, 2) == ESP_OK) {
                t.n = std::min<int>(n, 2);
                for (int f = 0; f < t.n; ++f) {
                    t.x[f] = int16_t(p[f].x), t.y[f] = int16_t(p[f].y);
                }
            }
            I.last = t, I.skip_run = 0;
        } else if (got == ESP_ERR_NOT_FINISHED) {
            t = ++I.skip_run * PERIOD_MS > 150 ? rb_touch_t{} : I.last;  // (no new report: the fingers as they were, a while)
            ++I.skipped;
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
        I.floor_n = std::min(I.floor_n, t.n);
        if (t.n > std::max(I.floor_n, I.pressed.n)) {
            I.pressed = t;
        }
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
    esp_iris_rpc_register(0x4744, 49, dev_rpc, nullptr);  // (a developer's command: none is lost if it fails)
    if (xTaskCreatePinnedToCoreWithCaps(reader, "rb_input", 4096, nullptr, 6, nullptr, 0, MALLOC_CAP_SPIRAM) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    if (xTaskCreatePinnedToCore(module_task, "rb_module", 4096, nullptr, 4, nullptr, 0) != pdPASS) {
        ESP_LOGW(TAG, "no Interaction module support");
    }
    // The vibration motor, if Glimdock's setting allows (mshell/haptics; on by default).
    uint8_t on = 1;
    nvs_handle_t h;
    if (nvs_open("mshell", NVS_READONLY, &h) == ESP_OK) {
        nvs_get_u8(h, "haptics", &on);
        nvs_close(h);
    }
    const esp_timer_create_args_t args = {.callback = motor_off, .arg = nullptr, .dispatch_method = ESP_TIMER_TASK, .name = "rb_motor",
                                          .skip_unhandled_events = true
                                         };
    I.haptics = on && bsp_motor_init() == ESP_OK && esp_timer_create(&args, &I.motor_off) == ESP_OK;
    if (I.haptics) {
        bsp_motor_set(false);
    }
    return ESP_OK;
}

bool rb_input_buttons(bool *left, bool *right)
{
    *left = I.left, *right = I.right;
    return I.module;
}

bool rb_input_dev(int *op, int *arg)
{
    const int d = I.dev.exchange(-1);
    if (d < 0) {
        return false;
    }
    *op = d >> 8, *arg = d & 0xFF;
    return true;
}

void rb_input_haptic(bool strong)
{
    if (!I.haptics) {
        return;
    }
    esp_timer_stop(I.motor_off);  // the BSP's own tap feedback: 18-40 ms
    bsp_motor_set_strength(strong ? 45 : 24);
    bsp_motor_set(true);
    esp_timer_start_once(I.motor_off, strong ? 40000 : 18000);
}

void rb_input_touch(rb_touch_t *out)
{
    taskENTER_CRITICAL(&I.lock);
    *out = I.pressed.n > I.fingers.n ? I.pressed : I.fingers;  // (a press already lifted: seen down now, up next time)
    I.pressed = {};
    I.floor_n = out->n;
    taskEXIT_CRITICAL(&I.lock);
}

uint32_t rb_input_skipped(void)
{
    taskENTER_CRITICAL(&I.lock);
    const uint32_t n = I.skipped;
    I.skipped = 0;
    taskEXIT_CRITICAL(&I.lock);
    return n;
}

void rb_input_motion(rb_motion_t *out)
{
    taskENTER_CRITICAL(&I.lock);
    *out = I.motion;
    taskEXIT_CRITICAL(&I.lock);
}
