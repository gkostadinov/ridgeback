// SPDX-License-Identifier: Apache-2.0
// Ridgeback standalone: the composition root. ESP-Iris (install, recovery,
// logs) starts before anything else; then the network, the panel, the input
// and the game. app_main stays as the owner of everything that writes flash
// (confirming the install, the saved game and settings, handing the board to
// Vibe Mode): a flash write freezes the caches, so it needs app_main's
// internal stack, never the game task's PSRAM one. It also prints the game's
// and the speaker's log lines, which wait for it: a print holds its task while
// the console's UART takes it in.
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "esp_iris.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "iris_ota_support.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "rb_audio.h"
#include "rb_camera.h"
#include "rb_display.h"
#include "rb_input.h"
#include "rb_log_ring.h"
#include "rb_net.h"
#include "rb_pad.h"
#include "rb_play.h"

static const char *TAG = "ridgeback";

// The saved game and settings live where Glimdock's Games app keeps
// Ridgeback's (namespace "games", game 9), so the first driver's progress
// carries over both ways; the other drivers' saves are the game's own.
#define GAMES_NS "games"
#define BEST_KEY "best9"
#define VOLUME_KEY "rb_volume"  // (the game's own: Glimdock's stays its own)
#define DRIVER_KEY "rb_driver"
#define ROOM_KEY "rb_room"
#define SPEED_KEY "rb_speed"  // (the speed over the minimap: off at first)
#define CAMERA_KEY "rb_cam"
#define LEVELS_KEY "rb_levels"  // (each driver's level: a byte each)
#define BOARD_KEY "rb_board"    // (the trail board the drivers share)
#define NEWS_KEY "rb_news"      // (a line for each driver's title: another beat their time)
#define CONTROLS_KEY "rb_ctl"   // (each driver's own controls: a byte each, RB_CTL_*)
#define HAPTICS_KEY "rb_haptics"
#define MUSIC_KEY "rb_music"
#define BRIGHT_KEY "rb_bright"
static const char *const PHOTO_KEYS[RB_DRIVERS] = {"rb_photo1", "rb_photo2", "rb_photo3", "rb_photo4"};
static const char *const SAVE_KEYS[RB_DRIVERS] = {"save9", "rb_save2", "rb_save3", "rb_save4"};
// (each driver's last expedition, kept as they end it for a new one; and a save this build couldn't read, copied
// aside before a new expedition took its place)
static const char *const LAST_KEYS[RB_DRIVERS] = {"rb_last1", "rb_last2", "rb_last3", "rb_last4"};
static const char *const ASIDE_KEYS[RB_DRIVERS] = {"rb_aside1", "rb_aside2", "rb_aside3", "rb_aside4"};
enum { SAVE_CAP = RB_SAVE_READ_CAP };  // (a save read or written: this build's own stay under RB_SAVE_CAP)
enum { ASK_HEALTHY = 1 << 0, ASK_BACK = 1 << 1, ASK_SAVE = 1 << 2, ASK_PREFS = 1 << 3, ASK_PHOTO = 1 << 4, ASK_BOARD = 1 << 5, ASK_ASIDE = 1 << 6, ASK_LAST = 1 << 7,
       ASK_COPY = 1 << 8, ASK_RELOAD = 1 << 9, ASK_PRINT = 1 << 10
     };

// What the game asks to have written waits in a place of each driver's own (PSRAM), so one driver's never takes the
// place of another's not yet written (as one of each kind did, most of all in the seconds app_main once waited for the
// network before its loop); app_main writes from a copy of its own (the _out ones), taken out of the lock.
static struct {
    TaskHandle_t main_task;
    portMUX_TYPE lock;
    uint8_t *save[RB_DRIVERS], *save_out;  // each driver's save to write next, its length (0: none waiting)
    int save_len[RB_DRIVERS];
    uint8_t *loaded[RB_DRIVERS];  // the blobs read at start (and again as test mode ends: reload)
    int loaded_len[RB_DRIVERS];
    // a save that wouldn't read (too long: a later build's); and one this build can't read at all, never written over
    // until it is copied aside (app_main's own: only its task reads or changes it)
    bool big[RB_DRIVERS], locked[RB_DRIVERS];
    uint8_t aside_want;  // the drivers whose save to copy aside next (a bit each: the game asks)
    uint8_t *copy[RB_DRIVERS];  // each driver's save as loaded, another build's, to keep aside next, its length (0: none)
    int copy_len[RB_DRIVERS];
    // each driver's last expedition read at start; the one to keep next, its length (-1: none waiting; 0: none kept)
    uint8_t *last[RB_DRIVERS], *last_new[RB_DRIVERS], *last_out;
    int last_len[RB_DRIVERS], last_new_len[RB_DRIVERS];
    rb_prefs_t prefs;  // the settings to write next (the latest the game gave)
    bool prefs_want;   // waiting: given, or their write didn't go through (then tried again with the next save)
    bool prefs_said;   // one that didn't go through, said (once, until one does)
    uint16_t *photo[RB_DRIVERS];  // the badge photos read at start (PSRAM), and each driver's to write next (or remove)
    bool has_photo[RB_DRIVERS];
    uint16_t *photo_new[RB_DRIVERS];
    uint8_t photo_want, photo_gone;  // (a bit each: one waiting; removed)
    // the warnings said as say has them: room_for's for the copy and the photo, and the photo's that doesn't go through
    size_t copy_said, photo_said, photo_write_said;
    uint8_t *board, *board_new, *board_out;  // the trail board read at start, the one to write next and its copy (PSRAM)
    int board_len, board_new_len;
    bool board_locked;  // one there this build can't keep whole (a later build's): kept as it is, never written over
    int volume;  // the volume the speaker started at (the settings read again as test mode ends begin with it, as at start)
    // test mode (rb_play_testing): the test whose dropped writes were said, and which kinds (ASK_*: each said once a
    // test; the game task's, where the want_ functions run)
    uint32_t drop_test, drop_said;
} M = {.lock = portMUX_INITIALIZER_UNLOCKED};

