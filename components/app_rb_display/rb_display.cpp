// SPDX-License-Identifier: Apache-2.0
// See rb_display.h. Adapted from Glimdock's frame_sync (tear-free sending
// behind the TE scan through two internal DMA chunks), with the 240 -> 480
// doubling done in the copy into each chunk: no 480x480 buffer at all.
//
// Why it is tear-free at 40 MHz: a full frame takes ~23 ms to send against a
// ~16.7 ms refresh. Started right behind the scan, the write is overtaken by
// the scan (which then shows the old frame, whole) and finishes before the
// next scan reaches each row (which then shows the new frame, whole). The
// panel stays at rotation 0, so the write always runs down the rows, as the
// scan does. That caps the glass at 30 frames a second (every other refresh).
#include "rb_display.h"
#include "rb_overlay.h"

#include <string.h>

#include <algorithm>
#include <atomic>

#include "bsp/esp_mosaico.h"
#include "driver/gpio.h"
#include "esp_heap_caps.h"
#include "esp_iris.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

namespace {
const char *TAG = "rb_display";
constexpr int PW = 480, PH = 480;          // the panel
constexpr int CHUNK = 16;                  // panel rows per DMA transfer (15 KB, internal DMA memory)
constexpr int ROWS = CHUNK / 2;            // frame rows per transfer
constexpr size_t CHUNK_BYTES = size_t(PW) * CHUNK * 2;
constexpr size_t FRAME_BYTES = size_t(RB_FRAME_W) * RB_FRAME_H * 2;
constexpr int SCANLINE = 26;               // odd panel rows at 26/32: the scanline look

struct {
    esp_lcd_panel_handle_t panel = nullptr;
    uint16_t *frame[2] = {};
    uint16_t *render = nullptr;            // the game draws here: internal RAM (copied to frame[] at present), or null
    uint8_t *dma[2] = {};
    int back = 0;                          // the frame the game draws into
    const uint16_t *src = nullptr;         // the frame going out
    SemaphoreHandle_t job = nullptr, frame_done = nullptr, chunk_done = nullptr, scan = nullptr, link = nullptr;
    std::atomic<bool> busy{false};
    // TE timing (ISR)
    volatile int64_t last_rise = 0, last_fall = 0, high_us = 0, low_us = 0, scan_start = 0, period_us = 16667;
    volatile uint32_t edges = 0;
    // stats since the last take
    portMUX_TYPE stats_lock = portMUX_INITIALIZER_UNLOCKED;
    uint32_t sent = 0;
    int64_t send_total = 0, send_worst = 0, wait_total = 0;
    // the screenshot: the frame last presented (finished, never the one drawn into), captured doubled on request; held
    // while it is copied, so present doesn't hand it back to the game meanwhile
    const uint16_t *shown = nullptr;
    SemaphoreHandle_t shot = nullptr;
    uint16_t *capture = nullptr;
    bool capture_ready = false;
} D;

// TE marks vertical blanking. The shorter of its two phases is the blank; the
// edge that ends it is where the panel starts scanning from the top.
void IRAM_ATTR te_isr(void *)
{
    const int64_t now = esp_timer_get_time();
    const bool high = gpio_get_level(BSP_LCD_TE);
    D.edges = D.edges + 1;
    if (high) {
        if (D.last_fall) {
            D.low_us = now - D.last_fall;
        }
        if (D.last_rise) {
            D.period_us = now - D.last_rise;
        }
        D.last_rise = now;
    } else {
        if (D.last_rise) {
            D.high_us = now - D.last_rise;
        }
        D.last_fall = now;
    }
    const bool blank_is_high = !D.low_us || !D.high_us || D.high_us <= D.low_us;
    if (high != blank_is_high) {  // this edge ends the blank: scanning starts
        D.scan_start = now;
        BaseType_t woken = pdFALSE;
        xSemaphoreGiveFromISR(D.scan, &woken);
        if (woken) {
            portYIELD_FROM_ISR();
        }
    }
}

bool IRAM_ATTR chunk_sent(esp_lcd_panel_io_handle_t, esp_lcd_panel_io_event_data_t *, void *)
{
    BaseType_t woken = pdFALSE;
    xSemaphoreGiveFromISR(D.chunk_done, &woken);
    return woken == pdTRUE;
}

inline uint32_t swap_pair(uint16_t c)  // one frame pixel as two panel pixels, in the panel's byte order
{
    const uint32_t s = uint32_t(uint16_t((c << 8) | (c >> 8)));
    return s | s << 16;
}

inline uint16_t swap1(uint16_t c)
{
    return uint16_t((c << 8) | (c >> 8));
}
inline uint16_t blend(uint16_t a, uint16_t b, int k)  // k 0..32: a to b
{
    const uint32_t x = (a | uint32_t(a) << 16) & 0x07E0F81Fu, y = (b | uint32_t(b) << 16) & 0x07E0F81Fu;
    const uint32_t r = ((x * uint32_t(32 - k) + y * uint32_t(k)) >> 5) & 0x07E0F81Fu;
    return uint16_t(r | r >> 16);
}

inline uint16_t scale(uint16_t c, int k)  // brightness k/32
{
    const uint32_t r = (c >> 11) * k >> 5, g = ((c >> 5) & 63) * k >> 5, b = (c & 31) * k >> 5;
    return uint16_t(r << 11 | g << 5 | b);
}

// One panel row from a frame row: doubled, dimmed on odd rows (scanlines) and
// where the HUD layer shades the game, and the layer's pixels over it in the
// 32-pixel blocks that hold anything (the sender must prepare a 16-row chunk
// in less time than the panel takes to receive one, ~0.8 ms).
IRAM_ATTR void panel_row(uint16_t *out, const uint16_t *s, int py, const rb_overlay_t *o)  // (in IRAM: the sender's per-pixel loop)
{
    int k = (py & 1) ? SCANLINE : 32;
    uint16_t blocks = 0;
    if (o) {
        k = k * o->shade[py] >> 5;
        blocks = o->blocks[py];
    }
    auto *d = reinterpret_cast<uint32_t *>(out);
    constexpr int PAIRS = RB_OVERLAY_BLOCK / 2;  // frame pixels in a block
    for (int blk = 0; blk < PW / RB_OVERLAY_BLOCK; ++blk) {
        const uint16_t *sb = s + blk * PAIRS;
        uint32_t *db = d + blk * PAIRS;
        if (!(blocks >> blk & 1)) {  // nothing over it: two panel pixels a write
            if (k >= 32) {
                for (int x = 0; x < PAIRS; ++x) {
                    db[x] = swap_pair(sb[x]);
                }
            } else {
                for (int x = 0; x < PAIRS; ++x) {
                    db[x] = swap_pair(scale(sb[x], k));
                }
            }
            continue;
        }
        const int px0 = blk * RB_OVERLAY_BLOCK;
        const uint16_t *oc = o->color + size_t(py) * PW + px0;
        const uint8_t *oa = o->alpha + size_t(py) * PW + px0;
        uint16_t *ob = out + px0;
        for (int x = 0; x < RB_OVERLAY_BLOCK; ++x) {
            uint16_t c = sb[x >> 1];
            if (k < 32) {
                c = scale(c, k);
            }
            const int a = oa[x];
            if (a) {
                c = a >= 250 ? oc[x] : blend(c, oc[x], (a + 4) >> 3);
            }
            ob[x] = swap1(c);
        }
    }
}

// ROWS frame rows from row r, doubled both ways into a chunk (2 x ROWS panel rows).
IRAM_ATTR void double_rows(uint8_t *dst, const uint16_t *src, int r, int rows, const rb_overlay_t *o)
{
    for (int k = 0; k < rows; ++k) {
        const uint16_t *s = src + size_t(r + k) * RB_FRAME_W;
        panel_row(reinterpret_cast<uint16_t *>(dst + size_t(2 * k) * PW * 2), s, 2 * (r + k), o);
        panel_row(reinterpret_cast<uint16_t *>(dst + size_t(2 * k + 1) * PW * 2), s, 2 * (r + k) + 1, o);
    }
}

void wait_until(int64_t target)  // a short wait spins, a longer one sleeps
{
    int64_t left = target - esp_timer_get_time();
    if (left > 2000) {
        vTaskDelay(pdMS_TO_TICKS(left / 1000 - 1));
        left = target - esp_timer_get_time();
    }
    if (left > 0) {
        esp_rom_delay_us(uint32_t(left));
    }
}

// Waits for the next refresh and for its scan to pass the first rows: the
// write then follows the scan down the panel.
void follow_scan()
{
    xSemaphoreTake(D.scan, 0);  // drop a stale edge
    if (xSemaphoreTake(D.scan, pdMS_TO_TICKS(40)) != pdTRUE) {
        return;  // no TE: send now
    }
    wait_until(D.scan_start + 400);
}

void sender(void *)
{
    for (;;) {
        xSemaphoreTake(D.job, portMAX_DELAY);
        xSemaphoreTake(D.link, portMAX_DELAY);  // a panel command being sent finishes first
        follow_scan();
        const rb_overlay_t *overlay = rb_overlay_front();  // the HUD layer for this whole frame
        const int64_t began = esp_timer_get_time();
        int inflight = 0, b = 0;
        for (int r = 0; r < RB_FRAME_H; r += ROWS) {
            if (inflight == 2) {
                xSemaphoreTake(D.chunk_done, portMAX_DELAY);  // the older transfer used this buffer
                --inflight;
            }
            const int rows = std::min(ROWS, RB_FRAME_H - r);
            double_rows(D.dma[b], D.src, r, rows, overlay);
            if (esp_lcd_panel_draw_bitmap(D.panel, 0, 2 * r, PW, 2 * (r + rows), D.dma[b]) == ESP_OK) {
                ++inflight;
            }
            b ^= 1;
        }
        while (inflight--) {
            xSemaphoreTake(D.chunk_done, pdMS_TO_TICKS(200));
        }
        const int64_t took = esp_timer_get_time() - began;
        taskENTER_CRITICAL(&D.stats_lock);
        ++D.sent;
        D.send_total += took;
        D.send_worst = std::max(D.send_worst, took);
        taskEXIT_CRITICAL(&D.stats_lock);
        xSemaphoreGive(D.link);
        D.busy = false;
        xSemaphoreGive(D.frame_done);
    }
}

// ---- the ESP-Iris screenshot: the frame last presented, doubled (480x480 RGB565) ----
// (Not the frame last sent: drawing straight into the PSRAM frames, with no room in internal RAM, the game draws into
// the frame last sent until the one going out is sent, so a capture copied a picture half drawn: the next one's sky
// over a view's top bar, the land over the truck and the truck not yet drawn, or only its wheels.)
esp_err_t shot_begin(const esp_iris_media_desc_t *, esp_iris_media_desc_t *actual, uint32_t *total, void *)
{
    if (!actual || !total) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!D.capture) {
        D.capture = static_cast<uint16_t *>(heap_caps_malloc(size_t(PW) * PH * 2, MALLOC_CAP_SPIRAM));
    }
    if (xSemaphoreTake(D.shot, pdMS_TO_TICKS(100)) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }
    const uint16_t *f = D.shown;
    if (!D.capture || !f) {
        xSemaphoreGive(D.shot);
        return ESP_ERR_NO_MEM;
    }
    const rb_overlay_t *o = rb_overlay_front();
    for (int y = 0; y < PH; ++y) {
        uint16_t *d = D.capture + size_t(y) * PW;
        panel_row(d, f + size_t(y >> 1) * RB_FRAME_W, y, o);
        for (int x = 0; x < PW; ++x) {
            d[x] = swap1(d[x]);  // (the panel's byte order back to native)
        }
    }
    xSemaphoreGive(D.shot);
    D.capture_ready = true;
    *actual = {};
    actual->width = PW;
    actual->height = PH;
    actual->stride = PW * 2;
    actual->format = ESP_IRIS_PIXEL_FORMAT_RGB565;
    *total = uint32_t(PW) * PH * 2;
    return ESP_OK;
}

