#!/usr/bin/env python3
"""Copy the games engine and Ridgeback from this repository into a Glimdock
checkout's Games app (components/games_app/src), which builds them in tree
until it takes them as components:

    python3 tools/sync_to_glimdock.py ../glimdock-mosaico

This repository is where the engine and the games are edited.
"""
import pathlib
import shutil
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
PARTS = {"games_engine": None, "game_ridgeback": {"game_ridgeback.h"}}  # what stays here only


def main() -> int:
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    dst = pathlib.Path(sys.argv[1]) / "components" / "games_app" / "src"
    if not dst.is_dir():
        print(f"no Games app at {dst}")
        return 1
    n = 0
    for part, keep in PARTS.items():
        for f in sorted((ROOT / "components" / part).iterdir()):
            if f.suffix not in (".h", ".cpp") or (keep and f.name in keep):
                continue
            shutil.copy2(f, dst / f.name)
            n += 1
    print(f"copied {n} files into {dst}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
