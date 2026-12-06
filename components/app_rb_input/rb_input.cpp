// SPDX-License-Identifier: Apache-2.0
// See rb_input.h. One task owns the touch panel and the IMU; snapshots go out
// under a spinlock. A scripted touch (ESP-Iris RPC 0x4744/48, the format
// Glimdock's shell uses) replaces the panel's fingers while it plays.
#include "rb_input.h"

#include <math.h>
#include <string.h>

#include <algorithm>
#include <atomic>

#include "bsp/button.h"
#include "bsp/esp_mosaico.h"
#include "bsp/imu.h"
#include "esp_iris.h"
#include "esp_lcd_touch.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "mosaico_module_interact.h"
#include "mosaico_module_joystick.h"
#include "mosaico_module_mgr.h"
#include "touch_sensor_lowlevel.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace {
const char *TAG = "rb_input";
constexpr int PERIOD_MS = 10, REST_MS = 50;  // a read's period: playing, resting (rb_input_rest)
constexpr int LDR_DARK_CODE = 2196;  // the module's light sensor in the dark, its raw ADC code (as its driver has it)

struct Key {
    int ms, n;
    int16_t x[2], y[2];
};

struct {
    esp_lcd_touch_handle_t touch = nullptr;
    bool imu = false;
    portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
    rb_touch_t fingers = {};
    // A press the reader saw that the game has not (a quick tap, down and up between two of its frames): the first
    // sample with more fingers than were down at any moment since the game last read, handed over once in place of
    // the lifted state.
    rb_touch_t pressed = {};
    int floor_n = 0;  // the fewest fingers down since the game last read
    // the panel's last good reading: a poll with no usable report (the driver's ESP_ERR_NOT_FINISHED) keeps it, not a
    // lifted finger (that read as one made a held button fire twice), and how many such polls since the log last asked
    rb_touch_t last = {};
    uint32_t skipped = 0;
    int skip_run = 0;  // such polls in a row (past 150 ms of them the fingers are taken as lifted: a lost release report)
    rb_motion_t motion = {};
    std::atomic<int> key_clicks{0};  // the AI key's clicks the game hasn't taken
    rb_stick_t stick = {};           // the Joystick module as last read (its own task: under the lock)
    // the scripted touch
    Key keys[32];
    int count = 0;
    std::atomic<bool> pending{false}, running{false};
    std::atomic<bool> rest{false};  // the game asleep: read every REST_MS
    int64_t start = 0;
    // the Interaction module (its own task: looking for it takes a while)
    std::atomic<bool> module {
        false
    }, left{false}, right{false};
    std::atomic<int64_t> touch_frame{0};  // when its touch pads were last read (the scan's last frame)
    std::atomic<int> light{-1};           // its light sensor (ADC counts from dark), and when its motion sensor last fired
    std::atomic<int64_t> moved_at{0};
    std::atomic<uint32_t> lights[4] = {};  // the game's colours for its four spare LEDs (bottom first)
    std::atomic<uint32_t> key_rgb[2] = {};  // and for the LEDs under its keys while held (0: KEY_LIT)
    // its LEDs shown a developer's colours (RPC 0x4744/50: which one is where), until then
    uint8_t chart[3 * MOSAICO_INTERACT_LED_COUNT] = {};
    std::atomic<int64_t> chart_until{0};
    // a developer's command (op << 8 | arg; -1: none)
    std::atomic<int> dev{-1};
    // the vibration motor: a pattern playing (its steps, the one at, how far into it in ms, its strength in permille)
    // and a rumble held (permille, until), the strength last set; a 10 ms tick runs it; the game's level (0 off, 1
    // light, 2 full)
    bool haptics = false;
    esp_timer_handle_t motor_tick = nullptr;
    portMUX_TYPE haptic_lock = portMUX_INITIALIZER_UNLOCKED;
    int pattern = -1, step = 0, step_ms = 0, strength = 1000;
    std::atomic<int> level{1};
    std::atomic<int> rumble{0};
    std::atomic<int64_t> rumble_until{0};
    int motor_pct = -1;
} I;

