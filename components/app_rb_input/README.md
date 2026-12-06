# app_rb_input

The fingers and the board's motion. One task (`rb_input`, priority 6, core 0,
PSRAM stack, 100 Hz) owns the CST9220 touch panel and the BMI270 IMU and
publishes snapshots under a spinlock.

- **Contract:** `rb_input_start()` once; `rb_input_touch()` and
  `rb_input_motion()` from any task (copies).
- **Touch:** up to two fingers, panel pixels (0..479, rotation 0). A press
  that comes and goes between two reads (a quick tap, shorter than the game's
  frame) is kept: the next read gets it down, the one after it lifted, so no
  tap is lost to the frame rate. A poll the panel answers with no usable report
  (`ESP_ERR_NOT_FINISHED`) keeps the last fingers, as the driver asks: it is
  not a lift. `rb_input_skipped()` counts them for the log.
- **Motion:** raw accelerometer (g) and gyroscope (degrees a second) in the
  sensor's axes; the game maps them.
- **Scripted touch:** ESP-Iris RPC 0x4744/48, the format Glimdock's shell uses
  (keyframes of 11 bytes: ms u16, fingers u8, x/y i16 for two points), replaces
  the panel's fingers while it plays. For tests without a finger on the glass.
- **A developer's command:** ESP-Iris RPC 0x4744/49, two bytes (op, arg), for
  the game (`rb_input_dev()`, once each). One at a time: one sent while another
  still waits is refused (`ESP_ERR_INVALID_STATE`), never put over it.
- **Interaction module:** a second task (`rb_module`, priority 4) looks for the
  module in either slot (a short look every 5 s), then reads its buttons every
  15 ms; `rb_input_buttons()` gives them (the game's pedals). Pulled out, it is
  let go and looked for again. Its pads are read by touch until the touch scan
  stalls, which is what a mechanical key fitted on a pad does (it shorts the pad
  to ground); from then on, for the run, they are read as plain switches. The
  LED under each key lights the moment it goes down, in the colour
  `rb_input_key_lights()` last gave (else the brake red, the throttle amber);
  the other four, a strip up its side, show the colours
  `rb_input_lights()` was last given (app_rb_play's: the game's lights). ESP-Iris RPC 0x4744/50 shows a colour on each of its six LEDs for 20 s
  (18 bytes, r g b each), to see which is where.
- **Joystick module:** a third task (`rb_stick`, priority 4, core 0, PSRAM
  stack) looks for it in either slot (a short look every 5 s), then reads it
  every 10 ms; `rb_input_stick()` gives its stick (-1..1, 0 in its dead zone)
  and its five keys once it has learned the stick (each time it is fitted:
  circled round its edge, then let go; the stage says which). In the left
  slot beside an Interaction module in the right it is left alone (both need
  the ADC's first unit; `clash` says so): swapped round, both work.
- **The AI key:** the board's own key beside the screen (the BSP's button
  driver); `rb_input_key_clicks()` gives its clicks since the last call.
- **Haptics:** the vibration motor (PWM strength) runs from a 10 ms
  esp_timer tick: `rb_input_haptic_play()` plays a pattern (a tap, a splash,
  thunder, a warning, a clunk, a find, a cheer, a landing, a knock, the end;
  a weightier one cuts in on a lighter one) over the rumble
  `rb_input_rumble()` holds (0..1, gone 250 ms after it was last given).
  `rb_input_haptic_strength()` plays one softer (a landing as hard as it
  was, by its air time; thunder far off): each step from where the motor
  first turns (~28 %) up to its own. The knock is the heaviest pattern,
  longer and stronger than any landing.
- **Haptic level:** `rb_input_haptic_level()` is the game's setting, at any
  time: 0 off (nothing plays, no rumble), 1 light (as above: the default), 2
  full (each pattern a third stronger, up to 100 %; the rumble from 28 % up to
  100 % instead of 80 %). Glimdock's own setting (`mshell/haptics`) is only
  the level app_main starts with until the game's is kept.
- **Dependencies:** esp-mosaico-bsp, mosaico_module_interact,
  mosaico_module_joystick, mosaico_module_mgr, esp_lcd, esp_timer, esp_iris,
  nvs_flash, touch_sensor_lowlevel.
