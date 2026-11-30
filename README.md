# Ridgeback (standalone)

Ridgeback, the off-road expedition game from Glimdock's Games app, as an
application of its own for the ESP-Mosaico board: no LVGL and no Glimdock, so
the game has the board to itself (fast internal RAM for its frame and hot code,
both cores, frames sent straight to the panel).

Status: **milestone 1**, the bare app: the panel (240 x 240 doubled, tear-free,
30 frames a second), touch, the IMU, ESP-Iris (install, logs, screenshots,
scripted touch) and a test pattern. Ridgeback itself comes next.

The board has one application slot: installing this app replaces Glimdock, and
reinstalling Glimdock brings it back. Neither touches NVS, so settings and the
saved game stay.

## Build and install

From an esp-mosaico-vibe workspace (this folder in its `projects/`), with
ESP-IDF at the workspace's pinned revision:

```sh
idf.py build
python ../../mosaico.py iris app-update --project . --skip-build --timeout 300
```

## Layout

| Path | Purpose |
| --- | --- |
| `main/main.c` | Start-up order and the milestone's test pattern |
| `components/app_rb_display` | The panel: sender, doubling, screenshots |
| `components/app_rb_input` | Touch, IMU, scripted touch |
| `components/app_rb_net` | Wi-Fi (Vibe Mode's network) |
| `components/app_rb_engine` | The games engine and Ridgeback (copied from Glimdock by `tools/sync_engine.py`) |
| `components/app_rb_hud` | The HUD's font (Inter, baked by `tools/make_font.py`) |
| `components/app_config` | Vibe Mode's shared settings (from the template) |
| `components/esp_driver_i2c` | ESP-IDF's I2C master with Glimdock's probe fix |