// Mechanical keys fitted on the Interaction module short its touch pads to ground, and the touch scan (no time limit)
// stops dead while one is held: a pressed key never reads as a touch. So the pads are read by touch (a bare pad, a
// finger) until the scan stalls once, and then as plain switches for the rest of the run.
constexpr int64_t STALL_US = 250000;  // no touch frame for this long (one comes every 11 ms): a key went down
// the LED under each key (left, right: the last two in the chain), lit while it is held: the brake red, the throttle
// amber
constexpr int KEY_LED[2] = {5, 4};
constexpr mosaico_interact_rgb_t KEY_LIT[2] = {{255, 40, 16}, {255, 150, 40}};

void touch_frame(uint32_t, touch_lowlevel_state_t state, void *, void *)
{
    if (state == TOUCH_LOWLEVEL_STATE_NEW_DATA) {
        I.touch_frame.store(esp_timer_get_time(), std::memory_order_relaxed);
    }
}

void module_task(void *)
{
    mosaico_module_mgr_init(nullptr);  // (idempotent)
    mosaico_interact_handle_t board = nullptr;
    mosaico_interact_info_t info = {};
    bool keys = false;   // mechanical keys found on the pads: read as switches
    touch_lowlevel_handle_t frames[2] = {};  // watching the touch scan (while the pads are read by touch)
    mosaico_interact_rgb_t shown[MOSAICO_INTERACT_LED_COUNT] = {};  // what the LEDs last showed
    bool known = false;  // (and whether they did: not since it was opened)
    const auto shut = [&] {
        for (auto &f : frames) {
            if (f) {
                touch_sensor_lowlevel_unregister(f);
                f = nullptr;
            }
        }
        mosaico_interact_close(board);
        board = nullptr;
        I.left = false, I.right = false;  // (nothing held while it is away or opened again)
        I.light.store(-1, std::memory_order_relaxed);
    };
    for (;;) {
        if (!board) {
            mosaico_interact_config_t cfg = MOSAICO_INTERACT_DEFAULT_CONFIG();
            cfg.discovery_timeout_ms = 300;
            cfg.led_brightness = 110;
            cfg.button_mode = keys ? MOSAICO_INTERACT_BUTTON_MODE_GPIO : MOSAICO_INTERACT_BUTTON_MODE_AUTO;
            if (mosaico_interact_open(&cfg, &board) != ESP_OK || mosaico_interact_get_info(board, &info) != ESP_OK) {
                if (board) {
                    shut();
                }
                board = nullptr;
                vTaskDelay(pdMS_TO_TICKS(5000));  // a short look now and then
                continue;
            }
            touch_lowlevel_info_t ti = {};
            if (info.button_mode == MOSAICO_INTERACT_BUTTON_MODE_TOUCH && touch_sensor_lowlevel_get_info(&ti) == ESP_OK) {
                I.touch_frame = 0;
                for (uint32_t k = 0; k < ti.channel_num && k < 2; ++k) {
                    touch_sensor_lowlevel_register(ti.channel_list[k], touch_frame, nullptr, &frames[k]);
                }
            }
            known = false;
            ESP_LOGI(TAG, "Interaction module: its buttons are the pedals (%s)", info.button_mode == MOSAICO_INTERACT_BUTTON_MODE_TOUCH ? "touch pads" : "keys");
            I.module = true;
        }
        mosaico_module_mgr_info_t m = {};
        if (mosaico_module_mgr_get_info(info.slot, &m) == ESP_OK && m.presence == MOSAICO_MODULE_PRESENCE_ABSENT) {
            shut();
            I.module = false;
            ESP_LOGI(TAG, "Interaction module removed");
            continue;
        }
        mosaico_interact_inputs_t in = {};
        if (mosaico_interact_read_inputs(board, &in) == ESP_OK) {
            I.left = in.left_pressed, I.right = in.right_pressed;
            // (the light: the reading's distance from the LDR's dark code. The module's own 0..100 spans to full sun,
            // so a lit room reads 1 or 2 on it: too coarse to set a brightness by)
            I.light.store(abs(in.light_raw - LDR_DARK_CODE), std::memory_order_relaxed);
            if (in.motion_detected) {
                I.moved_at.store(esp_timer_get_time(), std::memory_order_relaxed);
            }
        }
        const int64_t now = esp_timer_get_time(), seen = I.touch_frame.load(std::memory_order_relaxed);
        if (frames[0] && seen && now - seen > STALL_US) {
            ESP_LOGI(TAG, "Interaction module: keys on its pads (the touch scan stalled), read as switches from now on");
            keys = true;
            shut();
            continue;
        }
        // the LEDs: a developer's chart, else the game's four (the strip) and each key's own while it is held
        mosaico_interact_rgb_t rgb[MOSAICO_INTERACT_LED_COUNT] = {};
        const int n = std::min<int>(info.led_count, MOSAICO_INTERACT_LED_COUNT);
        const bool chart = now < I.chart_until.load();
        for (int k = 0; k < n; ++k) {
            if (chart) {
                rgb[k] = {I.chart[3 * k], I.chart[3 * k + 1], I.chart[3 * k + 2]};
            } else if (k < 4) {
                const uint32_t c = I.lights[k].load(std::memory_order_relaxed);
                rgb[k] = {uint8_t(c >> 16), uint8_t(c >> 8), uint8_t(c)};
            }
        }
        const bool held[2] = {I.left, I.right};
        for (int k = 0; k < 2 && !chart; ++k) {
            if (held[k] && KEY_LED[k] < n) {
                const uint32_t c = I.key_rgb[k].load(std::memory_order_relaxed);
                rgb[KEY_LED[k]] = c ? mosaico_interact_rgb_t{uint8_t(c >> 16), uint8_t(c >> 8), uint8_t(c)} : KEY_LIT[k];
            }
        }
        if (!known || memcmp(rgb, shown, sizeof(rgb)) != 0) {
            if (mosaico_interact_led_write(board, rgb, size_t(n)) == ESP_OK) {
                memcpy(shown, rgb, sizeof(rgb));
                known = true;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(15));
    }
}

// The Joystick module in the left slot and the Interaction module in the right both need the ADC's first unit (the
// stick's x on GPIO 48, the light sensor on GPIO 46), and only one driver can hold a unit: the Interaction module keeps
// it (its pedals and sensors), the joystick is let go (the other way round, they share nothing).
bool stick_clash()
{
    const auto is = [](mosaico_module_mgr_slot_t slot, mosaico_board_type_t type) {
        mosaico_module_mgr_info_t m = {};
        return mosaico_module_mgr_get_info(slot, &m) == ESP_OK && m.presence == MOSAICO_MODULE_PRESENCE_PRESENT &&
               m.descriptor_state == MOSAICO_MODULE_DESCRIPTOR_VALID && m.eeprom.board_type == type;
    };
    return is(MOSAICO_MODULE_MGR_SLOT_RIGHT, MOSAICO_BOARD_TYPE_INTERACT) && is(MOSAICO_MODULE_MGR_SLOT_LEFT, MOSAICO_BOARD_TYPE_HANDLE);
}

// The Joystick module (either slot): looked for now and then, claimed (as the Interaction module is), read every 10 ms
// while it is fitted (its own calibration runs as it is read: circle the stick, then let it go).
void stick_task(void *)
{
    mosaico_module_mgr_init(nullptr);  // (idempotent)
    mosaico_joystick_handle_t stick = nullptr;
    // (one whose letting go failed: its memory and its slot's claim still held, let go again before another is opened)
    mosaico_joystick_handle_t stale = nullptr;
    int reads = 0, misses = 0;
    bool told = false;  // (the clash: said once)
    const auto show = [](const rb_stick_t &s) {
        taskENTER_CRITICAL(&I.lock);
        I.stick = s;
        taskEXIT_CRITICAL(&I.lock);
    };
    for (;;) {
        rb_stick_t now = {};
        if (!stick) {
            if (stale && mosaico_joystick_del(stale) == ESP_OK) {
                stale = nullptr;
            }
            now.clash = stick_clash();
            if (now.clash && !told) {
                ESP_LOGW(TAG, "Joystick module (left) left alone: the Interaction module (right) needs its ADC; swap them round to use both");
            }
            told = now.clash;
            mosaico_joystick_config_t cfg = MOSAICO_JOYSTICK_DEFAULT_CONFIG();
            cfg.discovery_timeout_ms = 300;
            if (stale || now.clash || mosaico_joystick_new(&cfg, &stick) != ESP_OK) {
                if (stick) {  // (an open that failed and couldn't undo itself hands its handle back)
                    stale = stick, stick = nullptr;
                }
                show(now);
                vTaskDelay(pdMS_TO_TICKS(5000));  // a short look now and then
                continue;
            }
            ESP_LOGI(TAG, "Joystick module: it steers and drives (circle the stick to calibrate it)");
            reads = misses = 0;
        }
        mosaico_joystick_data_t d = {};
        const esp_err_t err = mosaico_joystick_read(stick, &d);
        if (err != ESP_OK && err != ESP_ERR_NOT_FOUND && ++misses < 100) {
            vTaskDelay(pdMS_TO_TICKS(10));  // (a sample missed, its ADC busy a moment: the last one stands)
            continue;
        }
        if (err != ESP_OK || (++reads % 100 == 0 && stick_clash())) {
            // removed (ESP_ERR_NOT_FOUND), unread for a second, or the Interaction module fitted beside it: let go
            stale = mosaico_joystick_del(stick) == ESP_OK ? nullptr : stick;
            stick = nullptr;
            ESP_LOGI(TAG, "Joystick module %s", err == ESP_ERR_NOT_FOUND ? "removed" : err != ESP_OK ? "unread for a second: looked for again" : "let go");
        } else {
            misses = 0;
            now.fitted = true, now.stage = d.state == MOSAICO_JOYSTICK_CAL_CIRCLE ? 0 : d.state == MOSAICO_JOYSTICK_CAL_CENTER ? 1 : 2;
            now.x = now.stage == 2 ? std::clamp(d.x, -1.0f, 1.0f) : 0, now.y = now.stage == 2 ? std::clamp(d.y, -1.0f, 1.0f) : 0;
            for (int k = 0; k < RB_STICK_KEYS && k < int(MOSAICO_JOYSTICK_BUTTON_COUNT); ++k) {
                now.keys[k] = d.buttons[k];
            }
        }
        show(now);
        vTaskDelay(pdMS_TO_TICKS(stick ? 10 : 0));
    }
}

// A developer's look at the Interaction module's LEDs: a colour for each (r, g, b; 18 bytes) shown for 20 s, or none
// (no payload) to end it.
esp_err_t chart_rpc(const esp_iris_rpc_request_t *request, uint8_t *, size_t, size_t *size, void *)
{
    *size = 0;
    if (request->payload_size != 0 && request->payload_size != sizeof(I.chart)) {
        return ESP_ERR_INVALID_ARG;
    }
    if (request->payload_size) {
        memcpy(I.chart, request->payload, sizeof(I.chart));
    }
    I.chart_until = request->payload_size ? esp_timer_get_time() + 20000000 : 0;
    return ESP_OK;
}

// The patterns, rb_haptic_t's order (the later, the weightier): steps of a strength (%) for a time (ms), 0 ms ending.
struct HapticStep {
    uint8_t pct;
    uint16_t ms;
};
constexpr int MAX_STEPS = 8;
const HapticStep PATTERNS[][MAX_STEPS] = {
    {{50, 20}, {0, 0}},                                                    // tap
    {{75, 30}, {50, 60}, {32, 100}, {0, 0}},                               // splash: a slap, then the wash
    {{30, 70}, {60, 120}, {42, 160}, {30, 220}, {0, 0}},                   // thunder: a roll that swells and dies
    {{65, 35}, {0, 70}, {65, 35}, {0, 0}},                                 // warn
    {{90, 20}, {0, 35}, {70, 25}, {0, 0}},                                 // clunk: two sharp knocks
    {{60, 40}, {0, 60}, {85, 90}, {0, 0}},                                 // find: a lift
    {{70, 50}, {0, 70}, {70, 50}, {0, 70}, {100, 160}, {0, 0}},            // cheer
    {{100, 50}, {55, 50}, {30, 50}, {0, 0}},                               // thud: a landing, felt through the frame (as hard as it was)
    {{100, 80}, {75, 60}, {45, 80}, {0, 0}},                               // knock: the heaviest blow, longer than any landing
    {{100, 130}, {0, 90}, {75, 260}, {35, 200}, {0, 0}},                   // over
};

void motor_tick(void *)
{
    int pct = 0;
    const int level = I.level.load(std::memory_order_relaxed);
    portENTER_CRITICAL(&I.haptic_lock);
    if (level <= 0) {  // (turned off: what plays stops)
        I.pattern = -1;
    }
    if (I.pattern >= 0) {
        I.step_ms += 10;
        while (I.step < MAX_STEPS && PATTERNS[I.pattern][I.step].ms && I.step_ms >= PATTERNS[I.pattern][I.step].ms) {
            I.step_ms -= PATTERNS[I.pattern][I.step].ms, ++I.step;
        }
        if (I.step >= MAX_STEPS || !PATTERNS[I.pattern][I.step].ms) {
            I.pattern = -1;
        } else {
            pct = PATTERNS[I.pattern][I.step].pct;
            // (at its strength, from where the motor first turns, ~28 %; full: a third stronger)
            pct = pct > 28 ? 28 + (pct - 28) * I.strength / 1000 : pct;
            pct = level >= 2 ? std::min(100, pct * 4 / 3) : pct;
        }
    }
    portEXIT_CRITICAL(&I.haptic_lock);
    // the rumble: from where the motor first turns (~28 %) up (full: to 100 %)
    const int r = level > 0 && esp_timer_get_time() < I.rumble_until.load() ? I.rumble.load() : 0;
    if (r > 40) {
        pct = std::max(pct, 28 + r * (level >= 2 ? 72 : 52) / 1000);
    }
    if (pct != I.motor_pct) {
        bsp_motor_set_strength(uint8_t(pct));  // (only the strength: bsp_motor_set(true) would be 100 %)
        I.motor_pct = pct;
    }
}

// A developer's command for the game (Game::debug): two bytes, op and arg. Taken only into an empty place: one sent
// while another still waits is refused (ESP_ERR_INVALID_STATE), never put over it, so the sender sees it wasn't taken.
esp_err_t dev_rpc(const esp_iris_rpc_request_t *request, uint8_t *, size_t, size_t *size, void *)
{
    *size = 0;
    if (request->payload_size != 2) {
        return ESP_ERR_INVALID_ARG;
    }
    int none = -1;
    return I.dev.compare_exchange_strong(none, int(request->payload[0]) << 8 | int(request->payload[1])) ? ESP_OK : ESP_ERR_INVALID_STATE;
}

esp_err_t script_rpc(const esp_iris_rpc_request_t *request, uint8_t *, size_t, size_t *size, void *)
{
    *size = 0;
    const size_t n = request->payload_size / 11;
    if (!n || n > 32 || request->payload_size % 11) {
        return ESP_ERR_INVALID_ARG;
    }
    if (I.pending || I.running) {
        return ESP_ERR_INVALID_STATE;
    }
    const auto u16 = [](const uint8_t *b) {
        return int(b[0] | b[1] << 8);
    };
    for (size_t i = 0; i < n; ++i) {
        const uint8_t *b = request->payload + i * 11;
        Key &k = I.keys[i];
        k.ms = u16(b), k.n = std::min<int>(b[2], 2);
        for (int f = 0; f < 2; ++f) {
            k.x[f] = int16_t(u16(b + 3 + f * 4)), k.y[f] = int16_t(u16(b + 5 + f * 4));
        }
    }
    I.count = int(n);
    I.pending = true;
    return ESP_OK;
}

void play_script(rb_touch_t *t)  // the script's fingers at this moment
{
    if (I.pending) {
        I.pending = false, I.running = true;
        I.start = esp_timer_get_time();
    }
    const int ms = int((esp_timer_get_time() - I.start) / 1000);
    int k = 0;
    while (k + 1 < I.count && I.keys[k + 1].ms <= ms) {
        ++k;
    }
    const Key &a = I.keys[k];
    t->n = a.n;
    for (int f = 0; f < 2; ++f) {
        t->x[f] = a.x[f], t->y[f] = a.y[f];
    }
    if (k + 1 < I.count && I.keys[k + 1].n == a.n) {  // between keyframes: a straight line
        const Key &b = I.keys[k + 1];
        const float u = float(ms - a.ms) / float(std::max(1, b.ms - a.ms));
        for (int f = 0; f < 2; ++f) {
            t->x[f] = int16_t(lroundf(a.x[f] + (b.x[f] - a.x[f]) * u)), t->y[f] = int16_t(lroundf(a.y[f] + (b.y[f] - a.y[f]) * u));
        }
    }
    if (k + 1 >= I.count) {
        I.running = false;
    }
}

void reader(void *)
{
    TickType_t wake = xTaskGetTickCount();
    for (;;) {
        rb_touch_t t = {};
        const esp_err_t got = I.touch ? esp_lcd_touch_read_data(I.touch) : ESP_FAIL;
        if (got == ESP_OK) {
            esp_lcd_touch_point_data_t p[2] = {};
            uint8_t n = 0;
            if (esp_lcd_touch_get_data(I.touch, p, &n, 2) == ESP_OK) {
                t.n = std::min<int>(n, 2);
                for (int f = 0; f < t.n; ++f) {
                    t.x[f] = int16_t(p[f].x), t.y[f] = int16_t(p[f].y);
                }
            }
            I.last = t, I.skip_run = 0;
        } else if (got == ESP_ERR_NOT_FINISHED) {
            t = ++I.skip_run * PERIOD_MS > 150 ? rb_touch_t{} : I.last;  // (no new report: the fingers as they were, a while)
            ++I.skipped;
        }
        if (I.pending || I.running) {
            play_script(&t);
        }
        rb_motion_t m = {};
        if (I.imu) {
            m.ok = bsp_imu_get_accel(&m.accel[0], &m.accel[1], &m.accel[2]) == ESP_OK &&
                   bsp_imu_get_gyro(&m.gyro[0], &m.gyro[1], &m.gyro[2]) == ESP_OK;
        }
        taskENTER_CRITICAL(&I.lock);
        I.fingers = t;
        I.floor_n = std::min(I.floor_n, t.n);
        if (t.n > std::max(I.floor_n, I.pressed.n)) {
            I.pressed = t;
        }
        I.motion = m;
        taskEXIT_CRITICAL(&I.lock);
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(I.rest ? REST_MS : PERIOD_MS));
    }
}
}  // namespace

