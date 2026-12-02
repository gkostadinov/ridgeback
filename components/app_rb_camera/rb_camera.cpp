// SPDX-License-Identifier: Apache-2.0
// The camera module: one task (core 0) opens it when asked, takes its frames
// (UYVY) and has the PPA crop the middle 640 x 640, turn, mirror and scale it
// to RB_CAMERA_SIDE square RGB565, into the back of two pictures; readers copy
// the front one. Closed, it only looks every few seconds whether a camera
// board sits in the left slot. See README.md.
#include "rb_camera.h"

#include <string.h>

#include <atomic>

#include "driver/gpio.h"
#include "driver/ppa.h"
#include "esp_cache.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "linux/videodev2.h"
#include "mosaico_module_camera.h"
#include "mosaico_module_mgr.h"

namespace {
const char *TAG = "rb_camera";

constexpr int SIDE = RB_CAMERA_SIDE, CROP = 640;  // (scaled by 3/16: a step the PPA takes exactly)
constexpr size_t BYTES = size_t(SIDE) * SIDE * 2;
constexpr size_t ALIGN = 128;                      // (the PPA's output: whole cache lines)
constexpr int LOOK_MS = 3000;                      // closed: how often to look for the board

struct {
    TaskHandle_t task = nullptr;
    std::atomic<bool> want{false}, fitted{false};
    std::atomic<int> state{RB_CAMERA_OFF};
    std::atomic<uint8_t> orient{1 | RB_CAMERA_MIRROR_Y}, upright{1 | RB_CAMERA_MIRROR_Y};
    mosaico_camera_handle_t camera = nullptr;
    bool streaming = false;
    ppa_client_handle_t ppa = nullptr;
    uint16_t *pic[2] = {};  // the pictures (DMA-capable PSRAM): the PPA writes the back one
    int front = 0;
    uint32_t seq = 0;
    SemaphoreHandle_t lock = nullptr;  // (the front picture, while it is copied or swapped)
} C;

// Whether the left slot holds a camera board (its EEPROM's descriptor says so).
bool look()
{
    mosaico_module_mgr_info_t m = {};
    const bool there = mosaico_module_mgr_get_info(MOSAICO_MODULE_MGR_SLOT_LEFT, &m) == ESP_OK && m.presence == MOSAICO_MODULE_PRESENCE_PRESENT &&
                       m.descriptor_state == MOSAICO_MODULE_DESCRIPTOR_VALID && m.eeprom.board_type == MOSAICO_BOARD_TYPE_CAMERA;
    if (there != C.fitted.load()) {
        ESP_LOGI(TAG, "%s", there ? "a camera module in the left slot" : "no camera module");
    }
    C.fitted = there;
    return there;
}

// A software restart (an install) keeps the camera board powered, and its sensor can come back without streaming:
// its reset pulsed and power-down released before every open, as Glimdock does (only with the camera board there:
// these are its pins).
void reset_sensor()
{
    gpio_config_t io = {};
    io.pin_bit_mask = BIT64(GPIO_NUM_53) | BIT64(GPIO_NUM_48);
    io.mode = GPIO_MODE_OUTPUT;
    if (gpio_config(&io) != ESP_OK) {
        return;
    }
    gpio_set_level(GPIO_NUM_48, 0);  // power-down released
    gpio_set_level(GPIO_NUM_53, 0);  // reset asserted
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level(GPIO_NUM_53, 1);
    vTaskDelay(pdMS_TO_TICKS(30));
}

void close_camera()
{
    if (!C.camera) {
        return;
    }
    if (C.streaming) {
        mosaico_camera_stop_stream(C.camera);
    }
    C.streaming = false;
    mosaico_camera_close(C.camera);
    mosaico_camera_del(C.camera);
    C.camera = nullptr;
    ESP_LOGI(TAG, "closed; internal RAM free %u", unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)));
}

bool open_camera()
{
    const size_t ram = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    reset_sensor();
    mosaico_camera_config_t config = MOSAICO_CAMERA_DEFAULT_CONFIG();
    config.slot = MOSAICO_MODULE_MGR_SLOT_LEFT;
    esp_err_t err = mosaico_camera_new(&config, &C.camera);
    if (err == ESP_OK) {
        err = mosaico_camera_open(C.camera);
    }
    mosaico_camera_info_t info = {};
    if (err == ESP_OK) {
        err = mosaico_camera_get_info(C.camera, &info);
    }
    if (err == ESP_OK && (info.pixel_format != V4L2_PIX_FMT_UYVY || info.width < CROP || info.height < CROP)) {
        err = ESP_ERR_NOT_SUPPORTED;
    }
    if (err == ESP_OK) {
        err = mosaico_camera_start_stream(C.camera);
        C.streaming = err == ESP_OK;
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "the camera didn't start: %s", esp_err_to_name(err));
        if (C.camera) {
            close_camera();
        }
        return false;
    }
    // The OV3640 (1024 x 768) is fitted as the BSP's example expects (270 degrees, a vertical mirror); the SC101IOT
    // (1280 x 720) a quarter turn on: as Glimdock shows them.
    C.upright = uint8_t((info.width == 1280 && info.height == 720 ? 1 : 3) | RB_CAMERA_MIRROR_Y);
    ESP_LOGI(TAG, "open: %ux%u at %u fps; internal RAM free %u (was %u)", unsigned(info.width), unsigned(info.height), unsigned(info.frame_rate),
             unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)), unsigned(ram));
    return true;
}

