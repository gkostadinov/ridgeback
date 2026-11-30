# app_rb_audio

The speaker (ES8311 at 48 kHz, through the BSP), playing the games engine's
mixer (`games_audio.h`, `games::Mixer`). The mixer does the following:

- **Effects:** short tunes of gliding notes and noise, two at once.
- **Engine:** a firing pulse at 70-220 Hz with grit when the tyres spin, and a
  winch motor's whine.
- **Under the tyres:** a crunch for each surface (stones, dirt, mud with its
  sucks, sand, snow, ice, grass) and a slosh in water.
- **Winch:** the ratchet clicks while it reels, and the cable creaks as it
  strains.
- **Sound bed:** wind with gusts, rain, birds and crickets.
- **Music:** sparse plucked phrases on each region's pentatonic scale. Camps
  get a low root and a motif when you arrive; nights are slower and lower.

A worker task (`rb_audio`, priority 5, core 0) owns the mixer. The game's calls
pack their levels into atomics and return at once. The worker:

- hands the mixer the current state every 256 samples (about 5 ms);
- writes the output as stereo;
- keeps the speaker open while anything sounds, and closes it after about
  0.6 s of quiet.

The mixer's sample loop runs from internal RAM (`app_rb_play/linker.lf`) and
costs a few percent of a core.

- **Contract:**
  - Call `rb_audio_start(volume)` once, with Glimdock's sound volume (0..100).
    Call it before the radios and the panel start: its DMA and task need
    internal RAM, which Bluetooth, Wi-Fi and the internal frame take a lot of.
  - `rb_audio_effect()` can be called from any task. It queues the sound and
    never blocks.
  - Call `rb_audio_engine()`, `rb_audio_ambient()` and `rb_audio_world()`
    about every frame while their sounds should play. Each layer fades out
    about 0.3 s after its last call.
- **Dependencies:** games_engine (the mixer), esp-mosaico-bsp
  (`bsp_audio_codec_speaker_init`), esp_timer.
