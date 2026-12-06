// SPDX-License-Identifier: Apache-2.0
// Ridgeback standalone: the composition root. ESP-Iris (install, recovery,
// logs) starts before anything else; then the network, the panel, the input
// and the game. app_main stays as the owner of everything that writes flash
// (confirming the install, the saved game and settings, handing the board to
// Vibe Mode): a flash write freezes the caches, so it needs app_main's
// internal stack, never the game task's PSRAM one.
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
#define CAMERA_KEY "rb_cam"
#define LEVELS_KEY "rb_levels"  // (each driver's level: a byte each)
#define BOARD_KEY "rb_board"    // (the trail board the drivers share)
static const char *const PHOTO_KEYS[RB_DRIVERS] = {"rb_photo1", "rb_photo2", "rb_photo3", "rb_photo4"};
static const char *const SAVE_KEYS[RB_DRIVERS] = {"save9", "rb_save2", "rb_save3", "rb_save4"};
enum { SAVE_CAP = RB_SAVE_CAP };
enum { ASK_HEALTHY = 1 << 0, ASK_BACK = 1 << 1, ASK_SAVE = 1 << 2, ASK_PREFS = 1 << 3, ASK_PHOTO = 1 << 4, ASK_BOARD = 1 << 5 };

static struct {
    TaskHandle_t main_task;
    portMUX_TYPE lock;
    uint8_t *save;        // the blob to write next (PSRAM), its length and whose
    int save_len, save_driver;
    uint8_t *loaded[RB_DRIVERS];  // the blobs read at start
    int loaded_len[RB_DRIVERS];
    rb_prefs_t prefs;     // the settings to write next
    uint16_t *photo[RB_DRIVERS];  // the badge photos read at start (PSRAM), and the one to write next (or remove)
    bool has_photo[RB_DRIVERS];
    uint16_t *photo_new;
    uint8_t *board, *board_new, *board_out;  // the trail board read at start, the one to write next and its copy (PSRAM)
    int board_len, board_new_len;
    int photo_driver;
    bool photo_gone;
} M = {.lock = portMUX_INITIALIZER_UNLOCKED};

static void load_saved(rb_prefs_t *prefs)
{
    prefs->tilt = true, prefs->flip = false, prefs->sound = true, prefs->pedals = true, prefs->room = true, prefs->camera = 0xFF, prefs->driver = 0, prefs->best = 0;  // (the volume: set before)
    for (int d = 0; d < RB_DRIVERS; ++d) {
        prefs->level[d] = 1;  // (Normal)
    }
    nvs_handle_t h;
    if (nvs_open(GAMES_NS, NVS_READONLY, &h) != ESP_OK) {
        return;
    }
    uint8_t v;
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
    if (nvs_get_u8(h, CAMERA_KEY, &v) == ESP_OK) {
        prefs->camera = v;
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
    for (int d = 0; d < RB_DRIVERS; ++d) {
        size_t len = SAVE_CAP;
        if (M.loaded[d] && nvs_get_blob(h, SAVE_KEYS[d], M.loaded[d], &len) == ESP_OK) {
            M.loaded_len[d] = (int)len;
        }
        len = RB_PHOTO_BYTES;
        M.has_photo[d] = M.photo[d] && nvs_get_blob(h, PHOTO_KEYS[d], M.photo[d], &len) == ESP_OK && len == RB_PHOTO_BYTES;
    }
    nvs_close(h);
}

// ---- the game's requests (game task): copied, then written on app_main ---------------------------
static void want_save(int driver, const uint8_t *data, int len)
{
    if (len <= 0 || len > SAVE_CAP || !M.save || driver < 0 || driver >= RB_DRIVERS) {
        return;
    }
    taskENTER_CRITICAL(&M.lock);
    memcpy(M.save, data, (size_t)len);
    M.save_len = len, M.save_driver = driver;
    taskEXIT_CRITICAL(&M.lock);
    xTaskNotify(M.main_task, ASK_SAVE, eSetBits);
}
static void want_prefs(const rb_prefs_t *prefs)
{
    taskENTER_CRITICAL(&M.lock);
    M.prefs = *prefs;
    taskEXIT_CRITICAL(&M.lock);
    xTaskNotify(M.main_task, ASK_PREFS, eSetBits);
}
static void want_photo(int driver, const uint16_t *photo)
{
    if (driver < 0 || driver >= RB_DRIVERS || !M.photo_new) {
        return;
    }
    taskENTER_CRITICAL(&M.lock);
    if (photo) {
        memcpy(M.photo_new, photo, RB_PHOTO_BYTES);
    }
    M.photo_driver = driver, M.photo_gone = !photo;
    taskEXIT_CRITICAL(&M.lock);
    xTaskNotify(M.main_task, ASK_PHOTO, eSetBits);
}
static void want_board(const uint8_t *data, int len)
{
    if (len <= 0 || len > RB_BOARD_CAP || !M.board_new) {
        return;
    }
    taskENTER_CRITICAL(&M.lock);
    memcpy(M.board_new, data, (size_t)len);
    M.board_new_len = len;
    taskEXIT_CRITICAL(&M.lock);
    xTaskNotify(M.main_task, ASK_BOARD, eSetBits);
}

// A blob written and committed. One that doesn't go through is logged with how full NVS is, and its error returned
// (ESP_ERR_NVS_NOT_ENOUGH_SPACE: the storage is full): the pause card says so.
static esp_err_t write_blob(const char *key, const void *data, size_t len, const char *what)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(GAMES_NS, NVS_READWRITE, &h);
    if (err == ESP_OK) {
        err = nvs_set_blob(h, key, data, len);
        if (err == ESP_OK) {
            err = nvs_commit(h);
        }
        nvs_close(h);
    }
    if (err != ESP_OK) {
        nvs_stats_t stats = {0};
        nvs_get_stats(NULL, &stats);
        ESP_LOGW(TAG, "%s wasn't written (%s): NVS %u of %u entries used, %u available", what, esp_err_to_name(err), (unsigned)stats.used_entries,
                 (unsigned)stats.total_entries, (unsigned)stats.available_entries);
    }
    return err;
}

