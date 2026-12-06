// SPDX-License-Identifier: Apache-2.0
// See rb_play.h. One task (core 1) owns the game, the HUD layer's back buffer
// and the controls' state; it reads input snapshots and presents frames.
#include "rb_play.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include <algorithm>
#include <atomic>
#include <memory>

#include "bsp/esp_mosaico.h"
#include "bsp/power.h"
#include "driver/i2c_master.h"
#include "driver/temperature_sensor.h"
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "nvs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "game_ridgeback.h"
#include "games_common.h"
#include "games_engine.h"
#include "rb_audio.h"
#include "rb_camera.h"
#include "rb_display.h"
#include "rb_draw.h"
#include "rb_icons.h"
#include "rb_input.h"
#include "rb_pad.h"
#include "rb_settings_note.h"

namespace {
const char *TAG = "rb_play";

// ---- look and layout (panel pixels, 480 x 480) --------------------------------------------------
// A field kit's look: ink on canvas in a leather frame, rust for what to press, moss for what is on, brass for Marks.
constexpr uint32_t INK = 0x2A2017, INK2 = 0x6B5944, INK3 = 0xA08A6A, PAPER = 0xEBDFC2, PAPER_D = 0xD3C197, PAPER_L = 0xF7F0DE,
                   PAPER_E = 0xB9A67C, PAPER_OFF = 0xE2D4B0, LEATHER = 0x4A3322, LEATHER_L = 0x6E4C30, LEATHER_D = 0x2C1D12, RUST = 0xC4622D,
                   RUST_D = 0x7E3A17, RUST_L = 0xF0C9A0, MOSS = 0x5F7F35, MOSS_D = 0x3B5220, MOSS_L = 0xB8D08A, BRASS = 0xE0AC48,
                   BRASS_D = 0x9A6E22, CREAM = 0xF7F0E0, CREAM2 = 0xCDBB98, BLACK = 0x000000;
constexpr uint32_t TEXT = 0xF4F1EA, HI = 0xF2E2A8;  // (a view seen bare: its words on the black bars)
constexpr int PW = 480, PH = 480;
constexpr int BTN_Y = 414, BTN_H = 46, BTN_GAP = 8;
constexpr int PAUSE_R = 22;
// The panel's rounded corners (Glimdock's setting, NVS mshell/radius; 80 px unless changed) clip what sits close to
// them, so the pieces there are laid out at start (corner_layout): the gauges' plaque in from the top left, the pause
// button in from the top right, the card's corners rounded with the panel's, the switches along the bottom narrower.
int corner_r = 80;
int BTN_W = 104;
int PAUSE_X = 446, PAUSE_Y = 40;
int PLAQUE_X = 8;
constexpr int PLAQUE_Y = 14, GAUGE_W = 98;  // (the gauges' plaque: its top, and each gauge's bar)
int CARD_R = 20;
// a card: its leather, the canvas page inside, a rust band across the top (the title; the way out at its right end)
constexpr int CARD_X = 18, CARD_Y = 12, CARD_W = 444, CARD_H = 456, HEAD_H = 46, CLOSE_W = 150;
constexpr int ROW_X = 36, ROW_W = 408, ROW_Y0 = 124, ROW_H = 50, ROW_GAP = 5;  // (the sixth row ends at 449)
constexpr int NOTE_Y = 78;             // the status line, and a message in its place (clear of the view's middle)
// the title: the driver (a tap: the drivers' card), Play, Settings (a tap: the settings' card)
constexpr int DRV_X = 60, DRV_Y = 200, DRV_W = 360, DRV_H = 54;
constexpr int PLAY_X = 150, PLAY_Y = 274, PLAY_W = 180, PLAY_H = 52;
constexpr int SET_X = 165, SET_Y = 344, SET_W = 150, SET_H = 42;
// the title's two cards: the drivers, one a row; the settings, a switch a row and the volume
constexpr int TC_X = 40, TC_Y = 50, TC_W = 400, TC_H = 386, TC_ROW0 = TC_Y + 7 + HEAD_H + 12, TC_ROW_H = 44, TC_DRV_H = 56;
constexpr int TOG_H = 34;
// under the drivers: the driving one's last expedition (kept as they ended it for a new one), a line and Bring back
constexpr int BACK_LINE_Y = TC_ROW0 + RB_DRIVERS * (TC_DRV_H + 6) + 6, BACK_X = TC_X + 30, BACK_Y = BACK_LINE_Y + 20, BACK_W = TC_W - 60, BACK_H = 30;
constexpr int64_t CONFIRM_US = 5000000;  // Bring back: a second tap within this (as the game's dear rows)
// a save copied aside: app_main's answer within this, else Play tries again (its writes begin only once the install is
// accepted, up to ~22 s after start: a copy asked for sooner waits that long)
constexpr int64_t ASIDE_WAIT_US = 30000000;
constexpr int VOL_X = 124, VOL_H = 34, VOL_TITLE_Y = TC_ROW0 + 6 * TC_ROW_H + 6, VOL_PAUSE_Y = 352;  // the volume row: its name, -, ten steps, +
constexpr int TOP_BAND = 130;          // with two thumbs: above, a drag looks and a tap is the action
constexpr float LOOK_REACH = 150;      // px of drag to look right round
constexpr float THUMB_REACH = 60;      // px of thumb travel for full steering or pedal
constexpr float TILT_FULL = 0.5f;      // radians of tilt for full steering (~29 degrees)
constexpr int64_t TAP_US = 260000;     // a tap: up within this, moved under TAP_MOVE
constexpr int64_t CARD_BOUNCE = 120000;  // a card's taps count from this long after it last changed (a finger's bounce)...
constexpr int64_t CARD_GUARD = 500000;   // ...but the same spot tapped again only after this (a double tap: no second buy)
constexpr int TAP_MOVE = 18;
constexpr float COUNTDOWN = 1.8f;      // the getting-ready count, s (the tilt levels as the board is held)
// A board set down mid-drive, tilt steering (flat reads as up to full pedal): still for SET_DOWN_S with no touch, button
// or stick, its tilt asking the truck to drive or the truck stopped, the game pauses (and the pause card lets the board
// sleep). Still: gravity's direction within STILL_DEG of where it pointed as the stillness began, and the gyro's turn
// under STILL_DPS (from its own offset, learned only while still: a gyro lying still reads a little turn), both
// averaged over STILL_AVG s so a buzz from the motor or the speaker doesn't count. Desk-still only: a hand's sway and
// drift are well past these. The log's stillness line (every STILL_LOG_US while playing) is what to set them by.
constexpr float STILL_AVG = 0.4f, STILL_DEG = 0.25f, STILL_DPS = 0.5f, STILL_LEARN = 3;  // (s of the offset learned)
constexpr float SET_DOWN_S = 2.5f, STOPPED_MS = 0.3f;
constexpr float SET_DOWN_WAIT_S = 60;  // a card, the map or a summit's view up (the world waits, or a view to look at)
constexpr float LIFT_DEG = 6;          // Resume with the board lying still waits for it lifted: this far from how it lay
constexpr int64_t STILL_LOG_US = 3000000;
constexpr uint8_t DEFAULT_IMU_MAP = 8; // Glimdock's mapping of the IMU's axes to the screen's (NVS mshell/imumap)
constexpr int MINI_CX_FRAME = 31, MINI_CY_FRAME = 179;  // Ridgeback's minimap, in the frame's pixels (a tap there opens its map)
constexpr int COMPASS_X_FRAME = 120, COMPASS_Y_FRAME = 78;  // and its compass (a tap there turns the view back behind the truck)

// The settings card, two pages of six rows: the driving one's own controls (each driver keeps theirs) and the way to
// the second, the board's own; under them the volume, or (the second) Vibe Mode, the version and the battery.
constexpr int SET_ROWS = 6;
enum { SET_TILT, SET_FLIP, SET_PEDALS, SET_THUMB, SET_MORE, SET_NOTE };               // the first page's rows
enum { SET_SOUND, SET_MUSIC, SET_HAPTICS, SET_BRIGHT, SET_SPEED, SET_ROOM };         // the second's
const char *const SET_NAMES[2][SET_ROWS] = {{"Tilt", "Flip", "Pedals", "Steering", "More settings", ""},
    {"Sound", "Music", "Vibration", "Brightness", "Speed", "Room sensors"}
};
const char *const SET_WHAT[2][SET_ROWS] = {
    {
        "Steer and drive by tilting the board", "Tip the other way to drive forward", "The module's buttons drive and brake",
        "Two thumbs: which one steers", "Sound, vibration, screen, Vibe Mode", ""
    },
    {
        "The engine, the land and the music", "The tunes (not the engine or the land)", "The motor's knocks and rumble",
        "Auto follows the room's light", "The truck's speed over the minimap", "Dims in the dark, wakes as you near"
    }
};
const char *const SET_ALONE = "With the Interaction module";  // (Pedals and the room sensors, none fitted)
const char *const HAPTIC_NAMES[3] = {"Off", "Light", "Full"};
const char *const BRIGHT_NAMES[5] = {"Auto", "25%", "50%", "75%", "100%"};
constexpr int BRIGHT_LEVELS[5] = {0, 25, 50, 75, 100};  // (the panel's brightness, per cent; 0: auto)
constexpr int PILL_W = 84, PILL_H = 28;
constexpr int VIBE_X = TC_X + 24, VIBE_W = RB_VIBE_W;  // the second page's Vibe Mode button (in the volume's place)
static_assert(VOL_H == RB_VIBE_H, "the Vibe Mode button's height (rb_settings_note.h: the host check measures its words)");
// The battery (its gauge's charge): low, the title and the pause card say so; nearly empty while playing, the game is
// saved and paused (once, until it is charged) before the board gives out.
constexpr int BAT_LOW = 15, BAT_EMPTY = 5;
// Asleep: the title or the pause card left alone this long goes dark (no game drawn, the panel dim), until a touch, a
// button or (the room sensors on) someone moving near the board wakes it.
constexpr int64_t SLEEP_US = 180000000;
// The board's heat: the chip's own thermometer, read every two seconds. Warm, the game eases off to 20 frames a second;
// hot, to 15; back up a step once it has cooled a few degrees below. The cores rest between frames and the board
// settles, instead of climbing on (a long drive took it to 74 C) to where it would have to stop.
constexpr float WARM_C = 70, HOT_C = 73, EASED_C = 4;  // (eased: how far under its mark a step goes back)
// The battery counts too: a lithium cell wants to stay under about 45 C, so its marks sit 20 C under the chip's (warm
// at 50, hot at 53). Past BAT_ALARM_C the title and the pause card say the board itself is too hot (its spot, the sun,
// a charger: the game alone never takes it there).
constexpr float BAT_OFFSET_C = 20, BAT_ALARM_C = 55;
constexpr int64_t HEAT_LOOK_US = 2000000;
constexpr int64_t HEAT_FRAME_US[3] = {0, 50000, 66667};  // a frame's shortest time: cool, warm, hot
// the drivers: each a name and a colour, and an expedition of their own
const char *const DRIVER_NAMES[RB_DRIVERS] = RB_DRIVER_NAMES;  // (rb_settings_note.h: the host check measures the note with them)
constexpr uint32_t DRIVER_COLOURS[RB_DRIVERS] = {RUST, 0x4F7FA8, MOSS, BRASS_D};
static_assert(RB_BOARD_CAP >= games::RIDGEBACK_BOARD_CAP && RB_BOARD_MOST == games::RIDGEBACK_BOARD_CAP, "the trail board's room");
static_assert(int(RB_SAVE_NEWER) == games::RIDGEBACK_SAVE_NEWER && int(RB_SAVE_DAMAGED) == games::RIDGEBACK_SAVE_DAMAGED, "a save's states");

// Today as days since 1970 (UTC), once the network has set the clock (the game's trail of the day); 0 before.
uint32_t today()
{
    const time_t now = time(nullptr);
    return now > 1700000000 ? uint32_t(now / 86400) : 0;
}
enum TitleCard { TC_NONE, TC_DRIVERS, TC_SETTINGS, TC_PHOTO, TC_LEVEL };
// a driver's level (games::Input::level): its name and its pill's colours on the drivers card
const char *const LEVEL_NAMES[3] = {"Easy", "Normal", "Hard"};
constexpr uint32_t LEVEL_FILL[3] = {MOSS, PAPER_D, RUST}, LEVEL_EDGE[3] = {MOSS_D, PAPER_E, RUST_D};
constexpr int LEVEL_W = 66;
// a new driver's first Play asks their level: a row each, what it means beside its pill
constexpr int LV_ROW0 = TC_ROW0 + 42, LV_ROW_H = 82;
const char *const LEVEL_WHAT[3] = {"No damage, tows at half price; stuck, low range goes in by itself. The compass keeps to the trails.",
                                   "Knocks need mending; fuel, tows and repairs at their price.",
                                   "Dearer fuel and repairs, harder knocks, and half the slate."
                                  };
enum Busy { BUSY_NONE, BUSY_TITLE, BUSY_PLAY };  // a slow change asked for: the title (its land made), an expedition (made, loaded)
// The camera's cards (a driver's photo, the paint shop's scan): its view in a disc, the buttons under it, and the scan's
// colour in a disc of its own (panel pixels).
constexpr int CAM_CX = 240, CAM_CY = 218, CAM_R = 110, CAM_BTN_Y = 358, CAM_BTN_H = 44;
constexpr int TURN_X = 56, TURN_W = 84, TAKE_X = 150, TAKE_W = 180, MIRROR_X = 340, MIRROR_W = 84, REMOVE_Y = 412;
constexpr int SWATCH_CX = 96, SWATCH_CY = 380, SWATCH_R = 24, PAINT_X = 140, PAINT_W = 280;
constexpr uint16_t CAM_BACK = 0x10A2;  // (the frame round the view: near black, warm)
// the title's ribbon: what the game is, for a driver with no expedition yet; else a message board (their save's notes
// on what is next, and a tip), a line every few seconds
const char *const TAGLINE = "Four wild regions in a 4x4: crest the hills, find what's out there, winch on through.";
const char *const TIPS[] = {
    "Tip: let air out of the tyres for sand, snow and rock; pump them up again for the trail",
    "Tip: low range and the lockers before a climb, not half way up it",
    "Tip: a tow from far out costs a lot; the winch and a stake driven in cost nothing",
    "Tip: the logbook's records card keeps your achievements",
    "Tip: up to four drivers, each with an expedition of their own: tap Change",
    "Tip: summits put the land below on the map",
};
constexpr int64_t NOTE_US = 6000000;  // a line's time on the ribbon
const char *const TEST_LINE = "Test mode: nothing is saved";  // (debug 50: the title's ribbon and the pause card say so)

enum class Mode { Title, Ready, Play, Paused };

struct Finger {
    bool on = false;
    int sx = 0, sy = 0, x = 0, y = 0;  // where it went down, where it is
    int64_t t0 = 0;
    int button = -1;                   // a HUD button it went down on
    bool fired = false;                // that button already pressed (in tilt mode, as the finger came down)
    bool look = false, steer = false, pedal = false;
};

// How still the board lies (SET_DOWN_S), in the IMU's own axes.
struct Stillness {
    float g[3] = {0, 0, 1}, w[3] = {};  // gravity (g) and the gyro (degrees a second), averaged over STILL_AVG
    float ref[3] = {0, 0, 1}, w0[3] = {};  // gravity's direction as this stillness began; the gyro then (its offset unknown)
    float off[3] = {}, learned = 0;     // the gyro's own offset, learned only while still, and for how long (s)
    float s = 0, level_s = 0;           // still for how long (s); gravity alone (its direction within STILL_DEG)
    float deg = 0, dps = 0, n = 1;      // gravity's turn since the stillness began (degrees), the gyro's turn, gravity (g)
    float peak_deg = 0, peak_dps = 0, peak_raw = 0;  // the most of each since the last log line (raw: a sample, not averaged)
    float lay[3] = {0, 0, 1};           // where it last lay still (a Resume waits for it lifted from there), and when
    int64_t lay_at = -10000000;
    int64_t quiet_at = 0;               // the last touch, button or stick (or the count's end)
    int64_t log_at = 0;
};

struct {
    rb_play_config_t cfg = {};
    rb_prefs_t prefs = {};
    std::unique_ptr<games::Game> game;
    Mode mode = Mode::Title;
    float ready_left = 0;
    // tilt
    float g[3] = {0, 0, 1}, pitch0 = 0, roll0 = 0;
    bool level_now = true;
    // a board set down mid-drive: its stillness; paused so; a Resume waiting for it lifted
    Stillness still;
    bool set_down = false, lift_wait = false;
    // touch
    Finger f[2];
    int tap_sx = -1, tap_sy = -1;  // the last tap: where its finger went down (panel pixels)
    int64_t tap_t0 = 0;            // and when
    int64_t card_at = 0;           // when the card last changed (a new card, new rows): a tap begun before it is not for it
    uint32_t card_seen = 0;        // the card's seq then
    float engine_revs = 0, engine_load = 0, engine_whine = 0, engine_slip = 0;  // what the speaker is given (eased under a card)
    int prev_n = 0;
    float look_x = 0, look_y = 0;
    bool looking = false;
    // HUD redraw: what was drawn last
    char drawn[512] = "";
    games::Hud hud;
    games::Menu menu;
    int64_t toast_until = 0;
    uint32_t pad_prev = 0;   // the controller's buttons last frame
    int menu_sel = 0;        // the menu row a controller has picked out
    bool pad_on = false;
    uint32_t toast_seq = 0;
    uint32_t card_seq = 0;   // the message showing when the card came up (only newer ones go on the card)
    bool card_up = false;
    int press_row = -1, press_button = -1;  // what a finger is down on now (drawn pressed in)
    int last_tap_x = -1000, last_tap_y = -1000;  // where the last tap that picked a row went down
    bool module = false;                    // the Interaction module is attached
    float sweep = -1;                       // its lights: a sweep of gold going up the strip (-1: none), how many more
    int sweeps = 0;
    float flash = 0;                        // and a flash over it, fading (its colour)
    uint32_t flash_rgb = 0;
    int still_frames = 0;                   // frames drawn since the scene stopped (paused)
    temperature_sensor_handle_t tsens = nullptr;  // the chip's own thermometer
    float chip_c = 0;                       // what it read last (0: not known), plus a test's degrees (debug 90)
    float bat_c = -100;                     // the battery's own temperature (-100: not known), its charge and current
    int bat_soc = -1, bat_ma = 0;
    char hot_note[96] = "";                 // the board too hot (BAT_ALARM_C): said on the title's ribbon and the pause card
    char goal[64] = "";                     // the expedition's nearest goal as the game says it, on the pause card
    int news_for = -1;                      // the driver whose news (S.prefs.news) the title's ribbon says now, since when
    int64_t news_at = 0;
    uint8_t *board = nullptr;               // the trail board the drivers share (PSRAM), its length, and the game's seq of it
    int board_len = 0;
    uint32_t board_seq = 0;
    bool board_locked = false;              // the one there is another build's (rb_play_config_t): kept as it is, unwritten
    int heat = 0, heat_test = 0;            // 0 cool, 1 warm, 2 hot (HEAT_FRAME_US)
    int64_t heat_at = 0;
    int title_card = TC_NONE;               // a card over the title: the drivers, or the settings
    int title_seen = TC_NONE, page_seen = 0;  // the one (and its page) the taps were last guarded for (card_at: when it changed)
    int set_page = 0;                       // the settings card's page: 0 the driving one's controls, 1 the board's
    int ctl_driver = -1;                    // whose controls are in use (prefs.controls: each driver's own)
    int64_t vibe_at = 0;                    // Vibe Mode tapped once: a second tap within CONFIRM_US leaves for it
    bool low_paused = false;                // the battery nearly empty: the game saved and paused (once, until charged)
    rb_stick_t stick = {};                  // the Joystick module this frame (rb_input_stick), and its keys last frame
    uint8_t stick_prev = 0;
    // a slow change asked for (seconds of making a land): its button is drawn pressed and the card says what comes
    // first, then (once that frame is out) it is made
    int busy = BUSY_NONE;
    bool busy_shown = false;
    uint8_t *store[RB_DRIVERS] = {};        // each driver's saved expedition (PSRAM), its length, how far along (per mille; -1: not known)
    int store_len[RB_DRIVERS] = {}, done[RB_DRIVERS] = {};
    // what each one's save is to this build (RB_SAVE_*): one it can't read is never played or written over, and Play
    // (Start a new one) has app_main copy it aside first. unread: known so, whatever it looks like (too long to read,
    // or refused as it loaded); aside_d: whose is being copied aside (-1: none), since when; aside_fail: it didn't go
    int state[RB_DRIVERS] = {}, unread[RB_DRIVERS] = {};
    int aside_d = -1;
    int64_t aside_at = 0;
    bool aside_fail[RB_DRIVERS] = {};
    // each driver's last expedition (PSRAM): kept as they end one for a new one; the drivers card brings it back (a
    // second tap within CONFIRM_US of the first, back_at: the one now goes in its place)
    uint8_t *last[RB_DRIVERS] = {};
    int last_len[RB_DRIVERS] = {};
    int64_t back_at = 0;
    int back_d = 0;
    // app_main's writes (rb_play_written): each kind's last result, and how many were seen; each driver's photo's too
    // (rb_play_photo_written)
    esp_err_t write_err[RB_WRITES] = {};
    uint32_t write_seen[RB_WRITES] = {};
    esp_err_t photo_err[RB_DRIVERS] = {};
    uint32_t photo_seen[RB_DRIVERS] = {};
    char notes[RB_DRIVERS][3][64] = {};     // and what is next in it, for the ribbon (from the save's end)
    int notes_n[RB_DRIVERS] = {};
    int ribbon = 0;                         // the ribbon's line now (its turn: time on the title, in NOTE_US)
    // the room: the last sign of someone there (a touch, a button, the module's motion sensor), asleep, the touch that
    // woke it (not a tap), the panel's brightness (Glimdock's, as the light makes it now: eased, 5% steps)
    int64_t active_at = 0;
    bool asleep = false, swallow = false;
    int bright_base = 80, bright_now = -1;
    bool bright_moving = false, bright_asleep = false;
    int64_t bright_at = 0;
    float light = -1;                       // the room's light, eased over a few seconds (-1: not known)
    // the camera: each driver's badge photo (PSRAM), whose the photo card takes, the newest picture and its number,
    // the paint shop's scan card up (the game asked, Hud::scan) and the colour in its ring
    uint16_t *photo[RB_DRIVERS] = {};
    bool has_photo[RB_DRIVERS] = {};
    int photo_driver = 0;
    uint16_t *cam = nullptr;
    uint32_t cam_seq = 0;
    bool scanning = false;
    uint32_t scan_rgb = 0;
    // test mode (debug 50): how many tests so far; its end asked for (debug 51), what is kept being read again
    uint32_t tests = 0;
    bool test_leaving = false;
} S;

// app_main's writes as rb_play_written tells them (from its task): each kind's last result, and how many so far; and
// each driver's photo's (rb_play_photo_written)
std::atomic<int> written_err[RB_WRITES];
std::atomic<uint32_t> written_n[RB_WRITES];
std::atomic<int> photo_written_err[RB_DRIVERS];
std::atomic<uint32_t> photo_written_n[RB_DRIVERS];

// Test mode (debug 50; debug 51 or a restart ends it): the board tested without touching anyone's save. Nothing is
// written meanwhile (main.c's want_ functions drop what is asked for: rb_play_testing); at its end app_main reads
// what is kept again (rb_play_reload) and the game goes on from it, made anew, whatever the tests changed. The test's
// number (each its own), 0: off.
std::atomic<uint32_t> testing{0};
// What app_main read again as test mode ends, copied for the game task to take (PSRAM); or that it couldn't be.
struct Reload {
    uint8_t save[RB_DRIVERS][RB_SAVE_READ_CAP], last[RB_DRIVERS][RB_SAVE_READ_CAP];
    int save_len[RB_DRIVERS], last_len[RB_DRIVERS];
    bool save_big[RB_DRIVERS], has_photo[RB_DRIVERS];
    uint16_t photo[RB_DRIVERS][RB_PHOTO_SIDE * RB_PHOTO_SIDE];
    uint8_t board[RB_BOARD_CAP];
    int board_len;
    bool board_locked;
    rb_prefs_t prefs;
};
std::atomic<Reload *> reload_in{nullptr};
std::atomic<bool> reload_failed{false};

// ---- the Interaction module's lights -------------------------------------------------------------
// Its four spare LEDs, a strip up its side (bottom first). The engine's revs as a bar (green, green, amber, red at
// the top); a rollover coming as a red pulse over all four, quicker and brighter the nearer it is; the fuel running
// low as the bottom one blinking orange. For a moment: a sweep of gold up the strip at a flag or a find (two at a
// trail run, a big step), a red flash at a knock, blue at a splash, white at lightning. Dimmer by night, and dark
// off the road (the title, the count, pause, a card, the map, a view seen bare). The LEDs under its keys light as
// each is held: the brake red, white once the truck backs up (its reversing lamps); the throttle amber, flickering
// red while the tyres spin (ease off), a dull red with the engine dead or dry.
uint32_t scale_rgb(uint32_t c, float k)
{
    k = std::clamp(k, 0.f, 1.f);
    return uint32_t(float((c >> 16) & 255) * k) << 16 | uint32_t(float((c >> 8) & 255) * k) << 8 | uint32_t(float(c & 255) * k);
}
uint32_t max_rgb(uint32_t a, uint32_t b)
{
    return std::max(a & 0xFF0000, b & 0xFF0000) | std::max(a & 0xFF00, b & 0xFF00) | std::max(a & 0xFF, b & 0xFF);
}

void update_lights(const games::Hud &h, uint32_t ev, float dt, int64_t now)
{
    if (ev & (games::EV_FANFARE | games::EV_LEVEL | games::EV_SHIMMER)) {
        S.sweep = 0, S.sweeps = 1;
    } else if ((ev & (games::EV_PICKUP | games::EV_DISCOVER)) && S.sweep < 0) {
        S.sweep = 0, S.sweeps = 0;
    }
    if (ev & games::EV_HIT) {
        S.flash = 1, S.flash_rgb = 0xFF2010;
    } else if (ev & games::EV_THUNDER) {
        S.flash = 1, S.flash_rgb = 0xD8E4FF;
    } else if (ev & games::EV_SPLASH) {
        S.flash = 1, S.flash_rgb = 0x2878FF;
    }
    uint32_t out[4] = {};
    const bool road = S.mode == Mode::Play && !S.menu.open && !h.map && h.cinematic < 0.5f && !h.quiet;
    const float t = float(now % 60000000) / 1e6f;  // (seconds, for the blinking)
    {
        uint32_t brake = 0xFF2810, throttle = 0xFF9628;
        if (road) {
            brake = h.reversing ? 0xFFF0D8 : brake;
            throttle = h.engine < 0 ? 0x601408 : h.engine_slip > 0.2f && fmodf(t * 8, 1.f) < 0.5f ? 0xFF2000 : throttle;
            brake = scale_rgb(brake, 1 - 0.4f * h.night), throttle = scale_rgb(throttle, 1 - 0.4f * h.night);
        }
        rb_input_key_lights(brake, throttle);
    }
    if (road) {
        if (h.tip > 0.15f) {  // a rollover coming
            const float pulse = 0.5f + 0.5f * sinf(t * (2 + 7 * h.tip) * 6.2831853f);
            const uint32_t red = scale_rgb(0xFF1808, (0.35f + 0.65f * h.tip) * (h.tip > 0.97f ? 1.f : 0.3f + 0.7f * pulse));
            std::fill(out, out + 4, red);
        } else if (h.engine >= 0) {  // the revs (idling: the bottom one glows)
            static const uint32_t BAR[4] = {0x18FF30, 0x90FF18, 0xFFA800, 0xFF2000};
            const float level = std::clamp((h.engine - 0.08f) / 0.92f, 0.f, 1.f) * 4;
            for (int k = 0; k < 4; ++k) {
                out[k] = scale_rgb(BAR[k], std::clamp(level - float(k), 0.f, 1.f));
            }
            if (!strcmp(h.meter_name, "Fuel") && h.meter < 0.15f) {  // the fuel running low
                out[0] = fmodf(t, 1.f) < 0.5f ? 0xFF6A00 : 0;
            }
        }
        if (S.sweep >= 0) {  // a sweep of gold: 0.4 s up the strip, a soft tail
            const float p = S.sweep * 12 - 1;
            for (int k = 0; k < 4; ++k) {
                out[k] = max_rgb(out[k], scale_rgb(0xFFC040, 1 - fabsf(p - float(k)) / 1.4f));
            }
        }
        if (S.flash > 0) {
            for (auto &c : out) {
                c = max_rgb(c, scale_rgb(S.flash_rgb, S.flash));
            }
        }
        const float dim = 1 - 0.6f * h.night;
        for (auto &c : out) {
            c = scale_rgb(c, dim);
        }
    }
    if (S.sweep >= 0 && (S.sweep += dt) * 12 - 1 > 5.4f) {
        S.sweep = S.sweeps-- > 0 ? 0 : -1;
    }
    S.flash = std::max(0.f, S.flash - dt * 3);
    rb_input_lights(out);
}

// ---- the vibration motor --------------------------------------------------------------------------
// Each of the game's moments its own feel (the weightiest of a frame's): a knock (the heaviest; a wreck's too), a
// landing as hard as it was (by its air time), the winch's clunk, a splash, thunder rolling (far off, lighter), a find,
// a trail run, a warning, a tick for a pickup. Under them, on the road, a rumble: rough ground shaking the truck, its
// tyres spinning, the winch straining, and a rollover coming felt as pulses with the lights' red.
void update_haptics(const games::Hud &h, uint32_t ev, int64_t now)
{
    if (S.mode != Mode::Play) {
        rb_input_rumble(0);
        return;
    }
    static const struct {
        uint32_t bits;
        rb_haptic_t pattern;
    } ORDER[] = {{games::EV_OVER, RB_HAPTIC_OVER},
        {games::EV_HIT | games::EV_WRECK, RB_HAPTIC_KNOCK},
        {games::EV_THUD, RB_HAPTIC_THUD},
        {games::EV_FANFARE, RB_HAPTIC_CHEER},
        {games::EV_SHIMMER | games::EV_DISCOVER | games::EV_LEVEL, RB_HAPTIC_FIND},
        {games::EV_CLUNK, RB_HAPTIC_CLUNK},
        {games::EV_WARN, RB_HAPTIC_WARN},
        {games::EV_THUNDER, RB_HAPTIC_THUNDER},
        {games::EV_SPLASH, RB_HAPTIC_SPLASH},
        {games::EV_POWER | games::EV_PICKUP, RB_HAPTIC_TAP}
    };
    for (const auto &o : ORDER) {
        if (ev & o.bits) {
            const float k = o.pattern == RB_HAPTIC_THUD ? (h.thud > 0 ? h.thud : 0.6f) : o.pattern == RB_HAPTIC_THUNDER && (ev & games::EV_RUMBLE) ? 0.5f : 1.f;
            rb_input_haptic_strength(o.pattern, k);
            break;
        }
    }
    float r = 0;
    if (!S.menu.open && !h.map && h.cinematic < 0.5f && !h.quiet) {
        r = std::max({h.jolt * 0.4f, h.engine_slip * 0.4f, h.strain * 0.35f});  // (rough ground: a light shake, not a buzz)
        if (h.tip > 0.4f) {  // (in step with the lights' pulse: its bright half)
            const float t = float(now % 60000000) / 1e6f;
            if (sinf(t * (2 + 7 * h.tip) * 6.2831853f) > 0.3f) {
                r = std::max(r, 0.35f + 0.5f * h.tip);
            }
        }
    }
    rb_input_rumble(r);
}

// ---- the HUD -------------------------------------------------------------------------------------
int button_x(int i, int count)
{
    const int total = count * BTN_W + (count - 1) * BTN_GAP;
    return (PW - total) / 2 + i * (BTN_W + BTN_GAP);
}
int button_count(const games::Hud &h)
{
    int n = 0;
    for (const auto &b : h.button) {
        n += b.label[0] != 0;
    }
    return n;
}
int button_at(const games::Hud &h, int x, int y)
{
    const int n = button_count(h);
    if (y < BTN_Y - 6 || y > BTN_Y + BTN_H + 6 || h.cinematic > 0.5f) {  // (a view: no buttons, a tap is the game's)
        return -1;
    }
    for (int i = 0, k = 0; i < games::HUD_BUTTONS; ++i) {
        if (!h.button[i].label[0]) {
            continue;
        }
        const int bx = button_x(k++, n);
        if (x >= bx - 4 && x < bx + BTN_W + 4) {
            return i;
        }
    }
    return -1;
}
bool in_box(int x, int y, int bx, int by, int bw, int bh)
{
    return x >= bx && x < bx + bw && y >= by && y < by + bh;
}

// Whether a disc of radius r, its centre x and y in from the nearest corner's two sides, stays inside the panel's
// rounded corner with 3 px to spare.
bool clear_of_corner(int x, int y, int r)
{
    if (x >= corner_r || y >= corner_r) {
        return true;  // (beside the curve: the edge is straight there)
    }
    return hypotf(float(corner_r - x), float(corner_r - y)) <= float(corner_r - r - 3);
}

void corner_layout()
{
    while (PLAQUE_X < 60 && !clear_of_corner(PLAQUE_X + 14, PLAQUE_Y + 14, 14)) {
        ++PLAQUE_X;
    }
    while (PAUSE_X > 400 && !clear_of_corner(PW - PAUSE_X, PAUSE_Y, PAUSE_R)) {
        --PAUSE_X;
    }
    while (CARD_R < 48 && !clear_of_corner(CARD_X + CARD_R, CARD_Y + CARD_R, CARD_R)) {  // (the bottom's the same: 12 px up)
        ++CARD_R;
    }
    while (BTN_W > 90 && !clear_of_corner(button_x(0, games::HUD_BUTTONS) + 12, PH - BTN_Y - BTN_H + 12, 12)) {
        --BTN_W;
    }
    ESP_LOGI(TAG, "panel corners %d px: gauges from x %d, pause at x %d, card corners %d, switches %d wide", corner_r, PLAQUE_X, PAUSE_X, CARD_R, BTN_W);
}

// ---- the field kit's pieces --------------------------------------------------------------------
// A picture (games::Icon) at twice its pixel art: ink, and a lighter tone for its fills.
void icon(rb_overlay_t *o, int id, int x, int y, uint32_t ink, uint32_t tone, int alpha)
{
    if (id <= games::ICON_NONE || id >= games::ICON_COUNT) {
        return;
    }
    rb_bitmap(o, x, y, 2, rb_icons::ART[id], rb_icons::SIZE, ink, tone, alpha);
}

// A raised piece, its edge showing under it; pressed, it sits down onto the edge.
void raised(rb_overlay_t *o, int x, int y, int w, int h, int r, uint32_t face, uint32_t edge, int alpha, bool pressed)
{
    rb_fill_round(o, x, y + 4, w, h - 4, r, edge, alpha);
    rb_fill_round(o, x, y + (pressed ? 3 : 0), w, h - 4, r, face, alpha);
}

// Stitching: short dashes just inside the edges of a piece of leather (its corners rounded r: none on the curve).
void stitch(rb_overlay_t *o, int x, int y, int w, int h, uint32_t rgb, int r = 20)
{
    const int from = std::max(14, r - int(sqrtf(float(4 * r - 4))) + 2);
    for (int i = from; i + 6 < w - from + 2; i += 11) {
        rb_fill_round(o, x + i, y, 6, 2, 0, rgb, 255);
        rb_fill_round(o, x + i, y + h - 2, 6, 2, 0, rgb, 255);
    }
    for (int j = from; j + 6 < h - from + 2; j += 11) {
        rb_fill_round(o, x, y + j, 2, 6, 0, rgb, 255);
        rb_fill_round(o, x + w - 2, y + j, 2, 6, 0, rgb, 255);
    }
}

// A card: a shadow on the land, stitched leather, the canvas page, a rust band across the top with the title in it.
void card(rb_overlay_t *o, int x, int y, int w, int h, const char *title, int title_icon, int title_w, int r = 20)
{
    rb_fill_round(o, x + w - 16, y + 6, 20, h, 10, BLACK, 100);  // (its shadow: only the edges that show, not blended under it all)
    rb_fill_round(o, x + 4, y + h - 14, w, 20, 10, BLACK, 100);
    rb_fill_round(o, x, y, w, h, r, LEATHER, 255);
    stitch(o, x + 3, y + 3, w - 6, h - 6, LEATHER_L, r);
    rb_fill_round(o, x + 7, y + 7, w - 14, h - 14, r - 7, PAPER, 255);
    rb_fill_round(o, x + 7, y + 7, w - 14, HEAD_H, r - 7, RUST, 255);
    rb_fill_round(o, x + 7, y + 7 + HEAD_H / 2, w - 14, HEAD_H / 2, 0, RUST, 255);  // (square below: the page meets it straight)
    rb_fill_round(o, x + 7, y + 7 + HEAD_H - 3, w - 14, 3, 0, RUST_D, 255);
    int tx = x + 22;
    if (title_icon > games::ICON_NONE) {
        icon(o, title_icon, tx, y + 7 + (HEAD_H - 24) / 2, CREAM, RUST_L, 255);
        tx += 32;
    }
    rb_text(o, RB_TEXT_20, tx, y + 7 + (HEAD_H - rb_text_height(RB_TEXT_20)) / 2, x + title_w - tx, RB_ALIGN_LEFT, CREAM, 255, 1, 1, title);
}

// A note pinned up: canvas with a brass edge, ink words (one line, two, or three smaller ones), centred at y.
void note(rb_overlay_t *o, int y, int wmax, const char *text, int alpha)
{
    const int inner = wmax - 40, tw = rb_text_width(RB_TEXT_16, text);
    // (more than two lines would hold, as its words break: three smaller ones)
    const bool small = tw > inner && rb_text(nullptr, RB_TEXT_16, 0, 0, wmax - 32, RB_ALIGN_LEFT, 0, 0, 1, 3, text) > 2;
    const rb_text_size_t size = small ? RB_TEXT_13 : RB_TEXT_16;
    const int lines = small ? 3 : tw > inner ? 2 : 1, lh = rb_text_height(size);
    const int w = lines == 1 ? tw + 40 : wmax, h = lines * lh + 14, x = (PW - w) / 2;
    rb_fill_round(o, x + 3, y + 4, w, h, 10, BLACK, 70);
    rb_fill_round(o, x, y, w, h, 10, PAPER_L, alpha);
    rb_fill_round(o, x, y, 7, h, 3, BRASS, 255);
    rb_text(o, size, x + 20, y + 7, w - 32, lines == 1 ? RB_ALIGN_CENTER : RB_ALIGN_LEFT, INK, 255, 1, lines, text);
}

// A gauge on the leather plaque: its picture, a track, the level in its colour.
void gauge(rb_overlay_t *o, int x, int y, int ic, float v, uint32_t color, int alpha)
{
    icon(o, ic, x, y, CREAM, CREAM2, alpha);
    rb_fill_round(o, x + 30, y + 7, GAUGE_W, 10, 5, LEATHER_D, 255);
    rb_fill_round(o, x + 30, y + 7, std::max(8, int(GAUGE_W * std::clamp(v, 0.f, 1.f))), 10, 5, color, alpha);
}

// The map's marks, sharp over the game's map: a canvas badge ringed by what it is (brass a camp, moss done, rust the
// job's, blue the pin, grey not yet visited), its picture in it, its name on a tag beside it.
void draw_map_marks(rb_overlay_t *o, const games::Hud &h)
{
    static const uint32_t RING[8] = {INK, MOSS, RUST_D, 0x2A5CA8, INK3, LEATHER, MOSS_D, 0xE8822C};
    for (int i = h.map_marks - 1; i >= 0; --i) {  // (the first, most important, drawn last: on top)
        const games::MapMark &m = h.map_mark[i];
        const int t = std::min<int>(m.tone, 7);
        const uint32_t ring = RING[t];
        // camps, bases, the job and the pin stand out: bigger, filled in their colour, the picture in cream
        const bool solid = t == 2 || t == 3 || t == 5 || t == 6;
        const uint32_t fill = t == 2 ? RUST : t == 3 ? 0x3C7DD9 : t == 5 ? BRASS : t == 6 ? MOSS : t == 4 ? PAPER_D : PAPER_L;
        const int r = solid ? 18 : 15;
        rb_fill_circle(o, m.x + 1, m.y + 2, r, BLACK, 90);
        rb_fill_circle(o, m.x, m.y, r, ring, 250);
        rb_fill_circle(o, m.x, m.y, r - 3, fill, 255);
        icon(o, m.icon, m.x - 12, m.y - 12, solid && t != 5 ? CREAM : t == 4 ? INK2 : INK, solid ? (t == 5 ? BRASS_D : CREAM2) : INK3, 255);
        if (m.name[0]) {
            const int tw = rb_text_width(RB_TEXT_13, m.name), w = tw + 16, x = m.x + r + 5 + w > PW - 4 ? m.x - r - 5 - w : m.x + r + 3;
            rb_fill_round(o, x, m.y - 10, w, 20, 8, PAPER_L, 225);
            rb_fill_round(o, x, m.y - 10, 4, 20, 2, ring, 255);
            rb_text(o, RB_TEXT_13, x + 9, m.y - 8, tw + 2, RB_ALIGN_LEFT, INK, 255, 0, 1, m.name);
        }
    }
}

// The truck on the map: a white arrow its way, a dark halo round it, over all the marks.
void draw_map_truck(rb_overlay_t *o, const games::Hud &h)
{
    if (h.map_truck_x < 0) {
        return;
    }
    const float c = cosf(h.map_truck_yaw), s = sinf(h.map_truck_yaw), x0 = h.map_truck_x, y0 = h.map_truck_y;
    rb_fill_circle(o, int(x0), int(y0), 15, LEATHER_D, 200);
    for (int j = -12; j <= 12; ++j) {  // (a filled arrow, row by row: its nose 12 px the truck's way)
        for (int i = -9; i <= 9; ++i) {
            const float ax = float(i), ay = float(j);  // (in the arrow's own frame: nose at -12, tail at +8)
            const bool in = ay >= -12 && ay <= 8 && fabsf(ax) <= (ay + 12) * 0.45f && !(ay > 4 && fabsf(ax) < (ay - 4) * 1.2f);
            if (in) {
                const int px = int(x0 + ax * c - ay * s), py = int(y0 + ax * s + ay * c);
                rb_fill_round(o, px, py, 1, 1, 0, CREAM, 255);
            }
        }
    }
}

void draw_play_hud(rb_overlay_t *o, const games::Hud &h, int64_t now)
{
    if (h.cinematic > 0.5f) {  // a view seen bare: its name in the top bar, a line in the bottom one (the game draws the bars)
        const int a = std::clamp(int((h.cinematic - 0.5f) * 2 * 255), 0, 255);
        rb_text(o, RB_TEXT_28, 0, 8, PW, RB_ALIGN_CENTER, TEXT, uint8_t(a), 1, 1, h.title);
        if (h.toast[0] && now < S.toast_until) {  // a message: in the bottom bar in the line's place, off the view's horizon
            rb_text(o, RB_TEXT_13, 24, 436, PW - 48, RB_ALIGN_CENTER, HI, 255, 1, 2, h.toast);
        } else {
            rb_text(o, RB_TEXT_16, 0, 446, PW, RB_ALIGN_CENTER, TEXT, uint8_t(a * 3 / 4), 1, 1, h.subtitle);
        }
        return;
    }
    if (h.quiet) {  // (a part's reveal: the truck, and the message that names what was fitted)
        if (h.toast[0] && now < S.toast_until) {
            note(o, NOTE_Y, 400, h.toast, 245);
        }
        return;
    }
    const int na = 255 - int(90 * h.night);  // (by night the HUD's light parts dimmed)
    if (!h.map) {
        // the Marks: a leather plaque at the top, a brass coin on it
        char s[24];
        snprintf(s, sizeof(s), "%d", h.score);
        const int sw = rb_text_width(RB_TEXT_20, s), pw = sw + 56, px = (PW - pw) / 2;
        rb_fill_round(o, px, 6, pw, 36, 18, LEATHER, 225 - int(70 * h.night));
        icon(o, games::ICON_COIN, px + 9, 12, BRASS_D, BRASS, na);
        rb_text(o, RB_TEXT_20, px + 39, 6 + (36 - rb_text_height(RB_TEXT_20)) / 2, sw + 4, RB_ALIGN_LEFT, CREAM, na, 0, 1, s);
        // fuel and the truck: gauges on a plaque at the top left
        if (h.meter_name[0]) {
            const bool two = h.meter2_name[0] != 0, load = h.cargo >= 0;
            rb_fill_round(o, PLAQUE_X, PLAQUE_Y, GAUGE_W + 46, (two ? 58 : 34) + (load ? 24 : 0), 14, LEATHER, 215 - int(70 * h.night));
            if (load) {  // (a load on: its worth, by the crate)
                gauge(o, PLAQUE_X + 6, PLAQUE_Y + (two ? 53 : 29), games::ICON_CRATE, h.cargo, h.cargo < 0.6f ? 0xFF5040 : h.cargo < 0.85f ? 0xF0C040 : 0x7ED060, na);
            }
            gauge(o, PLAQUE_X + 6, PLAQUE_Y + 5, strcmp(h.meter_name, "Fuel") ? games::ICON_WRENCH : games::ICON_CAN, h.meter, h.meter_color, na);
            if (two) {
                gauge(o, PLAQUE_X + 6, PLAQUE_Y + 29, strcmp(h.meter2_name, "Fuel") ? games::ICON_WRENCH : games::ICON_CAN, h.meter2, h.meter2_color, na);
            }
        }
    }
    if (h.map) {
        draw_map_marks(o, h);
        draw_map_truck(o, h);
    }
    // a message pinned up under them (never over the view's middle, where what it tells of is); else the status line
    // (below the gauges' plaque when it is taller: a load's gauge on it)
    const int note_y = NOTE_Y + (h.cargo >= 0 && !h.map ? 24 : 0);
    if (h.toast[0] && now < S.toast_until) {
        note(o, note_y, 400, h.toast, 245 - int(60 * h.night));
    } else if (h.line[0]) {  // (by night on leather in cream, as the Marks are: dimmed canvas under dimmed ink read at 1.8:1)
        const bool dark = h.night >= 0.5f;  // (where the HUD's key steps: int(night * 4) is 2)
        const int lw = std::min(PW - 120, rb_text_width(RB_TEXT_13, h.line) + 28), lx = (PW - lw) / 2;
        rb_fill_round(o, lx, note_y, lw, 22, 11, dark ? LEATHER : PAPER_L, dark ? 225 - int(70 * h.night) : 215 - int(90 * h.night));
        rb_text(o, RB_TEXT_13, lx + 14, note_y + 3, lw - 28, RB_ALIGN_CENTER, dark ? CREAM : INK, na, 1, 1, h.line);  // (too long: an ellipsis)
    }
    rb_fill_circle(o, PAUSE_X, PAUSE_Y, PAUSE_R, LEATHER, 225 - int(70 * h.night));  // pause: two bars on a leather button
    rb_fill_round(o, PAUSE_X - 7, PAUSE_Y - 9, 5, 18, 2, CREAM, na);
    rb_fill_round(o, PAUSE_X + 2, PAUSE_Y - 9, 5, 18, 2, CREAM, na);
    const int n = button_count(h);
    for (int i = 0, k = 0; i < games::HUD_BUTTONS; ++i) {  // the switches: canvas when off, moss with a lit lamp when on
        if (!h.button[i].label[0]) {
            continue;
        }
        const int bx = button_x(k++, n);
        const bool on = h.button[i].on, pressed = S.press_button == i, wide = rb_text_width(RB_TEXT_16, h.button[i].label) > BTN_W - 46;
        const int dy = pressed ? 3 : 0;
        raised(o, bx, BTN_Y, BTN_W, BTN_H, 12, on ? MOSS : PAPER_L, on ? MOSS_D : PAPER_E, h.map ? 235 : 235 - int(95 * h.night), pressed);  // (dimmer by night; the map's, not)
        icon(o, h.button[i].icon, bx + 8, BTN_Y + dy + 9, on ? CREAM : INK, on ? MOSS_L : INK3, 255);
        const rb_text_size_t size = wide ? RB_TEXT_13 : RB_TEXT_16;
        rb_text(o, size, bx + 37, BTN_Y + dy + (BTN_H - 4 - rb_text_height(size)) / 2, BTN_W - 42, RB_ALIGN_LEFT, on ? CREAM : INK, 255, 0, 1,
                h.button[i].label);
        if (on) {
            rb_fill_circle(o, bx + BTN_W - 10, BTN_Y + dy + 9, 4, BRASS, 255);
        }
    }
}

// A row's note: a price on a brass tag, a state (fitted, wearing) on a moss one, anything else plain.
void row_note(rb_overlay_t *o, int right, int y, const char *s, int alpha)
{
    const bool price = s[0] >= '0' && s[0] <= '9' && strspn(s, "0123456789") == strlen(s);
    static const char *const STATES[] = {"best", "wearing", "driving", "owned", "ready", "all good", "in hand"};
    bool state = false;
    for (const char *t : STATES) {
        state = state || !strcmp(s, t);
    }
    const int tw = std::min(150, rb_text_width(RB_TEXT_13, s));
    if (price || state) {
        const int w = tw + (price ? 34 : 18), x = right - w;
        rb_fill_round(o, x, y, w, 20, 10, price ? BRASS : MOSS, alpha);
        if (price) {
            rb_fill_circle(o, x + 11, y + 10, 5, BRASS_D, alpha);
        }
        rb_text(o, RB_TEXT_13, x + (price ? 22 : 9), y + 2, tw + 2, RB_ALIGN_LEFT, price ? INK : CREAM, alpha, 0, 1, s);
    } else {
        rb_text(o, RB_TEXT_13, right - tw - 2, y + 2, tw + 2, RB_ALIGN_RIGHT, INK2, alpha, 0, 1, s);
    }
}

int note_width(const char *s)
{
    if (!s[0]) {
        return 0;
    }
    return std::min(150, rb_text_width(RB_TEXT_13, s)) + 36;
}

// notice: a message from the game while the card is up, over the card's words (else none)
void draw_menu(rb_overlay_t *o, const games::Menu &m, const char *notice)
{
    const int cw = std::min(CLOSE_W - 14, rb_text_width(RB_TEXT_16, m.close) + 50), cx = CARD_X + CARD_W - 7 - 9 - cw, cy = CARD_Y + 7 + 6;
    card(o, CARD_X, CARD_Y, CARD_W, CARD_H, m.title, m.title_icon, cx - 10 - CARD_X, CARD_R);  // (the title up to the tab)
    {
        // the way out: a leather tab at the band's right end
        const bool back = !strcmp(m.close, "Back"), pressed = S.press_row == -2;
        raised(o, cx, cy, cw, HEAD_H - 10, 10, LEATHER, LEATHER_D, 255, pressed);
        icon(o, back ? games::ICON_BACK : games::ICON_CLOSE, cx + 9, cy + (pressed ? 3 : 0) + 4, CREAM, CREAM2, 255);
        rb_text(o, RB_TEXT_16, cx + 38, cy + (pressed ? 3 : 0) + (HEAD_H - 14 - rb_text_height(RB_TEXT_16)) / 2, cw - 44, RB_ALIGN_LEFT, CREAM, 255, 0,
                1, m.close);
    }
    const int body_y = CARD_Y + 7 + HEAD_H + 8;
    if (notice) {
        rb_fill_round(o, ROW_X, body_y - 3, ROW_W, 48, 8, PAPER_L, 255);
        rb_fill_round(o, ROW_X, body_y - 3, 7, 48, 3, BRASS, 255);
        rb_text(o, RB_TEXT_16, ROW_X + 18, body_y + 2, ROW_W - 28, RB_ALIGN_LEFT, INK, 255, 1, 2, notice);
    } else {
        rb_text(o, RB_TEXT_13, ROW_X + 4, body_y, ROW_W - 8, RB_ALIGN_LEFT, INK2, 255, 1, 3, m.body);
    }
    for (int i = 0; i < games::MENU_ROWS; ++i) {
        if (!m.row[i][0]) {
            continue;
        }
        const int y = ROW_Y0 + i * (ROW_H + ROW_GAP);
        const bool on = m.enabled[i], pressed = on && S.press_row == i;
        const int alpha = on || m.plain[i] ? 255 : 130, dy = pressed ? 3 : on ? 0 : 2;
        if (S.pad_on && i == S.menu_sel) {  // a controller's pick: a brass ring round it
            rb_fill_round(o, ROW_X - 4, y - 4, ROW_W + 8, ROW_H + 8, 14, BRASS, 255);
        }
        if (m.plain[i]) {  // (it tells, it is not a button: flat, at full strength)
            rb_fill_round(o, ROW_X, y + 2, ROW_W, ROW_H - 4, 10, PAPER_L, 255);
        } else if (on) {
            raised(o, ROW_X, y, ROW_W, ROW_H, 10, pressed ? PAPER_D : PAPER_L, PAPER_E, 255, pressed);
        } else {
            rb_fill_round(o, ROW_X, y + 2, ROW_W, ROW_H - 4, 10, PAPER_OFF, 255);  // (flat: it can't be pressed)
        }
        // its picture in a box at the left (a paint's chip in its colour)
        if (m.swatch[i] >> 24) {
            rb_fill_round(o, ROW_X + 7, y + dy + 5, 36, 36, 8, INK2, 255);
            rb_fill_round(o, ROW_X + 9, y + dy + 7, 32, 32, 7, m.swatch[i] & 0xFFFFFF, 255);
            rb_fill_round(o, ROW_X + 13, y + dy + 10, 12, 5, 2, 0xFFFFFF, 90);  // (its shine)
        } else if (m.icon[i] > games::ICON_NONE) {
            rb_fill_round(o, ROW_X + 7, y + dy + 5, 36, 36, 8, on ? PAPER_D : PAPER_E, 255);
            icon(o, m.icon[i], ROW_X + 13, y + dy + 11, INK, INK3, on ? 255 : 150);
        }
        const int pic = m.swatch[i] >> 24 || m.icon[i] > games::ICON_NONE ? 52 : 14;
        const int nw = note_width(m.note[i]), tw = ROW_W - pic - nw - 12;
        if (m.sub[i][0]) {
            rb_text(o, RB_TEXT_16, ROW_X + pic, y + dy + 5, tw, RB_ALIGN_LEFT, INK, alpha, 1, 1, m.row[i]);
            rb_text(o, RB_TEXT_13, ROW_X + pic, y + dy + 25, ROW_W - pic - 14 - (m.pips[i] ? 52 : 0), RB_ALIGN_LEFT, INK2, alpha, 1, 1, m.sub[i]);
        } else {
            rb_text(o, RB_TEXT_16, ROW_X + pic, y + dy + (ROW_H - 4 - rb_text_height(RB_TEXT_16)) / 2, tw, RB_ALIGN_LEFT, INK, alpha, 1, 1, m.row[i]);
        }
        if (m.note[i][0]) {
            row_note(o, ROW_X + ROW_W - 10, y + dy + (m.sub[i][0] ? 4 : 13), m.note[i], alpha);
        }
        if (m.pips[i]) {  // its tiers: what is fitted now, of how many
            const int have = m.pips[i] & 15, of = m.pips[i] >> 4;
            for (int k = 0; k < of; ++k) {
                const int px = ROW_X + ROW_W - 12 - (of - k) * 13;
                rb_fill_round(o, px, y + dy + 29, 10, 10, 2, k < have ? MOSS : PAPER_E, 255);
            }
        }
    }
}

void draw_switch(rb_overlay_t *o, int x, int y, bool on, bool dim = false)  // (dim: nothing to work on now)
{
    const int a = dim ? 110 : 255;
    rb_fill_round(o, x, y + 3, 44, TOG_H - 3, TOG_H / 2, on ? MOSS_D : PAPER_E, dim ? 110 : 245);
    rb_fill_round(o, x, y, 44, TOG_H - 3, TOG_H / 2, on ? MOSS : PAPER_D, dim ? 110 : 245);
    rb_fill_circle(o, on ? x + 44 - 15 : x + 15, y + 15, 11, PAPER_L, a);
}

// The volume row at y: its name, a minus, ten rising steps (lit to the volume), a plus; dim with the sound off.
void draw_volume(rb_overlay_t *o, int y, bool on_paper)
{
    const int a = S.prefs.sound ? 255 : 130, steps = S.prefs.volume / 10;
    const uint32_t words = on_paper ? INK : CREAM, unlit = on_paper ? PAPER_E : LEATHER_L;
    rb_text(o, RB_TEXT_16, VOL_X - 70, y + 7, 62, RB_ALIGN_RIGHT, words, a, 0, 1, "Volume");
    rb_fill_circle(o, VOL_X + 17, y + 18, 17, on_paper ? PAPER_E : LEATHER_D, 255);
    rb_fill_circle(o, VOL_X + 17, y + 16, 17, PAPER_L, 255);
    rb_fill_round(o, VOL_X + 10, y + 15, 14, 3, 1, INK, 255);
    for (int k = 0; k < 10; ++k) {
        const int h = 12 + k * 2;
        rb_fill_round(o, VOL_X + 44 + k * 21, y + VOL_H - h, 16, h, 3, k < steps && S.prefs.sound ? BRASS : unlit, k < steps ? a : 220);
    }
    rb_fill_circle(o, VOL_X + 279, y + 18, 17, on_paper ? PAPER_E : LEATHER_D, 255);
    rb_fill_circle(o, VOL_X + 279, y + 16, 17, PAPER_L, 255);
    rb_fill_round(o, VOL_X + 272, y + 15, 14, 3, 1, INK, 255);
    rb_fill_round(o, VOL_X + 277, y + 10, 3, 14, 1, INK, 255);
}

// A tap on the volume row at y: the volume it asks for (0..100), or -1 when it is not on the row.
int volume_tap(int tx, int ty, int y)
{
    if (ty < y - 10 || ty > y + VOL_H + 10 || tx < VOL_X - 8 || tx > VOL_X + 304) {
        return -1;
    }
    if (tx < VOL_X + 40) {
        return std::max(0, S.prefs.volume - 10);
    }
    if (tx > VOL_X + 256) {
        return std::min(100, S.prefs.volume + 10);
    }
    return std::clamp((tx - (VOL_X + 44)) / 21 + 1, 1, 10) * 10;  // (the step under the finger)
}

// A new volume: at once on the speaker, kept with the settings, and a chirp to hear it by.
void set_volume(int v)
{
    if (v < 0 || v == S.prefs.volume) {
        return;
    }
    S.prefs.volume = uint8_t(v);
    if (v > 0) {
        S.prefs.sound = true;  // (turning it up turns the sound on)
    }
    rb_audio_volume(v);
    if (S.cfg.want_prefs) {
        S.cfg.want_prefs(&S.prefs);
    }
    if (S.prefs.sound && v > 0) {
        rb_audio_effect(RB_SOUND_PICKUP);
    }
}

// A disc of the layer cleared: the game's frame shows through it (the camera's view, the scan's colour).
void cut_disc(rb_overlay_t *o, int cx, int cy, int r)
{
    for (int y = std::max(0, cy - r); y <= std::min(PH - 1, cy + r); ++y) {
        const int dx = int(sqrtf(float(r * r - (y - cy) * (y - cy))));
        const int x0 = std::max(0, cx - dx), x1 = std::min(PW - 1, cx + dx);
        memset(o->alpha + size_t(y) * PW + x0, 0, size_t(x1 - x0 + 1));
    }
}

// A picture (side x side, RGB565) on the layer, scaled into a disc of radius r.
void picture_disc(rb_overlay_t *o, int cx, int cy, int r, const uint16_t *px, int side)
{
    const int d = 2 * r + 1;
    for (int y = std::max(0, cy - r); y <= std::min(PH - 1, cy + r); ++y) {
        const int dx = int(sqrtf(float(r * r - (y - cy) * (y - cy)) + 0.5f));
        const int sy = (y - (cy - r)) * side / d;
        for (int x = std::max(0, cx - dx); x <= std::min(PW - 1, cx + dx); ++x) {
            const size_t i = size_t(y) * PW + x;
            o->color[i] = px[sy * side + (x - (cx - r)) * side / d];
            o->alpha[i] = 255;
            o->blocks[y] |= uint16_t(1u << (x / RB_OVERLAY_BLOCK));
        }
    }
}

// A driver's badge: a disc in their colour, their initial on it; or their photo.
void badge(rb_overlay_t *o, int cx, int cy, int r, int d)
{
    rb_fill_circle(o, cx + 1, cy + 3, r, BLACK, 80);
    rb_fill_circle(o, cx, cy, r, CREAM2, 255);  // (a pale rim round it)
    if (S.has_photo[d] && S.photo[d]) {
        picture_disc(o, cx, cy, r - 2, S.photo[d], RB_PHOTO_SIDE);
        return;
    }
    rb_fill_circle(o, cx, cy, r - 2, DRIVER_COLOURS[d], 255);
    const char s[2] = {DRIVER_NAMES[d][0], 0};
    rb_text(o, RB_TEXT_20, cx - r, cy - rb_text_height(RB_TEXT_20) / 2, 2 * r, RB_ALIGN_CENTER, CREAM, 255, 0, 1, s);
}

// A driver's save this build can't read, and what Play does about it: the ribbon's line.
const char *unread_line(int d)
{
    if (S.aside_d == d) {
        return "Keeping the old save aside...";
    }
    if (S.aside_fail[d]) {
        return S.write_err[RB_WRITE_ASIDE] == ESP_ERR_NVS_NOT_ENOUGH_SPACE ? "Couldn't keep the old save aside (the board's storage is full): it stays as it is."
               : "Couldn't keep the old save aside: it stays as it is. Start a new one tries again.";
    }
    return S.state[d] == RB_SAVE_NEWER ? "Saved by a newer Ridgeback: this one can't play it. Start a new one keeps it aside, safe."
           : "This Ridgeback can't read the saved expedition. Start a new one keeps it aside, safe.";
}

// The battery: its charge known, not charging (its current going out), at or under a mark.
bool battery_under(int mark)
{
    return S.bat_soc >= 0 && S.bat_ma <= 0 && S.bat_soc <= mark;
}
// The battery in a few words (the title, the pause card); "": not known.
const char *battery_words()
{
    static char s[32];
    if (S.bat_soc < 0) {
        return "";
    }
    snprintf(s, sizeof(s), S.bat_ma > 0 ? "Charging: %d%%" : "Battery %d%%", std::clamp(S.bat_soc, 0, 100));
    return s;
}
// The battery low, or nearly empty, as a line for the ribbon and the pause card; nullptr: neither.
const char *battery_note()
{
    static char s[96];
    if (!battery_under(BAT_LOW)) {
        return nullptr;
    }
    snprintf(s, sizeof(s), battery_under(BAT_EMPTY) ? "The battery is nearly empty (%d%%): the game is saved. Charge the board to play on."
             : "The battery is low (%d%%): charge the board soon.", S.bat_soc);
    return s;
}

// Each driver's own controls (prefs.controls): the driving one's are in use (tilt, flip, pedals, right_thumb) and kept
// as they change; another driver takes theirs (none kept yet: the ones in use, kept as theirs).
uint8_t controls_now()
{
    return uint8_t(RB_CTL_KEPT | (S.prefs.tilt ? RB_CTL_TILT : 0) | (S.prefs.flip ? RB_CTL_FLIP : 0) | (S.prefs.pedals ? RB_CTL_PEDALS : 0) |
                   (S.prefs.right_thumb ? RB_CTL_RIGHT : 0));
}
void use_controls()
{
    const int d = S.prefs.driver;
    if (d == S.ctl_driver) {
        return;
    }
    S.ctl_driver = d;
    const uint8_t was = controls_now(), c = S.prefs.controls[d];
    if (c & RB_CTL_KEPT) {
        S.prefs.tilt = c & RB_CTL_TILT, S.prefs.flip = c & RB_CTL_FLIP, S.prefs.pedals = c & RB_CTL_PEDALS, S.prefs.right_thumb = c & RB_CTL_RIGHT;
    }
    if (controls_now() != was || c != controls_now()) {  // (theirs now in use, or kept as theirs: written)
        S.prefs.controls[d] = controls_now();
        if (S.cfg.want_prefs) {
            S.cfg.want_prefs(&S.prefs);
        }
    }
}

// A driver's photo not kept, in words with their name (and a full stop); nullptr: theirs is kept, or none asked for.
const char *photo_not_kept(int d, bool stop)
{
    static const char *const WORDS[2] = RB_PHOTO_NOT_KEPT;  // (rb_settings_note.h: the host check measures them)
    static char s[96];
    if (S.photo_err[d] == ESP_OK) {
        return nullptr;
    }
    snprintf(s, sizeof(s), WORDS[S.photo_err[d] != ESP_ERR_NVS_NOT_ENOUGH_SPACE], DRIVER_NAMES[d]);
    const size_t n = strlen(s);
    if (stop && n + 1 < sizeof(s)) {
        s[n] = '.', s[n + 1] = 0;
    }
    return s;
}

// The ribbon's line: what the game is (a driver with no expedition), else their notes in turn and a tip. The notes up
// (the board hot, the battery low, the driver's photo not kept until one is, and in test mode their save this build
// can't read) take turns with the rest, a line each, so none crowds out another (one alone: every other line). The
// rest: another build's trail board every third time, else a save this build can't read (every line left; in test
// mode its turn is above), the test's line (it says why the copy aside Start a new one asks for isn't kept then), or
// the driver's notes and the tips.
const char *ribbon_line()
{
    const int d = S.prefs.driver, n = S.notes_n[d];
    if (S.prefs.news[d][0]) {  // (another driver beat their time: said first, once)
        return S.prefs.news[d];
    }
    const bool test = testing.load(std::memory_order_relaxed) != 0, unread = S.state[d] >= RB_SAVE_NEWER;
    const char *const up[4] = {S.hot_note[0] ? S.hot_note : nullptr, battery_note(), photo_not_kept(d, true), test && unread ? unread_line(d) : nullptr};
    const char *turns[4];
    int k = 0;
    for (const char *s : up) {
        if (s) {
            turns[k++] = s;
        }
    }
    if (S.ribbon % (k + 1) < k) {
        return turns[S.ribbon % (k + 1)];
    }
    const int r = S.ribbon / (k + 1);  // (the rest's own turn)
    if (S.board_locked && r % 3 == 1) {
        return "The trail board is another Ridgeback's: kept as it is, so the times set here aren't kept on it.";
    }
    if (unread && !test) {
        return unread_line(d);
    }
    if (test) {
        return TEST_LINE;
    }
    if (S.store_len[d] <= 0) {
        return TAGLINE;
    }
    const int j = r % (n + 1);
    constexpr int NTIPS = int(sizeof(TIPS) / sizeof(TIPS[0]));
    return j < n ? S.notes[d][j] : TIPS[r / (n + 1) % NTIPS];
}

// What the title knows of a driver's save: what it is to this build, how far along, and its notes.
void learn(int d)
{
    S.state[d] = S.unread[d] ? S.unread[d] : games::ridgeback_save_state(S.store[d], S.store_len[d]);
    const bool known = S.state[d] == RB_SAVE_READABLE;
    S.done[d] = known ? games::ridgeback_progress(S.store[d], S.store_len[d]) : 0;
    S.notes_n[d] = known ? games::ridgeback_notes(S.store[d], S.store_len[d], S.notes[d], 3) : 0;
}

// The driving one's last expedition, offered on the drivers card: one kept, that this build can read, and their save
// now not one it can't (that stays where it is until it is copied aside).
bool has_last(int d)
{
    return S.last[d] && S.last_len[d] > 0 && S.state[d] < RB_SAVE_NEWER && games::ridgeback_save_state(S.last[d], S.last_len[d]) == RB_SAVE_READABLE;
}
bool back_armed()  // (Bring back tapped once: a second tap within CONFIRM_US goes through)
{
    return S.back_at && S.back_d == S.prefs.driver && esp_timer_get_time() - S.back_at < CONFIRM_US;
}

// How far a driver's expedition is, in words.
void done_words(char *out, int n, int d)
{
    if (S.state[d] >= RB_SAVE_NEWER) {  // (kept as it is: the ribbon says why)
        snprintf(out, size_t(n), "%s", S.state[d] == RB_SAVE_NEWER ? "A newer build's save" : "A save it can't read");
    } else if (S.store_len[d] <= 0) {
        snprintf(out, size_t(n), "No expedition yet");
    } else if (S.done[d] < 0) {
        snprintf(out, size_t(n), "An expedition under way");
    } else {
        snprintf(out, size_t(n), "%d%% of the land done", S.done[d] / 10);
    }
}

// A level's pill: its name on its colour.
void level_pill(rb_overlay_t *o, int x, int y, int w, int h, int level)
{
    const int lv = std::clamp(level, 0, 2);
    rb_fill_round(o, x, y + 2, w, h, h / 2, LEVEL_EDGE[lv], 255);
    rb_fill_round(o, x, y, w, h, h / 2, LEVEL_FILL[lv], 255);
    rb_text(o, RB_TEXT_13, x, y + (h - rb_text_height(RB_TEXT_13)) / 2, w, RB_ALIGN_CENTER, lv == 1 ? INK : CREAM, 255, 0, 1, LEVEL_NAMES[lv]);
}

void draw_title(rb_overlay_t *o)
{
    rb_fill_fade(o, 0, 250, 175, 0);  // shade under the words, as Glimdock's title does
    rb_fill_fade(o, 330, 150, 0, 160);
    rb_text(o, RB_TEXT_13, 0, 32, PW, RB_ALIGN_CENTER, battery_under(BAT_LOW) ? BRASS : CREAM2, 255, 0, 1, battery_words());  // (over the plaque)
    // the emblem breaking the left end of a stitched leather plaque, the name lettered beside it
    rb_fill_round(o, 56, 66, 380, 72, 18, BLACK, 90);
    rb_fill_round(o, 52, 60, 380, 72, 18, LEATHER, 240);
    stitch(o, 56, 64, 372, 64, LEATHER_L);
    rb_fill_circle(o, 82 + 2, 96 + 4, 50, BLACK, 90);
    rb_fill_circle(o, 82, 96, 50, LEATHER_D, 255);
    rb_bitmap_pal(o, 82 - 48, 96 - 48, 3, rb_icons::LOGO, rb_icons::LOGO_SIZE, rb_icons::LOGO_KEYS, rb_icons::LOGO_COLOURS, 255);
    rb_bitmap_pal(o, 140 + (290 - 3 * rb_icons::WORDMARK_W) / 2, 96 - 3 * rb_icons::WORDMARK_H / 2, 3, rb_icons::WORDMARK, rb_icons::WORDMARK_H,
                  rb_icons::WORDMARK_KEYS, rb_icons::WORDMARK_COLOURS, 255);
    // the tagline on a rust ribbon, or the driver's message board (or, Play tapped, what is being made)
    const int d = S.prefs.driver;
    char s[48], how[40];
    if (S.busy == BUSY_PLAY) {
        snprintf(s, sizeof(s), S.store_len[d] > 0 ? "Loading %s's expedition..." : "Making %s's land...", DRIVER_NAMES[d]);
    }
    rb_fill_round(o, 52, 146, 376, 40, 6, RUST, 235);
    rb_text(o, RB_TEXT_13, 62, 150, 356, RB_ALIGN_CENTER, CREAM, 255, 1, 2, S.busy == BUSY_PLAY ? s : ribbon_line());
    // the driver: their badge, name and how far their expedition is (a tap: the others)
    done_words(how, sizeof(how), d);
    rb_fill_round(o, DRV_X + 3, DRV_Y + 4, DRV_W, DRV_H, DRV_H / 2, BLACK, 90);
    rb_fill_round(o, DRV_X, DRV_Y, DRV_W, DRV_H, DRV_H / 2, LEATHER, 240);
    stitch(o, DRV_X + 4, DRV_Y + 4, DRV_W - 8, DRV_H - 8, LEATHER_L, DRV_H / 2 - 4);
    badge(o, DRV_X + DRV_H / 2 + 2, DRV_Y + DRV_H / 2, 19, d);
    snprintf(s, sizeof(s), "%s, driving", DRIVER_NAMES[d]);
    rb_text(o, RB_TEXT_16, DRV_X + DRV_H + 12, DRV_Y + 7, DRV_W - DRV_H - 60, RB_ALIGN_LEFT, CREAM, 255, 0, 1, s);
    level_pill(o, DRV_X + DRV_W - 146, DRV_Y + 8, 62, 20, S.prefs.level[d]);  // (their level, by their name)
    rb_text(o, RB_TEXT_13, DRV_X + DRV_H + 12, DRV_Y + 28, DRV_W - DRV_H - 60, RB_ALIGN_LEFT, CREAM2, 255, 0, 1, how);
    rb_text(o, RB_TEXT_13, DRV_X + DRV_W - 66, DRV_Y + (DRV_H - rb_text_height(RB_TEXT_13)) / 2, 50, RB_ALIGN_RIGHT, BRASS, 255, 0, 1, "Change");
    const int down = S.busy == BUSY_PLAY || S.aside_d == d ? 3 : 0;
    raised(o, PLAY_X, PLAY_Y, PLAY_W, PLAY_H + 4, PLAY_H / 2, RUST, RUST_D, 255, down > 0);
    rb_text(o, RB_TEXT_20, PLAY_X, PLAY_Y + down + (PLAY_H - rb_text_height(RB_TEXT_20)) / 2, PLAY_W, RB_ALIGN_CENTER, CREAM, 255, 0, 1,
            S.state[d] >= RB_SAVE_NEWER ? "Start a new one" : S.store_len[d] > 0 ? "Continue" : "Play");
    raised(o, SET_X, SET_Y, SET_W, SET_H + 4, SET_H / 2, PAPER_L, PAPER_E, 255, false);
    icon(o, games::ICON_COG, SET_X + 16, SET_Y + (SET_H - 24) / 2, INK, INK3, 255);
    rb_text(o, RB_TEXT_16, SET_X + 46, SET_Y + (SET_H - rb_text_height(RB_TEXT_16)) / 2, SET_W - 56, RB_ALIGN_LEFT, INK, 255, 0, 1, "Settings");
    if (S.stick.fitted || S.stick.clash) {  // the Joystick module: how it plays (learning its stick: its card in the hint's place)
        rb_text(o, RB_TEXT_13, 50, 414, PW - 100, RB_ALIGN_CENTER, CREAM2, 255, 1, 2, S.stick.fitted && S.stick.stage < 2 ? ""
                : S.stick.fitted ? "The joystick steers and drives  \xC2\xB7  its keys 1 to 4 press the buttons, B is the tap  \xC2\xB7  drag to turn the view"
                : "The joystick needs the right slot beside the Interaction module: swap them round to use both");
        return;
    }
    rb_text(o, RB_TEXT_13, 50, 414, PW - 100, RB_ALIGN_CENTER, CREAM2, 255, 1, 2,
            S.prefs.tilt ? (S.prefs.pedals && S.module ? "Tilt to steer, the module's buttons drive and brake  \xC2\xB7  drag to turn the view  \xC2\xB7  tap for the menu"
                            : "Tilt to steer and drive  \xC2\xB7  drag to turn the view  \xC2\xB7  tap for the menu, the minimap for the map")
            : S.prefs.right_thumb ? "Right thumb steers, left thumb drives  \xC2\xB7  drag along the top to turn the view, tap it for the menu"
            : "Left thumb steers, right thumb drives  \xC2\xB7  drag along the top to turn the view, tap it for the menu");
}

// The camera's view on its card: a hole in a brass ring (the frame shows it), or why there is none.
void draw_camera_ring(rb_overlay_t *o)
{
    rb_fill_circle(o, CAM_CX, CAM_CY + 3, CAM_R + 6, PAPER_E, 255);
    rb_fill_circle(o, CAM_CX, CAM_CY, CAM_R + 6, BRASS, 255);
    cut_disc(o, CAM_CX, CAM_CY, CAM_R);
    const rb_camera_state_t st = rb_camera_state();
    const char *say = st == RB_CAMERA_NONE ? "No camera module: fit it in the left slot" : st == RB_CAMERA_FAILED ? "The camera didn't start"
                      : st != RB_CAMERA_ON ? "Starting the camera..." : nullptr;
    if (say) {
        rb_text(o, RB_TEXT_16, CAM_CX - CAM_R + 24, CAM_CY - 22, 2 * CAM_R - 48, RB_ALIGN_CENTER, CREAM2, 255, 1, 3, say);
    }
}

void cam_button(rb_overlay_t *o, int x, int w, const char *label, bool main, bool on)
{
    raised(o, x, CAM_BTN_Y, w, CAM_BTN_H + 4, CAM_BTN_H / 2, main ? RUST : PAPER_L, main ? RUST_D : PAPER_E, on ? 255 : 120, false);
    rb_text(o, main ? RB_TEXT_20 : RB_TEXT_16, x, CAM_BTN_Y + (CAM_BTN_H - rb_text_height(main ? RB_TEXT_20 : RB_TEXT_16)) / 2, w, RB_ALIGN_CENTER,
            main ? CREAM : INK, on ? 255 : 140, 0, 1, label);
}

// A driver's photo for their badge: the camera's view, Turn and Mirror to set it upright, Take; Remove for one taken.
void draw_photo_card(rb_overlay_t *o)
{
    char title[32];
    snprintf(title, sizeof(title), "%s's photo", DRIVER_NAMES[S.photo_driver]);
    card(o, TC_X, TC_Y, TC_W, TC_H, title, games::ICON_CAMERA, TC_W - 80);
    rb_text(o, RB_TEXT_16, TC_X + TC_W - 92, TC_Y + 7 + (HEAD_H - rb_text_height(RB_TEXT_16)) / 2, 70, RB_ALIGN_RIGHT, CREAM, 255, 0, 1, "Done");
    draw_camera_ring(o);
    const bool on = rb_camera_state() == RB_CAMERA_ON;
    cam_button(o, TURN_X, TURN_W, "Turn", false, on);
    cam_button(o, TAKE_X, TAKE_W, "Take", true, on);
    cam_button(o, MIRROR_X, MIRROR_W, "Mirror", false, on);
    if (S.has_photo[S.photo_driver]) {
        rb_text(o, RB_TEXT_13, TC_X, REMOVE_Y, TC_W, RB_ALIGN_CENTER, RUST_D, 255, 0, 1, "Remove the photo");
    }
    if (const esp_err_t err = S.photo_err[S.photo_driver]; err != ESP_OK) {  // (theirs not kept: under the camera, the title naming them)
        static const char *const WORDS[2] = RB_PHOTO_CARD_NOT_KEPT;
        rb_text(o, RB_TEXT_13, TC_X + 20, CAM_CY + CAM_R + 12, TC_W - 40, RB_ALIGN_CENTER, RUST_D, 255, 0, 1, WORDS[err != ESP_ERR_NVS_NOT_ENOUGH_SPACE]);
    }
}

// The paint shop's scan (over its card): the camera's view with a small ring in its middle, the colour in that ring
// beside the button that paints the truck it.
void draw_scan_card(rb_overlay_t *o)
{
    card(o, TC_X, TC_Y, TC_W, TC_H, "Scan a colour", games::ICON_CAMERA, TC_W - 80);
    rb_text(o, RB_TEXT_16, TC_X + TC_W - 92, TC_Y + 7 + (HEAD_H - rb_text_height(RB_TEXT_16)) / 2, 70, RB_ALIGN_RIGHT, CREAM, 255, 0, 1, "Cancel");
    draw_camera_ring(o);
    const bool on = rb_camera_state() == RB_CAMERA_ON;
    if (on) {
        rb_fill_circle(o, CAM_CX, CAM_CY, 16, PAPER_L, 235);
        cut_disc(o, CAM_CX, CAM_CY, 12);
    }
    rb_text(o, RB_TEXT_13, TC_X + 20, CAM_CY + CAM_R + 12, TC_W - 40, RB_ALIGN_CENTER, INK2, 255, 0, 1, "Hold a colour up to the camera, in the small ring");
    rb_fill_circle(o, SWATCH_CX, SWATCH_CY + 2, SWATCH_R + 5, PAPER_E, 255);
    rb_fill_circle(o, SWATCH_CX, SWATCH_CY, SWATCH_R + 5, PAPER_D, 255);
    cut_disc(o, SWATCH_CX, SWATCH_CY, SWATCH_R);
    cam_button(o, PAINT_X, PAINT_W, "Paint it this colour", true, on);
}

// The game's frame under a camera card: dark, the camera's view in its disc, the scan's colour (the middle of the
// view, averaged) in its own.
void draw_camera_frame(uint16_t *frame)
{
    for (int i = 0; i < RB_FRAME_W * RB_FRAME_H; ++i) {
        frame[i] = CAM_BACK;
    }
    if (!S.cam || rb_camera_state() != RB_CAMERA_ON) {
        S.cam_seq = 0;
        return;
    }
    rb_camera_picture(S.cam, &S.cam_seq);
    if (!S.cam_seq) {
        return;
    }
    constexpr int SIDE = RB_CAMERA_SIDE;
    const int fcx = CAM_CX / 2, fcy = CAM_CY / 2, r = CAM_R / 2 + 1;
    for (int y = -r; y <= r; ++y) {
        const int dx = int(sqrtf(float(r * r - y * y)));
        const int sy = std::clamp(y + SIDE / 2, 0, SIDE - 1);
        for (int x = -dx; x <= dx; ++x) {
            frame[(fcy + y) * RB_FRAME_W + fcx + x] = S.cam[sy * SIDE + std::clamp(x + SIDE / 2, 0, SIDE - 1)];
        }
    }
    if (!S.scanning) {
        return;
    }
    int sum[3] = {};
    constexpr int A = 6;  // (the ring's middle: 12 x 12 of the picture)
    for (int y = -A; y < A; ++y) {
        for (int x = -A; x < A; ++x) {
            const uint16_t c = S.cam[(SIDE / 2 + y) * SIDE + SIDE / 2 + x];
            sum[0] += (c >> 11) << 3 | (c >> 13), sum[1] += ((c >> 5) & 63) << 2 | ((c >> 9) & 3), sum[2] += (c & 31) << 3 | ((c >> 2) & 7);
        }
    }
    constexpr int N = 4 * A * A;
    S.scan_rgb = uint32_t(sum[0] / N) << 16 | uint32_t(sum[1] / N) << 8 | uint32_t(sum[2] / N);
    const uint16_t c = uint16_t(((S.scan_rgb >> 8) & 0xF800) | ((S.scan_rgb >> 5) & 0x07E0) | ((S.scan_rgb >> 3) & 0x1F));
    const int scx = SWATCH_CX / 2, scy = SWATCH_CY / 2, sr = SWATCH_R / 2 + 1;
    for (int y = -sr; y <= sr; ++y) {
        const int dx = int(sqrtf(float(sr * sr - y * y)));
        for (int x = -dx; x <= dx; ++x) {
            frame[(scy + y) * RB_FRAME_W + scx + x] = c;
        }
    }
}

// A new driver's first Play: their level, a row each with what it means (a tap: that one, and the expedition made).
void draw_level_card(rb_overlay_t *o)
{
    rb_fill_fade(o, 0, PH, 150, 150);
    card(o, TC_X, TC_Y, TC_W, TC_H, "Pick a level", games::ICON_PEAK, TC_W - 80);
    rb_text(o, RB_TEXT_16, TC_X + TC_W - 92, TC_Y + 7 + (HEAD_H - rb_text_height(RB_TEXT_16)) / 2, 70, RB_ALIGN_RIGHT, CREAM, 255, 0, 1, "Back");
    char s[96];
    snprintf(s, sizeof(s), "How hard should %s's expedition be? The drivers card changes it any time.", DRIVER_NAMES[S.prefs.driver]);
    rb_text(o, RB_TEXT_13, TC_X + 24, TC_ROW0, TC_W - 48, RB_ALIGN_CENTER, INK2, 255, 1, 2, s);
    for (int lv = 0; lv < 3; ++lv) {
        const int y = LV_ROW0 + lv * (LV_ROW_H + 8);
        if (S.pad_on && lv == S.menu_sel) {  // (a controller's pick: a brass ring round it)
            rb_fill_round(o, TC_X + 13, y - 3, TC_W - 26, LV_ROW_H + 6, 13, BRASS, 255);
        }
        raised(o, TC_X + 16, y, TC_W - 32, LV_ROW_H - 4, 10, PAPER_L, PAPER_E, 255, false);
        level_pill(o, TC_X + 32, y + (LV_ROW_H - 4 - 24) / 2 - 1, LEVEL_W, 24, lv);
        const int tx = TC_X + 32 + LEVEL_W + 16, tw = TC_W - 32 - (tx - TC_X) - 8, lh = rb_text_height(RB_TEXT_13);
        const int lines = std::min(3, (rb_text_width(RB_TEXT_13, LEVEL_WHAT[lv]) + tw - 1) / tw);
        rb_text(o, RB_TEXT_13, tx, y + (LV_ROW_H - 4 - lines * lh) / 2 - 1, tw, RB_ALIGN_LEFT, INK, 255, 1, 3, LEVEL_WHAT[lv]);
    }
}

// Over the title: the drivers, a row each (a tap: that one drives), or the settings (a switch a row, the volume).
// A setting's pill (a choice tapped round): its word on brass, or on paper for the first (off).
void setting_pill(rb_overlay_t *o, int x, int y, const char *word, bool first)
{
    rb_fill_round(o, x, y + 3, PILL_W, PILL_H - 3, (PILL_H - 3) / 2, first ? PAPER_E : BRASS_D, 255);
    rb_fill_round(o, x, y, PILL_W, PILL_H - 3, (PILL_H - 3) / 2, first ? PAPER_D : BRASS, 255);
    rb_text(o, RB_TEXT_13, x, y + (PILL_H - 3 - rb_text_height(RB_TEXT_13)) / 2, PILL_W, RB_ALIGN_CENTER, INK, 255, 0, 1, word);
}

// The settings card's rows (SET_ROWS), and under them the volume, or Vibe Mode, the version and the battery.
void draw_settings(rb_overlay_t *o)
{
    const int page = S.set_page;
    for (int i = 0; i < SET_ROWS; ++i) {
        const int y = TC_ROW0 + i * TC_ROW_H;
        if (i < SET_ROWS - 1) {
            rb_fill_round(o, TC_X + 20, y + TC_ROW_H - 4, TC_W - 40, 1, 0, PAPER_E, 255);
        }
        if (page == 0 && i == SET_NOTE) {  // (whose these are, and the AI key)
            char note[112];
            snprintf(note, sizeof(note), RB_SETTINGS_NOTE, DRIVER_NAMES[S.prefs.driver]);
            rb_text(o, RB_TEXT_13, TC_X + 24, y + 3, TC_W - 48, RB_ALIGN_CENTER, INK2, 255, 1, 2, note);
            continue;
        }
        const bool dim = ((page == 0 && i == SET_PEDALS) || (page == 1 && i == SET_ROOM)) && !S.module;  // (no module fitted)
        rb_text(o, RB_TEXT_16, TC_X + 24, y + 2, 200, RB_ALIGN_LEFT, INK, dim ? 140 : 255, 0, 1, SET_NAMES[page][i]);
        const bool pill = (page == 0 && i == SET_THUMB) || (page == 1 && (i == SET_HAPTICS || i == SET_BRIGHT));
        rb_text(o, RB_TEXT_13, TC_X + 24, y + 22, pill ? TC_W - 56 - PILL_W : TC_W - 110, RB_ALIGN_LEFT, INK2, dim ? 140 : 255, 1, 1,  // (clear of it)
                dim ? SET_ALONE : SET_WHAT[page][i]);
        const int px = TC_X + TC_W - 24 - PILL_W, sx = TC_X + TC_W - 72;
        if (page == 0 && i == SET_THUMB) {
            setting_pill(o, px, y + 5, S.prefs.right_thumb ? "Right" : "Left", false);
        } else if (page == 0 && i == SET_MORE) {
            icon(o, games::ICON_NEXT, TC_X + TC_W - 62, y + 7, INK, INK3, 255);
        } else if (page == 0) {
            draw_switch(o, sx, y + 4, i == SET_TILT ? S.prefs.tilt : i == SET_FLIP ? S.prefs.flip : S.prefs.pedals, dim);
        } else if (i == SET_HAPTICS) {
            setting_pill(o, px, y + 5, HAPTIC_NAMES[std::min<int>(S.prefs.haptics, 2)], S.prefs.haptics == 0);
        } else if (i == SET_BRIGHT) {
            setting_pill(o, px, y + 5, BRIGHT_NAMES[std::min<int>(S.prefs.bright, 4)], false);
        } else {
            const bool on = i == SET_SOUND ? S.prefs.sound : i == SET_MUSIC ? S.prefs.music : i == SET_SPEED ? S.prefs.speed : S.prefs.room;
            draw_switch(o, sx, y + 4, on, dim || (i == SET_MUSIC && !S.prefs.sound));
        }
    }
    if (page == 0) {
        draw_volume(o, VOL_TITLE_Y, true);
        return;
    }
    // (a second tap leaves for it; in test mode it waits, dimmed, till the test ends: the board is kept as it is)
    static const char *const vibe_words[3] = RB_VIBE_WORDS;
    const bool test = testing.load(std::memory_order_relaxed) != 0;
    const bool armed = !test && S.vibe_at && esp_timer_get_time() - S.vibe_at < CONFIRM_US;
    raised(o, VIBE_X, VOL_TITLE_Y, VIBE_W, VOL_H + 4, VOL_H / 2, armed ? RUST : PAPER_L, armed ? RUST_D : PAPER_E, test ? 120 : 255, false);
    rb_text(o, RB_TEXT_16, VIBE_X, VOL_TITLE_Y + (VOL_H - rb_text_height(RB_TEXT_16)) / 2, VIBE_W, RB_ALIGN_CENTER, armed ? CREAM : INK,
            test ? 140 : 255, 0, 1, vibe_words[test ? 2 : armed ? 1 : 0]);
    char version[48];
    snprintf(version, sizeof(version), "Ridgeback %s", esp_app_get_description()->version);
    const int rx = VIBE_X + VIBE_W + 12, rw = TC_X + TC_W - 24 - rx;
    rb_text(o, RB_TEXT_13, rx, VOL_TITLE_Y - 1, rw, RB_ALIGN_RIGHT, INK2, 255, 0, 1, version);
    rb_text(o, RB_TEXT_13, rx, VOL_TITLE_Y + 17, rw, RB_ALIGN_RIGHT, battery_under(BAT_LOW) ? RUST : INK2, 255, 0, 1, battery_words());
}

void draw_title_card(rb_overlay_t *o)
{
    if (S.title_card == TC_PHOTO) {
        draw_photo_card(o);
        return;
    }
    if (S.title_card == TC_LEVEL) {
        draw_level_card(o);
        return;
    }
    rb_fill_fade(o, 0, PH, 150, 150);
    const bool more = S.title_card == TC_SETTINGS && S.set_page;  // (the settings' second page: its band goes back)
    card(o, TC_X, TC_Y, TC_W, TC_H, S.title_card == TC_DRIVERS ? "Drivers" : more ? "More settings" : "Settings",
         S.title_card == TC_DRIVERS ? games::ICON_TRUCK : games::ICON_COG, TC_W - 80);
    rb_text(o, RB_TEXT_16, TC_X + TC_W - 92, TC_Y + 7 + (HEAD_H - rb_text_height(RB_TEXT_16)) / 2, 70, RB_ALIGN_RIGHT, CREAM, 255, 0, 1, more ? "Back" : "Done");
    if (S.title_card == TC_DRIVERS) {
        for (int d = 0; d < RB_DRIVERS; ++d) {
            const int y = TC_ROW0 + d * (TC_DRV_H + 6);
            const bool on = d == S.prefs.driver;
            if (on) {
                rb_fill_round(o, TC_X + 13, y - 3, TC_W - 26, TC_DRV_H + 6, 13, BRASS, 255);
            }
            raised(o, TC_X + 16, y, TC_W - 32, TC_DRV_H - 4, 10, PAPER_L, PAPER_E, 255, false);
            badge(o, TC_X + 16 + 30, y + (TC_DRV_H - 4) / 2, 18, d);
            char how[40];
            done_words(how, sizeof(how), d);
            const bool cam = rb_camera_fitted() || S.has_photo[d];  // (a photo for the badge: the camera's button)
            rb_text(o, RB_TEXT_16, TC_X + 16 + 60, y + 6, TC_W - 32 - 150, RB_ALIGN_LEFT, INK, 255, 0, 1, DRIVER_NAMES[d]);
            rb_text(o, RB_TEXT_13, TC_X + 16 + 60, y + 27, TC_W - 32 - (cam ? 214 : 164), RB_ALIGN_LEFT, INK2, 255, 0, 1, how);
            if (on) {
                rb_text(o, RB_TEXT_13, TC_X + TC_W - (cam ? 150 : 110), y + 6, 80, RB_ALIGN_RIGHT, MOSS_D, 255, 0, 1, "driving");
            }
            {
                // their level: a pill, tapped round Easy, Normal, Hard
                const int lv = std::min<int>(S.prefs.level[d], 2), px = TC_X + TC_W - (cam ? 150 : 110) + 6, py = y + 25;
                const uint32_t fill = LEVEL_FILL[lv], edge = LEVEL_EDGE[lv];
                rb_fill_round(o, px, py + 2, LEVEL_W, 22, 11, edge, 255);
                rb_fill_round(o, px, py, LEVEL_W, 22, 11, fill, 255);
                rb_text(o, RB_TEXT_13, px, py + (22 - rb_text_height(RB_TEXT_13)) / 2, LEVEL_W, RB_ALIGN_CENTER, lv == 1 ? INK : CREAM, 255, 0, 1, LEVEL_NAMES[lv]);
            }
            if (cam) {
                const int cx = TC_X + TC_W - 46, cy = y + (TC_DRV_H - 4) / 2;
                rb_fill_circle(o, cx, cy + 2, 19, PAPER_E, 255);
                rb_fill_circle(o, cx, cy, 19, PAPER_D, 255);
                icon(o, games::ICON_CAMERA, cx - 12, cy - 12, INK, INK3, 255);
            }
        }
        const int d = S.prefs.driver;
        if (has_last(d)) {  // the driving one's last expedition, kept as they ended it for a new one: Bring back
            char line[64];
            const int done = games::ridgeback_progress(S.last[d], S.last_len[d]);
            if (done >= 0) {
                snprintf(line, sizeof(line), "%s's last expedition: %d%% of the land done", DRIVER_NAMES[d], done / 10);
            } else {
                snprintf(line, sizeof(line), "%s's last expedition, kept as it ended", DRIVER_NAMES[d]);
            }
            rb_text(o, RB_TEXT_13, TC_X + 20, BACK_LINE_Y, TC_W - 40, RB_ALIGN_CENTER, INK2, 255, 0, 1, line);
            const bool armed = back_armed();
            raised(o, BACK_X, BACK_Y, BACK_W, BACK_H + 4, BACK_H / 2, armed ? RUST : PAPER_L, armed ? RUST_D : PAPER_E, 255, false);
            rb_text(o, RB_TEXT_16, BACK_X, BACK_Y + (BACK_H - rb_text_height(RB_TEXT_16)) / 2, BACK_W, RB_ALIGN_CENTER, armed ? CREAM : INK, 255, 0, 1,
                    armed ? "Tap again: they swap places" : "Bring back the last expedition");
            return;
        }
        rb_text(o, RB_TEXT_13, TC_X + 30, TC_ROW0 + RB_DRIVERS * (TC_DRV_H + 6) + 10, TC_W - 60, RB_ALIGN_CENTER, INK2, 255, 1, 3,
                "Tap a driver to drive, their level to change it. Easy: cheap tows, no damage. Hard: dear fuel, half the slate.");
        return;
    }
    draw_settings(o);
}

// A write of app_main's that didn't go through (the last of its kind: a save, the trail board, a last expedition kept,
// a copy of the save as the last version left it, the settings, the driving one's badge photo), in words for the pause
// card (RB_UNSAVED_WORDS, the host check measures them); nullptr: none.
const char *unsaved_note()
{
    static const char *const WORDS[5][2] = RB_UNSAVED_WORDS;
    static const rb_write_t KINDS[5] = {RB_WRITE_SAVE, RB_WRITE_BOARD, RB_WRITE_LAST, RB_WRITE_COPY, RB_WRITE_PREFS};
    for (int i = 0; i < 5; ++i) {
        const esp_err_t err = S.write_err[KINDS[i]];
        if (err != ESP_OK) {
            return WORDS[i][err != ESP_ERR_NVS_NOT_ENOUGH_SPACE];
        }
    }
    return photo_not_kept(S.prefs.driver, false);
}

void draw_paused(rb_overlay_t *o)
{
    rb_fill_fade(o, 0, PH, 150, 150);
    card(o, 40, 108, 400, 342, "Paused", games::ICON_NONE, 380);
    rb_text(o, RB_TEXT_13, 280, 115 + (HEAD_H - rb_text_height(RB_TEXT_13)) / 2, 140, RB_ALIGN_RIGHT, battery_under(BAT_LOW) ? HI : CREAM2, 255, 0, 1,
            battery_words());  // (the battery, at the band's end)
    const bool test = testing.load(std::memory_order_relaxed) != 0;  // (test mode: said in the goal's place, and as it leaves)
    rb_text(o, RB_TEXT_13, 60, 168, PW - 120, RB_ALIGN_CENTER, INK2, 255, 1, 1, test ? TEST_LINE : S.goal);  // (what is next: under the band)
    raised(o, 140, 196, 200, 58, 27, RUST, RUST_D, 255, false);
    rb_text(o, RB_TEXT_20, 140, 196 + (54 - rb_text_height(RB_TEXT_20)) / 2, 200, RB_ALIGN_CENTER, CREAM, 255, 0, 1, "Resume");
    const bool leaving = S.busy == BUSY_TITLE;  // (tapped: pressed in while the title's land is made)
    raised(o, 140, 270, 200, 54, 25, PAPER_L, PAPER_E, 255, leaving);
    rb_text(o, RB_TEXT_16, 140, 270 + (leaving ? 3 : 0) + (50 - rb_text_height(RB_TEXT_16)) / 2, 200, RB_ALIGN_CENTER, INK, 255, 0, 1, "Title screen");
    draw_volume(o, VOL_PAUSE_Y, true);
    const char *unsaved = unsaved_note();  // (a save that didn't go through: said first, until one does)
    char going[128];
    snprintf(going, sizeof(going), "%s. Going to the title screen...", test ? TEST_LINE : unsaved ? unsaved : "Saved");
    rb_text(o, RB_TEXT_13, 60, 404, PW - 120, RB_ALIGN_CENTER, INK2, 255, 1, 2,
            leaving ? going
            : unsaved ? unsaved
            : S.lift_wait ? "Lift the board to play on, or Resume again to play as it lies."
            : battery_note() ? battery_note()
            : S.set_down ? "The board was set down, so the game paused."
            : S.hot_note[0] ? S.hot_note
            : S.heat ? "The board is warm: the game runs a little slower until it cools."
            : "Tilt levels to how you hold the board on resume.");
}

void draw_ready(rb_overlay_t *o)
{
    char s[16];
    snprintf(s, sizeof(s), "%d", std::clamp(int(S.ready_left / (COUNTDOWN / 3)) + 1, 1, 3));
    rb_fill_circle(o, PW / 2 + 3, 204, 50, BLACK, 90);
    rb_fill_circle(o, PW / 2, 200, 50, LEATHER, 235);
    rb_text(o, RB_TEXT_44, 0, 200 - rb_text_height(RB_TEXT_44) / 2, PW, RB_ALIGN_CENTER, BRASS, 255, 0, 1, s);
    note(o, 262, 360, S.prefs.tilt ? "Hold the board as you'll play" : "Get ready", 245);
}

// Asleep: the emblem, small and dim on black, and how to wake it.
void draw_sleep(rb_overlay_t *o)
{
    rb_fill_circle(o, PW / 2, 208, 34, LEATHER_D, 150);
    rb_bitmap_pal(o, PW / 2 - 32, 208 - 32, 2, rb_icons::LOGO, rb_icons::LOGO_SIZE, rb_icons::LOGO_KEYS, rb_icons::LOGO_COLOURS, 150);
    int light = -1;
    int64_t moved = 0;
    const bool near = S.prefs.room && rb_input_room(&light, &moved);
    rb_text(o, RB_TEXT_13, 60, 262, PW - 120, RB_ALIGN_CENTER, INK3, 200, 1, 2, near ? "Asleep: touch it, or come near" : "Asleep: touch to wake");
}

int menu_choice(int x, int y);

// A tap on a card counts unless its finger went down as the card changed (a bounce), or it is the same spot as the
// last pick, again within half a second of the card changing (a double tap): quick taps elsewhere count at once.
bool card_tap_counts(int64_t t0, int x, int y)
{
    if (t0 <= S.card_at + CARD_BOUNCE) {
        return false;
    }
    return t0 > S.card_at + CARD_GUARD || abs(x - S.last_tap_x) > 40 || abs(y - S.last_tap_y) > 30;
}

// Redraws the HUD layer when what it shows changed; true when it did.
bool update_hud(int64_t now)
{
    const games::Hud &h = S.hud;
    const games::Menu &m = S.menu;
    S.ribbon = S.mode == Mode::Title && !S.asleep ? int(now / NOTE_US) : S.ribbon;  // (the title's ribbon: its next line in turn)
    {
        // the driver's news on the ribbon (another beat their time): a line's time in sight (no card over it), then gone
        const int d = S.prefs.driver;
        const bool saying = S.mode == Mode::Title && !S.asleep && S.title_card == TC_NONE && !S.busy && S.prefs.news[d][0];
        if (!saying || S.news_for != d) {
            S.news_for = saying ? d : -1, S.news_at = now;
        } else if (now - S.news_at > NOTE_US) {
            S.prefs.news[d][0] = 0, S.news_for = -1;
            if (S.cfg.want_prefs) {
                S.cfg.want_prefs(&S.prefs);
            }
        }
    }
    if (h.toast_seq != S.toast_seq) {
        S.toast_seq = h.toast_seq;
        S.toast_until = now + 2000000 + 35000 * int64_t(strlen(h.toast));  // (as long as it takes to read, as the game times it)
    }
    if (m.open != S.card_up) {
        S.card_up = m.open, S.card_seq = h.toast_seq;
    }
    // what a finger rests on now (still, not yet lifted): drawn pressed in
    S.press_row = -1, S.press_button = -1;
    for (const Finger &f : S.f) {
        if (!f.on || abs(f.x - f.sx) + abs(f.y - f.sy) >= TAP_MOVE) {
            continue;
        }
        if (S.mode == Mode::Play && m.open) {
            const int c = card_tap_counts(f.t0, f.sx, f.sy) ? menu_choice(f.sx, f.sy) : -1;  // (not counted: not drawn pressed)
            S.press_row = c != -1 ? c : S.press_row;
        } else if (f.button >= 0) {
            S.press_button = f.button;
        }
    }
    uint32_t marks = uint32_t(h.map_marks);  // (the map's marks: where they are, as one number)
    for (int i = 0; i < h.map_marks; ++i) {
        marks = marks * 31 + uint32_t(h.map_mark[i].x) * 7 + uint32_t(h.map_mark[i].y) + h.map_mark[i].tone + uint32_t(h.map_mark[i].name[0]);
    }
    marks = marks * 31 + uint32_t(h.map_truck_x) * 3 + uint32_t(h.map_truck_y) + uint32_t(int(h.map_truck_yaw * 20));
    // (the camera's cards: its state, whose photo, which are taken, how it is turned)
    const int cam = int(rb_camera_state()) + rb_camera_fitted() * 8 + S.scanning * 16 + S.photo_driver * 32 + S.has_photo[0] * 128 + S.has_photo[1] * 256 +
                    S.has_photo[2] * 512 + S.has_photo[3] * 1024 + S.prefs.camera * 2048;
    char key[512];  // everything shown, as text: redraw only when it differs
    snprintf(key, sizeof(key), "%u|%d|%d|%d|%d|%d|%s|%d|%s|%d%d%d%d|%s%s%s%s|%u|%d|%u|%d%d%d|%u|%d|%d|%s|%s|%d|%d|%d", unsigned(marks), int(S.mode) + S.busy * 10, h.score,
             int(h.meter * 60), int(h.meter2 * 60), h.meter_color != 0xFF6A3A, h.line, int(h.toast[0] && now < S.toast_until), h.toast,
             h.button[0].on, h.button[1].on, h.button[2].on, h.button[3].on, h.button[0].label, h.button[1].label, h.button[2].label,
             h.button[3].label, unsigned(m.seq), int(m.open),
             unsigned(S.title_card * 100000 + S.prefs.driver * 10000 + (S.store_len[S.prefs.driver] > 0) * 5000 + S.done[S.prefs.driver] + 1), S.prefs.tilt, S.prefs.flip, S.prefs.sound * 1000 + S.prefs.volume + S.prefs.pedals * 100000 + S.module * 1000000 + S.prefs.room * 10000000 + S.asleep * 20000000 + S.prefs.speed * 40000000,
             unsigned(S.mode == Mode::Ready ? int(S.ready_left / (COUNTDOWN / 3)) : 0), int(h.meter2_color) + S.menu_sel * 7 + S.pad_on * 1000,
             int(h.cinematic * 10) + int(h.cargo * 50) * 10000000 + (S.press_row + 3) * 100 + (S.press_button + 1) * 1000 + int(h.map) * 10000 + int(h.night * 4) * 100000 +
             int(h.quiet) * 1000000, h.title,
             h.subtitle, S.ribbon, cam, S.heat + (S.hot_note[0] ? 10 : 0) + 100 * (S.prefs.level[0] + 3 * S.prefs.level[1] + 9 * S.prefs.level[2] + 27 * S.prefs.level[3]) +
             100000 * (S.prefs.news[S.prefs.driver][0] != 0));  // (a bare view: its fade in steps, its words; what is pressed in)
    {
        // (the saves, as one number: what each is to this build and one not kept aside, the writes that didn't go
        // through, whose is being kept aside, Bring back)
        uint64_t saves = 0;
        auto said = [](esp_err_t err) {
            return uint64_t(err == ESP_OK ? 0 : err == ESP_ERR_NVS_NOT_ENOUGH_SPACE ? 1 : 2);
        };
        for (int d = 0; d < RB_DRIVERS; ++d) {
            saves = (saves * 8 + uint64_t(S.state[d] + 4 * S.aside_fail[d])) * 3 + said(S.photo_err[d]);
        }
        for (int k = 0; k < RB_WRITES; ++k) {
            saves = saves * 3 + said(S.write_err[k]);
        }
        saves = (saves * 8 + uint64_t(S.aside_d + 1)) * 4 + has_last(S.prefs.driver) + 2 * back_armed();
        const size_t n = strlen(key);
        snprintf(key + n, sizeof(key) - n, "|%llu", (unsigned long long)saves);
    }
    {
        // (the board set down: the pause card says so, and a Resume waiting for it lifted; test mode; the settings' page
        // and its new ones, Vibe Mode tapped once; the battery)
        const size_t n = strlen(key);
        const bool vibe = S.vibe_at && now - S.vibe_at < CONFIRM_US;
        snprintf(key + n, sizeof(key) - n, "|%d|%d|%d|%d|%d", int(S.set_down) + 2 * int(S.lift_wait) + 4 * S.set_page + 8 * int(vibe) + 16 * int(S.low_paused) +
                 32 * int(testing.load(std::memory_order_relaxed) != 0),
                 S.prefs.right_thumb + 2 * S.prefs.music + 4 * S.prefs.haptics + 16 * S.prefs.bright, S.bat_soc, S.bat_ma > 0,
                 S.stick.fitted ? S.stick.stage : S.stick.clash ? -2 : -1);  // (and the Joystick module's calibration)
    }
    if (!strcmp(key, S.drawn)) {
        return false;
    }
    strcpy(S.drawn, key);
    rb_overlay_clear();
    rb_overlay_t *o = rb_overlay_back();
    if (S.asleep) {
        draw_sleep(o);
        return true;
    }
    switch (S.mode) {
    case Mode::Title:
        if (S.title_card != TC_PHOTO) {  // (the photo card: over the camera's frame, not the title)
            draw_title(o);
        }
        if (S.title_card != TC_NONE) {
            draw_title_card(o);
        }
        break;
    case Mode::Ready:
        draw_play_hud(o, h, now);
        draw_ready(o);
        break;
    case Mode::Play:
        if (S.scanning) {
            draw_scan_card(o);
        } else if (m.open) {
            draw_menu(o, m, h.toast[0] && now < S.toast_until && h.toast_seq != S.card_seq ? h.toast : nullptr);
        } else {
            draw_play_hud(o, h, now);
        }
        break;
    case Mode::Paused:
        draw_play_hud(o, h, now);
        draw_paused(o);
        break;
    }
    if (S.stick.fitted && S.stick.stage < 2) {  // the Joystick module learning its stick: what to do, over whatever is up
        const int y = S.mode == Mode::Title ? 398 : 100;  // (the title: in its hint's place)
        rb_fill_round(o, 63, y + 3, 360, 58, 14, BLACK, 90);
        rb_fill_round(o, 60, y, 360, 58, 14, LEATHER, 245);
        stitch(o, 64, y + 4, 352, 50, LEATHER_L, 10);
        rb_text(o, RB_TEXT_16, 70, y + 6, 340, RB_ALIGN_CENTER, CREAM, 255, 0, 1, S.stick.stage == 0 ? "Circle the joystick round its edge" : "Now let the joystick go");
        rb_text(o, RB_TEXT_13, 70, y + 30, 340, RB_ALIGN_CENTER, CREAM2, 255, 0, 1,
                S.stick.stage == 0 ? "a few times: it learns how far it reaches" : "it learns where its middle is");
    }
    return true;
}

// ---- the controls ------------------------------------------------------------------------------
float dead_zone(float v, float zone)
{
    const float a = fabsf(v);
    return a < zone ? 0 : std::min(1.0f, (a - zone) / (1 - zone)) * (v < 0 ? -1.0f : 1.0f);
}

// The board's gravity in the screen's axes (x right, y down, z into the glass), filtered.
void read_tilt(const rb_motion_t &m)
{
    if (!m.ok) {
        return;
    }
    const uint8_t map = DEFAULT_IMU_MAP;
    const int ix = map & 3, iy = (map >> 3) & 3, iz = 3 - std::min(ix, 2) - std::min(iy, 2);
    const float px = m.accel[std::min(ix, 2)] * ((map & 4) ? -1.0f : 1.0f), py = m.accel[std::min(iy, 2)] * ((map & 32) ? -1.0f : 1.0f);
    const float v[3] = {-px, py, m.accel[std::clamp(iz, 0, 2)]};
    for (int k = 0; k < 3; ++k) {
        S.g[k] += 0.5f * (v[k] - S.g[k]);
    }
}

// The angle between two directions, degrees (any lengths; exact to a small angle, as acos near 1 isn't).
float angle_to(const float u[3], const float v[3])
{
    const float cx = u[1] * v[2] - u[2] * v[1], cy = u[2] * v[0] - u[0] * v[2], cz = u[0] * v[1] - u[1] * v[0];
    return atan2f(sqrtf(cx * cx + cy * cy + cz * cz), u[0] * v[0] + u[1] * v[1] + u[2] * v[2]) * 57.29578f;
}

// How still the board lies, each frame (SET_DOWN_S).
void measure_still(const rb_motion_t &m, float dt, int64_t now)
{
    Stillness &k = S.still;
    if (!m.ok) {
        k.s = k.level_s = 0;
        return;
    }
    const float a = std::min(1.0f, dt / STILL_AVG);
    float n = 0;
    for (int i = 0; i < 3; ++i) {
        k.g[i] += a * (m.accel[i] - k.g[i]);
        k.w[i] += a * (m.gyro[i] - k.w[i]);
        n += k.g[i] * k.g[i];
    }
    k.n = sqrtf(n);
    k.deg = angle_to(k.ref, k.g);
    k.peak_deg = std::max(k.peak_deg, k.deg);
    if (k.deg < STILL_DEG && k.n > 0.8f && k.n < 1.2f) {
        k.level_s += dt;
    } else {  // (gravity turned: a stillness begins again from here)
        k.level_s = 0;
        for (int i = 0; i < 3; ++i) {
            k.ref[i] = k.g[i] / std::max(k.n, 1e-3f), k.w0[i] = k.w[i];
        }
    }
    const bool learned = k.learned >= STILL_LEARN;
    float w = 0, steady = 0, raw = 0;
    for (int i = 0; i < 3; ++i) {
        const float d = k.w[i] - (learned ? k.off[i] : k.w0[i]), e = k.w[i] - k.w0[i], r = m.gyro[i] - (learned ? k.off[i] : k.w[i]);
        w += d * d, steady += e * e, raw += r * r;
    }
    k.dps = sqrtf(w);
    k.peak_dps = std::max(k.peak_dps, k.dps), k.peak_raw = std::max(k.peak_raw, sqrtf(raw));
    if (k.level_s > 0 && k.dps < STILL_DPS) {
        k.s += dt;
        if (k.s > 1) {  // (a while still: the gyro's own offset learned, and where it lies)
            for (int i = 0; i < 3; ++i) {
                k.off[i] = k.learned > 0 ? k.off[i] + std::min(1.0f, dt / 2) * (k.w[i] - k.off[i]) : k.w[i];
                k.lay[i] = k.g[i] / k.n;
            }
            k.learned += dt, k.lay_at = now;
        }
        return;
    }
    k.s = 0;
    if (sqrtf(steady) >= STILL_DPS) {  // (the gyro's turn changed: its stillness begins again from here)
        for (int i = 0; i < 3; ++i) {
            k.w0[i] = k.w[i];
        }
    } else if (learned && k.level_s > 4) {  // (gravity unmoved, the gyro steady, yet the offset reads a turn: it drifted,
        k.learned = 0;                       // as it does as the board warms, and is learned again)
    }
}

// The stillness numbers, a line every few seconds while playing: what SET_DOWN_S's marks are set by, from a desk's log.
// Still s / by gravity alone s, gravity turned deg / most, gyro dps / most / a sample's most, g, the gyro's offset (a
// "?" while it is learned). About 95 bytes with its prefix, 120 at its widest; app_main prints it, as it does all the
// game's lines (main.c), so the game's task never waits on the console.
void log_still(int64_t now)
{
    Stillness &k = S.still;
    if (now < k.log_at) {
        return;
    }
    k.log_at = now + STILL_LOG_US;
    ESP_LOGI(TAG, "still %.1f/%.1fs %.2f/%.2fdeg %.2f/%.2f/%.1fdps %.3fg off %.2f %.2f %.2f%s", double(k.s), double(k.level_s), double(k.deg),
             double(k.peak_deg), double(k.dps), double(k.peak_dps), double(k.peak_raw), double(k.n), double(k.off[0]), double(k.off[1]),
             double(k.off[2]), k.learned >= STILL_LEARN ? "" : "?");
    k.peak_deg = k.peak_dps = k.peak_raw = 0;
}

// A board set down mid-drive (SET_DOWN_S): paused now? asked: the pedal the game is given (the tilt's, unless a stick or
// the module's keys took it); pad: a controller is on.
bool set_down_now(float asked, bool pad, int64_t now)
{
    const Stillness &k = S.still;
    if (!S.prefs.tilt || S.scanning || now - k.quiet_at < int64_t(SET_DOWN_S * 1e6f)) {
        return false;
    }
    const bool waits = S.menu.open || S.hud.map || S.hud.cinematic > 0.5f;  // (the world waits, or a view to look at)
    const bool drives = !waits && asked != 0;
    if (pad && !drives) {  // (a controller's: the board stood where it is on purpose, the truck stopped by its player)
        return false;
    }
    return drives ? k.s >= SET_DOWN_S : k.s >= (waits ? SET_DOWN_WAIT_S : SET_DOWN_S) && (waits || S.hud.speed < STOPPED_MS);
}

// The board lying still, or so a moment ago (a tap on its glass jolts it); lifted from where it lay.
bool lying(int64_t now)
{
    return S.still.s > 1 || now - S.still.lay_at < 1500000;
}
bool lifted()
{
    return angle_to(S.still.lay, S.still.g) > LIFT_DEG;
}

// The fingers to the game's input (and the HUD's taps), as Glimdock's Games app does.
games::Input read_controls(const rb_touch_t &t, int64_t now, bool *pause_tap, int *title_tap)
{
    games::Input in;
    *pause_tap = false;
    *title_tap = -1;
    const bool tilt = S.prefs.tilt, thumbs = !tilt;
    if (tilt) {
        const float pitch = atan2f(S.g[1], S.g[2]);
        const float roll = atan2f(S.g[0], sqrtf(S.g[1] * S.g[1] + S.g[2] * S.g[2]));
        if (S.level_now) {
            S.pitch0 = pitch, S.roll0 = roll, S.level_now = false;
        }
        // (steering answers almost at once; the pedal waits for ~3.5 degrees, so a hand at rest keeps the truck still)
        in.x = dead_zone((roll - S.roll0) / TILT_FULL, 0.04f);
        in.y = dead_zone(games::angle_diff(S.pitch0, pitch) / TILT_FULL * (S.prefs.flip ? -1.0f : 1.0f), 0.12f);
        in.absolute = true;
    }
    // match each finger now to the one it was (nearest), then the new ones
    bool used[2] = {};
    for (Finger &f : S.f) {
        if (!f.on) {
            continue;
        }
        int best = -1, bd = 90 * 90;
        for (int i = 0; i < t.n; ++i) {
            const int d = (t.x[i] - f.x) * (t.x[i] - f.x) + (t.y[i] - f.y) * (t.y[i] - f.y);
            if (!used[i] && d < bd) {
                bd = d, best = i;
            }
        }
        if (best >= 0) {
            used[best] = true;
            f.x = t.x[best], f.y = t.y[best];
            if (thumbs && f.button >= 0 && abs(f.x - f.sx) + abs(f.y - f.sy) > TAP_MOVE * 3 / 2) {  // a thumb that slid off a button: it steers
                f.button = -1;
                f.steer = (f.sx < PW / 2) != S.prefs.right_thumb, f.pedal = !f.steer, f.look = false;
            }
            continue;
        }
        // lifted: a tap, a button, or the end of a drag
        // (a still press is a tap: quick on the view, which a resting finger turns, but on a card, the title, the pause
        // card or the pause button however long it was held, as it was drawn pressed)
        const bool held_ok = S.mode != Mode::Play || S.menu.open ||
                             (f.sx - PAUSE_X) * (f.sx - PAUSE_X) + (f.sy - PAUSE_Y) * (f.sy - PAUSE_Y) < (PAUSE_R + 8) * (PAUSE_R + 8);
        const bool tap = (now - f.t0 < TAP_US || held_ok) && abs(f.x - f.sx) + abs(f.y - f.sy) < TAP_MOVE;
        if (f.button >= 0) {
            if (!f.fired && button_at(S.hud, f.x, f.y) == f.button) {  // (thumb mode: on the lift, still on it)
                in.button = f.button;
            }
        } else if (tap) {
            in.tap_x = f.sx / 2, in.tap_y = f.sy / 2;  // in the frame's pixels
            S.tap_sx = f.sx, S.tap_sy = f.sy;          // (the panel's: the cards hit-test where this finger went down)
            S.tap_t0 = f.t0;
            if (!S.menu.open) {  // (a tap on the view that opens a card: a quick second one on that spot is held back too)
                S.last_tap_x = f.sx, S.last_tap_y = f.sy;
            }
            if (S.mode == Mode::Title) {
                *title_tap = 0;
            } else if ((f.sx - PAUSE_X) * (f.sx - PAUSE_X) + (f.sy - PAUSE_Y) * (f.sy - PAUSE_Y) < (PAUSE_R + 8) * (PAUSE_R + 8)) {
                *pause_tap = true;
                in.tap_x = in.tap_y = -1;
            } else if (!thumbs || f.sy < TOP_BAND) {
                in.action = true;
            }
        }
        f.on = false;
    }
    for (int i = 0; i < t.n; ++i) {
        if (used[i]) {
            continue;
        }
        for (Finger &f : S.f) {
            if (!f.on) {
                f = {};
                f.on = true, f.sx = f.x = t.x[i], f.sy = f.y = t.y[i], f.t0 = now;
                f.button = S.mode == Mode::Play && !S.menu.open ? button_at(S.hud, t.x[i], t.y[i]) : -1;
                if (f.button >= 0 && tilt) {  // (tilt steers: a button acts as it is pressed, no wait for the lift)
                    in.button = f.button, f.fired = true;
                }
                if (f.button < 0) {
                    if (S.hud.map) {
                        f.look = true;  // the map up: any finger drags it
                    } else if (thumbs) {
                        f.look = f.sy < TOP_BAND;
                        f.steer = !f.look && (f.sx < PW / 2) != S.prefs.right_thumb;  // (the steering thumb's half)
                        f.pedal = !f.look && !f.steer;
                    } else {
                        f.look = true;  // tilt steers: a finger turns the view
                    }
                }
                break;
            }
        }
    }
    // what the fingers down do
    for (const Finger &f : S.f) {
        if (!f.on || f.button >= 0) {
            continue;
        }
        if (f.look) {
            in.look = true;
            in.look_x = std::clamp(float(f.x - f.sx) / LOOK_REACH, -1.0f, 1.0f);
            in.look_y = std::clamp(float(f.sy - f.y) / LOOK_REACH, -1.0f, 1.0f);
        } else if (f.steer) {
            in.x = std::clamp(float(f.x - f.sx) / THUMB_REACH, -1.0f, 1.0f);
        } else if (f.pedal) {
            in.y = std::clamp(float(f.sy - f.y) / THUMB_REACH, -1.0f, 1.0f);
        }
    }
    return in;
}

// The Joystick module's part of the input, once it has learned its stick: it steers and drives (with tilt steering
// always, in the tilt's place; with two thumbs, while it is pushed), its keys 1 to 4 press the HUD's buttons and B is
// the tap.
void stick_input(games::Input &in, uint8_t pressed)
{
    if (!S.stick.fitted || S.stick.stage != 2) {
        return;
    }
    if (fabsf(S.stick.x) > 0.1f || fabsf(S.stick.y) > 0.1f || S.prefs.tilt) {  // (a stick a hair off its middle: the thumbs drive)
        in.x = S.stick.x, in.y = S.stick.y, in.absolute = true;
    }
    if (S.mode == Mode::Play && !S.menu.open) {
        for (int k = 1; k < RB_STICK_KEYS; ++k) {
            if (pressed & (1 << k)) {
                in.button = k - 1;
            }
        }
        in.action = in.action || (pressed & 1);
    }
}

// A tap's position on the menu card (rows, close) or the title screen.
int menu_choice(int x, int y)
{
    for (int i = 0; i < games::MENU_ROWS; ++i) {
        if (S.menu.row[i][0] && in_box(x, y, ROW_X, ROW_Y0 + i * (ROW_H + ROW_GAP), ROW_W, ROW_H)) {
            return S.menu.enabled[i] ? i : -1;
        }
    }
    return in_box(x, y, CARD_X + CARD_W - CLOSE_W, CARD_Y - 6, CLOSE_W + 12, HEAD_H + 26) ? -2 : -1;  // (the band's right end: the way out)
}

void start_title()
{
    S.game->reset(uint32_t(esp_timer_get_time()) ^ 0x5A5A1234u, true);
    S.mode = Mode::Title;
}

// The driver's expedition on: fresh, from their save (its land made: seconds), else from the pause card; then the count.
// Paused (made anew under the pause card, as test mode ends there): the pause card again, Resume going on as ever.
void start_play(bool fresh, bool paused = false)
{
    if (fresh) {
        const uint32_t seed = uint32_t(esp_timer_get_time()) ^ 0x5A5A1234u;
        const int d = S.prefs.driver;
        if (S.state[d] >= RB_SAVE_NEWER) {  // (one this build can't read is never played: Play keeps it aside first)
            return;
        }
        games::ridgeback_level(*S.game, S.prefs.level[d]);  // (a tow made as the save loads: at their level, not the title's)
        if (S.store[d] && S.store_len[d] > 0) {  // (the driver's expedition: on where they left it, its land made once)
            if (!S.game->resume(seed, S.store[d], S.store_len[d])) {
                // one that looked right but didn't load: kept as it is (the game saves nothing in its place), and the
                // title says so; Play then keeps it aside before a new one begins
                ESP_LOGW(TAG, "%s's save (%d bytes) didn't load: kept as it is", DRIVER_NAMES[d], S.store_len[d]);
                S.unread[d] = RB_SAVE_DAMAGED;
                learn(d);
                start_title();
                return;
            }
            S.done[d] = S.game->progress();  // (a save from before progress was kept: known from here)
            if (games::ridgeback_other_build(*S.game) && S.cfg.want_copy) {  // (another build's: kept aside as it was first)
                ESP_LOGI(TAG, "%s's save is another build's: a copy kept aside", DRIVER_NAMES[d]);  // (said first: before app_main's line on it)
                S.cfg.want_copy(d, S.store[d], S.store_len[d]);
            }
        } else {
            S.game->reset(seed, false);
        }
        S.board_seq = games::ridgeback_board_set(*S.game, S.board, S.board_len, d, DRIVER_NAMES);  // (whose runs: theirs)
        S.title_card = TC_NONE;
        S.game->take_events();
    }
    S.set_down = S.lift_wait = false;
    if (paused) {  // (no starter: the engine catches as Resume counts in; the new scene drawn behind the card, its goal)
        S.mode = Mode::Paused;
        S.still_frames = 0;
        games::ridgeback_goal(*S.game, S.goal, sizeof(S.goal));
        return;
    }
    // (a fresh start: the starter once the land is made, the engine catching as the countdown starts; seconds earlier,
    // while it was made, the catch would come with no engine to hear)
    if (S.prefs.sound) {
        rb_audio_effect(fresh ? RB_SOUND_CRANK : RB_SOUND_START);
    }
    S.mode = Mode::Ready;
    S.ready_left = COUNTDOWN;
    S.level_now = true;
}

// Resume (a tap, the AI key): at once, unless tilt steers and the board lies still (the count would level the tilt to
// it lying there, and lifting it would read as full pedal): then once it is lifted. Asked again while it waits: at once.
// (The Joystick module, once it has learned its stick, steers in the tilt's place: at once.)
void resume(int64_t now)
{
    const bool tilt = S.prefs.tilt && !(S.stick.fitted && S.stick.stage == 2);
    if (tilt && !S.lift_wait && lying(now) && !lifted()) {
        S.lift_wait = true;
        ESP_LOGI(TAG, "resume: once the board is lifted");
        return;
    }
    start_play(false);
}

// An expedition ended for a new one (the logbook's A new land, Start over): its last save (made as the card asked for
// the second tap) is kept as the driver's last expedition before the new one is saved in its place.
void keep_last(int d)
{
    if (!S.last[d] || S.store_len[d] <= 0) {
        return;  // (none saved yet: the last one kept stays)
    }
    memcpy(S.last[d], S.store[d], size_t(S.store_len[d]));
    S.last_len[d] = S.store_len[d];
    if (S.cfg.want_last) {
        S.cfg.want_last(d, S.last[d], S.last_len[d]);
    }
}

// Bring back (the drivers card, tapped twice): the driver's last expedition and the one now swap places, both kept.
void bring_back(int d)
{
    std::swap(S.store[d], S.last[d]);
    std::swap(S.store_len[d], S.last_len[d]);
    learn(d);
    // (said first: app_main prints it before any line of its own on the writes)
    ESP_LOGI(TAG, "%s's last expedition brought back (%d bytes; the one before kept in its place, %d)", DRIVER_NAMES[d], S.store_len[d], S.last_len[d]);
    if (S.cfg.want_last) {  // (app_main writes the last one first: the save then goes over the one it was)
        S.cfg.want_last(d, S.last_len[d] > 0 ? S.last[d] : nullptr, S.last_len[d]);
    }
    if (S.cfg.want_save) {
        S.cfg.want_save(d, S.store[d], S.store_len[d]);
    }
}

// The trail board, if a run changed it: kept for all the drivers.
void keep_board()
{
    if (!S.board || S.board_locked) {  // (another build's there: kept as it is, these runs' times not kept)
        return;
    }
    const int n = games::ridgeback_board_get(*S.game, S.board, RB_BOARD_CAP, &S.board_seq);
    if (n > 0) {
        S.board_len = n;
        if (S.cfg.want_board) {
            S.cfg.want_board(S.board, n);
        }
    }
}

void keep_save()
{
    keep_board();  // (the board with it: a run's finish saves its bonus and news, and the next frame can pause before the board is kept)
    const int d = S.prefs.driver;
    if (S.state[d] >= RB_SAVE_NEWER) {  // (one this build can't read: never written over)
        return;
    }
    if (games::ridgeback_ended(*S.game)) {  // an expedition just ended for a new one: its last save kept first
        keep_last(d);
    }
    const int n = S.store[d] ? S.game->save(S.store[d], RB_SAVE_CAP) : 0;
    if (n > 0) {  // the driver's next Play goes on from it, and the title says how far it is
        S.store_len[d] = n;
        learn(d);
        if (S.cfg.want_save) {
            S.cfg.want_save(d, S.store[d], n);
        }
    }
}

// How the camera's view is turned: the player's, else as its sensor sits.
uint8_t cam_orient()
{
    return S.prefs.camera == 0xFF ? rb_camera_upright() : S.prefs.camera;
}

// A photo for a driver's badge: the middle of the camera's view, each 3 x 3 of its pixels made one.
void take_photo(int d)
{
    if (!S.photo[d] || !S.cam || !S.cam_seq) {
        return;
    }
    constexpr int K = RB_CAMERA_SIDE / RB_PHOTO_SIDE;
    for (int y = 0; y < RB_PHOTO_SIDE; ++y) {
        for (int x = 0; x < RB_PHOTO_SIDE; ++x) {
            int r = 0, g = 0, b = 0;
            for (int j = 0; j < K; ++j) {
                for (int i = 0; i < K; ++i) {
                    const uint16_t c = S.cam[(y * K + j) * RB_CAMERA_SIDE + x * K + i];
                    r += c >> 11, g += (c >> 5) & 63, b += c & 31;
                }
            }
            S.photo[d][y * RB_PHOTO_SIDE + x] = uint16_t((r / (K * K)) << 11 | (g / (K * K)) << 5 | (b / (K * K)));
        }
    }
    S.has_photo[d] = true;
    if (S.cfg.want_photo) {
        S.cfg.want_photo(d, S.photo[d]);
    }
}

// A tap on the photo card: Turn, Take, Mirror, Remove.
void photo_tap(int tx, int ty)
{
    const int d = S.photo_driver;
    const bool on = rb_camera_state() == RB_CAMERA_ON;
    const bool row = ty >= CAM_BTN_Y - 8 && ty <= CAM_BTN_Y + CAM_BTN_H + 10;
    const uint8_t o = cam_orient();
    if (on && row && in_box(tx, ty, TURN_X - 6, CAM_BTN_Y - 8, TURN_W + 10, CAM_BTN_H + 18)) {
        S.prefs.camera = uint8_t((o & ~RB_CAMERA_TURN) | ((o + 1) & RB_CAMERA_TURN));
    } else if (on && row && in_box(tx, ty, MIRROR_X - 4, CAM_BTN_Y - 8, MIRROR_W + 10, CAM_BTN_H + 18)) {
        S.prefs.camera = uint8_t(o ^ RB_CAMERA_MIRROR_X);
    } else if (on && row && in_box(tx, ty, TAKE_X - 4, CAM_BTN_Y - 8, TAKE_W + 8, CAM_BTN_H + 18)) {
        take_photo(d);
        if (S.prefs.sound) {
            rb_audio_effect(RB_SOUND_PICKUP);
        }
        S.title_card = TC_DRIVERS;  // (back to the drivers: the badge with it)
        return;
    } else if (S.has_photo[d] && in_box(tx, ty, TC_X + 90, REMOVE_Y - 8, TC_W - 180, 30)) {
        S.has_photo[d] = false;
        if (S.cfg.want_photo) {
            S.cfg.want_photo(d, nullptr);
        }
        return;
    } else {
        return;
    }
    rb_camera_orient(cam_orient());
    if (S.cfg.want_prefs) {
        S.cfg.want_prefs(&S.prefs);
    }
}

// Play (the title's button, a controller's Start): the driver's expedition goes on; a new driver is asked their level
// first (the level card, theirs picked out). A save this build can't read (Start a new one) is first copied aside by
// app_main; the new expedition then begins as a new driver's does.
void play_pressed()
{
    const int d = S.prefs.driver;
    if (S.state[d] >= RB_SAVE_NEWER) {
        if (S.aside_d < 0 && S.cfg.want_aside) {
            S.aside_d = d, S.aside_at = esp_timer_get_time(), S.aside_fail[d] = false;
            S.cfg.want_aside(d);
        }
    } else if (S.store_len[d] > 0) {
        S.busy = BUSY_PLAY;  // (seconds of loading: the button shows it pressed first)
    } else {
        S.title_card = TC_LEVEL, S.menu_sel = std::min<int>(S.prefs.level[d], 2);
        S.card_at = esp_timer_get_time();  // (its taps count from now: Normal's row lies under Play)
    }
}

// A level picked on the level card: the driver's from now on, and their expedition made.
void pick_level(int lv)
{
    S.prefs.level[S.prefs.driver] = uint8_t(std::clamp(lv, 0, 2));
    if (S.cfg.want_prefs) {
        S.cfg.want_prefs(&S.prefs);
    }
    S.title_card = TC_NONE, S.busy = BUSY_PLAY;
    S.menu_sel = 0;  // (the camp's card that comes up: a controller's pick on its first row, the job board)
    rb_input_haptic_play(RB_HAPTIC_TAP);
}

// What app_main's writes came to (rb_play_written): one that didn't go through is said on the pause card; a save kept
// aside frees its place, and the new expedition Play asked for begins there (its level asked first).
void take_writes(int64_t now)
{
    for (int k = 0; k < RB_WRITES; ++k) {
        const uint32_t n = written_n[k].load(std::memory_order_acquire);
        if (n == S.write_seen[k]) {
            continue;
        }
        S.write_seen[k] = n;
        S.write_err[k] = written_err[k].load(std::memory_order_relaxed);
        if (k == RB_WRITE_ASIDE && S.aside_d >= 0) {
            const int d = S.aside_d;
            S.aside_d = -1, S.aside_fail[d] = S.write_err[k] != ESP_OK;
            if (!S.aside_fail[d]) {
                S.unread[d] = RB_SAVE_NONE, S.store_len[d] = 0;
                learn(d);
                if (S.mode == Mode::Title && d == S.prefs.driver && !S.busy && S.title_card == TC_NONE) {  // (a card up meanwhile: Play is theirs to press)
                    play_pressed();  // (now with no expedition: their level asked, as a new driver's)
                }
            }
        }
    }
    for (int d = 0; d < RB_DRIVERS; ++d) {
        const uint32_t n = photo_written_n[d].load(std::memory_order_acquire);
        if (n != S.photo_seen[d]) {
            S.photo_seen[d] = n, S.photo_err[d] = photo_written_err[d].load(std::memory_order_relaxed);
        }
    }
    if (S.aside_d >= 0 && now - S.aside_at > ASIDE_WAIT_US) {  // (no answer: as one that didn't go; Play tries again)
        S.aside_fail[S.aside_d] = true, S.write_err[RB_WRITE_ASIDE] = ESP_ERR_TIMEOUT;
        S.aside_d = -1;
    }
}

// Test mode's end (debug 51): what app_main read again (rb_play_reload) taken in place of all the tests changed, as at
// start (the saves, the last expeditions, the photos, the trail board, the settings), and the game made anew. Test
// mode is off before it is played: an expedition up (or Play pressed) goes on from the driver's save as Play has it,
// else the title. True: taken (the frame is the new screen's).
bool take_reload()
{
    if (reload_failed.exchange(false)) {
        S.test_leaving = false;
        ESP_LOGW(TAG, "test mode %u: what is kept wasn't read again: still on (debug 51 tries again)", unsigned(testing.load()));
    }
    Reload *const k = reload_in.exchange(nullptr, std::memory_order_acquire);
    if (!k) {
        return false;
    }
    const int64_t t0 = esp_timer_get_time();
    const bool play = S.busy == BUSY_PLAY || (S.busy != BUSY_TITLE && S.mode != Mode::Title);  // (where it was going)
    const bool paused = play && S.mode == Mode::Paused;  // (the pause card up: it stays, the expedition behind it anew)
    S.prefs = k->prefs;
    S.prefs.driver = std::min<uint8_t>(S.prefs.driver, RB_DRIVERS - 1);
    rb_input_haptic_level(S.prefs.haptics);
    rb_audio_music(S.prefs.music);
    rb_audio_volume(S.prefs.volume);
    S.ctl_driver = -1;  // (the driver's own controls in use again: use_controls)
    for (int d = 0; d < RB_DRIVERS; ++d) {
        S.store_len[d] = S.store[d] ? k->save_len[d] : 0;
        if (S.store_len[d] > 0) {
            memcpy(S.store[d], k->save[d], size_t(S.store_len[d]));
        }
        S.unread[d] = k->save_big[d] ? RB_SAVE_NEWER : RB_SAVE_NONE;
        S.last_len[d] = S.last[d] ? k->last_len[d] : 0;
        if (S.last_len[d] > 0) {
            memcpy(S.last[d], k->last[d], size_t(S.last_len[d]));
        }
        S.has_photo[d] = S.photo[d] && k->has_photo[d];
        if (S.has_photo[d]) {
            memcpy(S.photo[d], k->photo[d], RB_PHOTO_BYTES);
        }
        S.aside_fail[d] = false;
        learn(d);
    }
    S.board_locked = k->board_locked;
    S.board_len = S.board ? k->board_len : 0;
    if (S.board_len > 0) {
        memcpy(S.board, k->board, size_t(S.board_len));
    }
    heap_caps_free(k);
    S.aside_d = -1, S.back_at = S.vibe_at = 0, S.news_for = -1;
    S.busy = BUSY_NONE, S.busy_shown = false, S.title_card = TC_NONE, S.set_down = S.lift_wait = false;
    S.game.reset();  // (the tested one gone: a new one, as at start)
    S.game = games::make_ridgeback();
    S.board_seq = 0;
    const uint32_t test = testing.exchange(0);
    S.test_leaving = false;
    rb_pad_keep_bonds(true);
    const int d = S.prefs.driver;
    if (play && S.state[d] == RB_SAVE_READABLE && S.store_len[d] > 0) {
        start_play(true, paused);  // (one that won't load: the title, as Play has it)
    } else {
        start_title();
    }
    ESP_LOGI(TAG, "test mode %u off: what is kept read again, the game made anew and %s in %d ms; writes go on", unsigned(test),
             S.mode == Mode::Title ? "the title" : S.mode == Mode::Paused ? "the expedition loaded, paused" : "the expedition loaded",
             int((esp_timer_get_time() - t0) / 1000));
    return true;
}

// A tap on the settings card, under its band: a row's setting changed (and kept), the volume, the second page, or
// Vibe Mode (tapped twice).
void settings_tap(int tx, int ty)
{
    int row = -1;
    for (int i = 0; i < SET_ROWS; ++i) {
        if (in_box(tx, ty, TC_X + 10, TC_ROW0 + i * TC_ROW_H - 4, TC_W - 20, TC_ROW_H)) {
            row = i;
        }
    }
    if (S.set_page == 0) {
        set_volume(volume_tap(tx, ty, VOL_TITLE_Y));
        if (row == SET_MORE) {
            S.set_page = 1, S.vibe_at = 0;
        }
        if (row < 0 || row >= SET_MORE) {
            return;
        }
        bool *const v[4] = {&S.prefs.tilt, &S.prefs.flip, &S.prefs.pedals, &S.prefs.right_thumb};
        *v[row] = !*v[row];
        S.prefs.controls[S.prefs.driver] = controls_now();  // (the driving one's own)
    } else if (in_box(tx, ty, VIBE_X - 6, VOL_TITLE_Y - 6, VIBE_W + 12, VOL_H + 12)) {
        if (testing.load(std::memory_order_relaxed)) {  // (test mode: it waits till the test ends, dimmed; a tap does nothing)
            S.vibe_at = 0;
            return;
        }
        const int64_t now = esp_timer_get_time();
        const bool armed = S.vibe_at && now - S.vibe_at < CONFIRM_US;
        if (armed && now - S.vibe_at < CARD_GUARD) {
            return;  // (a double tap: not a second one)
        }
        if (armed) {
            ESP_LOGI(TAG, "to Vibe Mode");
            S.vibe_at = 0;
            if (S.cfg.want_back) {
                S.cfg.want_back();
            }
        } else {
            S.vibe_at = now;  // (the first: the button asks for a second)
        }
        rb_input_haptic_play(RB_HAPTIC_TAP);
        return;
    } else {
        switch (row) {
        case SET_SOUND:
            S.prefs.sound = !S.prefs.sound;
            break;
        case SET_MUSIC:
            S.prefs.music = !S.prefs.music;
            rb_audio_music(S.prefs.music);
            break;
        case SET_HAPTICS:  // (round it goes, and a knock to feel the new one by)
            S.prefs.haptics = uint8_t((S.prefs.haptics + 1) % 3);
            rb_input_haptic_level(S.prefs.haptics);
            rb_input_haptic_play(RB_HAPTIC_CLUNK);
            break;
        case SET_BRIGHT:
            S.prefs.bright = uint8_t((S.prefs.bright + 1) % 5);
            break;
        case SET_SPEED:
            S.prefs.speed = !S.prefs.speed;
            break;
        case SET_ROOM:
            S.prefs.room = !S.prefs.room;
            break;
        default:
            return;
        }
    }
    if (S.cfg.want_prefs) {
        S.cfg.want_prefs(&S.prefs);
    }
}

void on_title_tap(int tx, int ty)  // a tap on the title, or on a card over it
{
    if (!card_tap_counts(S.tap_t0, tx, ty)) {
        return;  // (a card came or went under a quick second tap there, or a finger's bounce: not a tap on what is there now)
    }
    S.last_tap_x = tx, S.last_tap_y = ty;
    if (S.title_card != TC_NONE) {
        if (S.title_card == TC_SETTINGS && S.set_page && in_box(tx, ty, TC_X, TC_Y, TC_W, 7 + HEAD_H)) {
            S.set_page = 0;  // (the settings' second page, its band: Back)
            return;
        }
        if (!in_box(tx, ty, TC_X, TC_Y, TC_W, TC_H) || ty < TC_Y + 7 + HEAD_H) {  // (off the card, or its band: Done)
            S.title_card = S.title_card == TC_PHOTO ? TC_DRIVERS : TC_NONE;
            return;
        }
        if (S.title_card == TC_PHOTO) {
            photo_tap(tx, ty);
            return;
        }
        if (S.title_card == TC_LEVEL) {
            for (int lv = 0; lv < 3; ++lv) {
                if (in_box(tx, ty, TC_X + 10, LV_ROW0 + lv * (LV_ROW_H + 8) - 3, TC_W - 20, LV_ROW_H + 6)) {
                    pick_level(lv);
                }
            }
            return;
        }
        if (S.title_card == TC_DRIVERS) {
            if (has_last(S.prefs.driver) && in_box(tx, ty, BACK_X - 6, BACK_Y - 6, BACK_W + 12, BACK_H + 12)) {
                const int64_t now = esp_timer_get_time();
                if (back_armed() && now - S.back_at < CARD_GUARD) {
                    return;  // (a double tap: not a second one)
                }
                if (back_armed()) {
                    S.back_at = 0;
                    bring_back(S.prefs.driver);
                } else {
                    S.back_at = now, S.back_d = S.prefs.driver;  // (the first: the button asks for a second)
                }
                if (S.prefs.sound) {
                    rb_audio_effect(RB_SOUND_PICKUP);
                }
                return;
            }
            for (int d = 0; d < RB_DRIVERS; ++d) {
                const int y = TC_ROW0 + d * (TC_DRV_H + 6);
                const bool cam = rb_camera_fitted() || S.has_photo[d];
                if (in_box(tx, ty, TC_X + TC_W - (cam ? 150 : 110) - 4, y + 16, LEVEL_W + 10, 40)) {  // (their level: round it goes)
                    S.prefs.level[d] = uint8_t((std::min<int>(S.prefs.level[d], 2) + 1) % 3);
                    if (S.cfg.want_prefs) {
                        S.cfg.want_prefs(&S.prefs);
                    }
                    if (S.prefs.sound) {
                        rb_audio_effect(RB_SOUND_PICKUP);
                    }
                    return;
                }
                if (cam && in_box(tx, ty, TC_X + TC_W - 80, y - 3, 70, TC_DRV_H + 6)) {
                    S.photo_driver = d, S.title_card = TC_PHOTO;  // (the camera's button: their photo)
                    return;
                }
                if (in_box(tx, ty, TC_X + 10, y - 3, TC_W - 20, TC_DRV_H + 6)) {
                    S.prefs.driver = uint8_t(d);  // (their expedition: Play goes on with it)
                    S.title_card = TC_NONE;
                    if (S.cfg.want_prefs) {
                        S.cfg.want_prefs(&S.prefs);
                    }
                    if (S.prefs.sound) {
                        rb_audio_effect(RB_SOUND_PICKUP);
                    }
                }
            }
            return;
        }
        settings_tap(tx, ty);
        return;
    }
    if (in_box(tx, ty, DRV_X - 6, DRV_Y - 6, DRV_W + 12, DRV_H + 10)) {
        S.title_card = TC_DRIVERS;
    } else if (in_box(tx, ty, SET_X - 10, SET_Y - 6, SET_W + 20, SET_H + 14)) {
        S.title_card = TC_SETTINGS;
        S.set_page = 0, S.vibe_at = 0;
    } else if (in_box(tx, ty, PLAY_X - 10, PLAY_Y - 8, PLAY_W + 20, PLAY_H + 16)) {
        play_pressed();
        rb_input_haptic_play(RB_HAPTIC_TAP);
    }
}

// The room: someone there keeps it awake (a touch, a button, the module's motion sensor; driving, always), and the
// title or the pause card left alone goes to sleep; the panel's brightness follows the room's light.
void update_room(int64_t now, float dt, bool touched)
{
    int light = -1;
    int64_t moved = 0;
    const bool sensors = S.prefs.room && rb_input_room(&light, &moved);
    if (touched || S.mode == Mode::Play || S.mode == Mode::Ready) {
        S.active_at = now;
    }
    const bool someone = sensors && moved > S.active_at;
    if (someone) {
        S.active_at = moved;
    }
    if (S.asleep && (touched || someone)) {
        S.asleep = false, S.still_frames = 0;  // (the scene drawn again: the title's goes on, the paused one is shown)
        S.swallow = touched;                   // (the touch that woke it is not a tap on what comes up)
        ESP_LOGI(TAG, "awake (%s)", touched ? "a touch" : "someone near");
    } else if (!S.asleep && (S.mode == Mode::Title || S.mode == Mode::Paused) && now - S.active_at > SLEEP_US) {
        S.asleep = true, S.still_frames = 0;
        ESP_LOGI(TAG, "asleep");
    }
    if (sensors && light >= 0) {  // (eased: a hand or a shadow passing doesn't flicker the panel)
        S.light = S.light < 0 ? float(light) : S.light + (float(light) - S.light) * std::min(1.f, dt * 0.4f);
    } else {
        S.light = -1;
    }
}

// The battery, from its gauge: charge (%), current (mA, + charging) and its own temperature. Read only (the gauge's
// standard commands; nothing is written to it), for the log: charging warms the board as much as the game does.
bool battery_read(int *soc, int *ma, float *temp_c)
{
    static i2c_master_dev_handle_t dev = nullptr;
    static bool tried = false;
    if (!dev && !tried) {
        tried = true;
        i2c_master_bus_handle_t bus = bsp_i2c_init() == ESP_OK ? bsp_i2c_get_handle() : nullptr;
        i2c_device_config_t dc = {};
        dc.dev_addr_length = I2C_ADDR_BIT_LEN_7;
        dc.device_address = BSP_BATTERY_I2C_ADDR;
        dc.scl_speed_hz = 100000;
        if (!bus || i2c_master_bus_add_device(bus, &dc, &dev) != ESP_OK) {
            dev = nullptr;
        }
    }
    if (!dev) {
        return false;
    }
    auto reg = [](uint8_t r, int16_t *v) {
        uint8_t b[2];
        if (i2c_master_transmit_receive(dev, &r, 1, b, 2, 50) != ESP_OK) {
            return false;
        }
        *v = int16_t(b[0] | b[1] << 8);
        return true;
    };
    int16_t t, c, q;
    if (!reg(0x06, &t) || !reg(0x0C, &c) || !reg(0x2C, &q)) {  // Temperature (0.1 K), Current, StateOfCharge
        return false;
    }
    *temp_c = float(uint16_t(t)) / 10.f - 273.15f, *ma = c, *soc = q;
    return true;
}

// The board's heat: the chip read every two seconds, and how far the game eases off for it (see WARM_C).
void update_heat(int64_t now)
{
    if (now < S.heat_at) {
        return;
    }
    S.heat_at = now + HEAT_LOOK_US;
    float c = 0;
    if (!S.tsens || temperature_sensor_get_celsius(S.tsens, &c) != ESP_OK) {
        return;
    }
    S.chip_c = c += float(S.heat_test);
    int soc = 0, ma = 0;
    float bc = 0;
    if (battery_read(&soc, &ma, &bc)) {
        S.bat_c = bc + float(S.heat_test), S.bat_soc = soc, S.bat_ma = ma;
        S.low_paused = S.low_paused && !(ma > 0 || soc > BAT_EMPTY + 2);  // (charged a little, or charging: it may pause again)
    }
    if (S.bat_c >= BAT_ALARM_C) {
        snprintf(S.hot_note, sizeof(S.hot_note), "The board is hot (its battery %.0f C): let it cool, out of the sun and off the charger", double(S.bat_c));
    } else if (S.bat_c < BAT_ALARM_C - EASED_C) {
        S.hot_note[0] = 0;
    }
    c = std::max(c, S.bat_c + BAT_OFFSET_C);  // (the hotter of the two, by its own marks)
    int h = c >= HOT_C ? 2 : c >= WARM_C ? std::max(S.heat, 1) : S.heat;
    if (h == 2 && c < HOT_C - EASED_C) {
        h = 1;
    }
    if (h == 1 && c < WARM_C - EASED_C) {
        h = 0;
    }
    if (h != S.heat) {
        ESP_LOGI(TAG, "%s (%.0f C): %s", h > S.heat ? (h == 2 ? "hot" : "warm") : (h ? "cooler" : "cool again"), c,
                 h ? (h == 2 ? "15 frames a second while it cools" : "20 frames a second while it cools") : "full speed");
        S.heat = h;
    }
}

// Where the cores' time went since the last call: each core's idle share, then the three busiest tasks (per cent of
// one core). The board's heat follows it: a core that never idles keeps the chip warm whatever the game draws.
void cpu_line(char *out, int cap)
{
    out[0] = 0;
#if configGENERATE_RUN_TIME_STATS && configUSE_TRACE_FACILITY
    constexpr int MAX = 48;
    struct Was {
        TaskHandle_t h;
        configRUN_TIME_COUNTER_TYPE t;
    };
    static TaskStatus_t *now_s = nullptr;
    static Was *was = nullptr;
    static int n_was = 0;
    static configRUN_TIME_COUNTER_TYPE total_was = 0;
    if (!now_s) {
        now_s = static_cast<TaskStatus_t *>(heap_caps_malloc(sizeof(TaskStatus_t) * MAX, MALLOC_CAP_SPIRAM));
        was = static_cast<Was *>(heap_caps_malloc(sizeof(Was) * MAX, MALLOC_CAP_SPIRAM));
        if (!now_s || !was) {
            return;
        }
    }
    configRUN_TIME_COUNTER_TYPE total = 0;
    const int n = int(uxTaskGetSystemState(now_s, MAX, &total));
    const float span = float(total - total_was);
    if (n_was > 0 && span > 0) {
        int idle[2] = {-1, -1};
        int top[3] = {-1, -1, -1};
        float top_k[3] = {0, 0, 0};
        for (int i = 0; i < n; ++i) {
            configRUN_TIME_COUNTER_TYPE before = now_s[i].ulRunTimeCounter;  // (a task new since: all of its time)
            for (int j = 0; j < n_was; ++j) {
                if (was[j].h == now_s[i].xHandle) {
                    before = was[j].t;
                    break;
                }
            }
            const float k = 100.f * float(now_s[i].ulRunTimeCounter - before) / span;
            const char *name = now_s[i].pcTaskName;
            if (strncmp(name, "IDLE", 4) == 0) {
                idle[name[4] == '1'] = int(lroundf(k));
                continue;
            }
            for (int t = 0; t < 3; ++t) {
                if (k > top_k[t]) {
                    for (int u = 2; u > t; --u) {
                        top[u] = top[u - 1], top_k[u] = top_k[u - 1];
                    }
                    top[t] = i, top_k[t] = k;
                    break;
                }
            }
        }
        int len = snprintf(out, size_t(cap), "cpu idle %d/%d%%", idle[0], idle[1]);
        for (int t = 0; t < 3 && top[t] >= 0 && len < cap; ++t) {
            len += snprintf(out + len, size_t(cap - len), ", %s %.0f%%", now_s[top[t]].pcTaskName, double(top_k[t]));
        }
    }
    n_was = n, total_was = total;
    for (int i = 0; i < n; ++i) {
        was[i] = {now_s[i].xHandle, now_s[i].ulRunTimeCounter};
    }
#endif
}

// The panel's brightness: Glimdock's, dimmer in a dim room (the room sensors on), low asleep. A change comes in
// steps of a few percent (a sleep or a wake at once), and only once it is worth one (no hunting round a level).
void update_brightness(int64_t now)
{
    int target = S.prefs.bright ? BRIGHT_LEVELS[std::min<int>(S.prefs.bright, 4)] : S.bright_base;  // (a level set: as it is)
    if (S.light >= 0 && !S.prefs.bright) {
        // (by the light's octaves: dark 35% of Glimdock's brightness, a dim lamp about two thirds, a lit room near all
        // of it, daylight all)
        const float k = log2f(1 + S.light) / 6;  // (64 counts and up: 1)
        target = int(lroundf(float(S.bright_base) * std::clamp(0.35f + 0.65f * k, 0.35f, 1.f)));
    }
    if (S.asleep) {
        target = std::max(3, target / 5);
    }
    if (S.bright_now < 0 || S.asleep != S.bright_asleep) {  // (the first, a sleep, a wake: at once)
        S.bright_now = target, S.bright_asleep = S.asleep, S.bright_moving = false, S.bright_at = now;
        rb_display_brightness(target);
        return;
    }
    if (target == S.bright_now) {
        S.bright_moving = false;
        return;
    }
    if (!S.bright_moving && abs(target - S.bright_now) < 5) {
        return;
    }
    if (now - S.bright_at < 300000) {
        return;
    }
    S.bright_moving = true, S.bright_at = now;
    S.bright_now += std::clamp(target - S.bright_now, -5, 5);
    rb_display_brightness(S.bright_now);
}

// A developer's op (the dev RPC: one at a time, each answered by its log line), taken as each frame begins, in every
// mode, so none waits in its place: the app's own (test mode, the heat's test, the speaker's sweep) act anywhere; the
// game's (Game::debug) only while driving (not under the scan's card), else dropped with a word. (Each answer is said
// before what it asks of app_main, which prints the game's lines as it gets to them: so before its own on that.)
void take_dev()
{
    int op, arg;
    if (!rb_input_dev(&op, &arg)) {
        return;
    }
    if (op == 90) {  // (a test of the heat: these degrees added to the chip's from now; 0 ends it)
        S.heat_test = std::clamp(arg, 0, 60), S.heat_at = 0;
        ESP_LOGI(TAG, "debug 90: the chip read %d C warmer", S.heat_test);
    } else if (op == 91) {  // (the speaker's low end: a sweep, 60 Hz to 2 kHz over 16 s; again stops it)
        rb_audio_sweep();
        ESP_LOGI(TAG, "debug 91: the speaker's sweep");
    } else if (op == 50 && !testing.load()) {  // (test mode: the driver's game kept as it stands, then nothing written until 51)
        // (their expedition, while it is up: driving, counting in, paused. On the title the game is the title's land,
        // never theirs: their save is as it was last kept, asked for as it was made)
        const bool theirs = S.mode != Mode::Title;
        ESP_LOGI(TAG, "debug 50: test mode %u on: %s, then nothing written until debug 51 or a restart", unsigned(S.tests + 1),
                 theirs ? "the game kept as it is" : "the driver's save as last kept (the title's land isn't theirs)");
        if (theirs) {
            keep_save();
        }
        testing.store(++S.tests);
        rb_pad_keep_bonds(false);  // (a controller paired meanwhile: not remembered)
    } else if (op == 51 && testing.load() && !S.test_leaving && S.cfg.want_reload) {  // (its end: what is kept, read again)
        S.test_leaving = true;
        ESP_LOGI(TAG, "debug 51: test mode %u ending: what is kept read again", unsigned(testing.load()));
        S.cfg.want_reload();
    } else if (op == 50 || op == 51) {  // (a 50 while one ends: not taken, as the reload turns test mode off)
        ESP_LOGI(TAG, "debug %d: test mode %s", op, !testing.load() ? "isn't on" : op == 51 ? "is ending already"
                 : S.test_leaving ? "is ending: not taken (send it again once it is off)" : "is on already");
    } else if (S.mode != Mode::Play || S.scanning) {
        ESP_LOGI(TAG, "debug %d %d: not taken: drive first", op, arg);
    } else {
        ESP_LOGI(TAG, "debug %d %d: %s", op, arg, S.game->debug(op, arg) ? "done" : "not known");
    }
}

void game_task(void *)
{
    S.game = games::make_ridgeback();
    {
        const int64_t t0 = esp_timer_get_time();
        start_title();
        ESP_LOGI(TAG, "the first title made in %d ms", int((esp_timer_get_time() - t0) / 1000));
    }
    int64_t last = esp_timer_get_time(), log_at = last + 10000000;
    S.active_at = last;
    int frames = 0;
    char prof[320];
    for (;;) {
        const int64_t now = esp_timer_get_time();
        const float dt = std::min(0.1f, float(now - last) / 1e6f);
        last = now;
        take_dev();  // (a developer's op: in every mode, as the frame begins)
        rb_touch_t touch;
        rb_motion_t motion;
        rb_input_touch(&touch);
        rb_input_motion(&motion);
        read_tilt(motion);
        measure_still(motion, dt, now);
        use_controls();  // (the driving one's own: another driver picked, theirs)
        bool pause_tap = false;
        int title_tap = -1;
        games::Input in = read_controls(touch, now, &pause_tap, &title_tap);
        // a tap on the menu card, the title screen or the pause card: where the lifted finger went down
        const int tx = S.tap_sx, ty = S.tap_sy;
        // a Bluetooth controller: sticks and triggers drive, buttons press the HUD's, d-pad and buttons work the menus
        rb_pad_t pad;
        rb_pad_read(&pad);
        S.pad_on = pad.connected;
        uint32_t pressed = pad.connected ? pad.buttons & ~S.pad_prev : 0;
        S.pad_prev = pad.connected ? pad.buttons : 0;
        bool left = false, right = false;
        S.module = rb_input_buttons(&left, &right);
        int key = rb_input_key_clicks();  // the AI key: a click pauses, and resumes
        // the Joystick module: its stick steers and drives once it has learned it, its keys 1 to 4 press the HUD's
        // buttons and B is the tap
        rb_input_stick(&S.stick);
        uint8_t stick_keys = 0;
        for (int k = 0; k < RB_STICK_KEYS; ++k) {
            stick_keys = uint8_t(stick_keys | (S.stick.keys[k] ? 1 << k : 0));
        }
        uint8_t stick_pressed = uint8_t(stick_keys & ~S.stick_prev);
        S.stick_prev = stick_keys;
        const bool stick_on = S.stick.fitted && S.stick.stage == 2;
        const bool stick_moved = stick_on && (fabsf(S.stick.x) > 0.3f || fabsf(S.stick.y) > 0.3f);
        // someone there: a finger, a button, a stick; asleep, it wakes (and that touch or button does nothing more)
        const bool sticks = pad.connected && (fabsf(pad.lx) > 0.3f || fabsf(pad.ly) > 0.3f || fabsf(pad.rx) > 0.3f || fabsf(pad.ry) > 0.3f ||
                                              pad.lt > 0.3f || pad.rt > 0.3f);
        const bool was_asleep = S.asleep;
        update_room(now, dt, touch.n > 0 || pressed || sticks || left || right || key || stick_moved || stick_pressed);
        if (touch.n > 0 || pressed || sticks || left || right || key || stick_moved || stick_pressed) {
            S.still.quiet_at = now;  // (someone there: not a board set down)
        }
        if (was_asleep || S.swallow) {
            in = games::Input{}, pressed = 0, title_tap = -1, pause_tap = false, key = 0, stick_pressed = 0;
            S.swallow = S.swallow && touch.n > 0;  // (until that finger lifts)
        }
        if (pad.connected) {
            auto dz = [](float v) {
                return fabsf(v) < 0.12f ? 0.f : (v - (v > 0 ? 0.12f : -0.12f)) / 0.88f;
            };
            const float steer = dz(pad.lx), drive = pad.triggers ? pad.rt - pad.lt : -dz(pad.ly);
            if (steer != 0 || fabsf(drive) > 0.05f) {  // the sticks drive while they are moved (else touch or tilt does)
                in.x = steer, in.y = drive, in.absolute = true;
                S.still.quiet_at = now;  // (a player at the controller, however gently: not a board set down)
            }
            in.pad = true;
            if (fabsf(pad.rx) > 0.15f || fabsf(pad.ry) > 0.15f) {
                in.look = true, in.look_x = pad.rx * 0.6f, in.look_y = -pad.ry * 0.8f;
            }
            static const uint32_t FACE[4] = {RB_PAD_B1, RB_PAD_B2, RB_PAD_B3, RB_PAD_B4};
            if (S.mode == Mode::Play && !S.menu.open) {
                for (int b = 0; b < 4; ++b) {
                    if (pressed & FACE[b]) {
                        in.button = b;
                    }
                }
                if (pressed & RB_PAD_SELECT) {
                    in.tap_x = MINI_CX_FRAME, in.tap_y = MINI_CY_FRAME;  // the minimap: the map
                }
                if (pressed & RB_PAD_R1) {
                    in.action = true;  // the tap: the camp's or the field's menu, right a rolled truck, start a trail
                }
                if (pressed & RB_PAD_L1) {
                    in.tap_x = COMPASS_X_FRAME, in.tap_y = COMPASS_Y_FRAME;  // the view back behind the truck
                }
                if (pressed & RB_PAD_START) {
                    pause_tap = true;
                }
            } else if ((S.mode == Mode::Title || S.mode == Mode::Paused) && (pressed & (RB_PAD_LEFT | RB_PAD_RIGHT))) {
                set_volume(std::clamp(S.prefs.volume + ((pressed & RB_PAD_RIGHT) ? 10 : -10), 0, 100));  // the d-pad: the volume
            } else if (S.mode == Mode::Title && S.title_card == TC_LEVEL && (pressed & (RB_PAD_UP | RB_PAD_DOWN | RB_PAD_B1 | RB_PAD_START))) {
                if (pressed & (RB_PAD_B1 | RB_PAD_START)) {
                    if (now - S.card_at > CARD_GUARD) {  // (START pressed twice: the card came up, no level picked yet)
                        pick_level(S.menu_sel);
                    }
                } else {
                    S.menu_sel = std::clamp(S.menu_sel + ((pressed & RB_PAD_DOWN) ? 1 : -1), 0, 2);
                }
            } else if (S.mode == Mode::Title && S.title_card != TC_NONE && (pressed & (RB_PAD_B2 | RB_PAD_START | RB_PAD_B1))) {
                S.title_card = TC_NONE;  // (a card over the title: closed)
            } else if (S.mode == Mode::Title && (pressed & RB_PAD_SELECT)) {
                S.prefs.driver = uint8_t((S.prefs.driver + 1) % RB_DRIVERS);  // the next driver
                if (S.cfg.want_prefs) {
                    S.cfg.want_prefs(&S.prefs);
                }
            } else if (S.mode == Mode::Title && !S.busy && (pressed & (RB_PAD_START | RB_PAD_B1))) {
                play_pressed();
            } else if (S.mode == Mode::Paused && !S.busy && (pressed & (RB_PAD_START | RB_PAD_B1))) {
                start_play(false);
            } else if (S.mode == Mode::Paused && !S.busy && (pressed & RB_PAD_B2)) {
                S.busy = BUSY_TITLE;
            }
        }
        stick_input(in, stick_pressed);
        if (stick_on && (S.stick.x != 0 || S.stick.y != 0)) {
            S.still.quiet_at = now;  // (a thumb on the stick, however light: not a board set down)
        }
        if (S.module) {  // the Interaction module: pedals (the game asks for them)
            in.module = true, in.module_left = left, in.module_right = right;
            in.left = in.left || left, in.right = in.right || right;
            if (S.prefs.pedals && S.prefs.tilt && !pad.connected && !stick_on) {  // (its buttons drive and brake; tilting forward and back does
                in.y = 0;                                             // nothing, so the board can be set down without the truck rolling off)
            }
        }
        const float asked = in.y;  // (the pedal the game is given, before a card takes the input)
        take_writes(now);  // (app_main's: a save that didn't go through, one kept aside)
        if (take_reload()) {  // (test mode's end: what is kept, the game made anew; seconds, as a slow change)
            S.swallow = true;
            continue;
        }
        const bool tapped = in.tap_x >= 0 || title_tap >= 0;
        // the button pressed and the card's word are out: the slow part now (as test mode ends, the reload's: it makes
        // what was asked for, once)
        if (S.busy && S.busy_shown && !S.test_leaving) {
            const int64_t t0 = esp_timer_get_time();
            const bool title = S.busy == BUSY_TITLE;
            if (title) {
                start_title();
            } else {
                start_play(true);
            }
            S.busy = BUSY_NONE, S.busy_shown = false;
            S.swallow = true;  // (a tap made while it was made was on a screen that stood still: not one on what comes up)
            ESP_LOGI(TAG, "%s in %d ms", title ? "the title made" : "the expedition loaded", int((esp_timer_get_time() - t0) / 1000));
            continue;  // (the next frame is the new screen's)
        }
        const bool empty = battery_under(BAT_EMPTY) && !S.low_paused;  // (the battery nearly empty: playing, saved and paused once)
        switch (S.mode) {
        case Mode::Title:
            if (!S.asleep && S.title_card != TC_PHOTO) {  // (asleep, or the camera's card up: the land stands still, not drawn)
                S.game->step(dt, games::Input{});
            }
            if (title_tap >= 0 && !S.busy) {
                on_title_tap(tx, ty);
            }
            break;
        case Mode::Ready:
            S.level_now = true;  // the tilt levels to the board as held until the count ends
            S.still.quiet_at = now;  // (a set-down's wait starts as play does: the count is no board left alone)
            if ((S.ready_left -= dt) <= 0) {
                S.mode = Mode::Play;
            }
            break;
        case Mode::Play:
            log_still(now);
            if ((pause_tap && !S.menu.open) || (key && !S.scanning) || empty || set_down_now(asked, pad.connected || stick_on, now)) {
                S.set_down = !pause_tap && !key && !empty;  // (set down: the pause card says so)
                if (empty) {
                    S.low_paused = true;
                    ESP_LOGW(TAG, "the battery nearly empty (%d%%): saved and paused", S.bat_soc);
                }
                if (S.set_down) {
                    ESP_LOGI(TAG, "set down: paused (still %.1f s, pedal %.2f, %.1f m/s)", double(S.still.s), double(asked), double(S.hud.speed));
                }
                S.mode = Mode::Paused;
                keep_save();
                games::ridgeback_goal(*S.game, S.goal, sizeof(S.goal));
                break;
            }
            if (S.scanning) {  // the scan's card takes the taps (and a controller's B1, B2): the colour, or put away
                in = games::Input{};
                const bool counts = tapped && card_tap_counts(S.tap_t0, tx, ty);
                const bool cancel = (counts && (!in_box(tx, ty, TC_X, TC_Y, TC_W, TC_H) || ty < TC_Y + 7 + HEAD_H)) || (pressed & (RB_PAD_B2 | RB_PAD_START));
                const bool paint = rb_camera_state() == RB_CAMERA_ON && S.cam_seq &&
                                   ((counts && in_box(tx, ty, PAINT_X - 6, CAM_BTN_Y - 8, PAINT_W + 12, CAM_BTN_H + 18)) || (pressed & RB_PAD_B1));
                if (paint || cancel) {
                    S.game->scanned(paint ? int32_t(S.scan_rgb) : -1);
                    S.last_tap_x = tx, S.last_tap_y = ty;
                    rb_input_haptic_play(RB_HAPTIC_TAP);
                }
                in.camera = true;
                S.game->step(dt, in);
                break;
            }
            if (S.menu.open) {  // the card takes the taps (and a controller's d-pad and buttons)
                in = games::Input{};
                // (a tap counts only when its finger went down on this card, a beat after it came: a quick second
                // tap on the last card, or a bounce, never picks the row now under it, nor buys a part's next tier)
                in.choice = tapped && card_tap_counts(S.tap_t0, tx, ty) ? menu_choice(tx, ty) : -1;
                if (in.choice != -1) {
                    S.last_tap_x = tx, S.last_tap_y = ty;
                }
                if (pad.connected) {
                    int rows[games::MENU_ROWS], n = 0;
                    for (int i = 0; i < games::MENU_ROWS; ++i) {
                        if (S.menu.row[i][0] && S.menu.enabled[i]) {
                            rows[n++] = i;
                        }
                    }
                    int at = 0;
                    while (at < n && rows[at] != S.menu_sel) {
                        ++at;
                    }
                    if (at >= n) {
                        at = 0;
                    }
                    if (pressed & RB_PAD_DOWN) {
                        at = n ? (at + 1) % n : 0;
                    } else if (pressed & RB_PAD_UP) {
                        at = n ? (at + n - 1) % n : 0;
                    }
                    S.menu_sel = n ? rows[at] : 0;
                    if ((pressed & RB_PAD_B1) && n) {
                        in.choice = S.menu_sel;
                    } else if (pressed & (RB_PAD_B2 | RB_PAD_START)) {
                        in.choice = -2;
                    }
                }
            }
            in.camera = rb_camera_fitted();  // (the paint shop can scan a colour)
            in.show_speed = S.prefs.speed;
            in.level = S.prefs.level[S.prefs.driver];
            in.day = today();
            keep_board();  // (a run on the trail board: kept for all the drivers)
            S.game->step(dt, in);
            if (in.button >= 0 || in.choice != -1) {  // a switch or a card's row: a tick under the finger
                rb_input_haptic_play(RB_HAPTIC_TAP);
            }
            break;
        case Mode::Paused:
            S.lift_wait = S.lift_wait && !S.asleep;  // (asleep: a Resume asked before is forgotten)
            if (S.lift_wait && !S.busy && lifted()) {  // (Resume waited for the board lifted: on now, the count levels it as held)
                ESP_LOGI(TAG, "lifted: on again");
                start_play(false);
                break;
            }
            if (key && !S.busy) {  // (the AI key: as Resume)
                resume(now);
                break;
            }
            if (tapped && !S.busy) {
                if (in_box(tx, ty, 130, 196, 220, 70)) {
                    resume(now);
                } else if (in_box(tx, ty, 130, 264, 220, 66)) {
                    S.busy = BUSY_TITLE;  // (seconds of making the title's land: the button shows it pressed first)
                    rb_input_haptic_play(RB_HAPTIC_TAP);
                } else {
                    set_volume(volume_tap(tx, ty, VOL_PAUSE_Y));
                }
            }
            break;
        }
        // Paused, the scene stands still: drawn twice (both frames), then left as it is, so a board left paused runs cool.
        // So under the game's cards and its map, while nothing behind them moves (the game says).
        // Asleep, both frames go black.
        // A camera's card: the frame is its view (the scene behind it isn't drawn).
        const bool held = S.mode == Mode::Paused || (S.mode == Mode::Play && !S.scanning && S.game->still());
        S.still_frames = held || S.asleep ? S.still_frames + 1 : 0;
        const bool camera_card = S.scanning || (S.mode == Mode::Title && S.title_card == TC_PHOTO);
        if (S.asleep) {
            if (S.still_frames <= 2) {
                memset(rb_display_back(), 0, size_t(RB_FRAME_W) * RB_FRAME_H * sizeof(uint16_t));
            }
        } else if (camera_card) {
            draw_camera_frame(rb_display_back());
        } else if (S.still_frames <= 2) {
            S.game->render(rb_display_back());
        }
        S.game->hud(&S.hud);
        const games::Menu *m = S.game->menu();
        S.menu = m ? *m : games::Menu{};
        if (S.menu.open && S.menu.seq != S.card_seen) {
            S.card_seen = S.menu.seq, S.card_at = now;
        }
        if (S.title_card != S.title_seen || S.set_page != S.page_seen) {  // (a title card came, went, gave way to another or
            S.title_seen = S.title_card, S.page_seen = S.set_page, S.card_at = now;  // turned its page: guarded as the game's are)
        }
        // the camera: open while one of its cards is up (the game asks for the scan's; the title's is the photo's)
        const bool scan = S.mode == Mode::Play && S.hud.scan;
        if (scan != S.scanning) {
            S.scanning = scan, S.card_at = now, S.cam_seq = 0;  // (the tap that asked is not a tap on it)
        }
        const bool camera_wanted = !S.asleep && (S.scanning || (S.mode == Mode::Title && S.title_card == TC_PHOTO));
        if (camera_wanted) {
            rb_camera_orient(cam_orient());
        }
        rb_camera_open(camera_wanted);
        const uint32_t ev = S.game->take_events();
        if (S.prefs.sound && S.mode == Mode::Play) {  // two sounds a frame (the mixer's two voices), the weightiest first
            // (in the mixer's own order of weight, games_audio.cpp's RANK)
            static const struct {
                uint32_t bit;
                rb_sound_t sound;
            } ORDER[] = {{games::EV_OVER, RB_SOUND_OVER}, {games::EV_WRECK, RB_SOUND_WRECK}, {games::EV_HIT, RB_SOUND_HIT},
                {games::EV_FANFARE, RB_SOUND_FANFARE}, {games::EV_THUD, RB_SOUND_THUD}, {games::EV_SHIMMER, RB_SOUND_SHIMMER},
                {games::EV_CRANK, RB_SOUND_CRANK}, {games::EV_SPLASH, RB_SOUND_SPLASH},
                {games::EV_CLUNK, RB_SOUND_CLUNK}, {games::EV_THUNDER, RB_SOUND_THUNDER}, {games::EV_DISCOVER, RB_SOUND_DISCOVER},
                {games::EV_LEVEL, RB_SOUND_LEVEL}, {games::EV_WARN, RB_SOUND_WARN}, {games::EV_RADIO, RB_SOUND_RADIO},
                {games::EV_RUMBLE, RB_SOUND_RUMBLE}, {games::EV_STAR, RB_SOUND_STAR}, {games::EV_POWER, RB_SOUND_POWER},
                {games::EV_AHEAD, RB_SOUND_AHEAD}, {games::EV_BEHIND, RB_SOUND_BEHIND}, {games::EV_PICKUP, RB_SOUND_PICKUP}
            };
            int played = 0;
            uint32_t heard = ev & (games::EV_SHIMMER | games::EV_FANFARE | games::EV_DISCOVER)
                             ? ev & ~(games::EV_LEVEL | games::EV_PICKUP)  // (the stinger in place of the plain jingle)
                             : ev;
            heard &= ev & games::EV_RUMBLE ? ~uint32_t(games::EV_THUNDER) : ~0u;  // (thunder far off: its rumble, no crack)
            heard &= ev & (games::EV_STAR | games::EV_RADIO) ? ~uint32_t(games::EV_POWER) : ~0u;  // (their own, not the flare's)
            heard &= ev & games::EV_WRECK ? ~uint32_t(games::EV_HIT) : ~0u;  // (the blow that wrecks it: its clank)
            heard &= ev & (games::EV_AHEAD | games::EV_BEHIND) ? ~uint32_t(games::EV_PICKUP) : ~0u;  // (a flag against the ghost)
            for (const auto &o : ORDER) {
                if ((heard & o.bit) && played < 2) {
                    rb_audio_effect(o.sound);
                    ++played;
                }
            }
            if (ev & games::EV_CALL) {  // an animal heard (on a voice of its own, under the effects)
                rb_audio_call(S.hud.call, S.hud.call_level);
            }
        }
        update_lights(S.hud, ev, dt, now);
        update_haptics(S.hud, ev, now);
        // (paused, counting back in, under a card or the map: it all goes on, softer)
        if (S.asleep) {
            // (asleep: quiet; what was playing fades out)
        } else if (S.prefs.sound && (S.mode == Mode::Play || S.mode == Mode::Paused || S.mode == Mode::Ready)) {
            const bool aside = S.menu.open || S.hud.map || S.mode != Mode::Play;
            if (S.hud.engine >= 0) {  // (under a card, the map or paused: the engine settles to an idle, never cut or jumped)
                const float k = std::min(1.f, dt * (aside ? 4.f : 25.f));
                S.engine_revs += ((aside ? std::min(S.hud.engine, 0.12f) : S.hud.engine) - S.engine_revs) * k;
                S.engine_load += ((aside ? 0.f : S.hud.engine_load) - S.engine_load) * k;
                S.engine_whine += ((aside ? 0.f : S.hud.engine_whine) - S.engine_whine) * k;
                S.engine_slip += ((aside ? 0.f : S.hud.engine_slip) - S.engine_slip) * k;
                rb_audio_engine(S.engine_revs, S.engine_load, S.engine_whine, S.engine_slip, S.hud.engine_kind, S.hud.engine_miss);
            }
            if (S.hud.ambient_wind + S.hud.ambient_rain + S.hud.ambient_birds + S.hud.ambient_crickets + S.hud.ambient_falls > 0) {  // the land goes on under a card, softer
                const float k = aside ? 0.6f : 1.f;
                rb_audio_ambient(S.hud.ambient_wind * k, S.hud.ambient_rain * k, S.hud.ambient_birds * k, S.hud.ambient_crickets * k, S.hud.ambient_land,
                                 S.hud.ambient_falls * k);
            }
            if (!aside && (S.hud.hiss > 0 || S.hud.pump > 0)) {  // the tyres' air, let out or pumped in (not while paused)
                rb_audio_tyres(S.hud.hiss, S.hud.pump);
            }
            if (S.hud.music || S.hud.crunch > 0 || S.hud.wade > 0 || S.hud.reel > 0 || S.hud.strain > 0) {  // round the truck, and the music (on under a card)
                const bool still = aside;
                rb_audio_world(still ? 0 : S.hud.crunch, S.hud.ground, still ? 0 : S.hud.wade, still ? 0 : S.hud.reel, still ? 0 : S.hud.strain,
                               S.hud.music, S.hud.key, S.mode == Mode::Paused ? 0 : S.hud.pulse);  // (paused: the run's beat rests)
            }
        } else if (S.prefs.sound && S.mode == Mode::Title) {  // the title: its own music (every region's tunes in turn), the land soft under it
            rb_audio_ambient(S.hud.ambient_wind * 0.4f, S.hud.ambient_rain * 0.4f, S.hud.ambient_birds * 0.5f, S.hud.ambient_crickets * 0.5f, S.hud.ambient_land,
                             S.hud.ambient_falls * 0.4f);
            rb_audio_world(0, 0, 0, 0, 0, 6, 0, 0);
        }
        if ((ev & games::EV_SAVE) && S.mode != Mode::Title) {
            keep_save();
            const int earned = S.hud.lifetime > 0 ? S.hud.lifetime : S.hud.score;  // all the Marks ever earned
            if (earned > 0 && uint32_t(earned) > S.prefs.best) {
                S.prefs.best = uint32_t(earned);
                if (S.cfg.want_prefs) {
                    S.cfg.want_prefs(&S.prefs);
                }
            }
            char beaten[RB_DRIVERS][48];  // (another driver's time beaten on this run: a line for their title)
            const int whose = games::ridgeback_beaten(*S.game, beaten);
            for (int k = 0; k < RB_DRIVERS; ++k) {
                if (whose >> k & 1) {
                    memcpy(S.prefs.news[k], beaten[k], sizeof(S.prefs.news[k]));
                    S.prefs.news[k][sizeof(S.prefs.news[k]) - 1] = 0;
                }
            }
            if (whose && S.cfg.want_prefs) {
                S.cfg.want_prefs(&S.prefs);
            }
        }
        const bool drew = update_hud(now);
        if (drew) {
            rb_overlay_swap();
        }
        update_brightness(now);  // (before the frame goes: the panel's link is free then)
        rb_input_rest(S.asleep);  // (asleep: the touch panel and the IMU read less often)
        update_heat(now);
        if (!S.asleep || S.still_frames <= 2 || drew) {
            rb_display_present();
        }
        S.busy_shown = S.busy != BUSY_NONE;  // (drawn this frame, as the key changed: on its way to the panel)
        if (S.asleep) {
            vTaskDelay(pdMS_TO_TICKS(100));  // (asleep: ten looks a second for a touch or someone near)
        } else if (S.still_frames > 2) {
            vTaskDelay(pdMS_TO_TICKS(30));  // (still quick to a tap)
        } else if (S.heat) {  // (warm: the rest of the frame's time, in ticks, spent resting)
            const int64_t spare = now + HEAT_FRAME_US[S.heat] - esp_timer_get_time();
            const int64_t ticks = (spare + portTICK_PERIOD_MS * 500) / (portTICK_PERIOD_MS * 1000);
            if (ticks > 0) {
                vTaskDelay(TickType_t(ticks));
            }
        }
        ++frames;
        if (now >= log_at) {  // (about 450 bytes, up to 620: app_main prints it, never this task: main.c)
            prof[0] = 0;
            S.game->profile(prof, sizeof(prof));
            char cpu[112], bat[48] = "battery ?";
            cpu_line(cpu, sizeof(cpu));
            if (S.bat_soc >= 0) {
                snprintf(bat, sizeof(bat), "battery %d%%, %+d mA, %.0f C", S.bat_soc, S.bat_ma, double(S.bat_c));
            }
            ESP_LOGI(TAG, "game: %.1f fps%s, chip %.0f C%s, light %d, panel %d%%, touch skips %u; %s; %s; %s", frames / 10.0, S.asleep ? " (asleep)" : "",
                     S.chip_c, S.heat == 2 ? " (hot: eased to 15 fps)" : S.heat ? " (warm: eased to 20 fps)" : "", int(lroundf(S.light)), S.bright_now,
                     unsigned(rb_input_skipped()), bat, cpu, prof);
            frames = 0, log_at = now + 10000000;
        }
    }
}
}  // namespace

