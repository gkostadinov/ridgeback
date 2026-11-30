// SPDX-License-Identifier: Apache-2.0
// The HUD's layer at the panel's own resolution (480 x 480): colour and
// coverage per pixel, blended over the doubled game frame as it is sent
// (app_rb_display). Drawn by one task into the back layer; rb_overlay_swap()
// hands it to the sender, which reads the front one. See README.md.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RB_OVERLAY_W 480
#define RB_OVERLAY_H 480

#define RB_OVERLAY_BLOCK 32  // the sender blends only the 32-pixel blocks of a row that hold anything

typedef struct {
    uint16_t *color;   // RB_OVERLAY_W x RB_OVERLAY_H, RGB565
    uint8_t *alpha;    // coverage, 0 (game shows) .. 255 (overlay shows)
    uint16_t *blocks;  // per row: a bit for each RB_OVERLAY_BLOCK pixels that hold anything
    uint8_t *shade;    // per row: the game's brightness under the layer, 0..32 (32: as drawn)
} rb_overlay_t;

esp_err_t rb_overlay_init(void);
// The layer to draw into (cleared by rb_overlay_clear); the drawing task's own.
rb_overlay_t *rb_overlay_back(void);
void rb_overlay_clear(void);
// The back layer goes to the sender from its next frame; the old front becomes
// the back (the sender is done with it once rb_display_present returns).
void rb_overlay_swap(void);
// The sender's: the layer for the frame it starts now (or NULL: none).
const rb_overlay_t *rb_overlay_front(void);

#ifdef __cplusplus
}
#endif
