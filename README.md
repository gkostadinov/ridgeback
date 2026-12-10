<p align="center">
  <img src="docs/media/logo.png" width="437" alt="Ridgeback: a pixel-art badge of a 4x4 on a ridge at sunset, beside the word RIDGEBACK">
</p>

<h3 align="center">Ridgeback: a 3D open-world off-road game for the ESP32</h3>

<p align="center">
  Ridgeback is a 4x4 expedition for the ESP-Mosaico board (ESP32-S31):
  procedurally generated lands, trails and summits, weather and night, a winch
  and a garage, in flat-shaded, low-poly 3D drawn in software by the chip's own
  CPU on the board's 480 x 480 AMOLED screen at up to 30 frames a second.
  Its engine grew into the <a href="https://github.com/gkostadinov/lampwork">Lampwork 3D Engine</a>,
  published on its own for making other games.
</p>

<p align="center">
  <a href="#gallery-moments-from-the-game">Gallery</a> ·
  <a href="#install-on-the-esp-mosaico">Install</a> ·
  <a href="#build-and-run-on-a-desktop-macos-linux">Build on a desktop</a> ·
  <a href="#the-engine-lampwork">The engine: Lampwork</a> ·
  <a href="#how-it-fits-together">How it fits together</a> ·
  <a href="CHANGELOG.md">Changelog</a>
</p>

<p align="center">
  <a href="https://github.com/gkostadinov/ridgeback/releases"><img src="https://img.shields.io/github/v/release/gkostadinov/ridgeback" alt="Latest release"></a>
  <a href="LICENSE"><img src="https://img.shields.io/github/license/gkostadinov/ridgeback" alt="Licence: Apache-2.0"></a>
  <a href="https://github.com/gkostadinov/lampwork"><img src="https://img.shields.io/badge/engine-Lampwork_3D_Engine-d9822b" alt="Engine: the Lampwork 3D Engine"></a>
  <a href="#hardware-esp-mosaico-esp32-s31"><img src="https://img.shields.io/badge/ESP32--S31-ESP--Mosaico-e7352c" alt="Runs on the ESP32-S31 of the ESP-Mosaico board"></a>
  <a href="#build-and-run-on-a-desktop-macos-linux"><img src="https://img.shields.io/badge/C%2B%2B-17-00599c" alt="Written in C++17"></a>
</p>

<p align="center">
  <img src="docs/media/hero.gif" width="480" alt="Ridgeback's title demo: the orange 4x4 drives itself up a dirt trail in Pine Ridge on a sunny morning, past rocks and pines, kicking up dust, as a fire-lookout tower on the left comes closer">
  <br>
  <sub>The title screen's demo: the game drives itself. These are the game's own frames, each pixel doubled, drawn on a
  desktop by <code>tools/showcase</code>. On the board the title card sits over them, and the screen shows every other
  row a little darker (scanlines).</sub>
</p>

<details open>
<summary><b>Contents</b></summary>

