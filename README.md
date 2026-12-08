<p align="center">
  <img src="docs/media/logo.png" width="437" alt="Ridgeback: a pixel-art badge of a 4x4 on a ridge at sunset, beside the word RIDGEBACK">
</p>

<p align="center">
  An off-road expedition game for the ESP-Mosaico board: generated lands, trails
  and summits, weather and night, a winch and a garage, drawn by the board's own
  CPU at up to 30 frames a second.
</p>

<p align="center">
  <a href="#install-on-the-board">Install</a> ·
  <a href="#try-it-on-a-desktop">Try it on a desktop</a> ·
  <a href="#how-it-fits-together">How it fits together</a> ·
  <a href="CHANGELOG.md">Changelog</a>
</p>

<p align="center">
  <a href="https://github.com/gkostadinov/ridgeback/releases"><img src="https://img.shields.io/github/v/release/gkostadinov/ridgeback" alt="Latest release"></a>
  <a href="LICENSE"><img src="https://img.shields.io/github/license/gkostadinov/ridgeback" alt="Licence: Apache-2.0"></a>
</p>

<p align="center">
  <img src="docs/media/hero.gif" width="480" alt="The orange 4x4 drives itself up a dirt trail in Pine Ridge on a sunny morning, past rocks and pines, kicking up dust, as a fire-lookout tower on the left comes closer">
  <br>
  <sub>The title screen's demo: the game drives itself. These are the game's own frames, each pixel doubled, drawn on a
  desktop by <code>tools/showcase</code>. On the board the title card sits over them, and the screen shows every other
  row a little darker (scanlines).</sub>
</p>

## What it is

- **Four regions.** Pine hills, autumn birches, red mesas and a snowy pass,
  each with its hills, ridges, mesas or peaks to climb. A pass opens with your
  reputation and a deed in the region before.
- **Crawl and winch.** Suspension that works on rocks, mud, sand, rivers, ice
  and deep snow; low range, lockers and aired-down tyres. A winch: strap it
  round a tree, chain a boulder or drive a stake in. Traction boards and a jack
  for the worst of it.
- **Jobs and camps.** Haul cargo, scout places, winch out trucks stuck in the
  mud, carry supplies until an old cabin opens again. Each region has two
  camps, each with a job board, fuel and repairs, a garage and a weather
  report.
- **Weather and night.** Thunderstorms, gales, sandstorms and blizzards, their
  front coming up the sky before they break. A day lasts 24 minutes; at night
  meteorites fall and glow from afar.
- **Things to find.** Challenge trails marked by flags, crates of paint and
  spares, named places with a postcard at their moment (dusk, dawn, night or
  their weather), ten animals for the album, a passport of the lands crossed,
  and twenty-six achievements.
- **The garage.** Five trucks (the challenge trails unlock four of them), ten
  parts to fit, and paint. With the camera module, the paint shop matches any
  colour held up to it.
- **It never ends.** Reach the top of Frost Pass and the land is stamped in
  your passport (gold once everything in it is found). Then on to another land,
  generated from its seed, with your garage.
- **Up to four drivers.** Each with their own expedition, level (Easy, Normal
  or Hard) and controls. Challenge trails keep everyone's best time and race
  you against the leader's ghost.

Up to 30 frames a second (CHANGELOG, 0.1.0, 2026-11-30): the most the panel
shows, every other refresh
([components/app_rb_display](components/app_rb_display/README.md)). Measured on
the board for 0.4.0 on 2026-12-06 (commit 3a1a4ab): the game draws a frame in
22-24 ms in most places, storms included, up to 29 ms in thick forest and up to
38 ms in a summit's view over the land. On a long drive that warms the chip, the
game eases off to 20 frames a second, 15 if it is hot (CHANGELOG, 0.2.0,
2026-12-02).

## Four regions