// ---- the log: the game's and the speaker's lines, printed on app_main ---------------------------------------------
// The console is UART0 at 115,200 baud, 86.8 us a byte. A print goes out as it is made: its task spins on the UART's
// 128-byte FIFO for each byte past it, holding the console (the C library's stdout, ESP-Iris's copy of it, the UART's
// lock) until the last is in. The game's line every ten seconds (about 450 bytes) held the game's task 28 ms (34 at its
// longest: a frame), and a short line of the game's or the speaker's waited out any other task's long one. So those
// two never print: their lines are copied whole as they are said (the time and the start as ever) into a ring, and
// app_main prints them, oldest first, as soon as it is free to. (Lines said just before a crash may not get out.)
enum { LOG_RING = 4096, LOG_LINE = 768 };  // (the game's line at its longest: about 620 bytes)
static struct {
    vprintf_like_t print;  // the console's own: every other task's lines, and these as app_main prints them
    TaskHandle_t from[2];  // the game's task, the speaker's
    char *line[2];         // each one's line as it is made (its own: no lock while it is formatted)
    char *out;             // app_main's, the one it prints
    rb_log_ring_t ring;    // the lines waiting (PSRAM, as the lines are)
    portMUX_TYPE lock;
} L = {.print = vprintf, .lock = portMUX_INITIALIZER_UNLOCKED};

// (esp_log's vprintf: ESP-IDF's own log lock is held only while the line's tag is looked up, never while it prints)
static int log_vprintf(const char *format, va_list args)
{
    const TaskHandle_t self = xTaskGetCurrentTaskHandle();
    const int k = self == L.from[0] ? 0 : self == L.from[1] ? 1 : -1;
    if (k < 0) {
        return L.print(format, args);
    }
    const size_t n = rb_log_line_len(L.line[k], vsnprintf(L.line[k], LOG_LINE, format, args), LOG_LINE);
    if (n > 0) {
        taskENTER_CRITICAL(&L.lock);  // (a copy: never held while anything prints)
        rb_log_ring_put(&L.ring, L.line[k], n);
        taskEXIT_CRITICAL(&L.lock);
        xTaskNotify(M.main_task, ASK_PRINT, eSetBits);
    }
    return (int)n;
}

static int print_with(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    const int n = L.print(format, args);
    va_end(args);
    return n;
}

// app_main: the lines waiting, printed oldest first (each taken out under the lock, printed after it is let go); then
// how many found no room, if any did
static void print_waiting(void)
{
    for (;;) {
        taskENTER_CRITICAL(&L.lock);
        const size_t n = rb_log_ring_take(&L.ring, L.out, LOG_LINE);
        const unsigned lost = n > 0 ? 0 : L.ring.lost;
        L.ring.lost -= lost;
        taskEXIT_CRITICAL(&L.lock);
        if (n == 0) {
            if (lost > 0) {
                ESP_LOGW(TAG, "%u of the game's or the speaker's log lines lost: no room for them to wait", lost);
            }
            return;
        }
        L.out[n] = 0;
        print_with("%s", L.out);
    }
}

// From here on the game's and the speaker's lines wait for app_main (their tasks are up). Without the memory for them,
// they print as they are said, as before.
static void quiet_log(void)
{
    char *const mem = heap_caps_malloc(LOG_RING + 3 * LOG_LINE + 1, MALLOC_CAP_SPIRAM);  // (the ring, the three lines)
    if (!mem) {
        ESP_LOGW(TAG, "no memory for the log's waiting lines: the game and the speaker print theirs as they are said");
        return;
    }
    L.ring.buf = mem, L.ring.cap = LOG_RING;
    L.line[0] = mem + LOG_RING, L.line[1] = L.line[0] + LOG_LINE, L.out = L.line[1] + LOG_LINE;
    L.from[0] = xTaskGetHandle("rb_game");
    L.from[1] = xTaskGetHandle("rb_audio");  // (none if the speaker didn't start)
    L.print = esp_log_set_vprintf(vprintf);  // (the console's own, kept before ours takes its place)
    esp_log_set_vprintf(log_vprintf);
}

static void load_saved(rb_prefs_t *prefs)
{
    prefs->tilt = true, prefs->flip = false, prefs->sound = true, prefs->pedals = true, prefs->room = true, prefs->speed = false, prefs->camera = 0xFF, prefs->driver = 0, prefs->best = 0;  // (the volume: set before)
    for (int d = 0; d < RB_DRIVERS; ++d) {
        prefs->level[d] = 1;  // (Normal)
    }
    prefs->music = true, prefs->bright = 0, prefs->haptics = 1, prefs->right_thumb = false;
    nvs_handle_t h;
    uint8_t v;
    if (nvs_open("mshell", NVS_READONLY, &h) == ESP_OK) {  // (the vibration: as Glimdock had it until the game's is set)
        if (nvs_get_u8(h, "haptics", &v) == ESP_OK) {
            prefs->haptics = v ? 1 : 0;
        }
        nvs_close(h);
    }
    if (nvs_open(GAMES_NS, NVS_READONLY, &h) != ESP_OK) {
        return;
    }
    if (nvs_get_u8(h, "tilt", &v) == ESP_OK) {
        prefs->tilt = v;
    }
    if (nvs_get_u8(h, "flip", &v) == ESP_OK) {
        prefs->flip = v;
    }
    if (nvs_get_u8(h, "sound", &v) == ESP_OK) {
        prefs->sound = v;
    }
    if (nvs_get_u8(h, "rb_pedals", &v) == ESP_OK) {  // (the game's own: the namespace is shared with Glimdock's games)
        prefs->pedals = v;
    }
    if (nvs_get_u8(h, ROOM_KEY, &v) == ESP_OK) {
        prefs->room = v;
    }
    if (nvs_get_u8(h, SPEED_KEY, &v) == ESP_OK) {
        prefs->speed = v;
    }
    if (nvs_get_u8(h, CAMERA_KEY, &v) == ESP_OK) {
        prefs->camera = v;
    }
    if (nvs_get_u8(h, HAPTICS_KEY, &v) == ESP_OK) {
        prefs->haptics = v > 2 ? 1 : v;
    }
    if (nvs_get_u8(h, MUSIC_KEY, &v) == ESP_OK) {
        prefs->music = v;
    }
    if (nvs_get_u8(h, BRIGHT_KEY, &v) == ESP_OK) {
        prefs->bright = v > 4 ? 0 : v;
    }
    size_t controls_len = sizeof(prefs->controls);  // (none kept: each driver takes the switches as they were)
    if (nvs_get_blob(h, CONTROLS_KEY, prefs->controls, &controls_len) != ESP_OK || controls_len != sizeof(prefs->controls)) {
        memset(prefs->controls, 0, sizeof(prefs->controls));
    }
    if (nvs_get_u8(h, VOLUME_KEY, &v) == ESP_OK) {
        prefs->volume = v > 100 ? 100 : v;
    }
    if (nvs_get_u8(h, DRIVER_KEY, &v) == ESP_OK) {
        prefs->driver = v < RB_DRIVERS ? v : 0;
    }
    uint32_t best;
    uint8_t levels[RB_DRIVERS];
    size_t levels_len = sizeof(levels);
    if (nvs_get_blob(h, LEVELS_KEY, levels, &levels_len) == ESP_OK && levels_len == sizeof(levels)) {
        for (int d = 0; d < RB_DRIVERS; ++d) {
            prefs->level[d] = levels[d] < 3 ? levels[d] : 1;
        }
    }
    if (nvs_get_u32(h, BEST_KEY, &best) == ESP_OK) {
        prefs->best = best;
    }
    char news[RB_DRIVERS][48];
    size_t news_len = sizeof(news);
    if (nvs_get_blob(h, NEWS_KEY, news, &news_len) == ESP_OK && news_len == sizeof(news)) {
        for (int d = 0; d < RB_DRIVERS; ++d) {
            news[d][sizeof(news[d]) - 1] = 0;
        }
        memcpy(prefs->news, news, sizeof(news));
    }
    for (int d = 0; d < RB_DRIVERS; ++d) {
        // (its size first: one too long to read here is a later build's, never taken for none and written over)
        size_t len = 0;
        if (M.loaded[d] && nvs_get_blob(h, SAVE_KEYS[d], NULL, &len) == ESP_OK && len > 0) {
            M.big[d] = len > SAVE_CAP || nvs_get_blob(h, SAVE_KEYS[d], M.loaded[d], &len) != ESP_OK;
            M.loaded_len[d] = M.big[d] ? 0 : (int)len;
            M.locked[d] = M.big[d] || rb_play_save_state(M.loaded[d], M.loaded_len[d]) >= RB_SAVE_NEWER;
            if (M.locked[d]) {
                ESP_LOGW(TAG, "driver %d's save (%u bytes) can't be read here: kept as it is", d + 1, (unsigned)len);
            }
        }
        len = SAVE_CAP;
        if (M.last[d] && nvs_get_blob(h, LAST_KEYS[d], M.last[d], &len) == ESP_OK) {
            M.last_len[d] = (int)len;
        }
        len = RB_PHOTO_BYTES;
        M.has_photo[d] = M.photo[d] && nvs_get_blob(h, PHOTO_KEYS[d], M.photo[d], &len) == ESP_OK && len == RB_PHOTO_BYTES;
    }
    nvs_close(h);
}

