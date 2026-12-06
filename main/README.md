# main

Ridgeback's composition root (`main.c`). `app_main()` starts everything in
order, then stays as the task that writes flash: a flash write freezes the
caches, so it needs app_main's internal stack, never the game task's PSRAM
one. The game asks for its writes through callbacks, and app_main makes them.
It also prints the game's and the speaker's log lines. It exports no headers.

- **Start-up:** ESP-Iris's boot probe, NVS (never erased: it holds Glimdock's
  settings and the saved games; an error is logged and the game goes on
  without them), then ESP-Iris's install and recovery support, so Recovery
  stays reachable whatever fails after. Then the speaker first (its DMA and
  task need internal RAM, which the radios and the panel take a lot of; at
  the game's own volume once set, else Glimdock's), the network
  (`app_rb_net`), Bluetooth (`app_rb_pad`), the panel (none: Recovery stays,
  nothing more starts), the input and the camera's task; the log gives the
  internal RAM left after the speaker, the network, Bluetooth and the panel.
  Then the saves, the last expeditions, the badge photos, the settings and
  the trail board are read and the game is started (`rb_play_start`).
- **The keys:** NVS namespace `games`, Glimdock's Games app's: the first
  driver's save and best score are its Ridgeback's (game 9: `save9`,
  `best9`) and Tilt, Flip and Sound its own (`tilt`, `flip`, `sound`), so
  they carry over both ways. The rest are the game's own: the other drivers'
  saves (`rb_save2..4`), last expeditions (`rb_last1..4`), copies aside
  (`rb_aside1..4`), badge photos (`rb_photo1..4`), the trail board
  (`rb_board`), the title's news (`rb_news`) and the other settings.
  Glimdock's vibration (`mshell/haptics`) and volume (`display/volume`) are
  only read, until the game's own are set.
- **The healthy mark:** the install is accepted (`esp_iris_mark_healthy()`:
  the installer hears it over ESP-Iris's TCP transport) once the game is
  drawing and the network is up: 1.5 s after it is first found up, 21.5 s
  after the game starts at most, or at once when the player leaves for Vibe
  Mode (a restart first would roll the install back). Nothing waits for it:
  the loop takes the game's asks from the start, looking at the network each
  tenth of a second until then. A write made before it stays if the install
  is rolled back (the board holds one game: Vibe Mode then starts this build
  again, or one installed over it).
- **The game's writes:** the `want_` callbacks (on the game's task) copy what
  is asked, each driver's in a place of its own in PSRAM (the settings and
  the trail board: the latest given), and wake app_main, which writes from a
  copy of its own, in this order: a copy of another build's save, a save set
  aside and a last expedition before the save that would write over them,
  the saves, the settings (each value, then the commit), the photos, the
  trail board. What each came to goes back to the game (`rb_play_written`,
  `rb_play_photo_written`: the pause card says one that didn't go through,
  the title's ribbon a save set aside; a photo, only to its driver). A save,
  a last expedition, a copy, the settings or a photo that didn't go through
  waits and is tried again with the next save.
- **Another build's save:** one this build can't read (a newer build's, or
  damaged) is kept as it is, never written over, until the game asks to set
  it aside (`want_aside`: copied to `rb_asideN` first). An older build's, as
  loaded, is kept aside (`want_copy`) before this build first writes over it:
  never over a copy aside this build can't read, nor again when the same, and
  only with room to spare; until it is kept it is only in RAM, and the save
  goes ahead. A trail board this build can't keep whole is kept as it is.
- **Room to spare:** a copy aside and a driver's first photo are written only
  when the trail board's and a save's rewrites at their caps still fit after
  them (`room_for`), so the saves keep their room on a nearly full NVS. Their
  warnings, and a photo's that doesn't go through, are logged the first time,
  then only with more entries available than when said.
- **The log:** once the game runs, its task's lines and the speaker's
  (`rb_game`, `rb_audio`) are made whole as they are said (their time and
  tag as ever) and copied into a 4 KB ring in PSRAM (`rb_log_ring.h`), and
  app_main prints them, oldest first, first thing each time it wakes. So
  neither waits on the console (UART0 at 115,200 baud: the game's line every
  ten seconds, about 450 bytes, held its task about a frame). A line with no
  room is dropped and counted (app_main says how many); one of 768 bytes or
  more is cut; lines said just before a crash may not get out. Without the
  memory, they print as they are said.
- **Test mode** (the game's `debug 50`, until `debug 51` or a restart): what
  the game asks to have written is dropped (never queued; each kind said once
  in the log), what was asked before still goes through, and leaving for
  Vibe Mode is dropped. Its end (`want_reload`, after the writes asked for
  before) reads the saves, the last expeditions, the photos, the trail board
  and the settings again, gives the game any still waiting as they wait
  (`rb_play_reload`), and writes go on. Not read (no memory, or NVS not open):
  the game stays in test mode, and `debug 51` tries again.
- **Leaving for Vibe Mode** (`want_back`: the settings card's Vibe Mode
  button, tapped twice): the install is accepted if it isn't yet, what waits
  gets one more try (a save and the trail board asked for too, in the usual
  order), then `iris_ota_support_enter_recovery()`, once: one that doesn't go
  through is logged, and the button's next two taps try again.
- **Dependencies:** app_rb_audio, app_rb_camera, app_rb_display,
  app_rb_input, app_rb_net, app_rb_pad, app_rb_play, esp_iris,
  esp_mosaico_app_recovery, nvs_flash, log; the BSP, the modules, the games
  engine and Ridgeback through `idf_component.yml`.
