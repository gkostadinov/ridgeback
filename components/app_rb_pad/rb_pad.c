// SPDX-License-Identifier: Apache-2.0
// See rb_pad.h. NimBLE as a central only, its memory in PSRAM; bonds kept in
// NVS (NimBLE's host task writes them, on its internal stack). A task looks
// for HID gamepads and joysticks when none is connected; ESP-IDF's HID host
// connects, pairs and delivers their reports, which are decoded with the
// controller's own report map (the fields for the sticks, triggers, hat and
// buttons found by a small HID descriptor parser), so most standard
// controllers work without a table of models.
#include "rb_pad.h"

#include <string.h>

#include <stdatomic.h>
#include <stdio.h>

#include "esp_hidh.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "host/ble_gap.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"

void ble_store_config_init(void);

static const char *TAG = "rb_pad";
#define HID_SERVICE 0x1812
#define SCAN_MS 5000
#define LOOK_EVERY_MS 12000
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))

// A field of an input report: where it is and what it means.
typedef struct {
    uint8_t report_id;
    uint16_t bit, size;
    int32_t min, max;
} field_t;
enum { F_X, F_Y, F_RX, F_RY, F_Z, F_RZ, F_ACCEL, F_BRAKE, F_HAT, F_KINDS };
#define MAX_BUTTONS 16

static struct {
    atomic_bool synced;
    // the bonds held (rb_pad_keep_bonds; said once a hold), and NimBLE's own store's writes, which keep them in NVS
    atomic_bool hold, held_said;
    ble_store_write_fn *store_write;
    ble_store_delete_fn *store_delete;
    portMUX_TYPE lock;
    rb_pad_t state;
    esp_hidh_dev_t *dev;
    // the open controller's layout (from its report map)
    field_t field[F_KINDS];
    bool has[F_KINDS];
    field_t button[MAX_BUTTONS];
    int buttons;
    // the search
    SemaphoreHandle_t scan_done;
    struct {
        bool found;
        ble_addr_t addr;
        int8_t rssi;
        char name[32];
    } best;
    uint16_t bitpos[256];  // the report map parser's next bit, per report id
} P = {.lock = portMUX_INITIALIZER_UNLOCKED};

// ---- the HID report map: the fields we read --------------------------------------------------------
static void parse_report_map(const uint8_t *d, int len)
{
    memset(P.has, 0, sizeof(P.has));
    P.buttons = 0;
    uint16_t page = 0;
    int32_t lmin = 0, lmax = 0;
    uint32_t rsize = 0, rcount = 0;
    uint8_t rid = 0;
    uint16_t usages[24];
    int nusages = 0;
    uint16_t umin = 0, umax = 0;
    uint16_t *bitpos = P.bitpos;
    memset(P.bitpos, 0, sizeof(P.bitpos));
    for (int i = 0; i < len;) {
        const uint8_t prefix = d[i];
        int size = prefix & 3;
        size = size == 3 ? 4 : size;
        if (i + 1 + size > len) {
            break;
        }
        uint32_t u = 0;
        for (int k = 0; k < size; ++k) {
            u |= (uint32_t)d[i + 1 + k] << (8 * k);
        }
        const int32_t s = size == 1 ? (int8_t)u : size == 2 ? (int16_t)u : (int32_t)u;
        switch (prefix & 0xFC) {
        case 0x04: page = (uint16_t)u; break;          // usage page
        case 0x14: lmin = s; break;                    // logical minimum
        case 0x24: lmax = size == 4 ? s : (int32_t)u <= 0x7FFF && lmin >= 0 ? (int32_t)u : s; break;  // logical maximum
        case 0x74: rsize = u; break;                   // report size
        case 0x84: rid = (uint8_t)u; break;            // report id
        case 0x94: rcount = u; break;                  // report count
        case 0x08:                                     // usage
            if (nusages < 24) {
                usages[nusages++] = (uint16_t)(size == 4 ? u & 0xFFFF : u);
            }
            break;
        case 0x18: umin = (uint16_t)u; break;          // usage minimum
        case 0x28: umax = (uint16_t)u; break;          // usage maximum
        case 0x80: {                                   // input
            const bool constant = u & 1;
            for (uint32_t k = 0; k < rcount; ++k) {
                const uint16_t at = bitpos[rid];
                bitpos[rid] = (uint16_t)(at + rsize);
                if (constant) {
                    continue;
                }
                const uint16_t usage = nusages ? usages[MIN((int)k, nusages - 1)] : (uint16_t)(umin + k);
                const field_t f = {rid, at, (uint16_t)rsize, lmin, lmax};
                int kind = -1;
                if (page == 0x01) {
                    kind = usage == 0x30 ? F_X : usage == 0x31 ? F_Y : usage == 0x32 ? F_Z : usage == 0x33 ? F_RX : usage == 0x34 ? F_RY
                           : usage == 0x35 ? F_RZ : usage == 0x39 ? F_HAT : -1;
                } else if (page == 0x02) {
                    kind = usage == 0xC4 ? F_ACCEL : usage == 0xC5 ? F_BRAKE : -1;
                } else if (page == 0x09 && rsize == 1 && usage >= 1 && usage <= MAX_BUTTONS && P.buttons < MAX_BUTTONS) {
                    P.button[usage - 1] = f;
                    P.buttons = MAX(P.buttons, (int)usage);
                }
                if (kind >= 0 && !P.has[kind]) {
                    P.field[kind] = f, P.has[kind] = true;
                }
            }
            nusages = 0, umin = umax = 0;
            break;
        }
        case 0x90: case 0xB0: case 0xA0: case 0xC0:  // output, feature, collection, end: the locals end
            nusages = 0, umin = umax = 0;
            break;
        default:
            break;
        }
        i += 1 + size;
    }
    ESP_LOGI(TAG, "layout: sticks %d%d/%d%d/%d%d, triggers %d%d, hat %d, %d buttons", P.has[F_X], P.has[F_Y], P.has[F_Z], P.has[F_RZ],
             P.has[F_RX], P.has[F_RY], P.has[F_ACCEL], P.has[F_BRAKE], P.has[F_HAT], P.buttons);
}