// The trail board, its size first: one too long to read here, or of a kind this build doesn't know, is a later build's,
// kept as it is (never taken for none and written over).
static void load_board(void)
{
    nvs_handle_t h;
    size_t len = 0;
    M.board_len = 0, M.board_locked = false;
    if (!M.board || nvs_open(GAMES_NS, NVS_READONLY, &h) != ESP_OK) {
        return;
    }
    if (nvs_get_blob(h, BOARD_KEY, NULL, &len) == ESP_OK && len > 0) {
        M.board_locked = len > RB_BOARD_CAP || nvs_get_blob(h, BOARD_KEY, M.board, &len) != ESP_OK;
        M.board_len = M.board_locked ? 0 : (int)len;
        M.board_locked = M.board_locked || rb_play_board_state(M.board, M.board_len) >= RB_SAVE_NEWER;
    }
    nvs_close(h);
    if (M.board_locked) {
        ESP_LOGW(TAG, "the trail board there (%u bytes) is another build's: kept as it is", (unsigned)len);
        M.board_len = 0;
    }
}

// ---- the game's requests (game task): copied, then written on app_main ---------------------------
// Test mode (rb_play_testing: the game's debug 50, until debug 51 or a restart): what the game asks to have written is
// dropped, never queued (so never written later with another driver's, nor tried again); each kind said once a test.
// What was asked for before it began is written as ever.
static bool dropped(uint32_t ask, const char *what)
{
    const uint32_t test = rb_play_testing();
    if (!test) {
        return false;
    }
    if (M.drop_test != test) {
        M.drop_test = test, M.drop_said = 0;
    }
    if (!(M.drop_said & ask)) {
        M.drop_said |= ask;
        ESP_LOGI(TAG, "test mode: %s dropped (and any more till it ends)", what);
    }
    return true;
}

static void want_save(int driver, const uint8_t *data, int len)
{
    if (len <= 0 || len > SAVE_CAP || driver < 0 || driver >= RB_DRIVERS || !M.save[driver] || !M.save_out || dropped(ASK_SAVE, "a save")) {
        return;
    }
    taskENTER_CRITICAL(&M.lock);
    memcpy(M.save[driver], data, (size_t)len);
    M.save_len[driver] = len;
    taskEXIT_CRITICAL(&M.lock);
    xTaskNotify(M.main_task, ASK_SAVE, eSetBits);
}
static void want_prefs(const rb_prefs_t *prefs)
{
    if (dropped(ASK_PREFS, "the settings")) {
        return;
    }
    taskENTER_CRITICAL(&M.lock);
    M.prefs = *prefs;
    M.prefs_want = true;
    taskEXIT_CRITICAL(&M.lock);
    xTaskNotify(M.main_task, ASK_PREFS, eSetBits);
}
static void want_photo(int driver, const uint16_t *photo)
{
    if (driver < 0 || driver >= RB_DRIVERS || !M.photo_new[driver] || dropped(ASK_PHOTO, "a badge photo")) {
        return;
    }
    taskENTER_CRITICAL(&M.lock);
    if (photo) {
        memcpy(M.photo_new[driver], photo, RB_PHOTO_BYTES);
    }
    M.photo_want |= (uint8_t)(1 << driver);
    M.photo_gone = (uint8_t)(photo ? M.photo_gone & ~(1 << driver) : M.photo_gone | 1 << driver);
    taskEXIT_CRITICAL(&M.lock);
    xTaskNotify(M.main_task, ASK_PHOTO, eSetBits);
}
static void want_board(const uint8_t *data, int len)
{
    if (len <= 0 || len > RB_BOARD_CAP || !M.board_new || !M.board_out || dropped(ASK_BOARD, "the trail board")) {
        return;
    }
    taskENTER_CRITICAL(&M.lock);
    memcpy(M.board_new, data, (size_t)len);
    M.board_new_len = len;
    taskEXIT_CRITICAL(&M.lock);
    xTaskNotify(M.main_task, ASK_BOARD, eSetBits);
}
static void want_aside(int driver)
{
    if (driver < 0 || driver >= RB_DRIVERS || dropped(ASK_ASIDE, "a save to set aside")) {
        return;
    }
    taskENTER_CRITICAL(&M.lock);
    M.aside_want |= (uint8_t)(1 << driver);
    taskEXIT_CRITICAL(&M.lock);
    xTaskNotify(M.main_task, ASK_ASIDE, eSetBits);
}
static void want_copy(int driver, const uint8_t *data, int len)
{
    if (len <= 0 || len > SAVE_CAP || !data || driver < 0 || driver >= RB_DRIVERS || !M.copy[driver] || dropped(ASK_COPY, "a copy of another build's save")) {
        return;
    }
    taskENTER_CRITICAL(&M.lock);
    memcpy(M.copy[driver], data, (size_t)len);
    M.copy_len[driver] = len;
    taskEXIT_CRITICAL(&M.lock);
    xTaskNotify(M.main_task, ASK_COPY, eSetBits);
}
static void want_last(int driver, const uint8_t *data, int len)
{
    if (len < 0 || len > SAVE_CAP || (len > 0 && !data) || driver < 0 || driver >= RB_DRIVERS || !M.last_new[driver] || !M.last_out ||
            dropped(ASK_LAST, "a last expedition")) {
        return;
    }
    taskENTER_CRITICAL(&M.lock);
    if (len > 0) {
        memcpy(M.last_new[driver], data, (size_t)len);
    }
    M.last_new_len[driver] = len;
    taskEXIT_CRITICAL(&M.lock);
    xTaskNotify(M.main_task, ASK_LAST, eSetBits);
}