- [Features](#features)
- [Gallery: moments from the game](#gallery-moments-from-the-game) and [on the board, with its HUD](#on-the-board-with-its-hud)
- [Four regions](#four-regions) and [the land](#the-land)
- [Performance on the ESP32-S31](#performance-on-the-esp32-s31)
- [Controls](#controls)
- [Hardware: ESP-Mosaico (ESP32-S31)](#hardware-esp-mosaico-esp32-s31)
- [Install on the ESP-Mosaico](#install-on-the-esp-mosaico)
- [Build and run on a desktop (macOS, Linux)](#build-and-run-on-a-desktop-macos-linux)
- [The engine: Lampwork](#the-engine-lampwork)
- [How it fits together](#how-it-fits-together)
- [Docs](#docs) and [licence](#licence)

</details>

## Features

| Regions | Trucks | Parts to fit | Animals to find | Achievements | Drivers |
| :---: | :---: | :---: | :---: | :---: | :---: |
| 4 | 5 | 10 | 10 | 26 | up to 4 |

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

## Gallery: moments from the game

<table>
  <tr>
    <td align="center" width="33%">
      <img src="docs/media/thunderstorm-pine-ridge.png" width="240" alt="A thunderstorm in Pine Ridge: a lightning bolt forks down behind the pines from a grey sky streaked with rain, and its flash lights the grass as the orange 4x4 drives a trail past a trail lamp">
      <br><sub>A thunderstorm in Pine Ridge: a strike's first instant</sub>
    </td>
    <td align="center" width="33%">
      <img src="docs/media/blizzard-frost-pass.png" width="240" alt="A blizzard on Frost Pass: a white-out hides the land and the sky, snow settles on the truck's roof and spare wheel, and only the nearest rocks and grass stalks show">
      <br><sub>A blizzard on Frost Pass: a white-out</sub>
    </td>
    <td align="center" width="33%">
      <img src="docs/media/falling-star-larch-camp.png" width="240" alt="Midnight at Larch Camp: a falling star streaks down over the pines beyond the camp's log cabin, whose lamp and campfire glow, as the truck stands by with its headlights on">
      <br><sub>Midnight at Larch Camp: a falling star comes down</sub>
    </td>
  </tr>
  <tr>
    <td align="center" width="33%">
      <img src="docs/media/winch-pine-ridge.png" width="240" alt="The truck on a steep grassy slope in Pine Ridge, its winch cable running taut up the hill to a strap round a pine, a flag on the hilltop beyond">
      <br><sub>Up a steep slope on the winch, strapped to a pine</sub>
    </td>
    <td align="center" width="33%">
      <img src="docs/media/falls-birch-hollow.png" width="240" alt="Birch Hollow in autumn: the truck stands in a stream below a waterfall, its water streaking down a dark rock, with golden hills, orange trees and a flag on the hilltop beyond">
      <br><sub>In a stream below a falls in Birch Hollow</sub>
    </td>
    <td align="center" width="33%">
      <img src="docs/media/trail-devils-backbone.png" width="240" alt="Devil's Backbone, a ridge-crawl challenge trail on Red Mesa: the truck on a red ridge above a cliff, the next flags ahead and flat-topped mesas on the horizon under a pink sky">
      <br><sub>Devil's Backbone, a ridge crawl on Red Mesa</sub>
    </td>
  </tr>
</table>

<sub>The game's own frames, whole (its minimap and compass too) and each pixel doubled as the panel shows them, drawn
on a desktop by <code>tools/showcase</code> from scenes set up with the game's debug ops, shown at half size so each
game pixel is one screen pixel (two on a high-density screen). On the board the HUD's switches, buttons and words go
over them, as below.</sub>

### On the board, with its HUD

<p align="center">
  <img src="store/covers/03-storm.png" width="400" alt="Ridgeback on the ESP-Mosaico in a storm: rain over a muddy trail and the truck from behind, a falls in the distance, with the HUD's two meters, 271 Marks, the job line Stuck truck: Kestrel Tower 439 m, the minimap and the Low, Lock, Air and Winch switches; beside it the headline Weather that changes the trail">
  <img src="store/covers/04-night.png" width="400" alt="Ridgeback on the ESP-Mosaico at night: the truck's headlamps light the grass and the pines under a dark, cloudy sky, with the HUD's meters, 659 Marks and switches; beside it the headline Drive by headlamp">
  <br>
  <img src="store/covers/05-winch.png" width="400" alt="Ridgeback on the ESP-Mosaico at dusk: the truck on a forest trail, its winch chain round a fallen trunk, the message A chain round the fallen trunk: reel it in to swing it off the trail, and the winch switch lit as Pull; beside it the headline Crawl, winch, haul">
  <img src="store/covers/06-garage.png" width="400" alt="Ridgeback's garage card on the ESP-Mosaico: 659 Marks and the parts to fit next, an engine, tyres, suspension, lockers and a winch, each with its price and pips for what is fitted; beside it the headline Build your truck">
  <br>
  <sub>Four of the Ideas store's covers (<code>store/covers</code>): screenshots taken on the board, on a build on the
  way to 0.4.0 (2026-12-06), each beside a short headline. The HUD is drawn in Inter over the game's frame.</sub>
</p>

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
  <img src="docs/media/land-first.webp" alt="Ridgeback's first land from above, its four regions left to right: green Pine Ridge, golden Birch Hollow, red Red Mesa and white Frost Pass, with rivers, trails, woods and rocks, and ringed badges for places, summits, trailheads and passes; the camps and summits are named">
  <br>
  <sub>The first land from above, 1440 x 920 m at 1 px a metre, drawn from the game's own data by
  <code>tools/showcase</code>: 40 places (8 of them camps), 11 summits, 16 challenge trails and the 3 passes between
  the regions.</sub>
</p>

Every land is procedurally generated from its seed: its ground, rivers, woods,
rocks, places and their names, so each new land is different.

## Performance on the ESP32-S31

The game shows up to 30 frames a second (CHANGELOG, 0.1.0, 2026-11-30): the
most the panel shows, every other refresh
([components/app_rb_display](components/app_rb_display/README.md)). Measured on
one ESP-Mosaico (ESP32-S31) on 2026-12-06, on a build on the way to 0.4.0
(the frame times are in commit 3a1a4ab), from the log line the game's task
writes every 10 s (`rb_play: game: N fps, ...`):

| Where | Frames a second | Drawing a frame |
| --- | --- | --- |
| Red Mesa's desert, and by a falls | 29.4 to 29.8 | 22 to 23 ms |
| In a storm | 29.7 | 23 to 24 ms |
| Pines, with a gale's trunk across the trail | 28.6 | 29 ms |
| A summit's view over the land (306 items in the scene) | 24.4 | 38 ms |

The title's demo, which drives itself, showed 26 to 29 frames a second; its
frame times were not logged.

On a long drive that warms the chip, the game eases off to 20 frames a second,
15 if it is hot (CHANGELOG, 0.2.0, 2026-12-02). A desktop's frame times are
only a first guide to the board's.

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

## Hardware: ESP-Mosaico (ESP32-S31)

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

Ridgeback is made for the ESP-Mosaico, and has run on no other board.

## Install on the ESP-Mosaico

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

## Build and run on a desktop (macOS, Linux)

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
see `make_media.py`), and `--exact` holds every pixel. `make_media.py` also
makes the repository's social preview, `docs/media/social-preview.png`.

## The engine: Lampwork

Ridgeback is drawn by its own games engine, the code the
[Lampwork 3D Engine](https://github.com/gkostadinov/lampwork) was cut from.
Lampwork is a 3D game engine for the ESP32 in plain C++17, a software renderer
that draws each frame on the CPU. It was cut, with its history, from the engine
in [`engine/components/games_engine`](engine/README.md) (namespace `games`)
into a repository of its own, where it has grown new engine parts, an ESP32
runtime, templates for new games, and a command line and an MCP server, for
people and for coding agents. What the engine gives the game:

- **3D on the CPU:** a camera, clipped flat-shaded polygons, glows; the sun,
  sky light and fog; sky gradients, clouds and a horizon the land covers.
- **The land:** a cached height field, drawn far to near as one sorted scene.
- **Models and effects:** models built from convex parts with decals (the
  trucks, for one); dust, spray, chunks, splats, tyre tracks, ripples, and
  rain, snow, leaves or dust in the air round the camera.
- **The 4x4:** springs, dampers and anti-roll bars, open or locked diffs, low
  range, aired-down tyres that dig into soft ground, and a winch.
- **Sound:** a 48 kHz mixer for the engine, the tyres on each surface, water,
  the winch, wind, rain, birds, crickets and generative music.

The regions, jobs, weather, camps, garage and saves are the game's own
([`engine/components/game_ridgeback`](engine/README.md)).

Other games on the engine start from Lampwork's four templates:

<div align="center">
<table>
  <tr>
    <td align="center">
      <img src="docs/media/lampwork-template-minimal.png" width="240" alt="Lampwork's minimal template: a small sailing boat on dark water at sunset, glowing lanterns to its right, a Daylight meter and the line Lanterns 1, best 1">
      <br><sub><code>minimal</code>: a boat gathering lanterns before dark</sub>
    </td>
    <td align="center">
      <img src="docs/media/lampwork-template-drive.png" width="240" alt="Lampwork's drive template: a buggy on green hills, a Time meter and the message Flag 1! +12 s">
      <br><sub><code>drive</code>: a buggy racing the clock from flag to flag</sub>
    </td>
  </tr>
  <tr>
    <td align="center">
      <img src="docs/media/lampwork-template-roll.png" width="240" alt="Lampwork's roll template: a blue marble on a green chequered island over the sea, pink gems ahead">
      <br><sub><code>roll</code>: a marble rolled by tilting, gathering gems</sub>
    </td>
    <td align="center">
      <img src="docs/media/lampwork-template-explore.png" width="240" alt="Lampwork's explore template: pine trees in a grassy valley at dusk, the line 1 of 5 found, Old Tower 63 m ahead left">
      <br><sub><code>explore</code>: a walk finding five landmarks, with no score</sub>
    </td>
  </tr>
</table>
<sub>Lampwork's four templates, each made by <code>lampwork new</code> and played on a desktop by
<code>lampwork run</code>, with Lampwork's own HUD: copies of its <code>docs/media/template-*.png</code>.</sub>
</div>

| Ridgeback and Lampwork | How it stands |
| --- | --- |
| Where Lampwork came from | This repository's engine, cut out with `git filter-repo`: Lampwork's history is this engine's |
| What Ridgeback 0.4.x builds | Its own engine in [`engine/`](engine/README.md), the code Lampwork was cut from, without what Lampwork has grown since |
| Built against Lampwork | With include shims and `-Dgames=lampwork`, the demo's 24 frames (`ridgeback-demo 12 0.5`: 12 s, a frame every half second) come out byte for byte as with its own engine, and the game's 159 checks pass (checked on 2026-12-10; the check, with its include shims, is kept outside this repository) |
| Next | The plan is for a later version to build against Lampwork as a dependency, in place of its own engine |

To make a game of your own on the engine, start from Lampwork:
[getting started](https://github.com/gkostadinov/lampwork/blob/main/docs/getting-started.md)
goes from installing to a first game, its
[docs](https://github.com/gkostadinov/lampwork/blob/main/docs/README.md) cover the
templates and the engine, and its command line and MCP server make, build, run
and check games for people and for AI coding agents
([setting up the MCP server](https://github.com/gkostadinov/lampwork/blob/main/docs/mcp.md)
in each client, and
[making games with a coding agent](https://github.com/gkostadinov/lampwork/blob/main/docs/agents.md)).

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
        engine["The games engine, which Lampwork<br/>was cut from: 3D, terrain, sky,<br/>vehicle, effects, sound mixer<br/>(games_engine)"]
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
| [engine/README.md](engine/README.md) | The games engine (Lampwork was cut from it) and the game: what is in each, the game interface, how the game builds against Lampwork |
| [Lampwork](https://github.com/gkostadinov/lampwork) | The engine cut from this one, as a project of its own: its docs, templates, ESP32 runtime, and the command line and MCP server for coding agents |
| [tools/quality/README.md](tools/quality/README.md) | The commit hooks and checks |
| [AGENTS.md](AGENTS.md) | Layout, commands and rules for changing the code |
| [CHANGELOG.md](CHANGELOG.md) | What changed in each version |
| [store/](store/) | The Ideas store package, with `mosaico-ideas.json`: the store page's readme and changelog, the covers (the board's own screenshots), the icon |

## Licence

Ridgeback is under the Apache License 2.0 ([LICENSE](LICENSE)). [NOTICE](NOTICE)
lists the parts that come from elsewhere, each under its own licence:

- **The games engine** (`engine/`), and the panel's sending and the game mixer,
  which follow Glimdock for ESP-Mosaico: Apache License 2.0, by the same
  authors. The Lampwork 3D Engine was cut from the engine.
- **Lampwork's four template pictures** (`docs/media/lampwork-template-*.png`):
  Apache License 2.0, Lampwork contributors, the same authors.
- **Inter**, the app's font, and the store's **Noto Sans SC** subset: SIL Open
  Font License 1.1.
- **ESP-IDF's I2C master driver**, and the files from the **ESP-Mosaico
  utilities' Hello World template**: Apache License 2.0, Espressif.

ESP32 is a trademark of Espressif Systems (Shanghai) Co., Ltd.
