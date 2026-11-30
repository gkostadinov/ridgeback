# app_rb_audio

The speaker (ES8311 at 48 kHz, through the BSP). A worker task (`rb_audio`,
priority 5, core 0) mixes the game's effects over its engine hum: a firing pulse
at 70-220 Hz with its buzz up to about 2 kHz (what a small speaker carries),
grit when the tyres spin, a winch motor's whine; the effects are short tunes of
gliding notes. The sum is softly limited, every voice fades in and out, and the
speaker stays open (silent) for about 0.6 s between sounds rather than opening
for each. The mixer is Glimdock's (glimdock_port/audio_mosaico.cpp).

- **Contract:** `rb_audio_start(volume)` once (Glimdock's sound volume, 0..100);
  `rb_audio_effect()` and `rb_audio_engine()` from any task (queued, never
  blocking). Call `rb_audio_engine()` about every frame while the engine runs;
  the hum fades out about 0.3 s after the last call.
- **Dependencies:** esp-mosaico-bsp (`bsp_audio_codec_speaker_init`), esp_timer.
