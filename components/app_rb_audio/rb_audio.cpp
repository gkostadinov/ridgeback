// SPDX-License-Identifier: Apache-2.0
// See rb_audio.h. Glimdock's game mixer (glimdock_port/audio_mosaico.cpp): one
// voice-by-voice mixer, 512 frames (about 10 ms) a call while the speaker is
// open: the hum (a firing pulse with grit, a winch's whine) under the effects
// (short tunes of gliding notes), summed and softly limited; every voice fades
// in and out, and the speaker stays open (silent) a moment between sounds.
#include "rb_audio.h"

#include <math.h>

#include <algorithm>
#include <atomic>

#include "bsp/esp_mosaico.h"
#include "esp_codec_dev.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

namespace {
const char *TAG = "rb_audio";
constexpr int RATE = 48000;
constexpr uint8_t ENGINE = 0x60;  // a queue item: the engine woke up (else an effect's index)

struct Note {
    uint16_t f0, f1, ms;  // a glide from f0 to f1 Hz over ms
    uint8_t level;        // % of the effects' level (0: a rest)
    bool noise;
};
constexpr Note FX_PICKUP[] = {{880, 1320, 55, 100, false}, {1760, 1760, 45, 100, false}};
constexpr Note FX_HIT[] = {{0, 0, 90, 100, true}, {300, 90, 140, 100, false}};
constexpr Note FX_LEVEL[] = {{523, 523, 70, 100, false}, {659, 659, 70, 100, false}, {784, 784, 70, 100, false}, {1047, 1047, 160, 100, false}};
constexpr Note FX_OVER[] = {{660, 640, 150, 100, false}, {494, 480, 150, 100, false}, {392, 380, 150, 100, false}, {262, 200, 320, 100, false}};
constexpr Note FX_POWER[] = {{260, 1300, 200, 100, false}};
constexpr Note FX_WARN[] = {{440, 440, 80, 50, false}, {440, 440, 50, 0, false}, {440, 440, 80, 50, false}};
constexpr Note FX_START[] = {{523, 523, 60, 100, false}, {784, 784, 60, 100, false}, {1047, 1047, 110, 100, false}};
struct Effect {
    const Note *notes;
    int count;
};
constexpr Note FX_SPLASH[] = {{0, 0, 50, 100, true}, {0, 0, 90, 55, true}, {0, 0, 140, 25, true}};
constexpr Effect EFFECTS[RB_SOUND_COUNT] = {{FX_PICKUP, 2}, {FX_HIT, 2}, {FX_LEVEL, 4}, {FX_OVER, 4}, {FX_POWER, 1}, {FX_WARN, 3}, {FX_START, 3}, {FX_SPLASH, 3}};
// The world's sound bed under a game (wind with its gusts, rain, birds,
// crickets), from noise and the sine table: integer maths, a few operations a
// sample. q packs the levels (wind, rain, birds, crickets: 0..255 each);
// chunk() eases toward them every 512 samples, sample() gives one sample at
// the effects' peak amp (the bed sits well under it).
struct Bed {
    uint32_t rnd = 0x9E3779B9u;
    int32_t lp1 = 0, lp2 = 0, gain = 0;  // gain 0..4096 (fades in and out)
    int32_t wind = 0, rain = 0, birds = 0, crickets = 0, gust = 128, gust_to = 128, gust_wait = 0;
    int chirps = 0, note_len = 0, note_t = 0, gap = 0;
    uint32_t chirp_phase = 0, f0 = 0, f1 = 0, cricket_t = 0, cricket_phase = 0;
    const int16_t *sine = nullptr;  // the mixer's table (one turn, 256 steps)
    uint32_t next()
    {
        rnd ^= rnd << 13, rnd ^= rnd >> 17, rnd ^= rnd << 5;
        return rnd;
    }
    void chunk(uint32_t q, bool on)
    {
        wind += (int32_t(q >> 24) - wind) / 4, rain += (int32_t(q >> 16 & 0xFF) - rain) / 4;
        birds += (int32_t(q >> 8 & 0xFF) - birds) / 4, crickets += (int32_t(q & 0xFF) - crickets) / 4;
        if (--gust_wait <= 0) {  // a gust now and then: the wind rises and falls
            gust_to = 70 + int32_t(next() % 186), gust_wait = 80 + int32_t(next() % 220);
        }
        gust += (gust_to - gust) / 20;
        if (on && !chirps && birds && int32_t(next() % 1000) < birds / 5) {  // a bird: a phrase of 2-5 notes
            chirps = 2 + int(next() % 4), note_t = 0, gap = 0;
            note_len = 1700 + int(next() % 1200);
            f0 = 2600 + next() % 1500, f1 = 2400 + next() % 1900;
        }
        (void)on;
    }
    int32_t sample(int amp, bool on)
    {
        gain += gain < (on ? 4096 : 0) ? 1 : gain > (on ? 4096 : 0) ? -1 : 0;  // about 85 ms in or out
        if (!gain) {
            return 0;
        }
        const int32_t n = int32_t(next() >> 16) - 32768;
        lp1 += (n - lp1) >> 3;    // about 1 kHz
        lp2 += (lp1 - lp2) >> 5;  // about 240 Hz
        int32_t s = 0;
        if (wind) {  // a band of noise, 240 Hz-1 kHz: a whoosh
            s += ((lp1 - lp2) * (amp * wind / 255 * gust / 255) >> 15) * 3 / 8;
        }
        if (rain) {  // what's above 1 kHz: a hiss
            s += ((n - lp1) * (amp * rain / 255) >> 15) / 5;
        }
        if (chirps) {
            if (gap > 0) {
                --gap;
            } else {
                const uint32_t f = f0 + uint32_t((int32_t(f1) - int32_t(f0)) * note_t / note_len);
                chirp_phase += f * 89478u;
                const int32_t edge = std::min(note_t, note_len - note_t), env = std::min<int32_t>(256, edge / 2);
                s += (int32_t(sine[chirp_phase >> 24]) * (amp * birds / 255) >> 15) * env / 256 / 8;
                if (++note_t >= note_len) {
                    note_t = 0, gap = 1200 + int(next() % 2400), --chirps;
                    f0 = f1, f1 = 2400 + next() % 1900;
                }
            }
        }
        if (crickets) {  // trills: three 12 ms pulses of 4.3 kHz every 0.9 s
            cricket_phase += 4300u * 89478u;
            const uint32_t t = cricket_t++ % 43200;
            if (t < 3456 && (t / 576) % 2 == 0) {
                s += (int32_t(sine[cricket_phase >> 24]) * (amp * crickets / 255) >> 15) / 14;
            }
        }
        return s * gain >> 12;
    }
};


struct {
    esp_codec_dev_handle_t speaker = nullptr;
    QueueHandle_t queue = nullptr;
    int amp = 0;  // the effects' peak, from the volume
    std::atomic<uint32_t> engine_state{0};  // revs, load, whine, slip (0..255 each)
    std::atomic<int64_t> engine_until{0};
    std::atomic<bool> live{false}, asked{false};
    std::atomic<uint32_t> ambient_state{0};
    std::atomic<int64_t> ambient_until{0};
    Bed bed;
    // the mixer (the worker's)
    int16_t sine[256];
    int16_t pcm[256];
    const Effect *fx = nullptr;
    int note = 0, pending = -1;
    uint32_t done = 0, frames = 0, phase = 0, step = 0, lfsr = 0xACE1u;
    uint32_t e_phase = 0, w_phase = 0, e_lfsr = 0xBEEFu;
    int32_t low = 0, revs = 0, whine = 0, gain = 0;
} A;

bool engine_running()
{
    return esp_timer_get_time() < A.engine_until.load();
}
void start_note()
{
    A.done = 0, A.frames = std::max<uint32_t>(1, RATE * A.fx->notes[A.note].ms / 1000);
}
void start_effect(int sound)
{
    if (A.fx) {
        A.pending = sound;
        return;
    }
    A.fx = &EFFECTS[sound], A.note = 0, A.pending = -1;
    start_note();
}

bool ambient_running()
{
    return esp_timer_get_time() < A.ambient_until.load();
}

bool mix_chunk(int amp, bool engine_on, bool bed_on)
{
    A.bed.chunk(A.ambient_state.load(), bed_on);
    const uint32_t q = A.engine_state.load();
    A.revs += (int32_t(q >> 24) - A.revs) / 4;
    A.whine += (int32_t(q >> 8 & 0xFF) - A.whine) / 3;
    const int32_t load = int32_t(q >> 16 & 0xFF), slip = int32_t(q & 0xFF);
    const uint32_t e_step = uint32_t(70 * 16 + 150 * 16 * A.revs / 255) * 5592u;  // Hz x16 -> phase a sample
    const uint32_t w_step = uint32_t(330 * 16 + 300 * 16 * A.whine / 255) * 5592u;
    const int32_t e_amp = amp * (450 + 300 * load / 255) / 1000, grit = 1500 + 3500 * load / 255 + 9000 * slip / 255;
    const int32_t target = engine_on ? 4096 : 0;
    for (int chunk = 0; chunk < 4; ++chunk) {
        for (int i = 0; i < 128; ++i) {
            int32_t out = 0;
            if (A.gain > 0 || target > 0) {
                A.e_phase += e_step;
                A.w_phase += w_step;
                int32_t x = A.e_phase < 0x50000000u ? 26000 : -11800;
                A.e_lfsr = (A.e_lfsr >> 1) ^ (-(A.e_lfsr & 1u) & 0xB400u);
                x += (A.e_lfsr & 1) ? grit : -grit;
                A.low += (x - A.low) >> 2;
                const int32_t saw = int32_t(A.w_phase >> 16) - 32768, tri = 2 * (saw < 0 ? -saw : saw) - 32768;
                const int32_t e = ((A.low * e_amp) >> 15) + ((tri * A.whine) >> 8) / 2 * e_amp / 32768;
                A.gain += A.gain < target ? 2 : A.gain > target ? -2 : 0;
                out = e * A.gain >> 12;
            }
            if (A.fx) {
                const Note &n = A.fx->notes[A.note];
                if ((A.done & 31) == 0) {
                    const uint32_t hz = n.f0 + uint32_t((int32_t(n.f1) - int32_t(n.f0)) * int32_t(A.done) / int32_t(A.frames));
                    A.step = hz * 89478u;
                }
                A.phase += A.step;
                int32_t v;
                if (n.noise) {
                    A.lfsr = (A.lfsr >> 1) ^ (-(A.lfsr & 1u) & 0xB400u);
                    v = (A.lfsr & 1) ? 22000 : -22000;
                } else {
                    v = A.sine[A.phase >> 24] + A.sine[(A.phase * 3) >> 24] / 3;
                }
                const uint32_t fade = RATE * 4 / 1000, edge = std::min(A.done, A.frames - 1 - A.done);
                const int32_t env = int32_t(std::min<uint32_t>(4096, edge * 4096 / fade)) * int32_t(2 * A.frames - A.done) / int32_t(2 * A.frames);
                out += ((v * (amp * n.level / 100)) >> 15) * env >> 12;
                if (++A.done >= A.frames) {
                    if (++A.note >= A.fx->count) {
                        A.fx = nullptr;
                        if (A.pending >= 0) {
                            const int next = A.pending;
                            A.pending = -1;
                            start_effect(next);
                        }
                    } else {
                        start_note();
                    }
                }
            }
            out += A.bed.sample(amp, bed_on);
            const int32_t a = out < 0 ? -out : out;
            if (a > 20000) {
                const int32_t c = std::min<int32_t>(32000, 20000 + (a - 20000) / 3);
                out = out < 0 ? -c : c;
            }
            A.pcm[2 * i] = A.pcm[2 * i + 1] = int16_t(out);
        }
        if (esp_codec_dev_write(A.speaker, A.pcm, int(sizeof(A.pcm))) != ESP_CODEC_DEV_OK) {
            return false;
        }
    }
    return true;
}

void worker(void *)
{
    for (;;) {
        uint8_t cue;
        if (xQueueReceive(A.queue, &cue, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        if (cue == ENGINE) {
            A.asked.store(false);
        }
        if (!A.amp) {
            continue;
        }
        esp_codec_dev_sample_info_t format = {};
        format.bits_per_sample = 16;
        format.channel = 2;
        format.sample_rate = RATE;
        if (esp_codec_dev_open(A.speaker, &format) != ESP_CODEC_DEV_OK) {
            ESP_LOGW(TAG, "speaker open failed");
            continue;
        }
        esp_codec_dev_set_out_vol(A.speaker, 80);
        A.fx = nullptr, A.pending = -1, A.gain = 0;
        if (cue < RB_SOUND_COUNT) {
            start_effect(cue);
        }
        A.live.store(true);
        bool ok = true;
        int idle = 0;
        while (ok) {
            while (xQueueReceive(A.queue, &cue, 0) == pdTRUE) {
                if (cue == ENGINE) {
                    A.asked.store(false);
                } else if (cue < RB_SOUND_COUNT) {
                    start_effect(cue);
                }
            }
            const bool engine = engine_running(), bed_on = ambient_running();
            idle = engine || bed_on || A.fx || A.gain > 0 || A.bed.gain > 0 ? 0 : idle + 1;
            if (idle > 60) {  // about 0.6 s of quiet: close
                break;
            }
            ok = mix_chunk(A.amp, engine, bed_on);  // paced by the speaker's DMA: about 10 ms a call
        }
        A.live.store(false);
        A.fx = nullptr;
        while (ok && (A.gain > 0 || A.bed.gain > 0)) {
            ok = mix_chunk(A.amp, false, false);
        }
        esp_codec_dev_close(A.speaker);
        if (!ok) {
            ESP_LOGW(TAG, "speaker write failed");
        }
    }
}
}  // namespace

esp_err_t rb_audio_start(int volume)
{
    for (int i = 0; i < 256; ++i) {
        A.sine[i] = int16_t(lroundf(32767 * sinf(float(i) * 6.28318530718f / 256)));
    }
    A.bed.sine = A.sine;
    A.amp = std::min(20000, 6 * 30 * std::clamp(volume, 0, 100));  // Glimdock's level: 30 per volume step, games 6x
    A.speaker = bsp_audio_codec_speaker_init();
    A.queue = A.speaker ? xQueueCreate(8, 1) : nullptr;
    if (!A.queue || xTaskCreatePinnedToCore(worker, "rb_audio", 4096, nullptr, 5, nullptr, 0) != pdPASS) {
        ESP_LOGW(TAG, "speaker unavailable");
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "speaker ready, volume %d", volume);
    return ESP_OK;
}

void rb_audio_effect(rb_sound_t sound)
{
    const uint8_t cue = uint8_t(sound);
    if (A.queue && A.amp && cue < RB_SOUND_COUNT) {
        xQueueSend(A.queue, &cue, 0);
    }
}

void rb_audio_ambient(float wind, float rain, float birds, float crickets)
{
    if (!A.queue || !A.amp) {
        return;
    }
    auto byte = [](float v) {
        return uint32_t(std::clamp(v, 0.f, 1.f) * 255);
    };
    A.ambient_state.store(byte(wind) << 24 | byte(rain) << 16 | byte(birds) << 8 | byte(crickets));
    A.ambient_until.store(esp_timer_get_time() + 300000);
    if (!A.live.load() && !A.asked.exchange(true)) {
        const uint8_t cue = ENGINE;
        if (xQueueSend(A.queue, &cue, 0) != pdTRUE) {
            A.asked.store(false);
        }
    }
}

void rb_audio_engine(float revs, float load, float whine, float slip)
{
    if (!A.queue || !A.amp) {
        return;
    }
    auto byte = [](float v) {
        return uint32_t(std::clamp(v, 0.f, 1.f) * 255);
    };
    A.engine_state.store(byte(revs) << 24 | byte(load) << 16 | byte(whine) << 8 | byte(slip));
    A.engine_until.store(esp_timer_get_time() + 300000);
    if (!A.live.load() && !A.asked.exchange(true)) {
        const uint8_t cue = ENGINE;
        if (xQueueSend(A.queue, &cue, 0) != pdTRUE) {
            A.asked.store(false);
        }
    }
}