// Whether a warning is said, with this many NVS entries available: each time without said; with it, the first time,
// then only with more available than it was said with (said: those, plus one; its caller's 0 once one goes through).
static bool say(size_t available, size_t *said)
{
    if (said && available < *said) {
        return false;
    }
    if (said) {
        *said = available + 1;
    }
    return true;
}

// A blob written and committed (data NULL: its key erased). One that doesn't go through is logged with how full NVS
// is (said: as say's), and its error returned (ESP_ERR_NVS_NOT_ENOUGH_SPACE: the storage is full): the pause card
// says so.
static esp_err_t write_blob(const char *key, const void *data, size_t len, const char *what, size_t *said)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(GAMES_NS, NVS_READWRITE, &h);
    if (err == ESP_OK) {
        err = data ? nvs_set_blob(h, key, data, len) : nvs_erase_key(h, key);
        if (err == ESP_OK || (!data && err == ESP_ERR_NVS_NOT_FOUND)) {  // (nothing there to erase: as good)
            err = nvs_commit(h);
        }
        nvs_close(h);
    }
    if (err == ESP_OK) {
        if (said) {
            *said = 0;
        }
        return err;
    }
    nvs_stats_t stats = {0};
    nvs_get_stats(NULL, &stats);
    if (say(stats.available_entries, said)) {
        ESP_LOGW(TAG, "%s wasn't written (%s): NVS %u of %u entries used, %u available", what, esp_err_to_name(err), (unsigned)stats.used_entries,
                 (unsigned)stats.total_entries, (unsigned)stats.available_entries);
    }
    return err;
}

// NVS entries a blob of len bytes takes at most: its index, a chunk's head for each page it spans (one more than it
// fills: the first starts where a page has room) and its data, 32 bytes an entry.
static size_t blob_entries(size_t len)
{
    const size_t data = (len + 31) / 32;
    return 1 + (data + 124) / 125 + 1 + data;
}
// Whether a blob the game can do without (a copy aside, a driver's first photo) has room to spare: what it takes and,
// after it, the trail board's and a save's rewrites at their caps (a blob's new copy is written before the old is
// erased), so it never takes the room the saves, last expeditions and the board need. (A copy kept with less, sized to
// the board's length then and one driver's writes after it, cost the board's writes and saves on a nearly full NVS:
// the board grows, and the other drivers' first saves and last expeditions in this build follow.) Without:
// ESP_ERR_NVS_NOT_ENOUGH_SPACE, logged as say has it (said: the kind's; the entries available move by a few with most
// saves, either way).
static esp_err_t room_for(size_t len, const char *what, size_t *said)
{
    nvs_stats_t stats = {0};
    const size_t need = blob_entries(len) + blob_entries(RB_BOARD_CAP) + blob_entries(RB_SAVE_CAP) + 8;
    if (nvs_get_stats(NULL, &stats) == ESP_OK && stats.available_entries >= need) {
        *said = 0;
        return ESP_OK;
    }
    if (say(stats.available_entries, said)) {
        ESP_LOGW(TAG, "%s wasn't written: NVS %u entries available, %u wanted (the saves' room kept)", what, (unsigned)stats.available_entries,
                 (unsigned)need);
    }
    return ESP_ERR_NVS_NOT_ENOUGH_SPACE;
}
static bool kept_there(const char *key)
{
    nvs_handle_t h;
    size_t len = 0;
    bool there = false;
    if (nvs_open(GAMES_NS, NVS_READONLY, &h) == ESP_OK) {
        there = nvs_get_blob(h, key, NULL, &len) == ESP_OK;
        nvs_close(h);
    }
    return there;
}

static esp_err_t write_board(void)
{
    taskENTER_CRITICAL(&M.lock);
    const int len = M.board_new_len;
    if (len > 0) {  // (none given yet, or no memory for it: leaving asks for it all the same)
        memcpy(M.board_out, M.board_new, (size_t)len);
    }
    taskEXIT_CRITICAL(&M.lock);
    if (len > 0 && M.board_locked) {  // (one this build can't keep whole: kept as it is)
        ESP_LOGW(TAG, "the trail board there is another build's: not written over");
        return ESP_ERR_INVALID_STATE;
    }
    return len > 0 ? write_blob(BOARD_KEY, M.board_out, (size_t)len, "the trail board", NULL) : ESP_OK;
}
static void want_back(void)
{
    if (dropped(ASK_BACK, "leaving for Vibe Mode (it writes the board's boot intent)")) {
        return;
    }
    xTaskNotify(M.main_task, ASK_BACK, eSetBits);
}
static void want_reload(void)
{
    xTaskNotify(M.main_task, ASK_RELOAD, eSetBits);
}

