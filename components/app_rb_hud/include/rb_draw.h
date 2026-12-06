// SPDX-License-Identifier: Apache-2.0
// Drawing on the HUD layer: filled and rounded rectangles, circles, text in
// the baked Inter font (UTF-8; ASCII and a few marks). Colours are 0xRRGGBB;
// alpha 0..255. Coordinates are panel pixels.
#pragma once

#include <stdint.h>

#include "rb_overlay.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { RB_TEXT_13, RB_TEXT_16, RB_TEXT_20, RB_TEXT_28, RB_TEXT_44, RB_TEXT_SIZES } rb_text_size_t;
typedef enum { RB_ALIGN_LEFT, RB_ALIGN_CENTER, RB_ALIGN_RIGHT } rb_align_t;

void rb_fill_round(rb_overlay_t *o, int x, int y, int w, int h, int r, uint32_t rgb, int alpha);
void rb_fill_circle(rb_overlay_t *o, int cx, int cy, int r, uint32_t rgb, int alpha);
// Pixel art: n_rows strings of characters ('#' in rgb, '+' in rgb2, anything else clear), each a scale x scale square.
void rb_bitmap(rb_overlay_t *o, int x, int y, int scale, const char *const *rows, int n_rows, uint32_t rgb, uint32_t rgb2, int alpha);
// The same in many colours: a character found in keys is drawn in colours[its index]; any other is clear.
void rb_bitmap_pal(rb_overlay_t *o, int x, int y, int scale, const char *const *rows, int n_rows, const char *keys, const uint32_t *colours, int alpha);
// The game darkened in a band, from dark_top to dark_bottom (0..255) down its
// height: shade under words. Applied as the rows are sent, almost free.
void rb_fill_fade(rb_overlay_t *o, int y, int h, int dark_top, int dark_bottom);
// Text in the box x..x+w (aligned there), top at y. Returns the lines drawn
// (wrap: break at spaces to fit w, at most max_lines; the last is cut with an
// ellipsis). With o null nothing is drawn: the lines it would take.
int rb_text(rb_overlay_t *o, rb_text_size_t size, int x, int y, int w, rb_align_t align, uint32_t rgb, int alpha, int wrap,
            int max_lines, const char *utf8);
int rb_text_width(rb_text_size_t size, const char *utf8);
int rb_text_height(rb_text_size_t size);

#ifdef __cplusplus
}
#endif