static int32_t read_bits(const uint8_t *data, int len, const field_t *pf)
{
    const field_t f = *pf;
    uint32_t v = 0;
    for (int b = 0; b < f.size; ++b) {
        const int bit = f.bit + b;
        if (bit / 8 < len && (data[bit / 8] >> (bit % 8) & 1)) {
            v |= 1u << b;
        }
    }
    if (f.min < 0 && f.size < 32 && (v >> (f.size - 1) & 1)) {  // signed
        return (int32_t)(v | (~0u << f.size));
    }
    return (int32_t)v;
}
static float axis(const uint8_t *data, int len, const field_t *f)  // -1..1
{
    const float v = (float)read_bits(data, len, f), lo = (float)f->min, hi = (float)(f->max > f->min ? f->max : f->min + 1);
    const float a = (v - lo) / (hi - lo) * 2 - 1;
    return a < -1 ? -1 : a > 1 ? 1 : a;
}

// One axis of the report into *out (-1..1, or 0..1 for unit), if the report holds it.
static void get(int k, uint8_t report_id, const uint8_t *data, int len, float *out, bool unit)
{
    if (P.has[k] && P.field[k].report_id == report_id) {
        const float a = axis(data, len, &P.field[k]);
        *out = unit ? (a + 1) / 2 : a;
    }
}

