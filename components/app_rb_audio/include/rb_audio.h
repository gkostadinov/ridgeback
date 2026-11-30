// SPDX-License-Identifier: Apache-2.0
// The speaker (ES8311, 48 kHz): the game's effects mixed over its engine hum,
// on a worker task. Calls from any task return at once. See README.md.
#pragma once

#include <stdbool.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

// The game's effects (games::EV_* order as Glimdock's games_sound_t).
typedef enum { RB_SOUND_PICKUP, RB_SOUND_HIT, RB_SOUND_LEVEL, RB_SOUND_OVER, RB_SOUND_POWER, RB_SOUND_WARN, RB_SOUND_START, RB_SOUND_SPLASH, RB_SOUND_COUNT } rb_sound_t;

// volume 0..100 (Glimdock's sound volume; 0 is silent).
esp_err_t rb_audio_start(int volume);
void rb_audio_effect(rb_sound_t sound);
// The engine's revs, load, a winch's whine and the tyres' slip, 0..1: call about
// every frame while it runs; the hum fades out ~0.3 s after the last call.
void rb_audio_engine(float revs, float load, float whine, float slip);
// The world's sound bed (wind, rain, birds, crickets, 0..1): about every frame
// while it plays; it fades out soon after the last call.
void rb_audio_ambient(float wind, float rain, float birds, float crickets);

#ifdef __cplusplus
}
#endif
