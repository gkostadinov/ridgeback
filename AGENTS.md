# Working on Ridgeback

Ridgeback is an off-road expedition game for the ESP-Mosaico board, as an
application of its own. Read the owning component's README before editing: the
READMEs say what the code does, and change with it.

## Layout

| Path | What it is |
| --- | --- |
| `main/` | The composition root: start-up order, and the task that writes the saves (a flash write needs its internal stack) |
| `components/app_rb_*` | The board app: the game's task and controls (`app_rb_play`), the panel (`app_rb_display`), HUD drawing (`app_rb_hud`), touch, motion and modules (`app_rb_input`), the speaker (`app_rb_audio`), a Bluetooth controller (`app_rb_pad`), the camera (`app_rb_camera`), Wi-Fi (`app_rb_net`) |
| `components/app_config` | Vibe Mode's shared settings (from the template) |
| `components/esp_driver_i2c` | ESP-IDF's I2C master with Glimdock's probe fix (`MOSAICO_PATCH.md`) |
| `engine/components/games_engine` | The games engine: plain C++17, no ESP-IDF, RTOS or LVGL calls. The [Lampwork 3D Engine](https://github.com/gkostadinov/lampwork) was cut from it (namespace `games` here, `lampwork` there) and has grown since; engine/README.md says how the two match |
| `engine/components/game_ridgeback` | The game, on the engine, as portable as it |
| `engine/host` | The desktop build: `ridgeback-check`, `ridgeback-demo`, `ridgeback-lands` |
| `tools/showcase` | `rb-showcase` and `make_media.py`: the README's pictures, drawn from the game |
| `tools/make_font.py` | Bakes Inter into `components/app_rb_hud/rb_font_data.h` |
| `tools/quality` | The commit hooks' rules and policy |
| `docs/media` | The README's pictures and the social preview (made by `make_media.py`, never by hand; `lampwork-template-*.png` are copies of Lampwork's own) |
| `store/`, `mosaico-ideas.json` | The Ideas store package |

## Commands

