// SPDX-License-Identifier: Apache-2.0
// See rb_play.h. One task (core 1) owns the game, the HUD layer's back buffer
// and the controls' state; it reads input snapshots and presents frames.
#include "rb_play.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <memory>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "game_ridgeback.h"
#include "games_common.h"
#include "games_engine.h"
#include "rb_audio.h"
#include "rb_display.h"
#include "rb_draw.h"
#include "rb_input.h"
#include "rb_pad.h"

namespace {
const char *TAG = "rb_play";

// ---- look and layout (panel pixels, 480 x 480) --------------------------------------------------
constexpr uint32_t HI = 0xF2E2A8, LO = 0x5E8E2E, GLOW = 0xE8B048, TEXT = 0xF4F1EA, TEXT2 = 0xB9B4A8, PANEL_BG = 0x18181C,
                   ROW_BG = 0x2C2C32, BLACK = 0x000000;
constexpr int PW = 480, PH = 480;
constexpr int BTN_Y = 412, BTN_H = 42, BTN_W = 98, BTN_GAP = 8;
constexpr int PAUSE_X = 423, PAUSE_Y = 51, PAUSE_R = 23;
constexpr int CARD_X = 36, CARD_Y = 26, CARD_W = 408, CARD_H = 428, ROW_X = 52, ROW_W = 376, ROW_Y0 = 150, ROW_H = 36, ROW_GAP = 4;  // (the sixth row ends at 386)
constexpr int CLOSE_X = 140, CLOSE_Y = 396, CLOSE_W = 200, CLOSE_H = 46;  // (clear of the rows: a tap on it never picks one)
constexpr int PLAY_X = 150, PLAY_Y = 352, PLAY_W = 180, PLAY_H = 52;
constexpr int TOG_Y = 300, TOG_H = 34;
constexpr int VOL_X = 124, VOL_H = 34, VOL_TITLE_Y = 244, VOL_PAUSE_Y = 352;  // the volume row: its name, -, ten steps, + (centred)
constexpr int TOP_BAND = 130;          // with two thumbs: above, a drag looks and a tap is the action
constexpr float LOOK_REACH = 150;      // px of drag to look right round
constexpr float THUMB_REACH = 60;      // px of thumb travel for full steering or pedal
constexpr float TILT_FULL = 0.5f;      // radians of tilt for full steering (~29 degrees)
constexpr int64_t TAP_US = 260000;     // a tap: up within this, moved under TAP_MOVE
constexpr int TAP_MOVE = 18;
constexpr float COUNTDOWN = 1.8f;      // the getting-ready count, s (the tilt levels as the board is held)
constexpr uint8_t DEFAULT_IMU_MAP = 8; // Glimdock's mapping of the IMU's axes to the screen's (NVS mshell/imumap)
constexpr int MINI_CX_FRAME = 31, MINI_CY_FRAME = 179;  // Ridgeback's minimap, in the frame's pixels (a tap there opens its map)
constexpr int COMPASS_X_FRAME = 120, COMPASS_Y_FRAME = 78;  // and its compass (a tap there turns the view back behind the truck)

const char *TOGGLE_NAMES[3] = {"Tilt", "Flip", "Sound"};

enum class Mode { Title, Ready, Play, Paused };

struct Finger {
    bool on = false;
    int sx = 0, sy = 0, x = 0, y = 0;  // where it went down, where it is
    int64_t t0 = 0;
    int button = -1;                   // a HUD button it went down on
    bool look = false, steer = false, pedal = false;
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
    // touch
    Finger f[2];
    int tap_sx = -1, tap_sy = -1;  // the last tap: where its finger went down (panel pixels)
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
    uint8_t save_buf[2048];
} S;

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

void draw_meter(rb_overlay_t *o, int y, const char *name, float v, uint32_t color)
{
    rb_text(o, RB_TEXT_13, 70, y - 6, 100, RB_ALIGN_RIGHT, TEXT, 255, 0, 1, name);
    rb_fill_round(o, 180, y, 120, 8, 4, BLACK, 110);
    rb_fill_round(o, 180, y, std::max(4, int(120 * std::clamp(v, 0.f, 1.f))), 8, 4, color, 255);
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
    char s[24];
    snprintf(s, sizeof(s), "%d", h.score);
    rb_text(o, RB_TEXT_28, 0, 8, PW, RB_ALIGN_CENTER, TEXT, 255, 0, 1, s);
    if (h.meter_name[0]) {
        draw_meter(o, 58, h.meter_name, h.meter, h.meter_color);
    }
    if (h.meter2_name[0]) {
        draw_meter(o, 74, h.meter2_name, h.meter2, h.meter2_color);
    }
    if (h.line[0]) {  // (a soft shade under the status line: readable over a bright cloud)
        const int lw = std::min(PW - 72, rb_text_width(RB_TEXT_13, h.line) + 24), ly = h.meter2_name[0] ? 86 : 72;
        rb_fill_round(o, (PW - lw) / 2, ly - 2, lw, 20, 10, BLACK, 110);
    }
    rb_text(o, RB_TEXT_13, 40, h.meter2_name[0] ? 86 : 72, PW - 80, RB_ALIGN_CENTER, TEXT, 255, 1, 1, h.line);  // (too long: an ellipsis)
    rb_fill_circle(o, PAUSE_X, PAUSE_Y, PAUSE_R, BLACK, 120);  // pause: two bars
    rb_fill_round(o, PAUSE_X - 7, PAUSE_Y - 9, 5, 18, 2, TEXT, 255);
    rb_fill_round(o, PAUSE_X + 2, PAUSE_Y - 9, 5, 18, 2, TEXT, 255);
    if (h.toast[0] && now < S.toast_until) {  // one line, or two in a taller pill
        const int tw = rb_text_width(RB_TEXT_16, h.toast), wmax = PW - 48;
        if (tw + 36 <= wmax) {
            const int w = tw + 36;
            rb_fill_round(o, (PW - w) / 2, 112, w, 34, 17, BLACK, 170);
            rb_text(o, RB_TEXT_16, (PW - w) / 2 + 18, 118, w - 36, RB_ALIGN_CENTER, TEXT, 255, 0, 1, h.toast);
        } else {
            rb_fill_round(o, (PW - wmax) / 2, 176, wmax, 58, 20, BLACK, 170);  // (below the compass)
            rb_text(o, RB_TEXT_16, (PW - wmax) / 2 + 18, 182, wmax - 36, RB_ALIGN_CENTER, TEXT, 255, 1, 2, h.toast);
        }
    }
    const int n = button_count(h);
    for (int i = 0, k = 0; i < games::HUD_BUTTONS; ++i) {
        if (!h.button[i].label[0]) {
            continue;
        }
        const int bx = button_x(k++, n);
        rb_fill_round(o, bx, BTN_Y, BTN_W, BTN_H, BTN_H / 2, h.button[i].on ? LO : BLACK, h.button[i].on ? 235 : 130);
        rb_text(o, RB_TEXT_16, bx, BTN_Y + 10, BTN_W, RB_ALIGN_CENTER, TEXT, 255, 0, 1, h.button[i].label);
    }
}

// notice: a message from the game while the card is up, over the card's words (else none)
void draw_menu(rb_overlay_t *o, const games::Menu &m, const char *notice)
{
    rb_fill_round(o, CARD_X, CARD_Y, CARD_W, CARD_H, 24, PANEL_BG, 238);
    rb_text(o, RB_TEXT_20, CARD_X + 20, CARD_Y + 18, CARD_W - 40, RB_ALIGN_LEFT, HI, 255, 0, 1, m.title);
    if (notice) {
        rb_fill_round(o, CARD_X + 12, CARD_Y + 46, CARD_W - 24, 72, 14, 0x3A2E12, 250);
        rb_text(o, RB_TEXT_16, CARD_X + 26, CARD_Y + 52, CARD_W - 52, RB_ALIGN_CENTER, HI, 255, 1, 3, notice);
    } else {
        rb_text(o, RB_TEXT_13, CARD_X + 20, CARD_Y + 52, CARD_W - 40, RB_ALIGN_LEFT, TEXT2, 255, 1, 4, m.body);
    }
    for (int i = 0; i < games::MENU_ROWS; ++i) {
        if (!m.row[i][0]) {
            continue;
        }
        const int y = ROW_Y0 + i * (ROW_H + ROW_GAP);
        const int alpha = m.enabled[i] ? 255 : 110;
        if (S.pad_on && i == S.menu_sel) {  // a controller's pick: a ring round it
            rb_fill_round(o, ROW_X - 3, y - 3, ROW_W + 6, ROW_H + 6, 14, GLOW, 255);
        }
        rb_fill_round(o, ROW_X, y, ROW_W, ROW_H, 12, ROW_BG, 240);
        const int note_w = m.note[i][0] ? std::min(140, rb_text_width(RB_TEXT_13, m.note[i]) + 4) : 0;
        rb_text(o, RB_TEXT_16, ROW_X + 14, y + 7, ROW_W - 28 - note_w - 8, RB_ALIGN_LEFT, TEXT, alpha, 1, 1, m.row[i]);  // (too long: an ellipsis)
        if (note_w) {
            rb_text(o, RB_TEXT_13, ROW_X + ROW_W - 14 - note_w, y + 9, note_w, RB_ALIGN_RIGHT, GLOW, alpha, 0, 1, m.note[i]);
        }
    }
    rb_fill_round(o, CLOSE_X, CLOSE_Y, CLOSE_W, CLOSE_H, CLOSE_H / 2, ROW_BG, 250);
    rb_text(o, RB_TEXT_16, CLOSE_X, CLOSE_Y + 12, CLOSE_W, RB_ALIGN_CENTER, TEXT, 255, 0, 1, m.close);
}

void draw_toggle(rb_overlay_t *o, int x, const char *name, bool on)
{
    rb_text(o, RB_TEXT_16, x, TOG_Y + 7, 56, RB_ALIGN_RIGHT, TEXT, 255, 0, 1, name);
    rb_fill_round(o, x + 64, TOG_Y, 60, TOG_H, TOG_H / 2, on ? GLOW : 0x55555A, 245);
    rb_fill_circle(o, on ? x + 64 + 60 - 17 : x + 64 + 17, TOG_Y + 17, 13, TEXT, 255);
}

// The volume row at y: its name, a minus, ten rising steps (lit to the volume), a plus; dim with the sound off.
void draw_volume(rb_overlay_t *o, int y)
{
    const int a = S.prefs.sound ? 255 : 120, steps = S.prefs.volume / 10;
    rb_text(o, RB_TEXT_16, VOL_X - 70, y + 7, 62, RB_ALIGN_RIGHT, TEXT, a, 0, 1, "Volume");
    rb_fill_circle(o, VOL_X + 17, y + 17, 17, 0x55555A, 245);
    rb_text(o, RB_TEXT_20, VOL_X, y + 4, 34, RB_ALIGN_CENTER, TEXT, a, 0, 1, "-");
    for (int k = 0; k < 10; ++k) {
        const int h = 12 + k * 2;
        rb_fill_round(o, VOL_X + 44 + k * 21, y + VOL_H - h, 16, h, 3, k < steps && S.prefs.sound ? GLOW : 0x55555A, k < steps ? a : 200);
    }
    rb_fill_circle(o, VOL_X + 279, y + 17, 17, 0x55555A, 245);
    rb_text(o, RB_TEXT_20, VOL_X + 262, y + 4, 34, RB_ALIGN_CENTER, TEXT, a, 0, 1, "+");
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

void draw_title(rb_overlay_t *o)
{
    rb_fill_fade(o, 0, 250, 175, 0);  // shade under the words, as Glimdock's title does
    rb_fill_fade(o, 330, 150, 0, 150);
    rb_text(o, RB_TEXT_44, 0, 84, PW, RB_ALIGN_CENTER, HI, 255, 0, 1, "Ridgeback");
    rb_text(o, RB_TEXT_13, 70, 146, PW - 140, RB_ALIGN_CENTER, TEXT2, 255, 1, 2,
            "Four wild regions in a 4x4: crest the hills, find what's out there, winch on through.");
    char s[40];
    snprintf(s, sizeof(s), "Earned  %u Marks", unsigned(S.prefs.best));
    rb_text(o, RB_TEXT_16, 0, 196, PW, RB_ALIGN_CENTER, TEXT, 255, 0, 1, s);
    const bool v[3] = {S.prefs.tilt, S.prefs.flip, S.prefs.sound};
    for (int i = 0; i < 3; ++i) {
        draw_toggle(o, 28 + i * 146, TOGGLE_NAMES[i], v[i]);
    }
    draw_volume(o, VOL_TITLE_Y);
    rb_fill_round(o, PLAY_X, PLAY_Y, PLAY_W, PLAY_H, PLAY_H / 2, GLOW, 255);
    rb_text(o, RB_TEXT_20, PLAY_X, PLAY_Y + 13, PLAY_W, RB_ALIGN_CENTER, 0x1A1408, 255, 0, 1, "Play");
    rb_text(o, RB_TEXT_13, 50, 414, PW - 100, RB_ALIGN_CENTER, TEXT2, 255, 1, 2,
            S.prefs.tilt ? "Tilt to steer and drive  \xC2\xB7  drag to turn the view  \xC2\xB7  tap for the menu, the minimap for the map"
            : "Left thumb steers, right thumb drives  \xC2\xB7  drag along the top to turn the view, tap it for the menu");
}

void draw_paused(rb_overlay_t *o)
{
    rb_fill_fade(o, 0, PH, 150, 150);
    rb_text(o, RB_TEXT_28, 0, 132, PW, RB_ALIGN_CENTER, TEXT, 255, 0, 1, "Paused");
    rb_fill_round(o, 140, 204, 200, 54, 27, GLOW, 255);
    rb_text(o, RB_TEXT_20, 140, 218, 200, RB_ALIGN_CENTER, 0x1A1408, 255, 0, 1, "Resume");
    rb_fill_round(o, 140, 272, 200, 50, 25, ROW_BG, 250);
    rb_text(o, RB_TEXT_16, 140, 286, 200, RB_ALIGN_CENTER, TEXT, 255, 0, 1, "Title screen");
    draw_volume(o, VOL_PAUSE_Y);
    rb_text(o, RB_TEXT_13, 60, 404, PW - 120, RB_ALIGN_CENTER, TEXT2, 255, 1, 2, "Tilt levels to how you hold the board on resume.");
}

void draw_ready(rb_overlay_t *o)
{
    char s[16];
    snprintf(s, sizeof(s), "%d", std::clamp(int(S.ready_left / (COUNTDOWN / 3)) + 1, 1, 3));
    rb_fill_circle(o, PW / 2, 200, 48, BLACK, 140);
    rb_text(o, RB_TEXT_44, 0, 172, PW, RB_ALIGN_CENTER, TEXT, 255, 0, 1, s);
    rb_text(o, RB_TEXT_16, 0, 262, PW, RB_ALIGN_CENTER, TEXT, 255, 0, 1, S.prefs.tilt ? "Hold the board as you'll play" : "Get ready");
}

// Redraws the HUD layer when what it shows changed; true when it did.
bool update_hud(int64_t now)
{
    const games::Hud &h = S.hud;
    const games::Menu &m = S.menu;
    if (h.toast_seq != S.toast_seq) {
        S.toast_seq = h.toast_seq;
        S.toast_until = now + 2000000 + 35000 * int64_t(strlen(h.toast));  // (as long as it takes to read, as the game times it)
    }
    if (m.open != S.card_up) {
        S.card_up = m.open, S.card_seq = h.toast_seq;
    }
    char key[512];  // everything shown, as text: redraw only when it differs
    snprintf(key, sizeof(key), "%d|%d|%d|%d|%d|%s|%d|%s|%d%d%d%d|%s%s%s%s|%u|%d|%u|%d%d%d|%u|%d|%d|%s|%s", int(S.mode), h.score,
             int(h.meter * 60), int(h.meter2 * 60), h.meter_color != 0xFF6A3A, h.line, int(h.toast[0] && now < S.toast_until), h.toast,
             h.button[0].on, h.button[1].on, h.button[2].on, h.button[3].on, h.button[0].label, h.button[1].label, h.button[2].label,
             h.button[3].label, unsigned(m.seq), int(m.open), unsigned(S.prefs.best), S.prefs.tilt, S.prefs.flip, S.prefs.sound * 1000 + S.prefs.volume,
             unsigned(S.mode == Mode::Ready ? int(S.ready_left / (COUNTDOWN / 3)) : 0), int(h.meter2_color) + S.menu_sel * 7 + S.pad_on * 1000,
             int(h.cinematic * 10), h.title, h.subtitle);  // (a bare view: its fade in steps, its words)
    if (!strcmp(key, S.drawn)) {
        return false;
    }
    strcpy(S.drawn, key);
    rb_overlay_clear();
    rb_overlay_t *o = rb_overlay_back();
    switch (S.mode) {
    case Mode::Title:
        draw_title(o);
        break;
    case Mode::Ready:
        draw_play_hud(o, h, now);
        draw_ready(o);
        break;
    case Mode::Play:
        if (m.open) {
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
                f.steer = f.sx < PW / 2, f.pedal = !f.steer, f.look = false;
            }
            continue;
        }
        // lifted: a tap, a button, or the end of a drag
        const bool tap = now - f.t0 < TAP_US && abs(f.x - f.sx) + abs(f.y - f.sy) < TAP_MOVE;
        if (f.button >= 0 && button_at(S.hud, f.x, f.y) == f.button) {
            in.button = f.button;
        } else if (tap) {
            in.tap_x = f.sx / 2, in.tap_y = f.sy / 2;  // in the frame's pixels
            S.tap_sx = f.sx, S.tap_sy = f.sy;          // (the panel's: the cards hit-test where this finger went down)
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
                if (f.button < 0) {
                    if (S.hud.map) {
                        f.look = true;  // the map up: any finger drags it
                    } else if (thumbs) {
                        f.look = f.sy < TOP_BAND;
                        f.steer = !f.look && f.sx < PW / 2;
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

// A tap's position on the menu card (rows, close) or the title screen.
int menu_choice(int x, int y)
{
    for (int i = 0; i < games::MENU_ROWS; ++i) {
        if (S.menu.row[i][0] && in_box(x, y, ROW_X, ROW_Y0 + i * (ROW_H + ROW_GAP), ROW_W, ROW_H)) {
            return S.menu.enabled[i] ? i : -1;
        }
    }
    return in_box(x, y, CLOSE_X - 10, CLOSE_Y - 4, CLOSE_W + 20, CLOSE_H + 12) ? -2 : -1;
}

void start_title()
{
    S.game->reset(uint32_t(esp_timer_get_time()) ^ 0x5A5A1234u, true);
    S.mode = Mode::Title;
}

void start_play(bool fresh)
{
    if (S.prefs.sound) {
        rb_audio_effect(RB_SOUND_START);
    }
    if (fresh) {
        S.game->reset(uint32_t(esp_timer_get_time()) ^ 0x5A5A1234u, false);
        if (S.cfg.save && S.cfg.save_len > 0) {
            S.game->load(S.cfg.save, S.cfg.save_len);
        }
        S.game->take_events();
    }
    S.mode = Mode::Ready;
    S.ready_left = COUNTDOWN;
    S.level_now = true;
}

void keep_save()
{
    const int n = S.game->save(S.save_buf, sizeof(S.save_buf));
    if (n > 0 && S.cfg.want_save) {
        S.cfg.want_save(S.save_buf, n);
        S.cfg.save = S.save_buf, S.cfg.save_len = n;  // the next Play goes on from it
    }
}

void game_task(void *)
{
    S.game = games::make_ridgeback();
    start_title();
    int64_t last = esp_timer_get_time(), log_at = last + 10000000;
    int frames = 0;
    char prof[320];
    for (;;) {
        const int64_t now = esp_timer_get_time();
        const float dt = std::min(0.1f, float(now - last) / 1e6f);
        last = now;
        rb_touch_t touch;
        rb_motion_t motion;
        rb_input_touch(&touch);
        rb_input_motion(&motion);
        read_tilt(motion);
        bool pause_tap = false;
        int title_tap = -1;
        games::Input in = read_controls(touch, now, &pause_tap, &title_tap);
        // a tap on the menu card, the title screen or the pause card: where the lifted finger went down
        const int tx = S.tap_sx, ty = S.tap_sy;
        // a Bluetooth controller: sticks and triggers drive, buttons press the HUD's, d-pad and buttons work the menus
        rb_pad_t pad;
        rb_pad_read(&pad);
        S.pad_on = pad.connected;
        const uint32_t pressed = pad.connected ? pad.buttons & ~S.pad_prev : 0;
        S.pad_prev = pad.connected ? pad.buttons : 0;
        if (pad.connected) {
            auto dz = [](float v) {
                return fabsf(v) < 0.12f ? 0.f : (v - (v > 0 ? 0.12f : -0.12f)) / 0.88f;
            };
            const float steer = dz(pad.lx), drive = pad.triggers ? pad.rt - pad.lt : -dz(pad.ly);
            if (steer != 0 || fabsf(drive) > 0.05f) {  // the sticks drive while they are moved (else touch or tilt does)
                in.x = steer, in.y = drive, in.absolute = true;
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
            } else if (S.mode == Mode::Title && (pressed & (RB_PAD_START | RB_PAD_B1))) {
                start_play(true);
            } else if (S.mode == Mode::Paused && (pressed & (RB_PAD_START | RB_PAD_B1))) {
                start_play(false);
            } else if (S.mode == Mode::Paused && (pressed & RB_PAD_B2)) {
                start_title();
            }
        }
        bool left = false, right = false;
        if (rb_input_buttons(&left, &right)) {  // the Interaction module: pedals (the game asks for them)
            in.module = true, in.module_left = left, in.module_right = right;
            in.left = in.left || left, in.right = in.right || right;
        }
        const bool tapped = in.tap_x >= 0 || title_tap >= 0;
        switch (S.mode) {
        case Mode::Title:
            S.game->step(dt, games::Input{});
            if (title_tap >= 0) {
                set_volume(volume_tap(tx, ty, VOL_TITLE_Y));
                for (int i = 0; i < 3; ++i) {
                    if (in_box(tx, ty, 28 + i * 146, TOG_Y - 8, 130, TOG_H + 16)) {
                        bool *v[3] = {&S.prefs.tilt, &S.prefs.flip, &S.prefs.sound};
                        *v[i] = !*v[i];
                        if (S.cfg.want_prefs) {
                            S.cfg.want_prefs(&S.prefs);
                        }
                    }
                }
                if (in_box(tx, ty, PLAY_X - 10, PLAY_Y - 8, PLAY_W + 20, PLAY_H + 16)) {
                    start_play(true);
                }
            }
            break;
        case Mode::Ready:
            S.level_now = true;  // the tilt levels to the board as held until the count ends
            if ((S.ready_left -= dt) <= 0) {
                S.mode = Mode::Play;
            }
            break;
        case Mode::Play:
            if (pause_tap && !S.menu.open) {
                S.mode = Mode::Paused;
                keep_save();
                break;
            }
            if (S.menu.open) {  // the card takes the taps (and a controller's d-pad and buttons)
                in = games::Input{};
                in.choice = tapped ? menu_choice(tx, ty) : -1;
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
            if (int op, arg; rb_input_dev(&op, &arg)) {
                ESP_LOGI(TAG, "debug %d %d: %s", op, arg, S.game->debug(op, arg) ? "done" : "not known");
            }
            S.game->step(dt, in);
            break;
        case Mode::Paused:
            if (tapped) {
                if (in_box(tx, ty, 130, 196, 220, 70)) {
                    start_play(false);
                } else if (in_box(tx, ty, 130, 264, 220, 66)) {
                    start_title();
                } else {
                    set_volume(volume_tap(tx, ty, VOL_PAUSE_Y));
                }
            }
            break;
        }
        S.game->render(rb_display_back());
        S.game->hud(&S.hud);
        const games::Menu *m = S.game->menu();
        S.menu = m ? *m : games::Menu{};
        const uint32_t ev = S.game->take_events();
        if (S.prefs.sound && S.mode == Mode::Play) {  // two sounds a frame (the mixer's two voices), the weightiest first
            static const struct {
                uint32_t bit;
                rb_sound_t sound;
            } ORDER[] = {{games::EV_OVER, RB_SOUND_OVER},       {games::EV_SHIMMER, RB_SOUND_SHIMMER}, {games::EV_FANFARE, RB_SOUND_FANFARE},
                {games::EV_HIT, RB_SOUND_HIT},         {games::EV_DISCOVER, RB_SOUND_DISCOVER}, {games::EV_LEVEL, RB_SOUND_LEVEL},
                {games::EV_THUD, RB_SOUND_THUD},   {games::EV_CLUNK, RB_SOUND_CLUNK},   {games::EV_POWER, RB_SOUND_POWER},
                {games::EV_PICKUP, RB_SOUND_PICKUP}, {games::EV_SPLASH, RB_SOUND_SPLASH}, {games::EV_WARN, RB_SOUND_WARN}
            };
            int played = 0;
            const uint32_t heard = ev & (games::EV_SHIMMER | games::EV_FANFARE | games::EV_DISCOVER)
                                   ? ev & ~(games::EV_LEVEL | games::EV_PICKUP)  // (the stinger in place of the plain jingle)
                                   : ev;
            for (const auto &o : ORDER) {
                if ((heard & o.bit) && played < 2) {
                    rb_audio_effect(o.sound);
                    ++played;
                }
            }
        }
        if (S.mode == Mode::Play && (ev & (games::EV_HIT | games::EV_OVER))) {  // a knock: a buzz
            rb_input_haptic(true);
        } else if (S.mode == Mode::Play && (ev & (games::EV_LEVEL | games::EV_POWER | games::EV_PICKUP))) {
            rb_input_haptic(false);
        }
        // (paused, counting back in, under a card or the map: it all goes on, softer)
        if (S.prefs.sound && (S.mode == Mode::Play || S.mode == Mode::Paused || S.mode == Mode::Ready)) {
            const bool aside = S.menu.open || S.hud.map || S.mode != Mode::Play;
            if (S.hud.engine >= 0) {  // (under a card, the map or paused: the engine idles, it is not cut)
                if (aside) {
                    rb_audio_engine(std::min(S.hud.engine, 0.12f), 0, 0, 0, S.hud.engine_kind);
                } else {
                    rb_audio_engine(S.hud.engine, S.hud.engine_load, S.hud.engine_whine, S.hud.engine_slip, S.hud.engine_kind);
                }
            }
            if (S.hud.ambient_wind + S.hud.ambient_rain + S.hud.ambient_birds + S.hud.ambient_crickets > 0) {  // the land goes on under a card, softer
                const float k = aside ? 0.6f : 1.f;
                rb_audio_ambient(S.hud.ambient_wind * k, S.hud.ambient_rain * k, S.hud.ambient_birds * k, S.hud.ambient_crickets * k);
            }
            if (S.hud.music || S.hud.crunch > 0 || S.hud.wade > 0 || S.hud.reel > 0 || S.hud.strain > 0) {  // round the truck, and the music (on under a card)
                const bool still = aside;
                rb_audio_world(still ? 0 : S.hud.crunch, S.hud.ground, still ? 0 : S.hud.wade, still ? 0 : S.hud.reel, still ? 0 : S.hud.strain,
                               S.hud.music, S.hud.key);
            }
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
        }
        if (update_hud(now)) {
            rb_overlay_swap();
        }
        rb_display_present();
        ++frames;
        if (now >= log_at) {
            prof[0] = 0;
            S.game->profile(prof, sizeof(prof));
            ESP_LOGI(TAG, "game: %.1f fps; %s", frames / 10.0, prof);
            frames = 0, log_at = now + 10000000;
        }
    }
}
}  // namespace

esp_err_t rb_play_start(const rb_play_config_t *config)
{
    S.cfg = *config;
    S.prefs = config->prefs;
    games::clock_us = [] {
        return int64_t(esp_timer_get_time());
    };
    rb_audio_start(config->volume);
    if (rb_overlay_init() != ESP_OK) {
        return ESP_ERR_NO_MEM;
    }
    // The game's task: PSRAM stack (it never writes flash: saves go to the caller), core 1.
    if (xTaskCreatePinnedToCoreWithCaps(game_task, "rb_game", 24 * 1024, nullptr, 3, nullptr, 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}