esp_err_t rb_play_start(const rb_play_config_t *config)
{
    S.cfg = *config;
    S.prefs = config->prefs;
    S.prefs.driver = std::min<uint8_t>(S.prefs.driver, RB_DRIVERS - 1);
    rb_input_haptic_level(S.prefs.haptics);
    rb_audio_music(S.prefs.music);
    S.cam = static_cast<uint16_t *>(heap_caps_malloc(size_t(RB_CAMERA_SIDE) * RB_CAMERA_SIDE * 2, MALLOC_CAP_SPIRAM));
    S.board = static_cast<uint8_t *>(heap_caps_malloc(RB_BOARD_CAP, MALLOC_CAP_SPIRAM));
    S.board_locked = config->board_locked || games::ridgeback_board_state(config->board, config->board_len) >= RB_SAVE_NEWER;
    if (S.board && config->board && config->board_len > 0 && !S.board_locked) {
        S.board_len = std::min(config->board_len, int(RB_BOARD_CAP));
        memcpy(S.board, config->board, size_t(S.board_len));
    }
    for (int d = 0; d < RB_DRIVERS; ++d) {  // each driver's expedition, copied: the game saves into it as it goes
        S.photo[d] = static_cast<uint16_t *>(heap_caps_malloc(RB_PHOTO_BYTES, MALLOC_CAP_SPIRAM));  // (and their photo)
        S.has_photo[d] = S.photo[d] && config->photo[d];
        if (S.has_photo[d]) {
            memcpy(S.photo[d], config->photo[d], RB_PHOTO_BYTES);
        }
        S.store[d] = static_cast<uint8_t *>(heap_caps_malloc(RB_SAVE_READ_CAP, MALLOC_CAP_SPIRAM));
        const int n = config->save[d] && S.store[d] ? std::min(config->save_len[d], int(RB_SAVE_READ_CAP)) : 0;
        if (n > 0) {
            memcpy(S.store[d], config->save[d], size_t(n));
        }
        S.store_len[d] = n;
        S.unread[d] = config->save_big[d] ? RB_SAVE_NEWER : RB_SAVE_NONE;  // (too long to read: a later build's)
        S.last[d] = static_cast<uint8_t *>(heap_caps_malloc(RB_SAVE_READ_CAP, MALLOC_CAP_SPIRAM));  // (and their last expedition)
        S.last_len[d] = config->last[d] && S.last[d] ? std::min(config->last_len[d], int(RB_SAVE_READ_CAP)) : 0;
        if (S.last_len[d] > 0) {
            memcpy(S.last[d], config->last[d], size_t(S.last_len[d]));
        }
        S.cfg.save[d] = S.cfg.last[d] = nullptr;  // (app_main frees what it read once these copies are made)
        learn(d);
    }
    nvs_handle_t h;  // the panel's corner radius and brightness, as Glimdock keeps them
    if (nvs_open("mshell", NVS_READONLY, &h) == ESP_OK) {
        uint8_t r = uint8_t(corner_r), b = uint8_t(S.bright_base);
        if (nvs_get_u8(h, "radius", &r) == ESP_OK) {
            corner_r = std::min<int>(r, 160);
        }
        if (nvs_get_u8(h, "bright", &b) == ESP_OK) {
            S.bright_base = std::clamp<int>(b, 5, 100);
        }
        nvs_close(h);
    }
    corner_layout();
    games::clock_us = [] {
        return int64_t(esp_timer_get_time());
    };
    rb_audio_start(config->volume);
    temperature_sensor_config_t tc = TEMPERATURE_SENSOR_CONFIG_DEFAULT(20, 100);
    if (temperature_sensor_install(&tc, &S.tsens) != ESP_OK || temperature_sensor_enable(S.tsens) != ESP_OK) {
        S.tsens = nullptr;  // (the log then reads 0 C)
    }
    if (rb_overlay_init() != ESP_OK) {
        return ESP_ERR_NO_MEM;
    }
    // The game's task: PSRAM stack (it never writes flash: saves go to the caller), core 1.
    if (xTaskCreatePinnedToCoreWithCaps(game_task, "rb_game", 24 * 1024, nullptr, 3, nullptr, 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

uint32_t rb_play_testing(void)
{
    return testing.load(std::memory_order_relaxed);
}

void rb_play_reload(const rb_play_config_t *c)
{
    Reload *const k = c ? static_cast<Reload *>(heap_caps_calloc(1, sizeof(Reload), MALLOC_CAP_SPIRAM)) : nullptr;
    if (!k) {
        reload_failed.store(true, std::memory_order_release);
        return;
    }
    for (int d = 0; d < RB_DRIVERS; ++d) {  // (as rb_play_start takes them)
        k->save_len[d] = c->save[d] ? std::clamp(c->save_len[d], 0, int(RB_SAVE_READ_CAP)) : 0;
        if (k->save_len[d] > 0) {
            memcpy(k->save[d], c->save[d], size_t(k->save_len[d]));
        }
        k->save_big[d] = c->save_big[d];
        k->last_len[d] = c->last[d] ? std::clamp(c->last_len[d], 0, int(RB_SAVE_READ_CAP)) : 0;
        if (k->last_len[d] > 0) {
            memcpy(k->last[d], c->last[d], size_t(k->last_len[d]));
        }
        k->has_photo[d] = c->photo[d] != nullptr;
        if (k->has_photo[d]) {
            memcpy(k->photo[d], c->photo[d], RB_PHOTO_BYTES);
        }
    }
    k->board_locked = c->board_locked || games::ridgeback_board_state(c->board, c->board_len) >= RB_SAVE_NEWER;
    k->board_len = c->board && !k->board_locked ? std::clamp(c->board_len, 0, int(RB_BOARD_CAP)) : 0;
    if (k->board_len > 0) {
        memcpy(k->board, c->board, size_t(k->board_len));
    }
    k->prefs = c->prefs;
    heap_caps_free(reload_in.exchange(k, std::memory_order_acq_rel));  // (one not taken yet: this one in its place)
}

void rb_play_written(rb_write_t what, esp_err_t err)
{
    if (unsigned(what) < RB_WRITES) {
        written_err[what].store(err, std::memory_order_relaxed);
        written_n[what].fetch_add(1, std::memory_order_release);
    }
}

void rb_play_photo_written(int driver, esp_err_t err)
{
    if (unsigned(driver) < RB_DRIVERS) {
        photo_written_err[driver].store(err, std::memory_order_relaxed);
        photo_written_n[driver].fetch_add(1, std::memory_order_release);
    }
}

int rb_play_save_state(const uint8_t *save, int len)
{
    return games::ridgeback_save_state(save, len);
}

int rb_play_board_state(const uint8_t *board, int len)
{
    return games::ridgeback_board_state(board, len);
}
