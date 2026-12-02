# app_rb_camera

The camera module (the left slot), for the game's two camera cards: a driver's
badge photo and the paint shop's colour scan. One task (`rb_camera`,
priority 4, core 0, PSRAM stack).

- **Closed** (the usual): every 3 s it asks the module manager whether the
  left slot holds a camera board (its descriptor's board type);
  `rb_camera_fitted()` says so. Nothing else is touched.
- **Open** (`rb_camera_open(true)`, while a card is up): the sensor's reset is
  pulsed and its power-down released (GPIO53, GPIO48: a software restart keeps
  the board powered and the sensor can come back mute), then the module is
  opened and streams UYVY. Each frame the PPA crops the middle 640 x 640,
  turns and mirrors it (`rb_camera_orient()`), scales it by 3/16 to
  120 x 120 RGB565 and writes the back of two pictures; `rb_camera_picture()`
  copies the front one. `rb_camera_open(false)` stops and closes it (its
  frame buffers are freed).
- **Upright:** `rb_camera_upright()` is how Glimdock shows the sensor found:
  the OV3640 (1024 x 768) at 270 degrees with a vertical mirror, the SC101IOT
  (1280 x 720) at 90 degrees with one. The game keeps the player's own turn and
  mirror (NVS `games/rb_cam`).
- **States:** off, starting, on, none (no camera board in the slot: it opens
  once one is fitted), failed (it didn't start: until asked again).
- **Dependencies:** mosaico_module_camera (and its sensors, set in
  `sdkconfig.defaults` as Glimdock has them), mosaico_module_mgr,
  esp_driver_ppa, esp_driver_gpio, esp_mm.
