# app_rb_play

The game on the board. One task (`rb_game`, priority 3, core 1, PSRAM stack)
owns Ridgeback (game_ridgeback, on games_engine), the HUD layer's back buffer
and the controls.

- **Screens:** the title (the game drives itself behind it to its own music:
  every region's tunes in turn, round their keys; a ribbon that says what the
  game is to a new driver and is otherwise a message board, a line every six
  seconds: first, once, another driver beating this one's time on a trail
  (`ridgeback_beaten`, kept till then in NVS `games/rb_news`), then the achievement nearest, the next truck or pass, where the expedition
  was left (notes the game keeps at the save's end), and a tip; the driver, their
  level and how far their expedition is, Play or Continue, Settings), its cards (the drivers: four,
  each with an expedition of their own, a tap picks who drives, the camera's
  button takes a photo for their badge; the settings: the driving one's own
  controls (Tilt, Flip, Pedals, which thumb steers) and the volume, then More
  settings: Sound, Music, Vibration (off, light, full), Brightness (auto or a
  fixed level), Speed and Room sensors, Vibe Mode (tapped twice: back to the
  board's own), the build's version and the battery; a driver's photo: the
  camera's view in a disc, Turn and Mirror to set it upright, Take, Remove; a new driver's
  first Play: their level, Easy, Normal or Hard, a line each on what it means), a getting-ready count (the tilt levels to the board as
  held), play (the HUD: score, meters, status line, messages, the game's four
  buttons, pause) with the game's menu cards, and pause (under its band the
  expedition's nearest goal, in the game's words: `ridgeback_goal`). The pieces near the
  panel's rounded corners (the gauges, pause, the card's corners, the buttons'
  width) are laid out at start for Glimdock's corner radius (NVS
  `mshell/radius`, 80 px unless changed), clear of the curve.
- **The room (the Interaction module's sensors, Room sensors on):** the
  panel's brightness is Glimdock's (NVS `mshell/bright`), lowered by the room's
  light on a log scale (35% of it in the dark, all of it in a lit room), in
  steps of 5% at most every 0.3 s and only once a change is worth one. The
  title or the pause card left alone for three minutes sleeps: the frame goes
  black, the land stops, the sound fades, the panel dims to a fifth and the
  loop looks ten times a second for a touch, a button, a stick or (sensors on)
  the motion sensor; the touch that wakes it does nothing more. Driving never
  sleeps.
- **The board's heat:** the chip's own thermometer is read every two seconds.
  At 70 C the game eases off to 20 frames a second, at 73 C to 15, each step
  going back once the chip is 4 C under it; the cores rest for the rest of each
  frame, so the board settles instead of climbing on. The pause card says so,
  and the log line every ten seconds gives the chip's temperature and the step.
  `debug 90 N` (the dev RPC) adds N degrees to the reading, to try it.
  `debug 91` plays the speaker's sweep (60 Hz to 2 kHz, app_rb_audio's).
  The game's `debug 92 N` sets the fuel to N tenths of a litre (3: the engine
  misses; 0: it stalls; more again: the starter), `debug 93 N` the truck's
  condition in percent (0: wrecked), and `debug 94 N` drops the truck from N
  tenths of a metre where it stands: a landing to feel, the motor as hard as
  the fall (`Hud::thud`).
- **Debug ops:** the dev RPC's (`debug N A`) are taken as each frame begins, in
  any mode, one at a time: one sent while another waits is refused with an
  error, and each taken is answered by its log line (`debug N ...`). The app's
  own (50, 51, 90, 91) act in any mode; the game's (`Game::debug`, 92 to 94
  and the rest) only while driving, else `debug N A: not taken: drive first`.
  After `debug 51`, wait for `test mode N off` before the next `debug 50`: one
  sent while a test ends is answered `not taken` (the reload turns test mode
  off, so the ops after it would be the driver's).
- **The log:** the game's lines (and the speaker's) wait in main.c and go out
  from app_main's task, so none holds a frame on the console (UART0 at
  115,200 baud: the line every ten seconds, about 450 bytes, takes 40 ms to
  send). They read as ever (`rb_play: game: N fps, chip N C, ...`,
  `rb_audio: mix: worst ...`), with the time they were said.