void rb_input_rest(bool rest)
{
    I.rest = rest;
}

static void key_clicked(void *, void *)
{
    I.key_clicks.fetch_add(1, std::memory_order_relaxed);
}

esp_err_t rb_input_start(void)
{
    if (bsp_touch_new(BSP_LCD_ROTATION_DEFAULT, &I.touch) != ESP_OK) {
        ESP_LOGW(TAG, "touch unavailable");
        I.touch = nullptr;
    }
    if (bsp_imu_init() == ESP_OK) {
        bsp_imu_config_t config = BSP_IMU_CONFIG_DEFAULT();
        I.imu = bsp_imu_start(&config) == ESP_OK;
    }
    if (!I.imu) {
        ESP_LOGW(TAG, "IMU unavailable");
    }
    if (esp_iris_rpc_register(0x4744, 48, script_rpc, nullptr) != ESP_OK) {
        ESP_LOGW(TAG, "scripted touch unavailable");
    }
    esp_iris_rpc_register(0x4744, 49, dev_rpc, nullptr);  // (a developer's command: none is lost if it fails)
    esp_iris_rpc_register(0x4744, 50, chart_rpc, nullptr);
    if (xTaskCreatePinnedToCoreWithCaps(reader, "rb_input", 4096, nullptr, 6, nullptr, 0, MALLOC_CAP_SPIRAM) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    if (xTaskCreatePinnedToCore(module_task, "rb_module", 4096, nullptr, 4, nullptr, 0) != pdPASS) {
        ESP_LOGW(TAG, "no Interaction module support");
    }
    if (xTaskCreatePinnedToCoreWithCaps(stick_task, "rb_stick", 4096, nullptr, 4, nullptr, 0, MALLOC_CAP_SPIRAM) != pdPASS) {
        ESP_LOGW(TAG, "no Joystick module support");
    }
    button_handle_t keys[BSP_BUTTON_NUM] = {};
    int keys_n = 0;
    if (bsp_iot_button_create(keys, &keys_n, BSP_BUTTON_NUM) != ESP_OK || keys_n < 1 ||
            iot_button_register_cb(keys[BSP_BUTTON_AI], BUTTON_SINGLE_CLICK, nullptr, key_clicked, nullptr) != ESP_OK) {
        ESP_LOGW(TAG, "the AI key unavailable");
    }
    // The vibration motor: how strong, the game's own setting (rb_input_haptic_level: Glimdock's until it is set).
    const esp_timer_create_args_t args = {.callback = motor_tick, .arg = nullptr, .dispatch_method = ESP_TIMER_TASK, .name = "rb_motor",
                                          .skip_unhandled_events = true
                                         };
    I.haptics = bsp_motor_init() == ESP_OK && esp_timer_create(&args, &I.motor_tick) == ESP_OK;
    if (I.haptics) {
        bsp_motor_set_strength(0);
        I.motor_pct = 0;
        I.haptics = esp_timer_start_periodic(I.motor_tick, 10000) == ESP_OK;
    }
    return ESP_OK;
}

bool rb_input_stick(rb_stick_t *out)
{
    taskENTER_CRITICAL(&I.lock);
    *out = I.stick;
    taskEXIT_CRITICAL(&I.lock);
    return out->fitted;
}

int rb_input_key_clicks(void)
{
    return I.key_clicks.exchange(0, std::memory_order_relaxed);
}

bool rb_input_buttons(bool *left, bool *right)
{
    *left = I.left, *right = I.right;
    return I.module;
}

bool rb_input_room(int *light, int64_t *moved_at)
{
    *light = I.light.load(std::memory_order_relaxed), *moved_at = I.moved_at.load(std::memory_order_relaxed);
    return I.module && *light >= 0;
}

void rb_input_key_lights(uint32_t left, uint32_t right)
{
    I.key_rgb[0].store(left, std::memory_order_relaxed), I.key_rgb[1].store(right, std::memory_order_relaxed);
}

void rb_input_lights(const uint32_t rgb[4])
{
    for (int k = 0; k < 4; ++k) {
        I.lights[k].store(rgb[k], std::memory_order_relaxed);
    }
}

bool rb_input_dev(int *op, int *arg)
{
    const int d = I.dev.exchange(-1);
    if (d < 0) {
        return false;
    }
    *op = d >> 8, *arg = d & 0xFF;
    return true;
}

void rb_input_haptic_strength(rb_haptic_t pattern, float strength)
{
    const int p = int(pattern);
    if (!I.haptics || I.level.load(std::memory_order_relaxed) <= 0 || p < 0 || p >= int(sizeof(PATTERNS) / sizeof(PATTERNS[0]))) {
        return;
    }
    portENTER_CRITICAL(&I.haptic_lock);
    if (I.pattern < 0 || p >= I.pattern) {
        I.pattern = p, I.step = 0, I.step_ms = -10;  // (the tick adds its 10 ms before the first step's time counts)
        I.strength = int(std::clamp(strength, 0.f, 1.f) * 1000);
    }
    portEXIT_CRITICAL(&I.haptic_lock);
}

void rb_input_haptic_play(rb_haptic_t pattern)
{
    rb_input_haptic_strength(pattern, 1);
}

void rb_input_haptic_level(int level)
{
    I.level.store(std::clamp(level, 0, 2), std::memory_order_relaxed);
}

void rb_input_rumble(float level)
{
    I.rumble.store(int(std::clamp(level, 0.f, 1.f) * 1000), std::memory_order_relaxed);
    I.rumble_until.store(level > 0 ? esp_timer_get_time() + 250000 : 0);
}

void rb_input_haptic(bool strong)
{
    rb_input_haptic_play(strong ? RB_HAPTIC_KNOCK : RB_HAPTIC_TAP);
}

void rb_input_touch(rb_touch_t *out)
{
    taskENTER_CRITICAL(&I.lock);
    *out = I.pressed.n > I.fingers.n ? I.pressed : I.fingers;  // (a press already lifted: seen down now, up next time)
    I.pressed = {};
    I.floor_n = out->n;
    taskEXIT_CRITICAL(&I.lock);
}

uint32_t rb_input_skipped(void)
{
    taskENTER_CRITICAL(&I.lock);
    const uint32_t n = I.skipped;
    I.skipped = 0;
    taskEXIT_CRITICAL(&I.lock);
    return n;
}

void rb_input_motion(rb_motion_t *out)
{
    taskENTER_CRITICAL(&I.lock);
    *out = I.motion;
    taskEXIT_CRITICAL(&I.lock);
}
