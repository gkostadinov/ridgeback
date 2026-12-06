# app_rb_audio

The speaker (ES8311 at 48 kHz, through the BSP), playing the games engine's
mixer (`games_audio.h`, `games::Mixer`). The mixer does the following:

- **Effects:** short tunes of gliding notes and noise, two at once. Each has a
  weight (`RANK` in `games_audio.cpp`: the run over, a knock, a big step, a
  landing first; chimes last). A weightier one cuts a lighter one short (a
  4 ms fade). A lighter one never takes the turn of a weightier one waiting,
  and one left waiting over 0.6 s is dropped. The low ones (a landing, a
  knock) start with a mid-range hit and ring through their 2nd to 4th
  harmonics, as the mud's suck does: the small speaker gives back little under
  300 Hz, and the ear hears the low note in its harmonics. Thunder near by
  cracks, then rolls; far off (`RB_SOUND_RUMBLE`) it only rumbles, low and
  dull. A falling star whistles down to a far thump; a radio call opens with
  a squelch and a two-tone beep.
- **Engine:** a firing pulse at 70-220 Hz with grit when the tyres spin, and a
  winch motor's whine. Its firings miss as the fuel all but runs out (the
  `miss` of `rb_audio_engine()`); stalling, its revs fall under the idle
  (under 0.14) and it coughs. The starter (`RB_SOUND_CRANK`, played on a
  fresh start and when the engine can run again) holds a running engine
  silent while it turns; then the engine catches, its revs flaring a moment.
  Wrecked, it dies with a clank (`RB_SOUND_WRECK`).
- **Under the tyres:** a crunch for each surface (stones, dirt, mud with its
  sucks, snow, ice, grass; sand a soft shush that swells as the wheels spin)
  and a slosh in water. The tyres' air let out is a high hiss.
- **Winch:** the ratchet clacks while it reels (~6 ms a click), and the
  cable creaks as it strains, higher than the motor's whine and over it (the
  whine sits back a little as the cable strains).
- **Sound bed:** wind with gusts, rain falling in separate drops (a light
  hiss under them only in a downpour), birds and crickets, and a falls'
  roar as near as it is (the `falls` of `rb_audio_ambient()`). Each land its own
  (the `land` of `rb_audio_ambient()`): the woods' birds by day; the
  desert's dry insects by day (a buzz swelling and dying away) and a hawk far
  off now and then; the snow's cold wind, sifting snow in its gusts and
  whistling thin, a tree creaking now and then.
- **Animals:** `rb_audio_call()` plays an animal heard (a red deer's bark, a
  fox's yelps, a boar's grunts, a coyote's yips and howl, a goat's bleat; the
  rarer ones: an elk's bugle, a lynx's yowl, a tortoise's shell knocking on
  stone) or one bolting (a snort and its hooves galloping off; a small one's
  quick feet; a tortoise's hiss as it draws into its shell), as loud as it is
  near (in seven steps): one 100 m off about a seventh as loud as one near by.
  They have a voice of their own under the effects (never in an effect's
  way), one at a time, a nearer one taking it from a farther one. The rarer
  ones' notes are in `games_calls.cpp`, out of the internal RAM that
  `games_audio.cpp` is mapped to.
- **Music:** sparse plucked phrases on each region's pentatonic scale. Camps
  get a low root and a motif when you arrive; nights are slower and lower.
  Entering a new region, the music swells with its motif. On a trail run (the
  `pulse` of `rb_audio_world()`), a soft bass pulse beats under it, an octave
  under the key's root and heard through its harmonics: 66 a minute stopped,
  up to 144 at the truck's top speed. A flag passed ahead of the ghost raced
  chimes rising (`RB_SOUND_AHEAD`), one behind it falling
  (`RB_SOUND_BEHIND`), in the music's key. `rb_audio_music(false)` turns
  the music off, the title's and the run's pulse with it; everything else
  plays on.

A worker task (`rb_audio`, priority 9, core 0) owns the mixer: over the panel's
sender (`rb_send`, 8, on the same core), whose blends under a card over the
whole screen are long enough to starve a lower task (the engine's note broke
up). A block's mix is short and the DMA holds about 30 ms. The game's calls
pack their levels into atomics and return at once. The worker:

- hands the mixer the current state every 128 samples (about 2.7 ms);
- writes the output as stereo;
- keeps the speaker open while anything sounds, and closes it after about
  0.6 s of quiet.

The mixer's sample loop runs from internal RAM (`app_rb_play/linker.lf`) and
costs a few percent of a core.

- **Contract:**
  - Call `rb_audio_start(volume)` once, with the volume to start at (0..100;
    main.c gives the game's own once set, else Glimdock's sound volume). Call
    it before the radios and the panel start: its DMA and task need internal
    RAM, which Bluetooth, Wi-Fi and the internal frame take a lot of.
  - `rb_audio_volume()` sets a new volume (0..100) while it plays, from the
    next block on.
  - `rb_audio_effect()` can be called from any task. It queues the sound and
    never blocks.
  - Call `rb_audio_engine()`, `rb_audio_ambient()` and `rb_audio_world()`
    about every frame while their sounds should play. Each layer fades out
    about 0.3 s after its last call.
  - `rb_audio_music()` is a switch: the music is on until it is called. It
    can be called at any time, before `rb_audio_start()` too.
- **The speaker's sweep:** `rb_audio_sweep()` (the app's `debug 91`) plays a
  sine from 60 Hz to 2 kHz over 16 s, rising evenly by octaves (each logged as
  it starts), with the mixer held meanwhile: to hear where the speaker's low
  end gives out.
- **Dependencies:** games_engine (the mixer), esp-mosaico-bsp
  (`bsp_audio_codec_speaker_init`), esp_timer.