- **The battery:** its charge (the gauge's) on the title and the pause card.
  At 15% they say it is low; at 5% while playing, the game is saved and
  paused (once, until it charges).
- **The camera (app_rb_camera):** open only while one of its cards is up: the
  title's photo card, or the paint shop's scan (the game asks with
  `Hud::scan`; the card shows the camera's view with a ring in its middle, the
  colour there beside the button that sends it to `scanned()`; Cancel sends
  -1). Under a camera card the scene isn't drawn: the frame is dark with the
  view in a disc the HUD layer leaves clear. A badge photo is the view's
  middle, 3 x 3 pixels to one (40 x 40), handed to `want_photo`.
- **The Interaction module's lights:** its four spare LEDs, a strip up its
  side, show the engine's revs as a bar (green to red at the top), a rollover
  coming as a red pulse over all four (quicker the nearer: the game's `tip`),
  low fuel as the bottom one blinking orange, and for a moment a gold sweep up
  the strip at a flag or a find (two at a trail run), a red flash at a knock,
  blue at a splash, white at lightning. Dimmer by night; dark off the road.
  The LEDs under its keys: the brake red, white once the truck backs up; the
  throttle amber, flickering red while the tyres spin, dull red with the
  engine dead or out of fuel.
- **Haptics:** each of the game's moments its own pattern (a knock, a hard
  landing, the winch's clunk, a splash, thunder, a find, a trail run, a
  warning, a tick for a pickup or a tapped switch or row), and on the road a
  rumble: rough ground (the game's `jolt`), tyres spinning, the winch
  straining, and pulses with the lights' red as a rollover comes.
- **Controls:** as Glimdock's Games app, each driver's own. Tilt steers and
  drives (levelled at the count), a drag turns the view; with Tilt off, one
  thumb steers and the other drives (the left steers unless Settings says the
  right), a drag along the top band turns the view and a tap there is the
  action. A quick tap anywhere also reports its spot (the game opens its map
  from a tap on the minimap). HUD buttons and menu rows take taps. The AI key
  pauses and resumes. The Joystick module (either slot), once it has learned
  its stick (a card says how: circle it, then let it go), steers and drives
  (in the tilt's place; with two thumbs, while it is pushed); its keys 1 to 4
  press the HUD's buttons and B is the tap.
- **Set down:** with Tilt on, a board left still mid-drive (2.5 s, gravity
  and the gyro unmoved, no touch, button or stick) pauses when the tilt asks
  for pedal or the truck has stopped (with a card or the map up, after a
  minute). Resume then waits for the board lifted, or plays it as it lies
  when asked again. While playing, the log gives the stillness numbers every
  3 s.
- **Saves:** never written here (a flash write needs an internal stack):
  `want_save`, `want_prefs` and `want_photo` hand copies to the caller
  (app_main writes them, in Glimdock's NVS keys so progress carries over; the
  photos in `games/rb_photo1..4`). A save another build wrote is copied aside
  (`want_copy`) before this build first writes over it. A copy aside and a
  driver's first photo are written only with room to spare in the shared NVS
  (after either, the trail board's and a save's rewrites at their caps), so
  the saves keep theirs. A save, last expedition, copy or the settings that
  don't go through are tried again with the next save, and the pause card
  says so (the log, for the settings, once until they are written). A photo
  too, said for its driver only (the title's ribbon while they are chosen,
  their photo card, the pause card while they drive). The log says a copy or
  a photo refused for room, or a photo that doesn't go through, the first
  time, then again only once more room is free than it said.
  The saves go ahead while a copy waits: until it is kept, it is only in RAM.
  Leaving for Vibe Mode tries each that waits once more first, the trail
  board too. None of it waits for the network at switch-on: app_main writes
  what is asked as it comes, and Vibe Mode leaves at once.
- **Test mode:** `debug 50` (in any mode) keeps the driver's game as it
  stands (their expedition while it is up: driving, counting in or paused; on
  the title, whose land isn't theirs, their save as it was last kept), then
  nothing at all is written: main.c's `want_` callbacks drop what is
  asked for (never queued, nor tried again later; each kind said once in the
  log), what was asked for before still goes through, the controllers' bonds
  are held (`rb_pad_keep_bonds`) and Vibe Mode doesn't leave (it writes the
  board's boot intent). The title's ribbon and the pause card say "Test mode:
  nothing is saved"; the game's own debug ops then work on a copy that is
  thrown away. `debug 51` ends it: app_main reads the saves, the last
  expeditions, the photos, the trail board and the settings again
  (`want_reload`, after the writes asked for before the test; one of those
  that didn't go through is given as it waits, and still tried again with the
  next save) and the game takes them in place of all the tests changed, made
  anew: an expedition up (or Play pressed) goes on from the driver's save as
  Play has it (a land made: seconds; on the pause card, it comes back on the
  pause card, and Resume goes on as ever), the title (or leaving for it) is the
  title; then writes go on. A restart ends it too. ESP-Iris's own
  writes (the install accepted 1.5 s after the network is first found up,
  21.5 s after the game starts at most, or at once when the player leaves
  for Vibe Mode; its crash-loop count; the installer's calls) aren't the
  game's and go on.
- **Dependencies:** game_ridgeback, games_engine, app_rb_display, app_rb_hud,
  app_rb_input, app_rb_audio, app_rb_pad, app_rb_camera; esp-mosaico-bsp,
  esp_driver_tsens, esp_driver_i2c, esp_app_format, esp_timer, nvs_flash,
  log.
