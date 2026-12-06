# app_rb_display

The panel. Owns the CO5300 (raw, through the BSP's `bsp_display_new`; LVGL is
never started), two 240 x 240 RGB565 frames, two 15 KB internal DMA chunks and
the sender task (`rb_send`, priority 8, core 0).

- **Contract:** draw into `rb_display_back()`, then `rb_display_present()`.
  Present returns at once unless the frame before is still going out (it then
  waits for it); at most one frame is queued. One task presents.
- **Sending:** each frame goes out just behind the panel's scan (its TE pin
  marks each refresh), so the glass never shows two frames at once. At the
  panel's 40 MHz a frame takes about 23 ms, so the glass shows at most 30 frames
  a second (every other refresh).
- **Doubling:** 240 -> 480 happens in the copy into each DMA chunk (8 frame rows
  -> 16 panel rows), with odd panel rows dimmed to 26/32 (scanlines). There is
  no 480 x 480 buffer.
- **Screenshots:** registers the ESP-Iris screen backend; a capture is the frame
  last presented (finished, never the one being drawn into; present waits for a
  capture being copied before handing that frame back), doubled, built in PSRAM
  only while it is read.
- **Stats:** `rb_display_take_stats()` (frames sent, send and wait times, the
  panel's refresh period).
- **Dependencies:** esp-mosaico-bsp, esp_lcd, esp_driver_gpio, esp_timer, esp_iris.