static esp_err_t write_board(void)
{
    taskENTER_CRITICAL(&M.lock);
    const int len = M.board_new_len;
    memcpy(M.board_out, M.board_new, (size_t)len);
    taskEXIT_CRITICAL(&M.lock);
    return len > 0 ? write_blob(BOARD_KEY, M.board_out, (size_t)len, "the trail board") : ESP_OK;
}
static void want_back(void)
{
    xTaskNotify(M.main_task, ASK_BACK, eSetBits);
}

static esp_err_t write_save(void)
{
    static uint8_t blob[SAVE_CAP];  // (app_main's: a copy taken out of the lock)
    taskENTER_CRITICAL(&M.lock);
    const int len = M.save_len, driver = M.save_driver;
    memcpy(blob, M.save, (size_t)len);
    taskEXIT_CRITICAL(&M.lock);
    return len > 0 ? write_blob(SAVE_KEYS[driver], blob, (size_t)len, "the save") : ESP_OK;
}
static void write_photo(void)
{
    static uint8_t blob[RB_PHOTO_BYTES];  // (app_main's: a copy taken out of the lock)
    taskENTER_CRITICAL(&M.lock);
    const int driver = M.photo_driver;
    const bool gone = M.photo_gone;
    memcpy(blob, M.photo_new, RB_PHOTO_BYTES);
    taskEXIT_CRITICAL(&M.lock);
    nvs_handle_t h;
    if (nvs_open(GAMES_NS, NVS_READWRITE, &h) == ESP_OK) {
        const esp_err_t err = gone ? nvs_erase_key(h, PHOTO_KEYS[driver]) : nvs_set_blob(h, PHOTO_KEYS[driver], blob, RB_PHOTO_BYTES);
        if ((err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND) || nvs_commit(h) != ESP_OK) {
            ESP_LOGW(TAG, "the photo wasn't written (%s)", esp_err_to_name(err));
        }
        nvs_close(h);
    }
}
static void write_prefs(void)
{
    taskENTER_CRITICAL(&M.lock);
    const rb_prefs_t p = M.prefs;
    taskEXIT_CRITICAL(&M.lock);
    nvs_handle_t h;
    if (nvs_open(GAMES_NS, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u8(h, "tilt", p.tilt);
        nvs_set_u8(h, "flip", p.flip);
        nvs_set_u8(h, "sound", p.sound);
        nvs_set_u8(h, "rb_pedals", p.pedals);
        nvs_set_u8(h, ROOM_KEY, p.room);
        nvs_set_u8(h, CAMERA_KEY, p.camera);
        nvs_set_u8(h, VOLUME_KEY, p.volume);
        nvs_set_u8(h, DRIVER_KEY, p.driver);
        nvs_set_u32(h, BEST_KEY, p.best);
        nvs_set_blob(h, LEVELS_KEY, p.level, sizeof(p.level));
        nvs_commit(h);
        nvs_close(h);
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
    M.save = heap_caps_malloc(SAVE_CAP, MALLOC_CAP_SPIRAM);
    for (int d = 0; d < RB_DRIVERS; ++d) {
        M.loaded[d] = heap_caps_malloc(SAVE_CAP, MALLOC_CAP_SPIRAM);
        M.photo[d] = heap_caps_malloc(RB_PHOTO_BYTES, MALLOC_CAP_SPIRAM);
    }
    M.photo_new = heap_caps_malloc(RB_PHOTO_BYTES, MALLOC_CAP_SPIRAM);
    M.board = heap_caps_malloc(RB_BOARD_CAP, MALLOC_CAP_SPIRAM);
    M.board_new = heap_caps_malloc(RB_BOARD_CAP, MALLOC_CAP_SPIRAM);
    M.board_out = heap_caps_malloc(RB_BOARD_CAP, MALLOC_CAP_SPIRAM);
    rb_play_config_t play = {0};
    play.prefs.volume = (uint8_t)volume;
    load_saved(&play.prefs);
    play.volume = volume;
    for (int d = 0; d < RB_DRIVERS; ++d) {
        play.save[d] = M.loaded_len[d] > 0 ? M.loaded[d] : NULL;
        play.save_len[d] = M.loaded_len[d];
        play.photo[d] = M.has_photo[d] ? M.photo[d] : NULL;
    }
    play.want_save = want_save;
    play.want_prefs = want_prefs;
    play.want_back = want_back;
    play.want_photo = want_photo;
    play.want_board = want_board;
    {
        nvs_handle_t h;
        size_t len = RB_BOARD_CAP;
        if (M.board && nvs_open(GAMES_NS, NVS_READONLY, &h) == ESP_OK) {
            M.board_len = nvs_get_blob(h, BOARD_KEY, M.board, &len) == ESP_OK ? (int)len : 0;
            nvs_close(h);
        }
        play.board = M.board_len > 0 ? M.board : NULL;
        play.board_len = M.board_len;
    }
    nvs_stats_t stats = {0};
    nvs_get_stats(NULL, &stats);
    ESP_LOGI(TAG, "saved games: %d, %d, %d, %d bytes; photos %d%d%d%d; driver %d; NVS %u of %u entries used", M.loaded_len[0], M.loaded_len[1],
             M.loaded_len[2], M.loaded_len[3], M.has_photo[0], M.has_photo[1], M.has_photo[2], M.has_photo[3], play.prefs.driver + 1,
             (unsigned)stats.used_entries, (unsigned)stats.total_entries);
    if (rb_play_start(&play) != ESP_OK) {
        ESP_LOGE(TAG, "the game didn't start; Recovery remains active");
        return;
    }
    // Accept this install once the game is drawing and the network is up (at most 20 s): the
    // installer hears the HEALTHY event over ESP-Iris's TCP transport.
    for (int i = 0; i < 200 && !rb_net_up(); ++i) {
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    vTaskDelay(pdMS_TO_TICKS(1500));
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_iris_mark_healthy());
    ESP_LOGI(TAG, "running, network %s: healthy; internal RAM free %u (least %u)", rb_net_up() ? "up" : "down",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL));
    for (;;) {  // app_main's internal stack: everything that writes flash
        uint32_t asks = 0;
        xTaskNotifyWait(0, UINT32_MAX, &asks, portMAX_DELAY);
        // (what each write came to goes back to the game)
        if (asks & ASK_SAVE) {
            rb_play_written(RB_WRITE_SAVE, write_save());
        }
        if (asks & ASK_PREFS) {
            write_prefs();
        }
        if (asks & ASK_PHOTO) {
            write_photo();
        }
        if (asks & ASK_BOARD) {
            rb_play_written(RB_WRITE_BOARD, write_board());
        }
        if (asks & ASK_BACK) {
            ESP_LOGI(TAG, "back: to Vibe Mode");
            iris_ota_support_enter_recovery();
        }
    }
}
