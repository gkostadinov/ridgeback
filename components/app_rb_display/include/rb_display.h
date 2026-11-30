// SPDX-License-Identifier: Apache-2.0
// The panel, owned by this component: a 240x240 RGB565 frame shown doubled on
// the 480x480 CO5300, tear-free (each frame goes out just behind the panel's
// scan, which its TE pin marks), with scanlines (odd panel rows dimmed).
// See README.md for ownership and timing.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RB_FRAME_W 240
#define RB_FRAME_H 240

// Brings up the panel (no LVGL) and the sender task (core 0). Call once, after
// ESP-Iris has started. Registers the ESP-Iris screenshot backend.
esp_err_t rb_display_start(void);

// The frame to draw the next picture into (RB_FRAME_W x RB_FRAME_H, native
// RGB565). It is not on the glass and not being sent; it stays the caller's
// until rb_display_present().
uint16_t *rb_display_back(void);

// Hands the back frame to the sender and returns at once if the frame before it
// has gone out; otherwise waits for that first (at most one frame is queued).
// The other frame becomes the back frame.
void rb_display_present(void);

// Since the last call: frames sent, their average and worst send time (us), and
// the panel's refresh period (us, 0 without TE).
typedef struct {
    uint32_t frames;
    uint32_t send_avg_us, send_worst_us, wait_avg_us;
    uint32_t refresh_us;
} rb_display_stats_t;
void rb_display_take_stats(rb_display_stats_t *out);

// The panel's brightness, 0..100 (waits for a frame going out).
void rb_display_brightness(int percent);

#ifdef __cplusplus
}
#endif