On the board, from an
[esp-mosaico-vibe](https://github.com/esp-mosaico/esp-mosaico-vibe) workspace
(cloned with `--recurse-submodules`, this repository in its `projects/`,
ESP-IDF at the workspace's pinned revision; README.md has the commands):

```sh
idf.py build
python ../../mosaico.py iris app-update --project . --skip-build --timeout 300
```

Device operations go through the workspace's `mosaico.py` only: never
`idf.py flash`, `esptool` or ESP-Iris device writes directly.

On a desktop (macOS, Linux):

```sh
cmake -S engine/host -B build-host && cmake --build build-host
build-host/ridgeback-check                                 # the game's checks: after any change to the game or its words
build-host/ridgeback-demo 60 10 build-host/frames          # the demo, headless: frames (PPM), step and draw times
build-host/ridgeback-lands                                 # lands in bulk, compared by digest: before a release
cmake -S engine/host -B build-asan -DRIDGEBACK_SANITIZE=ON && cmake --build build-asan
build-asan/ridgeback-check && build-asan/ridgeback-lands   # AddressSanitizer and UndefinedBehaviorSanitizer
python3 tools/showcase/make_media.py --check               # the README's pictures: list those whose pixels moved
python3 tools/showcase/make_media.py                       # make them again (in a release's commit)
python3 tools/showcase/make_media.py --only social-preview # the social preview, for the repository's Settings
```

The hooks: `python -m pre_commit run --files <files>` (see
`tools/quality/README.md`). Build folders go outside the repository or in a
`build-*` folder, which git ignores.

## Rules

- **The owner decides on the board and the repository.** No board commands
  (install, debug ops, screenshots, recovery), pushes, tags or releases
  without the owner's go-ahead.
- **Words fit the app's font.** The HUD and the cards draw Inter baked with
  ASCII and five marks: · ’ — ° … (`tools/make_font.py`). Any other character
  shows as a space. Words also fit their place: `rb_text()` wraps at spaces
  and ends a cut line with an ellipsis, and `ridgeback-check` measures every
  card's words in the app's font and fails on one cut.
- **The house voice.** Comments, READMEs, the changelog and commit messages are
  plain words in the game's terms (the truck, a land, a camp), saying what the
  code does and why, with numbers and their units. A comment sits directly
  above, or on the same line as, what it describes, and is changed with it.
- **The changelog.** A change a player would notice goes in `CHANGELOG.md` and
  in the store's copy, `store/website/changelog.md` (10,000 characters at
  most), as what the game does now and what updating shows.
- **Saves.** `SAVE_VERSION` stays 15. New fields go in a tagged record
  (`SaveTag` in `engine/components/game_ridgeback/ridgeback_game.h`) after
  version 15's fields and before the title's notes at the end; a record grows
  only at its end. An older build stops reading at the fields it knows, and a
  build skips a tag it doesn't know. `SAVE_BUILD` goes up by one with every
  release whose saves an older build would read otherwise, so the app keeps
  another build's save aside before it writes over it. A change to how lands
  are laid out raises `WORLD_GEN`. Never install an older build over a newer
  save: it drops what only the newer build keeps.
- **Debug ops are one byte on the board.** The dev RPC (ESP-Iris 0x4744/49)
  carries an op and an argument of one byte each (0 to 255); the desktop tools
  take more, the board does not. The app's own ops (50, 51, 90, 91) act in any
  mode; the game's act only while driving.
- **Test mode on the owner's board.** `debug 50` before trying anything there
  that changes the game: nothing is written until `debug 51` or a restart. Wait
  for `test mode N off` before the next `debug 50`
  (`components/app_rb_play/README.md`).
- **The engine stays portable.** No ESP-IDF, RTOS or LVGL includes under
  `engine/`. On the board it runs from PSRAM, so per-call cost, not pixels,
  bounds a frame; the hottest files are kept in internal RAM by
  `components/app_rb_play/linker.lf`.
- **Numbers and pictures.** A board number added to the docs, or changed, says
  when and how it was measured (the version, the date, and the CHANGELOG or a
  commit), as README.md's do. A desktop's times are only a first guide. Run
  `make_media.py --check` when a change alters what the game or the HUD draws;
  the pictures are made again in a release's commit, not with every change.
  They are made on arm64 macOS with Apple clang, a Release build, where
  `--check --exact` holds every pixel; elsewhere `--check` lets through the few
  pixels at edges that another compiler or chip draws differently. The social
  preview's words are drawn by ImageMagick and FreeType, so another version of
  either may move them and `--check` report the preview moved with the game
  unchanged: look at it, and make it again if only the words moved.
- **CMake.** Declare each component's dependencies explicitly, and keep `main`
  the device composition root.

## Shared configuration and credentials

For Wi-Fi credentials and other user-provisioned shared configuration, use
Vibe Mode's shared information through the public `mosaico_shared_get()` API.
`app_config_load_wifi()` reads the saved `wifi_ssid` / `wifi_password` pair
(`app_rb_net` uses it); see `components/app_config/README.md` for errors and
custom-key examples. The app must work with the public Tools components alone:
never import private Vibe Mode sources or read its private namespaces as a
fallback.

Keep credentials out of source, sdkconfig defaults, logs and UI diagnostics.
Treat a missing key as unconfigured; an explicitly empty Wi-Fi password means
an open network. Without shared configuration the game still runs (ESP-Iris
over USB only) and Recovery stays reachable; ask users to configure it in Vibe
Mode. Use `WIFI_STORAGE_RAM` for credentials from shared information, and clear
temporary credential buffers after use. The desktop builds (`engine/host`,
`tools/showcase`) have no device NVS and no network: a desktop consumer of
shared configuration takes explicit test values at its platform boundary.

Never erase NVS: it holds Glimdock's settings and every driver's saves. Do not
erase it to recover from a read failure, write back defaults or create a second
persistent copy of shared configuration. The game's own state stays apart from
shared configuration, in NVS namespace `games` (`main/README.md`). Preserve the
board's credentials, identity and user data.