<p align="center">
  <img src="docs/media/region-pine-ridge.png" width="400" alt="Pine Ridge from the top of Lookout Ridge in the morning: the orange truck by the summit's flag, pines below, green fields, a lake and pennants over named places, and hills on the horizon">
  <img src="docs/media/region-birch-hollow.png" width="400" alt="Birch Hollow from the top of Fiddler's Hill in the morning: golden hills and autumn trees below the truck, and the dark front of a gale coming up the sky">
  <br>
  <img src="docs/media/region-red-mesa.png" width="400" alt="Red Mesa at dawn by Dry Wash Cairn: the truck on red ground under a pink and orange sky, a trail running to a flag, and flat-topped mesas behind">
  <img src="docs/media/region-frost-pass.png" width="400" alt="Frost Pass from the top of Frost Dome in the morning: the truck on snow by the summit's cairn and flag, snowy pines and rocks, pennants in the distance">
  <br>
  <sub>Pine Ridge from Lookout Ridge, morning · Birch Hollow from Fiddler's Hill, morning, a gale coming ·
  Red Mesa at Dry Wash Cairn, dawn · Frost Pass from Frost Dome, morning. Views the game draws, its letterbox bars cut
  off, each pixel made 4 x 4.</sub>
</p>

## The land

<p align="center">
  <img src="docs/media/land-first.webp" alt="The first land from above, its four regions left to right: green Pine Ridge, golden Birch Hollow, red Red Mesa and white Frost Pass, with rivers, trails, woods and rocks, and ringed badges for places, summits, trailheads and passes; the camps and summits are named">
  <br>
  <sub>The first land from above, 1440 x 920 m at 1 px a metre, drawn from the game's own data by
  <code>tools/showcase</code>: 40 places (8 of them camps), 11 summits, 16 challenge trails and the 3 passes between
  the regions.</sub>
</p>

Every land is generated from its seed: its ground, rivers, woods, rocks, places
and their names, so each new land is different.

## Controls

Each driver keeps their own, in Settings.

| Control | What it does |
| --- | --- |
| Tilt (Tilt on) | Tilt the board to steer and drive. Flip: tip it the other way to go forward. Set the board down mid-drive and the game pauses. |
| Two thumbs (Tilt off) | One thumb steers and the other drives. The left one steers unless Steering says the right. |
| Drag | Turns the view, which stays where you leave it. With two thumbs, drag along the top of the screen. |
| Tap | What the moment needs: right a rolled truck, take a photo or a postcard of what is in the middle of the view, put the traction boards down, start a trail at its sign; else the camp's card or the field card. With two thumbs, tap the top of the screen. |
| Tap the minimap | The whole map; tap a place on it to pin it, and the compass leads there. With two thumbs, only when stopped. |
| Tap the compass | Turns the view back behind the truck. |
| The four switches | Low range, lockers, the tyres' air, and the winch. |
| The AI key | Pauses, and resumes. |
| The pause button | Pauses; Resume on the pause card goes on. |
| Interaction module | Its two keys are pedals: the right drives, the left brakes, then backs up. With Pedals and Tilt on, tilting forward and back does nothing. |
| Joystick module | The stick steers and drives, once it has learned the stick (circle it, then let it go). Keys 1 to 4 are the four switches; B is the tap. |
| Bluetooth game controller | Built in, not yet tried with one: the left stick steers, the triggers drive and brake, the right stick turns the view, the face buttons are the switches, R1 is the tap, L1 turns the view back, Select opens the map, Start pauses. |

## Hardware