// Each driver's save waiting, written (what the first that didn't go through came to; else ESP_OK). One that doesn't go
// through waits to be tried again with the next save, a later one in its place.
static esp_err_t write_save(void)
{
    esp_err_t first = ESP_OK;
    for (int driver = 0; driver < RB_DRIVERS; ++driver) {
        taskENTER_CRITICAL(&M.lock);  // (a copy taken out of the lock: the game may ask again while it is written)
        const int len = M.save_len[driver];
        if (len > 0) {
            memcpy(M.save_out, M.save[driver], (size_t)len);
            M.save_len[driver] = 0;
        }
        taskEXIT_CRITICAL(&M.lock);
        esp_err_t err = ESP_OK;
        if (len > 0 && M.locked[driver]) {  // (one this build can't read: kept as it is until it is copied aside)
            ESP_LOGW(TAG, "driver %d's save can't be read here: not written over", driver + 1);
            err = ESP_ERR_INVALID_STATE;
        } else if (len > 0 && (err = write_blob(SAVE_KEYS[driver], M.save_out, (size_t)len, "the save", NULL)) != ESP_OK) {
            taskENTER_CRITICAL(&M.lock);  // (still as the game left it, unless it asked again meanwhile: that one then)
            if (M.save_len[driver] == 0) {
                M.save_len[driver] = len;
            }
            taskEXIT_CRITICAL(&M.lock);
        }
        first = first != ESP_OK ? first : err;
    }
    return first;
}
// A save this build can't read, copied aside as it is in flash (ASIDE_KEYS) before a new expedition takes its place:
// only then is its slot written again.
static esp_err_t copy_aside(int d)
{
    nvs_handle_t h;
    size_t len = 0;
    uint8_t *blob = NULL;
    esp_err_t err = nvs_open(GAMES_NS, NVS_READONLY, &h);
    if (err == ESP_OK) {
        err = nvs_get_blob(h, SAVE_KEYS[d], NULL, &len);
        if (err == ESP_OK && len > 0) {
            blob = heap_caps_malloc(len, MALLOC_CAP_SPIRAM);
            err = blob ? nvs_get_blob(h, SAVE_KEYS[d], blob, &len) : ESP_ERR_NO_MEM;
        }
        nvs_close(h);
    }
    if (err == ESP_OK && blob) {
        err = write_blob(ASIDE_KEYS[d], blob, len, "the save set aside", NULL);
    }
    heap_caps_free(blob);
    if (err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGW(TAG, "driver %d's save wasn't set aside (%s): kept as it is", d + 1, esp_err_to_name(err));
        return err;
    }
    M.locked[d] = false;  // (set aside, or nothing there to keep: a new expedition takes its place)
    if (len > 0) {
        ESP_LOGI(TAG, "driver %d's save (%u bytes) set aside: a new expedition takes its place", d + 1, (unsigned)len);
    }
    return ESP_OK;
}
static esp_err_t copy_asides(void)
{
    taskENTER_CRITICAL(&M.lock);
    const uint8_t want = M.aside_want;
    M.aside_want = 0;
    taskEXIT_CRITICAL(&M.lock);
    esp_err_t first = ESP_OK;
    for (int d = 0; d < RB_DRIVERS; ++d) {
        if (want >> d & 1) {
            const esp_err_t err = copy_aside(d);
            first = first != ESP_OK ? first : err;
        }
    }
    return first;
}
// Another build's save, kept aside as it was loaded (ASIDE_KEYS) before this build first writes over it, so a bad
// upgrade can be undone: never over a copy aside this build can't read (that one is kept), nor again when the same,
// and only with room to spare (room_for). One that doesn't go through waits to be tried again, before the next save;
// the save goes ahead all the same (the player's progress first: the copy, until kept, is only in RAM). What the first
// tried came to; tried: how many were.
static esp_err_t keep_copies(int *tried)
{
    uint8_t *const blob = M.save_out;  // (app_main's copy, taken out of the lock: written before the saves are)
    esp_err_t first = ESP_OK;
    *tried = 0;
    for (int d = 0; d < RB_DRIVERS; ++d) {
        taskENTER_CRITICAL(&M.lock);
        const int len = blob ? M.copy_len[d] : 0;
        if (len > 0) {
            memcpy(blob, M.copy[d], (size_t)len);
            M.copy_len[d] = 0;
        }
        taskEXIT_CRITICAL(&M.lock);
        if (len <= 0) {
            continue;
        }
        ++*tried;
        nvs_handle_t h;
        size_t there = 0;
        bool keep = true;
        esp_err_t err = ESP_OK;
        if (nvs_open(GAMES_NS, NVS_READONLY, &h) == ESP_OK) {
            if (nvs_get_blob(h, ASIDE_KEYS[d], NULL, &there) == ESP_OK && there > 0) {
                uint8_t *const kept = there <= SAVE_CAP ? heap_caps_malloc(there, MALLOC_CAP_SPIRAM) : NULL;
                if (there <= SAVE_CAP && !kept) {
                    err = ESP_ERR_NO_MEM;  // (not looked at: tried again)
                } else {  // (too long to read here, or not read: a later build's, kept)
                    keep = kept && nvs_get_blob(h, ASIDE_KEYS[d], kept, &there) == ESP_OK && rb_play_save_state(kept, (int)there) < RB_SAVE_NEWER &&
                           !((int)there == len && !memcmp(kept, blob, (size_t)len));
                }
                heap_caps_free(kept);
            }
            nvs_close(h);
        }
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "driver %d's save from another build: the copy aside there wasn't read (%s)", d + 1, esp_err_to_name(err));
        } else if (!keep) {
            ESP_LOGI(TAG, "driver %d's save from another build: the copy aside there kept (%u bytes)", d + 1, (unsigned)there);
        } else if ((err = room_for((size_t)len, "the save from another build", &M.copy_said)) == ESP_OK &&
                   (err = write_blob(ASIDE_KEYS[d], blob, (size_t)len, "the save from another build", NULL)) == ESP_OK) {
            ESP_LOGI(TAG, "driver %d's save from another build (%d bytes) kept aside before this one writes over it", d + 1, len);
        }
        if (err != ESP_OK) {
            taskENTER_CRITICAL(&M.lock);  // (still as it was loaded, unless the game asked again meanwhile: tried again then)
            if (M.copy_len[d] == 0) {
                M.copy_len[d] = len;
            }
            taskEXIT_CRITICAL(&M.lock);
        }
        first = first != ESP_OK ? first : err;
    }
    return first;
}
// A driver's last expedition kept (or none: its key erased). Before a save in the same batch: the one it would write
// over is kept first. One that doesn't go through waits to be tried again, before the next save (what the first tried
// came to; tried: how many were).
static esp_err_t write_last(int *tried)
{
    esp_err_t first = ESP_OK;
    *tried = 0;
    for (int driver = 0; driver < RB_DRIVERS; ++driver) {
        taskENTER_CRITICAL(&M.lock);
        const int len = M.last_new_len[driver];
        if (len > 0) {
            memcpy(M.last_out, M.last_new[driver], (size_t)len);
        }
        M.last_new_len[driver] = -1;
        taskEXIT_CRITICAL(&M.lock);
        if (len < 0) {
            continue;
        }
        ++*tried;
        const esp_err_t err = write_blob(LAST_KEYS[driver], len > 0 ? M.last_out : NULL, (size_t)len, "the last expedition", NULL);
        if (err != ESP_OK) {
            taskENTER_CRITICAL(&M.lock);  // (still as the game left it, unless it asked again meanwhile: that one then)
            if (M.last_new_len[driver] < 0) {
                M.last_new_len[driver] = len;
            }
            taskEXIT_CRITICAL(&M.lock);
        }
        first = first != ESP_OK ? first : err;
    }
    return first;
}
// Each driver's photo waiting, written (or removed: its key erased); a driver's first only with room to spare
// (room_for). What each came to is the game's, for its driver (rb_play_photo_written). One that doesn't go through
// waits to be tried again after the next save (logged as say has it), even with no more room than before: a write
// that doesn't go through still moves NVS on (for each page it fills, the one with the most erased entries is copied
// and erased), and the saves after it find room more often than without.
static void write_photo(void)
{
    static uint8_t blob[RB_PHOTO_BYTES];  // (app_main's: a copy taken out of the lock)
    for (int driver = 0; driver < RB_DRIVERS; ++driver) {
        taskENTER_CRITICAL(&M.lock);
        const bool want = M.photo_want >> driver & 1, gone = M.photo_gone >> driver & 1;
        if (want && !gone) {
            memcpy(blob, M.photo_new[driver], RB_PHOTO_BYTES);
        }
        M.photo_want &= (uint8_t)~(1 << driver);
        taskEXIT_CRITICAL(&M.lock);
        if (!want) {
            continue;
        }
        esp_err_t err = gone || kept_there(PHOTO_KEYS[driver]) ? ESP_OK : room_for(RB_PHOTO_BYTES, "the photo", &M.photo_said);
        if (err == ESP_OK) {
            err = write_blob(PHOTO_KEYS[driver], gone ? NULL : blob, RB_PHOTO_BYTES, "the photo", &M.photo_write_said);
        }
        rb_play_photo_written(driver, err);
        if (err != ESP_OK) {
            taskENTER_CRITICAL(&M.lock);  // (in its place still, or a newer one the game asked for meanwhile)
            M.photo_want |= (uint8_t)(1 << driver);
            taskEXIT_CRITICAL(&M.lock);
        }
    }
}
// The first of two results that isn't ESP_OK (the later one was tried all the same).
static esp_err_t first_of(esp_err_t first, esp_err_t then)
{
    return first != ESP_OK ? first : then;
}
// The settings waiting (the latest the game gave), written: each value (NVS skips one unchanged), then the commit; one
// that doesn't go through doesn't stop the rest. Not all through: they wait, tried again with the next save (or
// settings), the log saying so once until a write goes through. What it came to (the first that didn't go through);
// tried: whether any waited.
static esp_err_t write_prefs(int *tried)
{
    taskENTER_CRITICAL(&M.lock);
    *tried = M.prefs_want;
    const rb_prefs_t p = M.prefs;
    M.prefs_want = false;
    taskEXIT_CRITICAL(&M.lock);
    if (!*tried) {
        return ESP_OK;
    }
    nvs_handle_t h;
    esp_err_t err = nvs_open(GAMES_NS, NVS_READWRITE, &h);
    if (err == ESP_OK) {
        err = first_of(err, nvs_set_u8(h, "tilt", p.tilt));
        err = first_of(err, nvs_set_u8(h, "flip", p.flip));
        err = first_of(err, nvs_set_u8(h, "sound", p.sound));
        err = first_of(err, nvs_set_u8(h, "rb_pedals", p.pedals));
        err = first_of(err, nvs_set_u8(h, ROOM_KEY, p.room));
        err = first_of(err, nvs_set_u8(h, SPEED_KEY, p.speed));
        err = first_of(err, nvs_set_u8(h, CAMERA_KEY, p.camera));
        err = first_of(err, nvs_set_u8(h, VOLUME_KEY, p.volume));
        err = first_of(err, nvs_set_u8(h, DRIVER_KEY, p.driver));
        err = first_of(err, nvs_set_u32(h, BEST_KEY, p.best));
        err = first_of(err, nvs_set_blob(h, LEVELS_KEY, p.level, sizeof(p.level)));
        err = first_of(err, nvs_set_blob(h, NEWS_KEY, p.news, sizeof(p.news)));
        err = first_of(err, nvs_set_blob(h, CONTROLS_KEY, p.controls, sizeof(p.controls)));
        err = first_of(err, nvs_set_u8(h, HAPTICS_KEY, p.haptics));
        err = first_of(err, nvs_set_u8(h, MUSIC_KEY, p.music));
        err = first_of(err, nvs_set_u8(h, BRIGHT_KEY, p.bright));
        err = first_of(err, nvs_commit(h));
        nvs_close(h);
    }
    if (err != ESP_OK) {
        taskENTER_CRITICAL(&M.lock);  // (as the game left them, or newer ones it gave meanwhile: written then)
        M.prefs_want = true;
        taskEXIT_CRITICAL(&M.lock);
        if (!M.prefs_said) {
            nvs_stats_t stats = {0};
            nvs_get_stats(NULL, &stats);
            ESP_LOGW(TAG, "the settings weren't written (%s): NVS %u of %u entries used, %u available; tried again with each save, said once",
                     esp_err_to_name(err), (unsigned)stats.used_entries, (unsigned)stats.total_entries, (unsigned)stats.available_entries);
        }
        M.prefs_said = true;
    } else if (M.prefs_said) {
        M.prefs_said = false;
        ESP_LOGI(TAG, "the settings written, tried again");
    }
    return err;
}