static void decode(uint8_t report_id, const uint8_t *data, int len)
{
    rb_pad_t s = P.state;
    get(F_X, report_id, data, len, &s.lx, false);
    get(F_Y, report_id, data, len, &s.ly, false);
    // the right stick: Z/Rz on most controllers, Rx/Ry on some
    if (P.has[F_Z] && P.has[F_RZ]) {
        get(F_Z, report_id, data, len, &s.rx, false);
        get(F_RZ, report_id, data, len, &s.ry, false);
        get(F_RX, report_id, data, len, &s.lt, true);  // (with Z/Rz as the stick, Rx/Ry are often the triggers)
        get(F_RY, report_id, data, len, &s.rt, true);
        s.triggers = P.has[F_ACCEL] || P.has[F_RX];
    } else {
        get(F_RX, report_id, data, len, &s.rx, false);
        get(F_RY, report_id, data, len, &s.ry, false);
        s.triggers = P.has[F_ACCEL];
    }
    get(F_BRAKE, report_id, data, len, &s.lt, true);
    get(F_ACCEL, report_id, data, len, &s.rt, true);
    uint32_t b = s.buttons & ~(uint32_t)0xFFF;
    int face = 0;
    for (int i = 0; i < P.buttons; ++i) {  // the first four pressed-capable buttons are the face ones; then shoulders
        if (!P.button[i].size || P.button[i].report_id != report_id) {
            continue;
        }
        const bool on = read_bits(data, len, &P.button[i]) != 0;
        static const uint32_t ORDER[8] = {RB_PAD_B1, RB_PAD_B2, RB_PAD_B3, RB_PAD_B4, RB_PAD_L1, RB_PAD_R1, RB_PAD_SELECT, RB_PAD_START};
        if (on && face < 8) {
            b |= ORDER[MIN(face, 7)];
        }
        ++face;
    }
    if (P.has[F_HAT] && P.field[F_HAT].report_id == report_id) {
        const int32_t h = read_bits(data, len, &P.field[F_HAT]) - P.field[F_HAT].min;  // 0 up, clockwise in eighths; else centred
        static const uint32_t DIRS[8] = {RB_PAD_UP, RB_PAD_UP | RB_PAD_RIGHT, RB_PAD_RIGHT, RB_PAD_RIGHT | RB_PAD_DOWN,
                                         RB_PAD_DOWN, RB_PAD_DOWN | RB_PAD_LEFT, RB_PAD_LEFT, RB_PAD_LEFT | RB_PAD_UP
                                        };
        if (h >= 0 && h < 8) {
            b |= DIRS[h];
        }
    }
    s.buttons = b;
    taskENTER_CRITICAL(&P.lock);
    P.state = s;
    taskEXIT_CRITICAL(&P.lock);
}

// ---- HID host events ---------------------------------------------------------------------------
static void hidh_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg, (void)base;
    esp_hidh_event_data_t *p = (esp_hidh_event_data_t *)data;
    switch ((esp_hidh_event_t)id) {
    case ESP_HIDH_OPEN_EVENT:
        if (p->open.status != ESP_OK) {
            ESP_LOGW(TAG, "couldn't open the controller");
            P.dev = NULL;
            break;
        }
        {
            size_t n = 0;
            esp_hid_raw_report_map_t *maps = NULL;
            if (esp_hidh_dev_report_maps_get(p->open.dev, &n, &maps) == ESP_OK && n) {
                parse_report_map(maps[0].data, maps[0].len);
            }
            rb_pad_t s = {0};
            s.connected = true;
            snprintf(s.name, sizeof(s.name), "%s", esp_hidh_dev_name_get(p->open.dev) ? esp_hidh_dev_name_get(p->open.dev) : "Controller");
            taskENTER_CRITICAL(&P.lock);
            P.state = s;
            taskEXIT_CRITICAL(&P.lock);
            P.dev = p->open.dev;
            ESP_LOGI(TAG, "controller connected: %s", s.name);
        }
        break;
    case ESP_HIDH_INPUT_EVENT:
        if (p->input.dev == P.dev) {
            decode((uint8_t)p->input.report_id, p->input.data, (int)p->input.length);
        }
        break;
    case ESP_HIDH_CLOSE_EVENT:
        if (p->close.dev == P.dev) {
            ESP_LOGI(TAG, "controller gone");
            esp_hidh_dev_free(p->close.dev);
            P.dev = NULL;
            taskENTER_CRITICAL(&P.lock);
            memset(&P.state, 0, sizeof(P.state));
            taskEXIT_CRITICAL(&P.lock);
        }
        break;
    default:
        break;
    }
}

// ---- the search --------------------------------------------------------------------------------
static int gap_event(struct ble_gap_event *e, void *arg)
{
    (void)arg;
    if (e->type == BLE_GAP_EVENT_DISC) {
        struct ble_hs_adv_fields f;
        if (ble_hs_adv_parse_fields(&f, e->disc.data, e->disc.length_data) != 0) {
            return 0;
        }
        bool hid = false;
        for (int i = 0; i < f.num_uuids16; ++i) {
            hid = hid || ble_uuid_u16(&f.uuids16[i].u) == HID_SERVICE;
        }
        // a gamepad or joystick (appearance 0x03C3/0x03C4), or a HID device that says it is one
        const bool pad = f.appearance_is_present && (f.appearance == 0x03C4 || f.appearance == 0x03C3);
        char name[32] = "";
        if (f.name && f.name_len) {
            memcpy(name, f.name, MIN((size_t)f.name_len, sizeof(name) - 1));
        }
        const bool named = strstr(name, "ontroller") || strstr(name, "amepad") || strstr(name, "Pad") || strstr(name, "pad");
        if (hid && (pad || named || !f.appearance_is_present) && (!P.best.found || e->disc.rssi > P.best.rssi)) {
            P.best.found = true, P.best.addr = e->disc.addr, P.best.rssi = e->disc.rssi;
            snprintf(P.best.name, sizeof(P.best.name), "%s", name);
        }
    } else if (e->type == BLE_GAP_EVENT_DISC_COMPLETE) {
        xSemaphoreGive(P.scan_done);
    }
    return 0;
}

