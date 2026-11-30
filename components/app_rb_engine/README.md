# app_rb_engine

The games engine (a 3D software renderer drawing a 240 x 240 RGB565 frame, and
its modules: light, effects, sky, terrain, models, vehicles) and Ridgeback, the
game. It is a snapshot of Glimdock's Games app sources, copied by
`tools/sync_engine.py <glimdock checkout>`, without Glimdock's game picker.

- **Responsibility:** the game's rules, world, drawing and saves (`games::Game`:
  `reset`, `step`, `render`, `hud`, `menu`, `save`/`load`).
- **Dependencies:** none beyond the C++ standard library, ESP-IDF's log and timer.
- **Ownership:** one task owns the game object; `render` writes the frame it is
  given and nothing else.
- **Usage:** `auto game = games::make_ridgeback(); game->reset(seed, false);`
  then each frame `game->step(dt, input); game->render(frame); game->hud(&hud);`.

Edit the engine in Glimdock (where nine other games use it) and sync.
