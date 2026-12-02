# app_rb_play

The game on the board. One task (`rb_game`, priority 3, core 1, PSRAM stack)
owns Ridgeback (app_rb_engine), the HUD layer's back buffer and the controls.

- **Screens:** the title (the game drives itself behind it to its own music:
  every region's tunes in turn, round their keys; a ribbon that says what the
  game is to a new driver and is otherwise a message board, a line every six
  seconds: the achievement nearest, the next truck or pass, where the expedition
  was left (notes the game keeps at the save's end), and a tip; the driver and
  how far their expedition is, Play or Continue, Settings), its two cards (the drivers: four,
  each with an expedition of their own, a tap picks who drives; the settings:
  the Tilt, Flip, Sound and Pedals switches and the volume), a getting-ready count (the tilt levels to the board as
  held), play (the HUD: score, meters, status line, messages, the game's four
  buttons, pause) with the game's menu cards, and pause. The pieces near the
  panel's rounded corners (the gauges, pause, the card's corners, the buttons'
  width) are laid out at start for Glimdock's corner radius (NVS
  `mshell/radius`, 80 px unless changed), clear of the curve.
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
- **Controls:** as Glimdock's Games app. Tilt steers and drives (levelled at
  the count), a drag turns the view; with Tilt off, the left thumb steers and the
  right drives, a drag along the top band turns the view and a tap there is the
  action. A quick tap anywhere also reports its spot (the game opens its map
  from a tap on the minimap). HUD buttons and menu rows take taps.
- **Saves:** never written here (a flash write needs an internal stack):
  `want_save` and `want_prefs` hand copies to the caller (app_main writes them,
  in Glimdock's NVS keys so progress carries over).
- **Dependencies:** app_rb_engine, app_rb_display, app_rb_hud, app_rb_input.