static void search(void *arg)
{
    (void)arg;
    while (!atomic_load(&P.synced)) {
        vTaskDelay(pdMS_TO_TICKS(200));
    }
    for (;;) {
        if (P.dev) {
            vTaskDelay(pdMS_TO_TICKS(1000));
            continue;
        }
        uint8_t own = 0;
        ble_hs_id_infer_auto(0, &own);
        struct ble_gap_disc_params params = {0};
        params.filter_duplicates = 1, params.passive = 0, params.itvl = 0x50, params.window = 0x30;
        memset(&P.best, 0, sizeof(P.best));
        if (ble_gap_disc(own, SCAN_MS, &params, gap_event, NULL) == 0) {
            xSemaphoreTake(P.scan_done, pdMS_TO_TICKS(SCAN_MS + 2000));
        }
        if (P.best.found) {
            ESP_LOGI(TAG, "a controller in range: %s (%d dBm): connecting", P.best.name[0] ? P.best.name : "unnamed", P.best.rssi);
            esp_hidh_dev_open(P.best.addr.val, ESP_HID_TRANSPORT_BLE, P.best.addr.type);
        }
        vTaskDelay(pdMS_TO_TICKS(LOOK_EVERY_MS));
    }
}

static void on_sync(void)
{
    ble_hs_util_ensure_addr(0);
    atomic_store(&P.synced, true);
}

// NimBLE's bonds written and removed by its own store (NVS), unless held: then neither, and a pairing made
// meanwhile lasts only as long as its connection.
static int held(void)
{
    if (!atomic_exchange(&P.held_said, true)) {
        ESP_LOGI(TAG, "bonds held: a controller's bond not written or removed (nor any more till the hold ends)");
    }
    return 0;
}
static int store_write(int type, const union ble_store_value *value)
{
    return atomic_load(&P.hold) ? held() : P.store_write(type, value);
}
static int store_delete(int type, const union ble_store_key *key)
{
    return atomic_load(&P.hold) ? held() : P.store_delete(type, key);
}

static void host_task(void *arg)
{
    (void)arg;
    nimble_port_run();  // returns only when nimble_port_stop() runs
    nimble_port_freertos_deinit();
}
esp_err_t rb_pad_start(void)
{
    esp_err_t err = nimble_port_init();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Bluetooth unavailable: %s", esp_err_to_name(err));
        return err;
    }
    ble_hs_cfg.sync_cb = on_sync;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
    ble_hs_cfg.sm_io_cap = BLE_SM_IO_CAP_NO_IO;  // controllers pair "just works"
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_store_config_init();
    P.store_write = ble_hs_cfg.store_write_cb, P.store_delete = ble_hs_cfg.store_delete_cb;
    if (P.store_write && P.store_delete) {  // (through rb_pad_keep_bonds' hold)
        ble_hs_cfg.store_write_cb = store_write, ble_hs_cfg.store_delete_cb = store_delete;
    }
    const esp_hidh_config_t config = {.callback = hidh_event, .event_stack_size = 4096, .callback_arg = NULL};
    err = esp_hidh_init(&config);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "HID host unavailable: %s", esp_err_to_name(err));
        return err;
    }
    P.scan_done = xSemaphoreCreateBinary();
    nimble_port_freertos_init(host_task);
    if (!P.scan_done || xTaskCreatePinnedToCore(search, "rb_pad", 4096, NULL, 3, NULL, 0) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    ESP_LOGI(TAG, "Bluetooth LE up: looking for a game controller");
    return ESP_OK;
}

void rb_pad_keep_bonds(bool keep)
{
    atomic_store(&P.held_said, false);
    atomic_store(&P.hold, !keep);
}

void rb_pad_read(rb_pad_t *out)
{
    taskENTER_CRITICAL(&P.lock);
    *out = P.state;
    taskEXIT_CRITICAL(&P.lock);
}