// What was read (load_saved, load_board), as the game is given it: at start, and again as test mode ends.
static void give_kept(rb_play_config_t *c)
{
    for (int d = 0; d < RB_DRIVERS; ++d) {
        c->save[d] = M.loaded_len[d] > 0 ? M.loaded[d] : NULL;
        c->save_len[d] = M.loaded_len[d];
        c->save_big[d] = M.big[d];
        c->last[d] = M.last_len[d] > 0 ? M.last[d] : NULL;
        c->last_len[d] = M.last_len[d];
        c->photo[d] = M.has_photo[d] ? M.photo[d] : NULL;
    }
    c->board = M.board_len > 0 ? M.board : NULL;
    c->board_len = M.board_len;
    c->board_locked = M.board_locked;
}

// What was asked for before test mode began and still waits to be tried again (a save, a last expedition, a photo or
// the settings that didn't go through; the trail board as the game last gave it), put in place of what reload() read
// (the settings: in prefs): the game goes on as it was kept, as it would have without the test, and they are written
// with the next save. How many.
static int as_kept(rb_prefs_t *prefs)
{
    int n = 0;
    taskENTER_CRITICAL(&M.lock);
    if (M.prefs_want) {
        *prefs = M.prefs, ++n;
    }
    taskEXIT_CRITICAL(&M.lock);
    for (int d = 0; d < RB_DRIVERS; ++d) {
        taskENTER_CRITICAL(&M.lock);
        if (M.save_len[d] > 0 && !M.locked[d]) {
            memcpy(M.loaded[d], M.save[d], (size_t)M.save_len[d]);
            M.loaded_len[d] = M.save_len[d], ++n;
        }
        if (M.last_new_len[d] >= 0) {  // (0: none kept, its key to be erased)
            if (M.last_new_len[d] > 0) {
                memcpy(M.last[d], M.last_new[d], (size_t)M.last_new_len[d]);
            }
            M.last_len[d] = M.last_new_len[d], ++n;
        }
        if ((M.photo_want >> d & 1) && M.photo[d]) {
            M.has_photo[d] = !(M.photo_gone >> d & 1);
            if (M.has_photo[d]) {
                memcpy(M.photo[d], M.photo_new[d], RB_PHOTO_BYTES);
            }
            ++n;
        }
        taskEXIT_CRITICAL(&M.lock);
    }
    taskENTER_CRITICAL(&M.lock);
    if (M.board_new_len > 0 && M.board && !M.board_locked) {  // (the one in flash, or newer: its write didn't go through)
        memcpy(M.board, M.board_new, (size_t)M.board_new_len);
        M.board_len = M.board_new_len;
    }
    taskEXIT_CRITICAL(&M.lock);
    return n;
}

