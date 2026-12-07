// SPDX-License-Identifier: Apache-2.0
// See rb_audio.h. The engine's mixer (games_audio.h) on a worker task: the
// game's calls pack their levels into atomics and return; the worker opens the
// speaker when something is to be heard, hands the mixer the state every block
// (128 samples, about 2.7 ms), writes its samples out as stereo, and closes
// the speaker after about 0.6 s of quiet.
#include "rb_audio.h"

#include <algorithm>
#include <atomic>
#include <cmath>

#include "bsp/esp_mosaico.h"
#include "esp_codec_dev.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "games_audio.h"

namespace {
const char *TAG = "rb_audio";
constexpr int RATE = 48000, BLOCK = 128;  // (2.7 ms a block: short bursts over the panel's sender, which runs below it)
constexpr uint8_t WAKE = 0x60, SWEEP = 0x61;  // queue items: something started, the speaker's sweep (else an effect's index)
constexpr uint8_t CALL = 0x80;  // (and an animal heard: this, its call << 3, its level 1..7)
static_assert(games::CALL_COUNT <= 16, "a game's calls in four bits");
constexpr float SWEEP_LOW = 60, SWEEP_HIGH = 2000, SWEEP_S = 16;
static_assert(int(RB_SOUND_COUNT) == int(games::SND_COUNT), "rb_sound_t is games::Sound");

uint32_t byte(float v)
{
    return uint32_t(std::clamp(v, 0.f, 1.f) * 255);
}

struct {
    esp_codec_dev_handle_t speaker = nullptr;
    QueueHandle_t queue = nullptr;
    int amp = 0;  // the effects' peak, from the volume
    std::atomic<uint32_t> engine{0}, ambient{0}, world{0}, music{0}, tyres{0};  // levels packed a byte each
    std::atomic<uint16_t> engine_kind{0};  // (its voice and tier, the low byte; its missed firings, the high one)
    std::atomic<uint8_t> land{0};          // (whose bed)
    std::atomic<uint8_t> falls{0};         // (a falls' roar in it)
    std::atomic<int64_t> engine_until{0}, ambient_until{0}, world_until{0}, tyres_until{0};
    std::atomic<bool> live{false}, asked{false};
    std::atomic<bool> music_on{true};  // (the music's switch)
    // the worker's
    games::Mixer mixer;
    int16_t mono[BLOCK];
    int16_t pcm[BLOCK * 2];
    int sweep_at = -1;  // the sweep: samples into it (-1: none), its phase (of a turn) and the octave last logged
    float sweep_phase = 0;
    int sweep_octave = -1;
} A;

// The speaker's sweep, a block of it: the pitch rising evenly by octaves (exponentially), faded in and out over 50 ms.
void sweep_block(int16_t *out)
{
    const int total = int(SWEEP_S * RATE);
    const float t = float(A.sweep_at) / float(total), hz = SWEEP_LOW * powf(SWEEP_HIGH / SWEEP_LOW, t);
    const int octave = int(log2f(hz / SWEEP_LOW));
    if (octave != A.sweep_octave) {
        A.sweep_octave = octave;
        ESP_LOGI(TAG, "sweep: %d Hz", int(SWEEP_LOW) << octave);
    }
    const float step = hz / RATE, peak = float(A.amp) * 0.7f;
    for (int i = 0; i < BLOCK; ++i, ++A.sweep_at) {
        const float edge = float(std::min(A.sweep_at, total - A.sweep_at)) / (0.05f * RATE);
        out[i] = int16_t(peak * std::min(1.f, std::max(0.f, edge)) * sinf(6.2831853f * A.sweep_phase));
        A.sweep_phase += step;
        A.sweep_phase -= floorf(A.sweep_phase);
    }
    if (A.sweep_at >= total) {
        A.sweep_at = -1;
        ESP_LOGI(TAG, "sweep: done");
    }
}

void cue(uint8_t c)
{
    if (c == WAKE) {
        A.asked.store(false);
    } else if (c == SWEEP) {
        A.sweep_at = A.sweep_at >= 0 ? -1 : 0, A.sweep_phase = 0, A.sweep_octave = -1;  // (again while it plays: stopped)
    } else if (c & CALL) {
        A.mixer.call(games::Call(c >> 3 & 15), (c & 7) * 36);
    } else if (c < games::SND_COUNT) {
        A.mixer.play(games::Sound(c));
    }
}

void wake()
{
    if (!A.live.load() && !A.asked.exchange(true)) {
        const uint8_t cue = WAKE;
        if (xQueueSend(A.queue, &cue, 0) != pdTRUE) {
            A.asked.store(false);
        }
    }
}

// What plays now, from what the game last said (each layer lapses ~0.3 s after its last call).
games::AudioState state()
{
    const int64_t now = esp_timer_get_time();
    games::AudioState s;
    auto f = [](uint32_t q, int at) {
        return float(q >> at & 0xFF) / 255.f;
    };
    if (now < A.engine_until.load()) {
        const uint32_t q = A.engine.load();
        const uint16_t k = A.engine_kind.load();
        s.engine = true, s.revs = f(q, 24), s.load = f(q, 16), s.whine = f(q, 8), s.slip = f(q, 0), s.engine_kind = k & 7, s.engine_tier = k >> 3 & 3, s.miss = f(k, 8);
    }
    if (now < A.ambient_until.load()) {
        const uint32_t q = A.ambient.load();
        s.bed = true, s.wind = f(q, 24), s.rain = f(q, 16), s.birds = f(q, 8), s.crickets = f(q, 0), s.land = A.land.load();
        s.falls = f(A.falls.load(), 0);
    }
    if (now < A.tyres_until.load()) {
        const uint32_t q = A.tyres.load();
        s.hiss = f(q, 8), s.pump = f(q, 0);
    }
    if (now < A.world_until.load()) {
        const uint32_t q = A.world.load(), m = A.music.load();
        s.crunch = f(q, 24), s.wade = f(q, 16), s.reel = f(q, 8), s.strain = f(q, 0);
        s.ground = uint8_t(m >> 16 & 0xFF), s.music = uint8_t(m >> 8 & 0xFF), s.key = uint8_t(m & 0xFF), s.pulse = f(m, 24);
    }
    if (!A.music_on.load()) {  // (the music off: its tunes and a run's pulse; the rest plays on)
        s.music = 0, s.pulse = 0;
    }
    return s;
}

void worker(void *)
{
    for (;;) {
        uint8_t c;
        if (xQueueReceive(A.queue, &c, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        if (c == WAKE) {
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
        if (c != WAKE) {
            cue(c);
        }
        A.live.store(true);
        bool ok = true;
        int idle = 0;
        int64_t worst = 0, log_at = esp_timer_get_time() + 60000000;  // (the mix's longest, a minute at a time: what the panel's sender waits)
        while (ok) {
            while (xQueueReceive(A.queue, &c, 0) == pdTRUE) {
                cue(c);
            }
            A.mixer.set(state());
            idle = A.mixer.busy() || A.sweep_at >= 0 ? 0 : idle + 1;
            if (idle > int(RATE * 0.6f) / BLOCK) {  // about 0.6 s of quiet: close
                break;
            }
            if (A.sweep_at >= 0) {  // (the speaker's test: the mixer waits)
                sweep_block(A.mono);
                for (int i = 0; i < BLOCK; ++i) {
                    A.pcm[2 * i] = A.pcm[2 * i + 1] = A.mono[i];
                }
                ok = esp_codec_dev_write(A.speaker, A.pcm, int(sizeof(A.pcm))) == ESP_CODEC_DEV_OK;
                continue;
            }
            const int64_t t0 = esp_timer_get_time();
            A.mixer.mix(A.mono, BLOCK);
            for (int i = 0; i < BLOCK; ++i) {
                A.pcm[2 * i] = A.pcm[2 * i + 1] = A.mono[i];
            }
            const int64_t t1 = esp_timer_get_time();
            worst = std::max(worst, t1 - t0);
            if (t1 >= log_at) {  // (app_main prints it, never this task: main.c)
                ESP_LOGI(TAG, "mix: worst %d us a block of %d", int(worst), BLOCK);
                worst = 0, log_at = t1 + 60000000;
            }
            ok = esp_codec_dev_write(A.speaker, A.pcm, int(sizeof(A.pcm))) == ESP_CODEC_DEV_OK;  // paced by the speaker's DMA
        }
        A.live.store(false);
        esp_codec_dev_close(A.speaker);
        if (!ok) {
            ESP_LOGW(TAG, "speaker write failed");
        }
    }
}

// The level for a volume, in even steps of loudness: 1.5 dB a tenth from 30 (Glimdock's usual, as loud as it always
// was) to full, 4.8 dB a tenth below it, down to a quiet tenth (as quiet as it always was); 0 silent.
int amp_of(int volume)
{
    volume = std::clamp(volume, 0, 100);
    if (volume == 0) {
        return 0;
    }
    const float at30 = 18000.f * powf(10.f, -0.75f * 0.7f);  // (about 5370)
    return volume >= 30 ? int(18000.f * powf(10.f, -0.75f * (1 - float(volume) / 100)))
           : int(at30 * powf(1800.f / at30, float(30 - volume) / 20));
}
}  // namespace

esp_err_t rb_audio_start(int volume)
{
    if (A.queue) {
        return ESP_OK;  // (started already)
    }
    A.amp = amp_of(volume);
    A.mixer.init(A.amp);
    A.speaker = bsp_audio_codec_speaker_init();
    A.queue = A.speaker ? xQueueCreate(8, 1) : nullptr;
    // (over the panel's sender, 8, on the same core: a block's mix is short and the DMA holds ~30 ms, but a card over the
    // whole screen makes every sender chunk a blend, long enough to starve a lower task: the engine's note broke up)
    if (!A.queue || xTaskCreatePinnedToCore(worker, "rb_audio", 4096, nullptr, 9, nullptr, 0) != pdPASS) {
        ESP_LOGW(TAG, "speaker unavailable");
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "speaker ready, volume %d", volume);
    return ESP_OK;
}

void rb_audio_volume(int volume)
{
    A.amp = amp_of(volume);
    A.mixer.set_level(A.amp);  // (a plain int the worker reads each block)
}

void rb_audio_effect(rb_sound_t sound)
{
    const uint8_t cue = uint8_t(sound);
    if (A.queue && A.amp && cue < games::SND_COUNT) {
        xQueueSend(A.queue, &cue, 0);
    }
}

void rb_audio_call(int call, float level)
{
    const uint32_t l = uint32_t(std::clamp(level, 0.f, 1.f) * 7 + 0.5f);
    const uint8_t cue = uint8_t(CALL | uint32_t(call & 15) << 3 | l);
    const bool game = (call >= 0 && call <= games::CALL_PATTER) || (call >= games::CALL_ELK && call < games::CALL_COUNT);  // (not the bed's own)
    if (A.queue && A.amp && l > 0 && game) {
        xQueueSend(A.queue, &cue, 0);
    }
}

void rb_audio_music(bool on)
{
    A.music_on.store(on);  // (before the start too: the switch's setting from the first frame)
}

void rb_audio_sweep(void)
{
    const uint8_t c = SWEEP;
    if (A.queue && A.amp) {
        xQueueSend(A.queue, &c, 0);
    }
}

void rb_audio_engine(float revs, float load, float whine, float slip, int kind, float miss)
{
    A.engine_kind.store(uint16_t(byte(miss) << 8 | uint32_t(std::clamp(kind & 7, 0, 5) | (kind & 0x18))));  // (its voice, the garage's engine tier << 3)
    if (!A.queue || !A.amp) {
        return;
    }
    A.engine.store(byte(revs) << 24 | byte(load) << 16 | byte(whine) << 8 | byte(slip));
    A.engine_until.store(esp_timer_get_time() + 300000);
    wake();
}

void rb_audio_ambient(float wind, float rain, float birds, float crickets, int land, float falls)
{
    if (!A.queue || !A.amp) {
        return;
    }
    A.land.store(uint8_t(std::clamp(land, 0, 2)));
    A.falls.store(uint8_t(byte(falls)));
    A.ambient.store(byte(wind) << 24 | byte(rain) << 16 | byte(birds) << 8 | byte(crickets));
    A.ambient_until.store(esp_timer_get_time() + 300000);
    wake();
}

void rb_audio_tyres(float hiss, float pump)
{
    if (!A.queue || !A.amp) {
        return;
    }
    A.tyres.store(byte(hiss) << 8 | byte(pump));
    A.tyres_until.store(esp_timer_get_time() + 300000);
    wake();
}

void rb_audio_world(float crunch, int ground, float wade, float reel, float strain, int music, int key, float pulse)
{
    if (!A.queue || !A.amp) {
        return;
    }
    A.world.store(byte(crunch) << 24 | byte(wade) << 16 | byte(reel) << 8 | byte(strain));
    const uint32_t beat = pulse > 0 ? std::max<uint32_t>(1, byte(pulse)) : 0;  // (a run's pulse: never 0 while one is on)
    A.music.store(beat << 24 | uint32_t(ground & 0xFF) << 16 | uint32_t(music & 0xFF) << 8 | uint32_t(key & 0xFF));
    A.world_until.store(esp_timer_get_time() + 300000);
    wake();
}
