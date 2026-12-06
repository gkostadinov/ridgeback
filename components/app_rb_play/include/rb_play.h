// SPDX-License-Identifier: Apache-2.0
// The game on the board: Ridgeback's loop (core 1), its title screen, pause,
// HUD and menus, and the controls (tilt, two thumbs, drags, taps). Saves and
// settings are written by the caller's task (a flash write needs an internal
// stack): rb_play hands them over through the callbacks. See README.md.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

// Drivers: each their own expedition (saved apart), for more than one person playing on the board.
#define RB_DRIVERS 4
#define RB_SAVE_CAP 2048       // a save as this build writes it
#define RB_SAVE_READ_CAP 4096  // and as the app reads one: a later build's longer save is still read (never taken for none)
#define RB_BOARD_CAP 10240     // the trail board (games::RIDGEBACK_BOARD_CAP, rounded up)
#define RB_BOARD_MOST 9331     // and the longest this build's game makes it (games::RIDGEBACK_BOARD_CAP)
// A driver's photo for their badge (taken with the camera module): RB_PHOTO_SIDE square, RGB565 in native byte order.
#define RB_PHOTO_SIDE 40
#define RB_PHOTO_BYTES (RB_PHOTO_SIDE * RB_PHOTO_SIDE * 2)

typedef struct {
    bool tilt, flip, sound;  // the player's switches
    bool pedals;             // with the Interaction module: only its buttons drive and brake (tilt steers only)
    bool room;               // with the Interaction module: its light sets the panel's brightness, its motion sensor wakes the title
    bool speed;              // the truck's speed over the minimap (games::Input::show_speed; off at first)
    uint8_t volume;          // the sound's volume, 0..100 (Glimdock's until the player sets it)
    uint8_t driver;          // the driver playing, 0..RB_DRIVERS-1: whose expedition Play goes on with
    uint8_t camera;          // how the camera's view is turned (rb_camera.h: quarter turns | mirrors); 0xFF: as its sensor sits
    uint32_t best;           // the best score kept
    uint8_t level[RB_DRIVERS];  // each driver's level: 0 Easy, 1 Normal, 2 Hard (games::Input::level)
    char news[RB_DRIVERS][48];  // a line for each driver's title, said once there ("Hawk beat your time on Red Steps"); "": none
    // Each driver's own controls (RB_CTL_* bits; 0: none kept yet, they take the ones in use): the driving one's are
    // tilt, flip, pedals and right_thumb.
    uint8_t controls[RB_DRIVERS];
    bool right_thumb;        // two thumbs: the right one steers, the left drives (else the other way round)
    uint8_t haptics;         // the vibration motor: 0 off, 1 light, 2 full (rb_input_haptic_level)
    bool music;              // the music (rb_audio_music; off: the engine, the land and the effects play on)
    uint8_t bright;          // the panel: 0 auto (Glimdock's, dimmed in a dark room by the room sensors), 1..4 a fixed level
} rb_prefs_t;
#define RB_CTL_TILT 1
#define RB_CTL_FLIP 2
#define RB_CTL_PEDALS 4
#define RB_CTL_RIGHT 8   // (the right thumb steers)
#define RB_CTL_KEPT 0x80  // (kept: the bits are theirs)

// What app_main's flash writes came to (rb_play_written): a save, the trail board, a save set aside, a driver's last
// expedition kept, another build's save kept aside as it was loaded, the settings (and a badge photo:
// rb_play_photo_written).
typedef enum { RB_WRITE_SAVE, RB_WRITE_BOARD, RB_WRITE_ASIDE, RB_WRITE_LAST, RB_WRITE_COPY, RB_WRITE_PREFS, RB_WRITES } rb_write_t;