// Test mode's end (the game's debug 51): the saves, the last expeditions, the photos, the trail board and the
// settings read again as at start, and given to the game in place of all the tests changed. Last in app_main's round:
// what was asked for before the test began is in flash first, and one that didn't go through is given as it waits
// (as_kept). Not read (no memory, or NVS not open): the game stays in test mode, and debug 51 tries again.
static void reload(void)
{
    nvs_handle_t h;
    const esp_err_t opened = nvs_open(GAMES_NS, NVS_READONLY, &h);
    if (opened == ESP_OK) {
        nvs_close(h);
    }
    esp_err_t err = opened == ESP_ERR_NVS_NOT_FOUND ? ESP_OK : opened;  // (nothing there: nothing kept yet)
    for (int d = 0; d < RB_DRIVERS; ++d) {
        M.loaded[d] = heap_caps_malloc(SAVE_CAP, MALLOC_CAP_SPIRAM);
        M.last[d] = heap_caps_malloc(SAVE_CAP, MALLOC_CAP_SPIRAM);
        err = err == ESP_OK && !(M.loaded[d] && M.last[d]) ? ESP_ERR_NO_MEM : err;
    }
    rb_play_config_t kept = {0};
    if (err == ESP_OK) {
        for (int d = 0; d < RB_DRIVERS; ++d) {  // (what is there now, as load_saved finds it)
            M.loaded_len[d] = M.last_len[d] = 0;
            M.big[d] = M.locked[d] = M.has_photo[d] = false;
        }
        kept.prefs.volume = (uint8_t)M.volume;
        load_saved(&kept.prefs);
        load_board();
        const int waiting = as_kept(&kept.prefs);
        give_kept(&kept);
        ESP_LOGI(TAG, "test mode's end: saved games read again: %d, %d, %d, %d bytes; driver %d; %d still to be written, given as kept", M.loaded_len[0],
                 M.loaded_len[1], M.loaded_len[2], M.loaded_len[3], kept.prefs.driver + 1, waiting);
    } else {
        ESP_LOGW(TAG, "test mode's end: the saved games weren't read again (%s)", esp_err_to_name(err));
    }
    rb_play_reload(err == ESP_OK ? &kept : NULL);
    for (int d = 0; d < RB_DRIVERS; ++d) {  // (copied by the game)
        heap_caps_free(M.loaded[d]);
        heap_caps_free(M.last[d]);
        M.loaded[d] = M.last[d] = NULL;
    }
}

