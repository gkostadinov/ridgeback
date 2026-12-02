// SPDX-License-Identifier: Apache-2.0
// The camera module (the left slot), open only while a card wants it: a task
// takes its frames and the PPA makes each a small square picture (the middle
// of the sensor, turned and mirrored as asked) for the game to show and take
// from. See README.md.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

// The picture: RB_CAMERA_SIDE x RB_CAMERA_SIDE, RGB565 in native byte order
// (as the game's frame), from the middle 640 x 640 of the sensor.
#define RB_CAMERA_SIDE 120

// How the picture is turned: quarter turns (0..3, as the PPA turns: anticlockwise) and mirrors.
#define RB_CAMERA_TURN 3
#define RB_CAMERA_MIRROR_X 4
#define RB_CAMERA_MIRROR_Y 8

typedef enum {
    RB_CAMERA_OFF,       // not asked for (closed)
    RB_CAMERA_STARTING,  // asked for: opening
    RB_CAMERA_ON,        // pictures coming
    RB_CAMERA_NONE,      // asked for, but there is no camera module in the left slot
    RB_CAMERA_FAILED,    // there is one, but it didn't start
} rb_camera_state_t;

// Starts the camera's task (idle until asked). Call once.
esp_err_t rb_camera_start(void);
// Whether a camera module sits in the left slot (its board's descriptor says so; looked at every few seconds).
bool rb_camera_fitted(void);
// Open it (in the background: the state says when pictures come), or close it.
void rb_camera_open(bool on);
rb_camera_state_t rb_camera_state(void);
// How the pictures are turned from now (RB_CAMERA_TURN bits | mirrors), and the way that shows the module's sensor
// upright as it is usually fitted (known once it has opened; Glimdock's choice for it).
void rb_camera_orient(uint8_t orient);
uint8_t rb_camera_upright(void);
// The newest picture, copied to out (RB_CAMERA_SIDE squared), if it is newer than *seq (then *seq is its number).
bool rb_camera_picture(uint16_t *out, uint32_t *seq);

#ifdef __cplusplus
}
#endif
