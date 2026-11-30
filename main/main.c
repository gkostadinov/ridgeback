// SPDX-License-Identifier: Apache-2.0
// Ridgeback standalone, milestone 1: the composition root. ESP-Iris (install,
// recovery, logs) starts before anything else; then the network, the panel and
// the input; then a test pattern on core 1 that marks the app healthy once its
// first frame is out. A tap on the top-left "back" box hands the board to Vibe
// Mode. Once a second it logs memory and frame rates, and every five seconds
// it times the same fill into a PSRAM frame and an internal one (the gain a
// render frame in internal RAM would bring).
#include <math.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "esp_iris.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "iris_ota_support.h"
#include "nvs_flash.h"
#include "rb_display.h"
#include "rb_input.h"
#include "rb_net.h"

static const char *TAG = "ridgeback";

// What the test task asks of app_main: confirming the install and handing the
// board to Vibe Mode both write flash, and a flash write freezes the caches, so
// they must run on a task whose stack is in internal RAM (app_main's), never on
// the test task's PSRAM stack.
enum { ASK_HEALTHY = 1 << 0, ASK_BACK = 1 << 1 };
static TaskHandle_t main_task;

enum { BACK_W = 48, BACK_H = 32, BENCH_EVERY = 150 };

static inline uint16_t rgb(int r, int g, int b)
{
    return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

static void rect(uint16_t *f, int x0, int y0, int w, int h, uint16_t c)
{
    for (int y = y0 < 0 ? 0 : y0; y < y0 + h && y < RB_FRAME_H; ++y) {
        for (int x = x0 < 0 ? 0 : x0; x < x0 + w && x < RB_FRAME_W; ++x) {
            f[y * RB_FRAME_W + x] = c;
        }
    }
}

// The same per-pixel work as the game's sky gradient: one frame's fill.
static int64_t bench_fill(uint16_t *f, int t)
{
    const int64_t t0 = esp_timer_get_time();
    for (int y = 0; y < RB_FRAME_H; ++y) {
        const int k = (y + t) & 255;
        for (int x = 0; x < RB_FRAME_W; ++x) {
            f[y * RB_FRAME_W + x] = rgb(k, (x + k) & 255, 255 - k);
        }
    }
    return esp_timer_get_time() - t0;
}

static void test_pattern(void *arg)
{
    (void)arg;
    bool healthy = false, was_down = false, down_in_back = false;
    int frames = 0, t = 0;
    int64_t last_log = esp_timer_get_time();
    for (;;) {
        uint16_t *f = rb_display_back();
        rb_touch_t touch;
        rb_motion_t motion;
        rb_input_touch(&touch);
        rb_input_motion(&motion);
        for (int y = 0; y < RB_FRAME_H; ++y) {  // diagonal bands that move: tearing would show as a break
            for (int x = 0; x < RB_FRAME_W; ++x) {
                const int k = (x + y + t * 2) & 63;
                f[y * RB_FRAME_W + x] = k < 32 ? rgb(20, 40 + k * 3, 90) : rgb(30, 30 + (63 - k) * 3, 70);
            }
        }
        rect(f, 120 + (int)(80 * sinf(t * 0.05f)) - 10, 120 + (int)(60 * cosf(t * 0.037f)) - 10, 20, 20, rgb(255, 200, 60));
        if (motion.ok) {  // tilt: a bar from the middle, by the sensor's x and y
            rect(f, 120, 220, (int)(motion.accel[0] * 100), 6, rgb(90, 220, 120));
            rect(f, 230, 120, 6, (int)(motion.accel[1] * 100), rgb(90, 220, 120));
        }
        for (int i = 0; i < touch.n; ++i) {  // each finger: a dot (panel pixels halved)
            rect(f, touch.x[i] / 2 - 4, touch.y[i] / 2 - 4, 9, 9, i ? rgb(255, 90, 200) : rgb(255, 255, 255));
        }
        rect(f, 0, 0, BACK_W, BACK_H, rgb(200, 60, 50));  // the back box: an arrow in it
        for (int k = 0; k < 10; ++k) {
            rect(f, 12 + k, 16 - k, 2, 2 * k + 1, rgb(255, 255, 255));
        }
        rect(f, 22, 14, 16, 4, rgb(255, 255, 255));
        rb_display_present();
        ++frames, ++t;
        if (!healthy) {  // the first frame is out: accept this install (on app_main)
            healthy = true;
            xTaskNotify(main_task, ASK_HEALTHY, eSetBits);
        }
        const bool down = touch.n > 0;  // a tap in the back box: to Vibe Mode
        if (down && !was_down) {
            down_in_back = touch.x[0] < 2 * BACK_W && touch.y[0] < 2 * BACK_H;
        } else if (!down && was_down && down_in_back) {
            xTaskNotify(main_task, ASK_BACK, eSetBits);
        }
        was_down = down;
        const int64_t now = esp_timer_get_time();
        if (now - last_log >= 1000000) {
            rb_display_stats_t s;
            rb_display_take_stats(&s);
            ESP_LOGI(TAG, "%.1f fps drawn, %u sent (send %.1f ms avg %.1f worst, wait %.1f ms), refresh %.1f ms | internal %u free (largest %u), DMA %u, PSRAM %u | touch %d, imu %d, net %d",
                     frames * 1e6 / (double)(now - last_log), (unsigned)s.frames, s.send_avg_us / 1000.0, s.send_worst_us / 1000.0,
                     s.wait_avg_us / 1000.0, s.refresh_us / 1000.0, (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                     (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_free_size(MALLOC_CAP_DMA),
                     (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM), touch.n, motion.ok, rb_net_up());
            frames = 0, last_log = now;
        }
        if (t % BENCH_EVERY == 0) {  // the same fill: PSRAM frame against an internal one
            uint16_t *fast = heap_caps_malloc(RB_FRAME_W * RB_FRAME_H * 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
            const int64_t slow_us = bench_fill(rb_display_back(), t);
            const int64_t fast_us = fast ? bench_fill(fast, t) : -1;
            ESP_LOGI(TAG, "fill bench: PSRAM frame %lld us, internal frame %lld us", (long long)slow_us, (long long)fast_us);
            heap_caps_free(fast);
        }
    }
}

void app_main(void)
{
    main_task = xTaskGetCurrentTaskHandle();
    esp_log_level_set("wifi", ESP_LOG_WARN);
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_iris_boot_probe());
    const esp_err_t err = nvs_flash_init();
    if (err != ESP_OK) {  // never erase NVS: it holds Glimdock's settings and the saved game
        ESP_LOGE(TAG, "NVS unavailable (%s); Recovery remains active", esp_err_to_name(err));
    }
    /* Recovery must remain reachable even when the panel cannot start. */
    iris_ota_support_start();
    rb_net_start();
    if (rb_display_start() != ESP_OK) {
        ESP_LOGE(TAG, "no panel; Recovery remains active");
        return;
    }
    if (rb_input_start() != ESP_OK) {
        ESP_LOGW(TAG, "no input");
    }
    if (xTaskCreatePinnedToCoreWithCaps(test_pattern, "rb_test", 8192, NULL, 4, NULL, 1, MALLOC_CAP_SPIRAM) != pdPASS) {
        ESP_LOGE(TAG, "no test task; Recovery remains active");
    }
    ESP_LOGI(TAG, "milestone 1 running");
    for (;;) {  // app_main's internal stack: the flash-writing requests
        uint32_t asks = 0;
        xTaskNotifyWait(0, UINT32_MAX, &asks, portMAX_DELAY);
        if (asks & ASK_HEALTHY) {
            // The installer accepts the app on its HEALTHY event, sent to the Mac over
            // ESP-Iris: wait for the network (at most 20 s) so the event isn't sent
            // before the TCP connection is back.
            for (int i = 0; i < 200 && !rb_net_up(); ++i) {
                vTaskDelay(pdMS_TO_TICKS(100));
            }
            vTaskDelay(pdMS_TO_TICKS(1500));  // (ESP-Iris's TCP transport starts once the address is up)
            ESP_ERROR_CHECK_WITHOUT_ABORT(esp_iris_mark_healthy());
            ESP_LOGI(TAG, "first frame presented, network %s: healthy", rb_net_up() ? "up" : "down");
        }
        if (asks & ASK_BACK) {
            ESP_LOGI(TAG, "back: to Vibe Mode");
            iris_ota_support_enter_recovery();
        }
    }
}