typedef struct {
    const uint8_t *save[RB_DRIVERS];  // each driver's saved expedition (the first's: NVS games/save9), or NULL
    int save_len[RB_DRIVERS];
    bool save_big[RB_DRIVERS];        // one there that wouldn't read (past RB_SAVE_READ_CAP: a later build's): kept as it is
    const uint8_t *last[RB_DRIVERS];  // each driver's last expedition (kept when they ended it for a new one), or NULL
    int last_len[RB_DRIVERS];
    const uint16_t *photo[RB_DRIVERS];  // each driver's badge photo (RB_PHOTO_BYTES), or NULL
    rb_prefs_t prefs;
    int volume;           // the volume the speaker started at, 0..100 (as prefs.volume)
    const uint8_t *board;  // the trail board the drivers share (their best times, the leader's ghost), or NULL
    int board_len;
    bool board_locked;     // one there this build can't keep whole (past RB_BOARD_CAP, another build's kind): kept as it is
    // Called from the game task; copy what you need and return at once.
    void (*want_save)(int driver, const uint8_t *data, int len);
    // the settings (answered by rb_play_written(RB_WRITE_PREFS, ...); not written, tried again with each save until
    // they are)
    void (*want_prefs)(const rb_prefs_t *prefs);
    // a new badge photo (RB_PHOTO_BYTES), or NULL: removed. Answered by rb_play_photo_written; one not kept is tried
    // again after each save until it is (one refused for room, once more room is free).
    void (*want_photo)(int driver, const uint16_t *photo);
    void (*want_back)(void);  // the player asked to leave (to Vibe Mode)
    void (*want_board)(const uint8_t *data, int len);  // the trail board changed (at most RB_BOARD_CAP)
    // The driver's save, one this build can't read (a newer build's, or damaged): copy it aside, as it is in flash,
    // before a new expedition is saved in its place. Answered by rb_play_written(RB_WRITE_ASIDE, ...).
    void (*want_aside)(int driver);
    // The driver's save as it was loaded, another build's: kept aside all the same before this build first writes over
    // it (so a bad upgrade can be undone), unless the copy aside there now is one this build can't read. Answered by
    // rb_play_written(RB_WRITE_COPY, ...); one not kept is tried again before each save until it is.
    void (*want_copy)(int driver, const uint8_t *data, int len);
    void (*want_last)(int driver, const uint8_t *data, int len);  // keep this as the driver's last expedition (NULL: none)
    // Test mode ended (the game's debug 51): read what is kept again, as for rb_play_start, and give it to
    // rb_play_reload once the writes asked for before the test began are done (one that didn't go through: as it
    // waits to be tried again).
    void (*want_reload)(void);
} rb_play_config_t;

// The game's task begun. The saves and last expeditions given are copied: they may be freed once it returns.
esp_err_t rb_play_start(const rb_play_config_t *config);
// Test mode (the game's debug 50, until debug 51 or a restart): the board tested without touching anyone's save.
// Nothing is written meanwhile: the want_ callbacks drop what is asked for (never queued). Its number, each test its
// own (0: off); from any task.
uint32_t rb_play_testing(void);
// Test mode's end (want_reload): what is kept, read again (only the data fields, copied: they may be freed once it
// returns); the game goes on from it, made anew, and test mode is off. NULL: it couldn't be read (test mode stays on).
void rb_play_reload(const rb_play_config_t *kept);
// After each of app_main's writes: what it came to (ESP_OK, or why not; ESP_ERR_NVS_NOT_ENOUGH_SPACE: the storage is
// full, or too full to spare the room). A save, the board, a last expedition, a copy aside or the settings not
// written is said on the pause card until one goes through.
void rb_play_written(rb_write_t what, esp_err_t err);
// And a driver's badge photo, kept or removed (as rb_play_written): one not kept is said for that driver only (the
// title's ribbon while they are chosen, their photo card, the pause card while they drive) until one of theirs is.
void rb_play_photo_written(int driver, esp_err_t err);
// What a kept save is to this build (games::ridgeback_save_state): none, one it goes on with, a newer build's, one it
// can't read. For main.c: a save this build can't read is never written over before it is copied aside.
typedef enum { RB_SAVE_NONE, RB_SAVE_READABLE, RB_SAVE_NEWER, RB_SAVE_DAMAGED } rb_save_state_t;
int rb_play_save_state(const uint8_t *save, int len);
// And a kept trail board (games::ridgeback_board_state): one this build can't keep whole is never written over.
int rb_play_board_state(const uint8_t *board, int len);

#ifdef __cplusplus
}
#endif
