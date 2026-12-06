// SPDX-License-Identifier: Apache-2.0
// The fingers on the glass and the board's motion, read by this component's
// task (100 Hz). Readers get a snapshot. See README.md.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int n;               // fingers down, 0..2
    int16_t x[2], y[2];  // panel pixels, 0..479 (rotation 0)
} rb_touch_t;

typedef struct {
    bool ok;             // the IMU answered
    float accel[3];      // g, the sensor's axes
    float gyro[3];       // degrees per second
} rb_motion_t;

// Starts the touch panel, the IMU and the reading task; registers the scripted
// touch RPC (0x4744/48: keyframes of 11 bytes, as Glimdock's). Call once.
esp_err_t rb_input_start(void);
// The fingers now, for one reader (the game): a press that came and went since
// its last read is given to it down, then lifted on the read after.
void rb_input_touch(rb_touch_t *out);
// Polls since the last call that the panel answered with no usable report (the
// fingers were kept as they were), for the log.
uint32_t rb_input_skipped(void);
// Resting (the game asleep): the touch panel and the IMU read 20 times a second instead of 100 (a touch still wakes it
// at once; the core idles the rest).
void rb_input_rest(bool rest);
void rb_input_motion(rb_motion_t *out);
// The Joystick module (either slot), when one is fitted (false: none): its stick, -1..1 (x right, y up: forward; 0
// within its dead zone), and its five keys (B, then 1 to 4). It learns its stick each time it is fitted: stage 0,
// circle the stick round its edge; 1, let it go to its middle; 2, ready (x and y are 0 until then). clash: one in the
// left slot left alone, the Interaction module in the right needing the same ADC (swapped round, both work).
#define RB_STICK_KEYS 5
typedef struct {
    bool fitted;
    int stage;
    float x, y;
    bool keys[RB_STICK_KEYS];
    bool clash;
} rb_stick_t;
bool rb_input_stick(rb_stick_t *out);
// The AI key (the board's own, beside the screen): its clicks since the last call (a click: pressed and let go, not
// held; the game pauses and resumes by it).
int rb_input_key_clicks(void);
// The Interaction module's two buttons (the game's pedals), when one is fitted
// in either slot: false when none is.
bool rb_input_buttons(bool *left, bool *right);
// The Interaction module's room sensors: the light (ADC counts up from dark, unfiltered: a lit room reads a few
// dozen, full sun a couple of thousand; not lux) and when its motion sensor last saw someone move (esp_timer
// microseconds; 0: not yet). False when no module is fitted.
bool rb_input_room(int *light, int64_t *moved_at);
// The Interaction module's four spare LEDs, the strip up its side (the bottom one first): 0xRRGGBB each (0: off),
// shown until changed. The LEDs under its keys stay the keys'.
void rb_input_lights(const uint32_t rgb[4]);
// The colours the LEDs under its keys light while each is held (0xRRGGBB; 0: their own, the brake red and the
// throttle amber). A key lights the moment it goes down, in the colour last given.
void rb_input_key_lights(uint32_t left, uint32_t right);
// The vibration motor, unless the game's level is off: a pattern played (a weightier
// one cuts in on a lighter one, not the other way), over a rumble the caller holds (0..1; it dies away 250 ms after it
// was last given).
typedef enum {
    RB_HAPTIC_TAP,      // a light tick: a button, a row, a pickup
    RB_HAPTIC_SPLASH,   // into water
    RB_HAPTIC_THUNDER,  // a storm's thunder, rolling
    RB_HAPTIC_WARN,     // running low: two short
    RB_HAPTIC_CLUNK,    // metal on metal: a hook on, a winch let go, a stake driven
    RB_HAPTIC_FIND,     // a place found, a treasure, a level
    RB_HAPTIC_CHEER,    // a trail run, a big step
    RB_HAPTIC_THUD,     // a hard landing (played as hard as it was: rb_input_haptic_strength())
    RB_HAPTIC_KNOCK,    // a hit: the heaviest blow
    RB_HAPTIC_OVER,     // the end
} rb_haptic_t;
void rb_input_haptic_play(rb_haptic_t pattern);
// A pattern at a strength, 0..1 of its own (each step from where the motor first turns, ~28 %, up to its own).
void rb_input_haptic_strength(rb_haptic_t pattern, float strength);
void rb_input_rumble(float level);
// How strong the motor is, the game's setting: 0 off (nothing plays, no rumble), 1 light (the patterns and the rumble
// as they come: the default), 2 full (each a third stronger, up to the motor's 100 %; the rumble up to 100 % too).
// Any time, before rb_input_start() too.
void rb_input_haptic_level(int level);
// A buzz (strong: a knock, else a tick).
void rb_input_haptic(bool strong);
// A developer's command from the RPC 0x4744/49 (two bytes: op, arg), for the game's debug(); true once per
// command (then it is cleared). One at a time: one sent while another waits is refused (the RPC answers
// ESP_ERR_INVALID_STATE), so take it each frame.
bool rb_input_dev(int *op, int *arg);

#ifdef __cplusplus
}
#endif