- **[ESP-Mosaico](https://github.com/esp-mosaico):** an ESP32-S31 with a
  480 x 480 AMOLED touch screen, a motion sensor for the tilt, a speaker (the
  engine, the land's sounds, the music and the effects), a vibration motor
  (knocks and rumble), a battery and the AI key. The game draws a 240 x 240
  frame, shown doubled. The title and the pause card show the battery; at 5%
  the game saves and pauses.
- **Interaction module** (optional, either slot): its keys are pedals and its
  lights show the revs. With Room sensors on, the screen dims in a dark room
  (Brightness on Auto), and the title sleeps when nobody is about and wakes as
  someone comes near.
- **Joystick module** (optional, either slot): steers and drives. Beside an
  Interaction module it needs the right slot.
- **Camera module** (optional, left slot): a photo for each driver's badge, and
  any colour for the paint shop.

## Install on the board

Ridgeback builds inside an
[esp-mosaico-vibe](https://github.com/esp-mosaico/esp-mosaico-vibe) workspace,
which brings the board support package, the shared app components and the
`mosaico.py` tool. Set the workspace up as its README describes, with ESP-IDF
at its pinned revision, then clone this repository into its `projects/` folder,
and build and install from there:

```sh
git clone --recurse-submodules https://github.com/esp-mosaico/esp-mosaico-vibe.git
cd esp-mosaico-vibe
git clone https://github.com/gkostadinov/ridgeback.git projects/ridgeback
cd projects/ridgeback
idf.py build
python ../../mosaico.py iris app-update --project . --skip-build --timeout 300
```

Installing Ridgeback replaces the app on the board. Your settings, and a saved
expedition from Glimdock's Games app, stay: Ridgeback began there, in the Games
app of [Glimdock for ESP-Mosaico](https://github.com/gkostadinov/glimdock-mosaico).
Releases (the store package and its firmware) are on the
[Releases page](https://github.com/gkostadinov/ridgeback/releases).

How the app starts, where the saves, settings and photos are kept, and test
mode (nothing written while you try things): [main/README.md](main/README.md).
The controls, screens, heat and test mode as the game task has them:
[components/app_rb_play/README.md](components/app_rb_play/README.md).

The store package: `mosaico-ideas.json` describes the Ideas store release
(category Games); the covers, the icon and the zh-CN presentation's font (a
Noto Sans SC subset of just its characters: remake it with `pyftsubset` when
that text changes) are in `store/`. Build the system-update bundle with
`idf.py -D ESP_IRIS_PYTHON=<a Python with the Ideas tools> system-update-bundle`,
then `python ../../mosaico.py project package --project . --output <zip>`.

## Try it on a desktop

The games engine and the game build on macOS and Linux with CMake and a C++17
compiler. From this folder:

```sh
cmake -S engine/host -B build-host && cmake --build build-host
build-host/ridgeback-check                          # the game's checks; exits non-zero when one fails
build-host/ridgeback-demo 60 10 build-host/frames   # the demo drives itself 60 s: a frame every 10 s, and timings
build-host/ridgeback-lands                          # 2,000 seeds and the family's lands, each made several ways
```

`-DRIDGEBACK_SANITIZE=ON` builds all three with AddressSanitizer and
UndefinedBehaviorSanitizer, in a build folder of its own (`-B build-asan`). A
desktop's frame times are only a first guide to the board's.

The pictures in this README are remade from the game by `tools/showcase`. It
needs ffmpeg, ImageMagick 7 and cwebp as well:

```sh
python3 tools/showcase/make_media.py --only hero   # one picture
python3 tools/showcase/make_media.py --check       # render again; list the pictures whose pixels moved
```

The committed pictures were made on arm64 macOS with Apple clang, a Release
build; there `--check` finds them pixel for pixel. The game is built with fast
floating-point maths, so another compiler or chip draws a few pixels at edges
differently. `--check` lets those through (at most 0.2% of a frame's pixels:
see `make_media.py`), and `--exact` holds every pixel.

## How it fits together

```mermaid
flowchart LR
    subgraph inputs["Input"]
        touch["Touch, tilt, the AI key,<br/>Interaction and Joystick modules<br/>tasks rb_input, rb_module, rb_stick<br/>(app_rb_input)"]
        pad["Bluetooth game controller<br/>task rb_pad<br/>(app_rb_pad)"]
        cam["Camera module<br/>task rb_camera<br/>(app_rb_camera)"]
    end
    subgraph app["The board app: main/ and components/"]
        play["The game's task, rb_game:<br/>the loop, title, pause, cards, HUD, controls<br/>(app_rb_play)"]
        hud["HUD drawing in Inter<br/>(app_rb_hud)"]
        disp["Sender task rb_send: doubles the frame,<br/>scanlines, blends the HUD layer<br/>(app_rb_display)"]
        audio["Speaker task rb_audio<br/>(app_rb_audio)"]
        appmain["app_main: start-up,<br/>writes what the game asks<br/>(main)"]
    end
    subgraph eng["engine/components"]
        game["Ridgeback, a games::Game<br/>(game_ridgeback)"]
        engine["The games engine: 3D, terrain, sky,<br/>vehicle, effects, sound mixer<br/>(games_engine)"]
    end
    panel[["480 x 480 screen"]]
    speaker[["Speaker"]]
    nvs[("NVS: saves, settings,<br/>photos, trail board")]

    touch --> play
    pad --> play
    cam --> play
    play -- "step(dt, input)" --> game
    game -- "hud(), menu(), events" --> play
    game -- "render(): 240 x 240 frame" --> disp
    play --> hud -- "480 x 480 HUD layer" --> disp
    disp --> panel
    play -- "the Hud's sound, events" --> audio --> speaker
    game --> engine
    audio -- "games::Mixer" --> engine
    play -- "want_save, want_prefs, want_photo" --> appmain --> nvs
```

No LVGL and no Glimdock: the game has the board to itself, with the frame it
draws and its hottest code in fast internal RAM, both cores, and frames sent
straight to the panel. The game owns its world; the app owns the screen, input,
sound and storage. The game's side of that is the `games::Game` interface: see
[engine/README.md](engine/README.md).

## Docs

| File | What it covers |
| --- | --- |
| [main/README.md](main/README.md) | Start-up order, the install's healthy mark, saves and their NVS keys, test mode, leaving for Vibe Mode |
| [components/app_rb_play](components/app_rb_play/README.md) | The game's loop, controls, title, pause, HUD and cards; the room, the heat, the debug ops |
| [components/app_rb_display](components/app_rb_display/README.md) | The panel: sender, doubling, screenshots |
| [components/app_rb_input](components/app_rb_input/README.md) | Touch, motion, scripted touch; the Interaction and Joystick modules; haptics |
| [components/app_rb_pad](components/app_rb_pad/README.md) | A Bluetooth LE game controller (NimBLE, ESP-IDF's HID host) |
| [components/app_rb_camera](components/app_rb_camera/README.md) | The camera module: its view as a small picture, open only while a card wants it |
| [components/app_rb_net](components/app_rb_net/README.md) | Wi-Fi (Vibe Mode's network) and the date |
| [components/app_rb_audio](components/app_rb_audio/README.md) | The speaker: hum, sound bed, effects, music |
| [components/app_rb_hud](components/app_rb_hud/README.md) | Drawing on the HUD layer; the font (Inter, baked by `tools/make_font.py`) |
| [components/app_config](components/app_config/README.md) | Vibe Mode's shared settings (from the template) |
| [components/esp_driver_i2c](components/esp_driver_i2c/MOSAICO_PATCH.md) | ESP-IDF's I2C master with Glimdock's probe fix |
| [engine/README.md](engine/README.md) | The games engine and the game: what is in each, the game interface |
| [tools/quality/README.md](tools/quality/README.md) | The commit hooks and checks |
| [AGENTS.md](AGENTS.md) | Layout, commands and rules for changing the code |
| [CHANGELOG.md](CHANGELOG.md) | What changed in each version |
| [store/](store/) | The Ideas store package, with `mosaico-ideas.json`: the store page's readme and changelog, the covers (the board's own screenshots), the icon |

## Licence

Apache License 2.0 ([LICENSE](LICENSE)). Inter, the app's font, and the store's
Noto Sans SC subset are under the SIL Open Font License 1.1. Third-party parts
are listed in [NOTICE](NOTICE).
