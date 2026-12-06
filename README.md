# Ridgeback (standalone)

Ridgeback, an off-road expedition game for the ESP-Mosaico board (it began in
Glimdock's Games app), as an application of its own: no LVGL and no Glimdock, so
the game has the board to itself (fast internal RAM for its frame and hot code,
both cores, frames sent straight to the panel).

What it has: the whole game (four regions, jobs, challenge trails, meteorites,
crates, cabins, five trucks, the garage, achievements, the animal album,
postcards, a passport of the lands crossed, new lands), its title screen, HUD
and menus at the panel's full 480 x 480 in Inter, the controls of Glimdock's
Games app, each driver's own (tilt or two thumbs, the left or the right one
steering, drag to turn the view, the Interaction module's buttons as pedals),
the Joystick module, the engine's hum, the world's sound bed, the music and the
effects, haptics (Music, Vibration and Brightness each a setting), and up to
four drivers on one board, each with their own expedition (the first's is
Glimdock's, so a saved expedition from it carries over). The AI key pauses, as
does a board set down mid-drive with tilt steering; the title and the pause card
show the battery (at 5% the game saves and pauses). With the Interaction module,
the panel dims in a dark room (Brightness on Auto) and the title sleeps when
nobody is about and wakes as someone comes near; with the camera module, each
driver can take a photo for their badge and the paint shop paints the truck any
colour held up to it. Up to 30 frames a second (the panel's limit): the scene
draws in about 22-24 ms in most places, storms included; thick forest takes up
to 29 ms and a summit's view over the land up to 38, and the game eases off to
20 (15 when hot) when the board runs warm.

![The title screen](store/covers/01-title.png)

## Build and install

From an esp-mosaico-vibe workspace (this folder in its `projects/`; the games
engine and the game are in `engine/`), with ESP-IDF at the workspace's pinned
revision:

```sh
idf.py build
python ../../mosaico.py iris app-update --project . --skip-build --timeout 300
```

## Layout

| Path | Purpose |
| --- | --- |
| `main/main.c` | Start-up order and the install's healthy mark; the saved games, settings, badge photos and trail board the game asks for (written on its internal stack), and leaving for Vibe Mode; the game's and the speaker's log lines (printed on its task) |
| `components/app_rb_display` | The panel: sender, doubling, screenshots |
| `components/app_rb_input` | Touch, IMU, scripted touch; the Interaction module (buttons, LEDs, light and motion sensors); the Joystick module |
| `components/app_rb_pad` | A Bluetooth LE game controller (NimBLE, ESP-IDF's HID host) |
| `components/app_rb_camera` | The camera module: its view as a small picture, open only while a card wants it |
| `components/app_rb_net` | Wi-Fi (Vibe Mode's network) |
| `components/app_rb_play` | The game's loop, controls, title, pause, HUD and menus |
| `components/app_rb_audio` | The speaker: hum, sound bed, effects |
| `components/app_rb_hud` | Drawing on the HUD layer; the font (Inter, baked by `tools/make_font.py`) |
| `components/app_config` | Vibe Mode's shared settings (from the template) |
| `components/esp_driver_i2c` | ESP-IDF's I2C master with Glimdock's probe fix |

## Store package

`mosaico-ideas.json` describes the Ideas store release (category Games); the
covers, the icon and the zh-CN presentation's font (a Noto Sans SC subset of
just its characters: remake it with `pyftsubset` when that text changes) are in
`store/`. Build the system-update bundle with
`idf.py -D ESP_IRIS_PYTHON=<a Python with the Ideas tools> system-update-bundle`,
then `python ../../mosaico.py project package --project . --output <zip>`.
Releases (the package and its firmware) are on the repository's Releases page.

## Licence

Apache License 2.0 (LICENSE); third-party parts in NOTICE.