void app_main(void)
{
    M.main_task = xTaskGetCurrentTaskHandle();
    esp_log_level_set("wifi", ESP_LOG_WARN);
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_iris_boot_probe());
    const esp_err_t err = nvs_flash_init();
    if (err != ESP_OK) {  // never erase NVS: it holds Glimdock's settings and the saved game
        ESP_LOGE(TAG, "NVS unavailable (%s); Recovery remains active", esp_err_to_name(err));
    }
    /* Recovery must remain reachable even when the panel cannot start. */
    iris_ota_support_start();
    // The speaker first: its DMA and task need internal RAM, which the radios and the panel take a lot of.
    int volume = 30;  // the game's own volume once set on its title; until then Glimdock's (its "display" settings)
    nvs_handle_t h;
    if (nvs_open("display", NVS_READONLY, &h) == ESP_OK) {
        uint8_t v;
        if (nvs_get_u8(h, "volume", &v) == ESP_OK) {
            volume = v > 100 ? 100 : v;
        }
        nvs_close(h);
    }
    if (nvs_open(GAMES_NS, NVS_READONLY, &h) == ESP_OK) {
        uint8_t v;
        if (nvs_get_u8(h, VOLUME_KEY, &v) == ESP_OK) {
            volume = v > 100 ? 100 : v;
        }
        nvs_close(h);
    }
    rb_audio_start(volume);
    const size_t ram0 = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    rb_net_start();
    const size_t ram1 = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    rb_pad_start();  // Bluetooth LE: a game controller, when one is near
    const size_t ram2 = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    if (rb_display_start() != ESP_OK) {
        ESP_LOGE(TAG, "no panel; Recovery remains active");
        return;
    }
    if (rb_input_start() != ESP_OK) {
        ESP_LOGW(TAG, "no input");
    }
    if (rb_camera_start() != ESP_OK) {  // (idle: it opens only while a card wants it)
        ESP_LOGW(TAG, "no camera task");
    }
    ESP_LOGI(TAG, "internal RAM free: %u after the speaker, %u after the network, %u after Bluetooth, %u after the panel", (unsigned)ram0,
             (unsigned)ram1, (unsigned)ram2, (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    M.save_out = heap_caps_malloc(SAVE_CAP, MALLOC_CAP_SPIRAM);
    M.last_out = heap_caps_malloc(SAVE_CAP, MALLOC_CAP_SPIRAM);
    for (int d = 0; d < RB_DRIVERS; ++d) {
        M.save[d] = heap_caps_malloc(SAVE_CAP, MALLOC_CAP_SPIRAM);
        M.copy[d] = heap_caps_malloc(SAVE_CAP, MALLOC_CAP_SPIRAM);
        M.last_new[d] = heap_caps_malloc(SAVE_CAP, MALLOC_CAP_SPIRAM);
        M.last_new_len[d] = -1;  // (none waiting)
        M.photo_new[d] = heap_caps_malloc(RB_PHOTO_BYTES, MALLOC_CAP_SPIRAM);
        M.loaded[d] = heap_caps_malloc(SAVE_CAP, MALLOC_CAP_SPIRAM);
        M.last[d] = heap_caps_malloc(SAVE_CAP, MALLOC_CAP_SPIRAM);
        M.photo[d] = heap_caps_malloc(RB_PHOTO_BYTES, MALLOC_CAP_SPIRAM);
    }
    M.board = heap_caps_malloc(RB_BOARD_CAP, MALLOC_CAP_SPIRAM);
    M.board_new = heap_caps_malloc(RB_BOARD_CAP, MALLOC_CAP_SPIRAM);
    M.board_out = heap_caps_malloc(RB_BOARD_CAP, MALLOC_CAP_SPIRAM);
    rb_play_config_t play = {0};
    play.prefs.volume = (uint8_t)volume;
    load_saved(&play.prefs);
    play.volume = M.volume = volume;
    load_board();
    give_kept(&play);
    play.want_save = want_save;
    play.want_aside = want_aside;
    play.want_copy = want_copy;
    play.want_last = want_last;
    play.want_prefs = want_prefs;
    play.want_back = want_back;
    play.want_photo = want_photo;
    play.want_board = want_board;
    play.want_reload = want_reload;
    nvs_stats_t stats = {0};
    nvs_get_stats(NULL, &stats);
    ESP_LOGI(TAG, "saved games: %d, %d, %d, %d bytes; photos %d%d%d%d; driver %d; NVS %u of %u entries used, %u available; the trail board %d bytes%s",
             M.loaded_len[0], M.loaded_len[1], M.loaded_len[2], M.loaded_len[3], M.has_photo[0], M.has_photo[1], M.has_photo[2], M.has_photo[3],
             play.prefs.driver + 1, (unsigned)stats.used_entries, (unsigned)stats.total_entries, (unsigned)stats.available_entries, M.board_len,
             M.board_locked ? " (another build's)" : "");
    const esp_err_t started = rb_play_start(&play);
    for (int d = 0; d < RB_DRIVERS; ++d) {  // (the saves read at start: copied by the game, not needed here again)
        heap_caps_free(M.loaded[d]);
        heap_caps_free(M.last[d]);
        M.loaded[d] = M.last[d] = NULL;
    }
    if (started != ESP_OK) {
        ESP_LOGE(TAG, "the game didn't start; Recovery remains active");
        return;
    }
    quiet_log();
    // The install is accepted (esp_iris_mark_healthy: the installer hears it over ESP-Iris's TCP transport) once the
    // game is drawing and the network is up: 1.5 s after it is first found up, 21.5 s from here at most, or at once if
    // the player leaves for Vibe Mode before that (a restart first would roll the install back). Nothing waits for the
    // network: the game's writes and lines are taken as they come, the network looked at each tenth of a second till
    // the install is accepted (by the tick count: main has no esp_timer). A write made before then stays if the install
    // is rolled back after all (the board holds one game: Vibe Mode then starts this build again, or one installed over
    // it; another build's save is copied aside first, room allowing).
    const TickType_t start = xTaskGetTickCount();
    TickType_t up_at = start;  // (when the network was first found up)
    bool up = rb_net_up(), healthy = false, left = false;  // (left: the restart into Vibe Mode scheduled)
    for (;;) {  // app_main's internal stack: everything that writes flash
        uint32_t asks = 0;
        xTaskNotifyWait(0, UINT32_MAX, &asks, healthy ? portMAX_DELAY : pdMS_TO_TICKS(100));
        if (asks & ASK_PRINT) {  // (first: what the game said before it asked for a write goes out before the write's)
            print_waiting();
        }
        if (!healthy) {
            const TickType_t now = xTaskGetTickCount();
            if (!up && rb_net_up()) {
                up = true, up_at = now;
            }
            healthy = (asks & ASK_BACK) || (up && now - up_at >= pdMS_TO_TICKS(1500)) || now - start >= pdMS_TO_TICKS(21500);
            if (healthy) {
                ESP_ERROR_CHECK_WITHOUT_ABORT(esp_iris_mark_healthy());
                ESP_LOGI(TAG, "running, network %s: healthy%s; internal RAM free %u (least %u)", rb_net_up() ? "up" : "down",
                         (asks & ASK_BACK) ? " (leaving for Vibe Mode)" : "", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                         (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL));
            }
        }
        // (leaving for Vibe Mode: what waits, a write that didn't go through, gets one more try first, in the usual
        // order, as with a save; the trail board as the game last gave it too, which NVS skips when it is there)
        if (asks & ASK_BACK) {
            asks |= ASK_SAVE | ASK_BOARD;
        }
        // (what each write came to goes back to the game; a save set aside, or the last expedition kept, before one is
        // written in its place: a copy of another build's or a last expedition not kept yet, before each save, the
        // settings and a photo after it)
        int tried = 0;
        if (asks & (ASK_COPY | ASK_SAVE)) {
            const esp_err_t err = keep_copies(&tried);
            if (tried > 0) {
                rb_play_written(RB_WRITE_COPY, err);
            }
        }
        if (asks & ASK_ASIDE) {
            rb_play_written(RB_WRITE_ASIDE, copy_asides());
        }
        if (asks & (ASK_LAST | ASK_SAVE)) {
            const esp_err_t err = write_last(&tried);
            if (tried > 0) {
                rb_play_written(RB_WRITE_LAST, err);
            }
        }
        if (asks & ASK_SAVE) {
            rb_play_written(RB_WRITE_SAVE, write_save());
        }
        if (asks & (ASK_PREFS | ASK_SAVE)) {
            const esp_err_t err = write_prefs(&tried);
            if (tried > 0) {
                rb_play_written(RB_WRITE_PREFS, err);
            }
        }
        if (asks & (ASK_PHOTO | ASK_SAVE)) {
            write_photo();
        }
        if (asks & ASK_BOARD) {
            rb_play_written(RB_WRITE_BOARD, write_board());
        }
        // (once: called again as the restart goes ahead, its schedule fails, and its failure turns the boot back to
        // this build; one that didn't go through is tried again with the button's next two taps)
        if ((asks & ASK_BACK) && !left) {
            ESP_LOGI(TAG, "back: to Vibe Mode");
            const esp_err_t back = iris_ota_support_enter_recovery();
            left = back == ESP_OK;
            if (!left) {
                ESP_LOGW(TAG, "back: Vibe Mode wasn't entered (%s): the game goes on", esp_err_to_name(back));
            }
        }
        if (asks & ASK_RELOAD) {  // (test mode's end: after the writes asked for before it began)
            reload();
        }
    }
}