// A frame made a picture: into the back one, which then becomes the front.
void convert(const mosaico_camera_frame_t &frame)
{
    if (frame.pixel_format != V4L2_PIX_FMT_UYVY || frame.width < CROP || frame.height < CROP) {
        return;
    }
    uint16_t *out = C.pic[C.front ^ 1];
    const uint32_t bpl = frame.bytes_per_line ? frame.bytes_per_line : frame.width * 2;
    esp_cache_msync(const_cast<void *>(frame.data), frame.size, ESP_CACHE_MSYNC_FLAG_DIR_M2C | ESP_CACHE_MSYNC_FLAG_INVALIDATE);
    ppa_srm_oper_config_t op = {};
    op.in.buffer = frame.data;
    op.in.pic_w = bpl / 2;
    op.in.pic_h = frame.height;
    op.in.block_w = CROP;
    op.in.block_h = CROP;
    op.in.block_offset_x = ((frame.width - CROP) / 2) & ~1u;
    op.in.block_offset_y = ((frame.height - CROP) / 2) & ~1u;
    op.in.srm_cm = PPA_SRM_COLOR_MODE_YUV422_UYVY;
    op.in.yuv_range = PPA_COLOR_RANGE_LIMIT;
    op.in.yuv_std = PPA_COLOR_CONV_STD_RGB_YUV_BT601;
    op.out.buffer = out;
    op.out.buffer_size = BYTES;
    op.out.pic_w = SIDE;
    op.out.pic_h = SIDE;
    op.out.srm_cm = PPA_SRM_COLOR_MODE_RGB565;
    const uint8_t o = C.orient.load();
    op.rotation_angle = ppa_srm_rotation_angle_t(o & RB_CAMERA_TURN);
    op.scale_x = op.scale_y = float(SIDE) / CROP;
    op.mirror_x = (o & RB_CAMERA_MIRROR_X) != 0;
    op.mirror_y = (o & RB_CAMERA_MIRROR_Y) != 0;
    op.mode = PPA_TRANS_MODE_BLOCKING;
    if (ppa_do_scale_rotate_mirror(C.ppa, &op) != ESP_OK) {
        return;
    }
    esp_cache_msync(out, BYTES, ESP_CACHE_MSYNC_FLAG_DIR_M2C | ESP_CACHE_MSYNC_FLAG_INVALIDATE);
    xSemaphoreTake(C.lock, portMAX_DELAY);
    C.front ^= 1;
    ++C.seq;
    xSemaphoreGive(C.lock);
}

void camera_task(void *)
{
    mosaico_module_mgr_init(nullptr);  // (idempotent: the input's module task starts it too)
    for (;;) {
        if (!C.want) {
            close_camera();
            C.state = RB_CAMERA_OFF;
            look();
            ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(LOOK_MS));
            continue;
        }
        if (!C.camera) {
            if (C.state == RB_CAMERA_FAILED || (C.state == RB_CAMERA_NONE && !look())) {  // (failed: until it is asked again;
                ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(LOOK_MS));                           // none: until one is fitted)
                continue;
            }
            C.state = RB_CAMERA_STARTING;
            if (!look()) {
                C.state = RB_CAMERA_NONE;
                continue;
            }
            C.state = open_camera() ? RB_CAMERA_ON : RB_CAMERA_FAILED;
            continue;
        }
        mosaico_camera_frame_t frame = {};
        if (mosaico_camera_get_frame(C.camera, &frame) == ESP_OK) {
            convert(frame);
            mosaico_camera_return_frame(C.camera, &frame);
        } else {
            vTaskDelay(pdMS_TO_TICKS(50));
        }
    }
}
}  // namespace

esp_err_t rb_camera_start(void)
{
    ppa_client_config_t ppa = {};
    ppa.oper_type = PPA_OPERATION_SRM;
    ppa.max_pending_trans_num = 1;
    const uint32_t caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_DMA | MALLOC_CAP_8BIT;
    for (uint16_t * &p : C.pic) {
        p = static_cast<uint16_t *>(heap_caps_aligned_calloc(ALIGN, 1, BYTES, caps));
    }
    C.lock = xSemaphoreCreateMutex();
    if (!C.pic[0] || !C.pic[1] || !C.lock || ppa_register_client(&ppa, &C.ppa) != ESP_OK) {
        return ESP_ERR_NO_MEM;
    }
    if (xTaskCreatePinnedToCoreWithCaps(camera_task, "rb_camera", 6 * 1024, nullptr, 4, &C.task, 0, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

bool rb_camera_fitted(void)
{
    return C.fitted;
}

void rb_camera_open(bool on)
{
    if (on != C.want.load()) {
        C.want = on;
        if (on) {
            C.state = RB_CAMERA_STARTING;  // (at once: a card asking sees it coming, not the last time's answer)
        }
        if (C.task) {
            xTaskNotifyGive(C.task);
        }
    }
}

rb_camera_state_t rb_camera_state(void)
{
    return rb_camera_state_t(C.state.load());
}

void rb_camera_orient(uint8_t orient)
{
    C.orient = uint8_t(orient & (RB_CAMERA_TURN | RB_CAMERA_MIRROR_X | RB_CAMERA_MIRROR_Y));
}

uint8_t rb_camera_upright(void)
{
    return C.upright;
}

bool rb_camera_picture(uint16_t *out, uint32_t *seq)
{
    if (!C.lock || C.state != RB_CAMERA_ON) {
        return false;
    }
    xSemaphoreTake(C.lock, portMAX_DELAY);
    const bool newer = C.seq != 0 && C.seq != *seq;
    if (newer) {
        memcpy(out, C.pic[C.front], BYTES);
        *seq = C.seq;
    }
    xSemaphoreGive(C.lock);
    return newer;
}
