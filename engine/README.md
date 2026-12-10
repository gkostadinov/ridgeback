# The games engine and Ridgeback

A small 3D software engine for retro games on microcontrollers, and the games
on it; the [Lampwork 3D Engine](https://github.com/gkostadinov/lampwork) was
cut from this engine and has grown since (see [Lampwork](#lampwork) below). It
draws a 240 x 240 RGB565 frame on the CPU (shown doubled on a 480 x 480
screen) and was built for the ESP-Mosaico board (ESP32-S31), where it runs
from PSRAM: per-call cost, not pixels, bounds a frame, so the engine favours
fewer calls (tables over trig, cached cells, one sorted scene).

Plain C++17 with no ESP-IDF or RTOS calls: the same code builds as ESP-IDF
components and on a desktop (tests, screenshots).

## What's here

| Component | What it is |
| --- | --- |
| `components/games_engine` | The engine: `games_3d` (camera, projection, clipped polygon and span fillers, glows), `games_light` (sun, sky light, fog), `games_sky` (gradients, clouds, a horizon the land covers), `games_terrain` (a cached height field, per-cell caches, a far-to-near scene), `games_model` (convex parts with decals, ordered by separating planes; a wheel builder), `games_fx` (dust, spray, chunks, splats, tracks, ripples, weather motes), `games_vehicle` (a 4x4 on springs, dampers and anti-roll bars, rim-sampled wheels, open or locked diffs, low range, aired tyres, tyres that dig into soft ground, a winch) and `games_vehicle_fx` (what tyres throw up and what a body wears), and `games_audio` (a 48 kHz sound mixer: two effect voices, an engine, tyre crunch by surface, water, a winch's ratchet and creak, a sound bed of wind, rain, birds, crickets and a falls' roar, and a sparse generative music; integer maths in the sample loop). `games_engine.h` is the game interface. |
| `components/game_ridgeback` | Ridgeback: an off-road expedition across four regions (jobs, challenge trails, meteorites, crates, cabins, five trucks, a garage, saves). Every land is generated from a seed (its ground, mud, rocks, woods, places and names); a far land shows the view from the hilltops when the frame time allows. |

## The game interface

A game is a `games::Game` (`games_engine.h`): `reset(seed, demo)`, then each
frame `step(dt, input)` and `render(frame)`; `hud()` says what the app shows
over the frame (score, meters, a status line, up to four buttons, a message,
an engine's revs, the world's sound bed, what is under the tyres and the
music's mood), `menu()` a card of rows, `wants()`
which controls it takes (pedals on a two-button module, a drag to look round,
two thumbs), `take_events()` what happened (for sounds and haptics), and
`save()`/`load()` a blob the app keeps (`progress()`: how much is done, per
mille; Ridgeback's blob ends with it, read by `ridgeback_progress()` without
loading); `resume(seed, blob)` goes on from one as `reset()` then `load()`
would (Ridgeback makes only the save's land, and not at all when it is the
one already there; its title keeps the land last driven). A game can ask for a colour from the app's camera (`Input::camera`
says the app has one; `Hud::scan` asks; the app answers with `scanned(rgb)`,
or -1); a setting can ask for the speed shown (`Input::show_speed`: Ridgeback's over its
minimap). The app owns the screen, input, sound
and storage; the game owns its world. For the sound, an app can run a
`games::Mixer` (`games_audio.h`) on its audio task: hand it the Hud's levels,
cue the events' sounds, and feed the speaker what `mix()` makes.

## Use

As ESP-IDF components, from an application's `main/idf_component.yml` (as
this repository's app does):

```yaml
dependencies:
  games_engine:
    override_path: "../engine/components/games_engine"
  game_ridgeback:
    override_path: "../engine/components/game_ridgeback"
```

On a desktop:

```sh
cmake -S host -B build-host && cmake --build build-host
build-host/ridgeback-demo 60 10 frames   # the demo drives itself; frames-NN.ppm every 10 s
```

## Lampwork

[Lampwork](https://github.com/gkostadinov/lampwork) was cut from this engine,
with its history (`git filter-repo`), so its history is
`components/games_engine`'s. There it is plain C++17 still, in namespace
`lampwork`, and has grown since: engine parts this one lacks (a lit ball, a
default HUD drawn in its own bitmap font, default sounds for a game's events),
an ESP32 runtime, board glue, four game templates, and a command line and MCP
server that make, build, run and check games for people and for coding agents
([its docs](https://github.com/gkostadinov/lampwork/tree/main/docs)).

Ridgeback 0.4.x builds the engine here, `components/games_engine` in
namespace `games`, not Lampwork. Built against Lampwork instead (include shims,
`-Dgames=lampwork`), the demo's 24 frames (`ridgeback-demo 12 0.5`: 12 s, a
frame every half second) come out byte for byte as with the engine here, and
the game's 159 checks pass (checked on 2026-12-10; the check, with its include
shims, is kept outside this repository). The plan is for a later version to
build against Lampwork as a dependency, in place of the engine here.

## History

The engine and Ridgeback began in the Games app of
[Glimdock for ESP-Mosaico](https://github.com/gkostadinov/glimdock-mosaico),
which keeps its own copy of the engine for its other games. Ridgeback now lives
here, as an app of its own (the repository's root), and Lampwork was cut from
the engine here.

## Licence

Apache License 2.0 (LICENSE), as Lampwork's.
