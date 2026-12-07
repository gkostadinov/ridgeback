// SPDX-License-Identifier: Apache-2.0
// The speaker (ES8311, 48 kHz): the engine's mixer (games_audio.h) on a worker
// task: the game's effects over its engine, the ground under the tyres, the
// winch, the world's sound bed and a sparse music. Calls from any task return
// at once. See README.md.
#pragma once

#include <stdbool.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

// The game's effects (games::EV_* order, as games_audio.h's games::Sound).
typedef enum {
    RB_SOUND_PICKUP, RB_SOUND_HIT, RB_SOUND_LEVEL, RB_SOUND_OVER, RB_SOUND_POWER, RB_SOUND_WARN, RB_SOUND_START, RB_SOUND_SPLASH,
    RB_SOUND_CLUNK, RB_SOUND_THUD, RB_SOUND_DISCOVER, RB_SOUND_FANFARE, RB_SOUND_SHIMMER, RB_SOUND_THUNDER,  // (games::Sound order)
    RB_SOUND_RUMBLE,  // thunder far off
    RB_SOUND_STAR,    // a falling star
    RB_SOUND_RADIO,   // a radio call
    RB_SOUND_WRECK,   // the truck wrecked: a clank
    RB_SOUND_CRANK,   // the starter (a running engine held till it ends, then it catches)
    RB_SOUND_AHEAD,   // a run's flag ahead of the ghost
    RB_SOUND_BEHIND,  // behind it
    RB_SOUND_COUNT
} rb_sound_t;

// volume 0..100 (main.c gives the game's own once set on its title, else Glimdock's; 0 is silent).
esp_err_t rb_audio_start(int volume);
// A new volume (0..100) while it plays (the title's and the pause card's volume row).
void rb_audio_volume(int volume);
// An effect: two at once; a weightier one cuts a lighter one short, a lighter one waits (games_audio.cpp's RANK).
void rb_audio_effect(rb_sound_t sound);
// The engine's revs, load, a winch's whine, the tyres' slip and its missed firings (miss: the
// fuel all but gone, a cough as it stalls), 0..1: call about every frame while it runs (revs
// under the idle's 0.14 as it stalls); the hum fades out ~0.3 s after the last call.
void rb_audio_engine(float revs, float load, float whine, float slip, int kind, float miss);
// The world's sound bed (wind, rain, birds, crickets, 0..1; birds: the day's small life) and whose it is (land: 0 the
// woods, 1 the desert: its insects and a hawk far off; 2 the snow: snow sifting, a creak; games::AudioState::land), a
// falls roaring (0..1, by how near it is): about every frame while it plays; it fades out soon after the last call.
void rb_audio_ambient(float wind, float rain, float birds, float crickets, int land, float falls);
// An animal heard (games::Call, the first seven and the rarer animals' from CALL_ELK: its call, or one bolting) as near
// as level says (0..1: 1 within 18 m, ~0.18 at 100 m), on a voice of its own under the effects. Never blocks.
void rb_audio_call(int call, float level);
// Round the truck, about every frame while it plays (it fades soon after the last call): the tyres
// rolling (crunch) on ground (games::AudioState::ground), water at the wheels, a winch reeling and its
// cable's strain (0..1 each); the music's mood (0 none, 1 open land, 2 camp, 3 night; games::AudioState::music)
// and key (0..3); a run's pulse (0 none, else its pace: 0.01 slow .. 1 fast).
void rb_audio_world(float crunch, int ground, float wade, float reel, float strain, int music, int key, float pulse);
// The tyres' air (0..1 each, held ~0.3 s like the others): let out (a hiss), pumped in (the compressor).
void rb_audio_tyres(float hiss, float pump);
// The music on or off (on until told): off, the moods' tunes (the title's too) and a run's pulse go quiet, notes
// ringing dying away; the effects, the engine, the land and the tyres play on. Any time, before rb_audio_start() too.
void rb_audio_music(bool on);
// A test of the speaker's low end: a sine sweep from 60 Hz to 2 kHz over 16 s (by octaves, each logged as it starts),
// at the volume's level, everything else held meanwhile. Again while it plays: stopped.
void rb_audio_sweep(void);

#ifdef __cplusplus
}
#endif
