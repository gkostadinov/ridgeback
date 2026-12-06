// SPDX-License-Identifier: Apache-2.0
// A Bluetooth LE game controller (HID gamepad or joystick): found, paired and
// read by this component (NimBLE and ESP-IDF's HID host). Readers get a
// snapshot. See README.md.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

// Buttons, in the order the controller numbers them (its first four face
// buttons, shoulders, select, start), and the d-pad.
enum {
    RB_PAD_B1 = 1 << 0, RB_PAD_B2 = 1 << 1, RB_PAD_B3 = 1 << 2, RB_PAD_B4 = 1 << 3,
    RB_PAD_L1 = 1 << 4, RB_PAD_R1 = 1 << 5, RB_PAD_SELECT = 1 << 6, RB_PAD_START = 1 << 7,
    RB_PAD_UP = 1 << 8, RB_PAD_DOWN = 1 << 9, RB_PAD_LEFT = 1 << 10, RB_PAD_RIGHT = 1 << 11,
};

typedef struct {
    bool connected;
    float lx, ly, rx, ry;  // sticks, -1..1 (y up is negative, as the controller reports)
    float lt, rt;          // triggers, 0..1
    bool triggers;         // the controller has analogue triggers
    uint32_t buttons;      // RB_PAD_*
    char name[32];
} rb_pad_t;

// Starts Bluetooth LE and the search: while no controller is connected it
// looks for one now and then (one in pairing mode, or one paired before) and
// connects to the nearest. Call once, after nvs_flash_init().
esp_err_t rb_pad_start(void);
void rb_pad_read(rb_pad_t *out);
// Bonds kept as controllers pair (NimBLE writes them to NVS), as at start; or not (false: the app's test mode, when
// nothing is written): a controller paired meanwhile works while it stays connected, then pairs again. Any task.
void rb_pad_keep_bonds(bool keep);

#ifdef __cplusplus
}
#endif