esp_err_t shot_read(uint32_t offset, uint8_t *out, size_t capacity, size_t *out_size, void *)
{
    const size_t total = size_t(PW) * PH * 2;
    if (!out || !out_size || !capacity || !D.capture_ready || offset >= total) {
        return ESP_ERR_INVALID_STATE;
    }
    const size_t size = std::min<size_t>(capacity, total - offset);
    memcpy(out, reinterpret_cast<const uint8_t *>(D.capture) + offset, size);
    *out_size = size;
    return ESP_OK;
}

void shot_end(void *)
{
    D.capture_ready = false;
    heap_caps_free(D.capture);  // 460 KB of PSRAM, only while a screenshot is read
    D.capture = nullptr;
}
}  // namespace

esp_err_t rb_display_start(void)
{
    const bsp_display_config_t config = BSP_DISPLAY_DEFAULT_CONFIG();
    esp_err_t err = bsp_display_new(&config, &D.panel);
    esp_lcd_panel_io_handle_t io = bsp_display_get_panel_io();
    if (err != ESP_OK || !D.panel || !io) {
        ESP_LOGE(TAG, "panel unavailable: %s", esp_err_to_name(err));
        return err != ESP_OK ? err : ESP_ERR_INVALID_STATE;
    }
    esp_lcd_panel_disp_on_off(D.panel, true);
    for (auto &f : D.frame) {  // the frames the sender reads (PSRAM)
        f = static_cast<uint16_t *>(heap_caps_aligned_alloc(64, FRAME_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    }
    // The frame the game draws into, in internal RAM when there is room: every
    // fill and span hits SRAM instead of PSRAM line fills and write-backs (the
    // frame is bigger than the 64 KB data cache). One copy into a PSRAM frame at
    // present hands it to the sender.
    D.render = static_cast<uint16_t *>(heap_caps_aligned_alloc(64, FRAME_BYTES, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    if (D.render) {
        memset(D.render, 0, FRAME_BYTES);
    }
    for (auto &d : D.dma) {
        d = static_cast<uint8_t *>(heap_caps_aligned_alloc(64, CHUNK_BYTES, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL));
    }
    D.job = xSemaphoreCreateBinary();
    D.frame_done = xSemaphoreCreateBinary();
    D.chunk_done = xSemaphoreCreateCounting(4, 0);
    D.scan = xSemaphoreCreateBinary();
    D.link = xSemaphoreCreateMutex();
    D.shot = xSemaphoreCreateMutex();
    if (!D.frame[0] || !D.frame[1] || !D.dma[0] || !D.dma[1] || !D.job || !D.frame_done || !D.chunk_done || !D.scan || !D.link || !D.shot) {
        ESP_LOGE(TAG, "out of memory for the frames or the DMA chunks");
        return ESP_ERR_NO_MEM;
    }
    memset(D.frame[0], 0, FRAME_BYTES);
    memset(D.frame[1], 0, FRAME_BYTES);
    const esp_lcd_panel_io_callbacks_t cbs = {.on_color_trans_done = chunk_sent};
    esp_lcd_panel_io_register_event_callbacks(io, &cbs, nullptr);
    gpio_config_t te = {};
    te.pin_bit_mask = BIT64(BSP_LCD_TE);
    te.mode = GPIO_MODE_INPUT;
    te.intr_type = GPIO_INTR_ANYEDGE;
    gpio_config(&te);
    err = gpio_install_isr_service(0);
    if (err == ESP_OK || err == ESP_ERR_INVALID_STATE) {
        gpio_isr_handler_add(BSP_LCD_TE, te_isr, nullptr);
    }
    if (xTaskCreatePinnedToCore(sender, "rb_send", 4096, nullptr, 8, nullptr, 0) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    const esp_iris_screen_backend_t backend = {shot_begin, shot_read, shot_end, nullptr};
    if (esp_iris_screen_register(&backend) != ESP_OK) {
        ESP_LOGW(TAG, "screenshots unavailable");
    }
    ESP_LOGI(TAG, "panel up: 240x240 doubled, sent behind the TE scan; drawn in %s", D.render ? "internal RAM" : "PSRAM");
    return ESP_OK;
}

uint16_t *rb_display_back(void)
{
    return D.render ? D.render : D.frame[D.back];
}

void rb_display_present(void)
{
    const int64_t t0 = esp_timer_get_time();
    while (D.busy) {
        xSemaphoreTake(D.frame_done, pdMS_TO_TICKS(50));  // the frame before is still going out
    }
    const int64_t waited = esp_timer_get_time() - t0;
    taskENTER_CRITICAL(&D.stats_lock);
    D.wait_total += waited;
    taskEXIT_CRITICAL(&D.stats_lock);
    if (D.render) {  // drawn in internal RAM: into the PSRAM frame the sender is done with
        memcpy(D.frame[D.back], D.render, FRAME_BYTES);
    }
    xSemaphoreTake(D.shot, portMAX_DELAY);  // (a screenshot being copied out of the frame drawn into next: done first)
    D.src = D.shown = D.frame[D.back];
    D.back ^= 1;
    xSemaphoreGive(D.shot);
    D.busy = true;
    xSemaphoreGive(D.job);
}

void rb_display_take_stats(rb_display_stats_t *out)
{
    taskENTER_CRITICAL(&D.stats_lock);
    out->frames = D.sent;
    out->send_avg_us = D.sent ? uint32_t(D.send_total / D.sent) : 0;
    out->send_worst_us = uint32_t(D.send_worst);
    out->wait_avg_us = D.sent ? uint32_t(D.wait_total / D.sent) : 0;
    D.sent = 0, D.send_total = D.send_worst = D.wait_total = 0;
    taskEXIT_CRITICAL(&D.stats_lock);
    out->refresh_us = D.edges > 2 ? uint32_t(D.period_us) : 0;
}

void rb_display_brightness(int percent)
{
    if (D.link && xSemaphoreTake(D.link, pdMS_TO_TICKS(250)) == pdTRUE) {
        bsp_display_brightness_set(percent);
        xSemaphoreGive(D.link);
    }
}
