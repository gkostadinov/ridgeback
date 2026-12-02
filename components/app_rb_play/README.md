# app_rb_play

The game on the board. One task (`rb_game`, priority 3, core 1, PSRAM stack)
owns Ridgeback (app_rb_engine), the HUD layer's back buffer and the controls.

- **Screens:** the title (the game drives itself behind it; Tilt, Flip and
  Sound switches; Play), a getting-ready count (the tilt levels to the board as
  held), play (the HUD: score, meters, status line, messages, the game's four
  buttons, pause) with the game's menu cards, and pause. The pieces near the
  panel's rounded corners (the gauges, pause, the card's corners, the buttons'
  width) are laid out at start for Glimdock's corner radius (NVS
  `mshell/radius`, 80 px unless changed), clear of the curve.
- **Controls:** as Glimdock's Games app. Tilt steers and drives (levelled at
  the count), a drag turns the view; with Tilt off, the left thumb steers and the
  right drives, a drag along the top band turns the view and a tap there is the
  action. A quick tap anywhere also reports its spot (the game opens its map
  from a tap on the minimap). HUD buttons and menu rows take taps.
- **Saves:** never written here (a flash write needs an internal stack):
  `want_save` and `want_prefs` hand copies to the caller (app_main writes them,
  in Glimdock's NVS keys so progress carries over).
- **Dependencies:** app_rb_engine, app_rb_display, app_rb_hud, app_rb_input.
