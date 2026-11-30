# Ridgeback (standalone)

Ridgeback, the off-road expedition game from Glimdock's Games app, as an
application of its own for the ESP-Mosaico board: no LVGL and no Glimdock, so
the game has the board to itself (fast internal RAM for its frame and hot code,
both cores, frames sent straight to the panel).

What it has: the whole game (four regions, jobs, challenge trails, meteorites,
crates, cabins, three trucks, the garage, new lands), its title screen, HUD and
menus at the panel's full 480 x 480 in Inter, the controls of Glimdock's Games
app (tilt or two thumbs, drag to turn the view, the Interaction module's buttons
as pedals), the engine's hum, the world's sound bed and the effects, haptics,
and the saved expedition shared with Glimdock. A locked 30 frames a second (the
panel's limit); the scene draws in about 20-23 ms.

![The title screen](store/covers/01-title.png)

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
| `main/main.c` | Start-up order; the saved game and settings (written on its internal stack) |
| `components/app_rb_display` | The panel: sender, doubling, screenshots |
| `components/app_rb_input` | Touch, IMU, scripted touch |
| `components/app_rb_net` | Wi-Fi (Vibe Mode's network) |
| `components/app_rb_play` | The game's loop, controls, title, pause, HUD and menus |
| `components/app_rb_audio` | The speaker: hum, sound bed, effects |
| `components/app_rb_engine` | The games engine and Ridgeback (copied from Glimdock by `tools/sync_engine.py`) |
| `components/app_rb_hud` | Drawing on the HUD layer; the font (Inter, baked by `tools/make_font.py`) |
| `components/app_config` | Vibe Mode's shared settings (from the template) |
| `components/esp_driver_i2c` | ESP-IDF's I2C master with Glimdock's probe fix |

## Store package

`mosaico-ideas.json` describes the Ideas store release (category Games); the
covers and icon are in `store/`. Build the system-update bundle with
`idf.py system-update-bundle` before packaging.

## Licence

Apache License 2.0 (LICENSE); third-party parts in NOTICE.
