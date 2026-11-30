#!/usr/bin/env python3
"""Copy the games engine and Ridgeback from a Glimdock checkout into
components/app_rb_engine (a snapshot: the standalone app builds on its own).

    python3 tools/sync_engine.py ../glimdock          # or another checkout

The engine is shared with Glimdock's Games app; edit it there, then sync. The
copy leaves out Glimdock's game picker (make_game, which names its other nine
games): the standalone app makes Ridgeback directly.
"""
import pathlib
import re
import shutil
import sys

FILES = [
    "games_engine.h", "games_common.h", "games_common.cpp", "games_3d.h", "games_3d.cpp",
    "games_light.h", "games_light.cpp", "games_fx.h", "games_fx.cpp", "games_sky.h", "games_sky.cpp",
    "games_terrain.h", "games_terrain.cpp", "games_model.h", "games_model.cpp",
    "games_vehicle.h", "games_vehicle.cpp", "games_vehicle_fx.cpp",
    "ridgeback.h", "ridgeback_world.cpp", "ridgeback_truck.cpp", "ridgeback_draw.cpp", "game_ridgeback.cpp",
]


def main() -> int:
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    src = pathlib.Path(sys.argv[1]) / "components" / "games_app" / "src"
    dst = pathlib.Path(__file__).resolve().parent.parent / "components" / "app_rb_engine" / "src"
    if not src.is_dir():
        print(f"no games engine at {src}")
        return 1
    dst.mkdir(parents=True, exist_ok=True)
    for name in FILES:
        shutil.copy2(src / name, dst / name)
    common = dst / "games_common.cpp"
    text = common.read_text()
    # the picker: the other games' makers and make_game()
    text = re.sub(r"std::unique_ptr<Game> make_\w+\(\);\n", "", text)
    text = re.sub(r"\nstd::unique_ptr<Game> make_game\(int index\)\n\{.*?\n\}\n", "\n", text, flags=re.S)
    common.write_text(text)
    print(f"copied {len(FILES)} files from {src}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
