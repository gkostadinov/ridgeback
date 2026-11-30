# app_rb_input

The fingers and the board's motion. One task (`rb_input`, priority 6, core 0,
PSRAM stack, 100 Hz) owns the CST9220 touch panel and the BMI270 IMU and
publishes snapshots under a spinlock.

- **Contract:** `rb_input_start()` once; `rb_input_touch()` and
  `rb_input_motion()` from any task (copies).
- **Touch:** up to two fingers, panel pixels (0..479, rotation 0).
- **Motion:** raw accelerometer (g) and gyroscope (degrees a second) in the
  sensor's axes; the game maps them.
- **Scripted touch:** ESP-Iris RPC 0x4744/48, the format Glimdock's shell uses
  (keyframes of 11 bytes: ms u16, fingers u8, x/y i16 for two points), replaces
  the panel's fingers while it plays. For tests without a finger on the glass.
- **Dependencies:** esp-mosaico-bsp, esp_lcd, esp_timer, esp_iris.
