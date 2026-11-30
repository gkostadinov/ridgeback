// SPDX-License-Identifier: Apache-2.0
// See rb_overlay.h. Two layers in PSRAM (colour 460 KB, coverage 230 KB each).
#include "rb_overlay.h"

#include <string.h>

#include <atomic>

#include "esp_heap_caps.h"

namespace {
constexpr size_t N = size_t(RB_OVERLAY_W) * RB_OVERLAY_H;
rb_overlay_t layer[2];
std::atomic<int> front{-1};  // the sender's (-1: nothing yet)
int back = 0;
}  // namespace

esp_err_t rb_overlay_init(void)
{
    for (rb_overlay_t &l : layer) {
        l.color = static_cast<uint16_t *>(heap_caps_malloc(N * 2, MALLOC_CAP_SPIRAM));
        l.alpha = static_cast<uint8_t *>(heap_caps_calloc(N, 1, MALLOC_CAP_SPIRAM));
        l.blocks = static_cast<uint16_t *>(heap_caps_calloc(RB_OVERLAY_H, sizeof(uint16_t), MALLOC_CAP_INTERNAL));
        l.shade = static_cast<uint8_t *>(heap_caps_malloc(RB_OVERLAY_H, MALLOC_CAP_INTERNAL));
        if (!l.color || !l.alpha || !l.blocks || !l.shade) {
            return ESP_ERR_NO_MEM;
        }
        memset(l.shade, 32, RB_OVERLAY_H);
    }
    return ESP_OK;
}

rb_overlay_t *rb_overlay_back(void)
{
    return &layer[back];
}

void rb_overlay_clear(void)
{
    rb_overlay_t &l = layer[back];
    for (int y = 0; y < RB_OVERLAY_H; ++y) {
        if (l.blocks[y]) {
            memset(l.alpha + size_t(y) * RB_OVERLAY_W, 0, RB_OVERLAY_W);
            l.blocks[y] = 0;
        }
    }
    memset(l.shade, 32, RB_OVERLAY_H);
}

void rb_overlay_swap(void)
{
    front.store(back);
    back ^= 1;
}

const rb_overlay_t *rb_overlay_front(void)
{
    const int f = front.load();
    return f < 0 ? nullptr : &layer[f];
}
