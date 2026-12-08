#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""The README's pictures, made again from their scenes.

It builds rb-showcase (this folder) out of tree, renders each picture's scene into the build folder and encodes it
into docs/media: the animation as a GIF (ffmpeg, one palette from all of its frames, no dither), the views and the logo
as 8-bit PNGs (ImageMagick, no metadata), the map as WebP (cwebp -q 80). A committed picture whose decoded pixels come
out the same is kept as it is, so a newer encoder never churns the history. Pictures are made again in a release's
commit, not with every change.

  python3 tools/showcase/make_media.py                  every picture
  python3 tools/showcase/make_media.py --only hero      one picture (or more: --only hero --only logo)
  python3 tools/showcase/make_media.py --sheet hero     a contact sheet of its scene and the others tried (or: all)
  python3 tools/showcase/make_media.py --check          render again, list the pictures whose pixels moved; writes
                                                        nothing in docs/media (exit 1 if any moved)

The build folder is build-showcase/ (ignored by git) unless --build-dir names another. It needs CMake and a C++17
compiler, ffmpeg, ImageMagick 7 (magick) and cwebp. The whole set takes well under a minute.
"""

import argparse
import hashlib
import shutil
import subprocess
import sys
import textwrap
from pathlib import Path
from typing import List, NamedTuple, Tuple

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
MEDIA = ROOT / "docs" / "media"
FONT = ROOT / "components" / "app_rb_hud" / "fonts" / "Inter-SemiBold.ttf"

KiB = 1 << 10
MiB = 1 << 20
FILE_CAP = 3 * MiB  # any one picture
README_CAP = 7 * MiB  # all of the README's pictures together

# A view's frame: 240 x 240 with the letterbox bars of a summit's or a place's view (24 rows each), cut off and the
# rest made 4 times larger, each game pixel a 4 x 4 square.
VIEW_CROP = "240x192+0+24"
VIEW_SCALE = 4
PNG = ["-define", "png:compression-level=9"]


class Picture(NamedTuple):
    name: str  # its file in docs/media, without the type
    kind: str  # "gif" (a clip), "view" (a still with its bars cut off), "logo", "map"
    scene: str  # rb-showcase's run script (gif, view) or its arguments (logo, map)
    budget: int  # bytes
    readme: bool = True  # shown in the README (counted against README_CAP)
    others: Tuple[str, ...] = ()  # other scenes tried for it, for --sheet


# Every committed picture. Alt text and captions live in the Markdown, where they are read. The scenes run without a
# clock (the far land at the board's driving reach, 112 m), so every run is the same, byte for byte.
PICTURES = (
    Picture("logo", "logo", "logo --scale 7", 32 * KiB),
    Picture(
        "hero",
        "gif",
        "clock none; reset 1 demo; debug 3 42; run 9.5; clip hero 6 2",
        int(2.5 * MiB),
        others=(
            "clock none; reset 1 demo; debug 3 42; run 3.5; clip hero 6 2",
            "clock none; reset 1 demo; debug 3 42; run 15.5; clip hero 6 2",
            "clock none; reset 1 demo; debug 3 70; run 9.5; clip hero 6 2",
        ),
    ),
    Picture(
        "region-pine-ridge",
        "view",
        "clock none; reset 1 played; debug 3 42; debug 1 1; steps 661",
        64 * KiB,
        others=(
            "clock none; reset 1 played; debug 3 42; debug 1 1; steps 541",
            "clock none; reset 1 played; debug 3 42; debug 1 1; steps 901",
            "clock none; reset 1 played; debug 3 42; debug 1 23; steps 661",
        ),
    ),
    Picture(
        "region-birch-hollow",
        "view",
        "clock none; reset 1 played; debug 60 1; debug 3 38; debug 41 40; debug 1 36; steps 541",
        64 * KiB,
        others=(
            "clock none; reset 1 played; debug 60 1; debug 3 38; debug 41 40; debug 1 14; steps 541",
            "clock none; reset 1 played; debug 60 1; debug 3 38; debug 41 40; debug 1 25; steps 541",
            "clock none; reset 1 played; debug 60 1; debug 3 38; debug 41 40; debug 1 47; steps 541",
        ),
    ),
    Picture(
        "region-red-mesa",
        "view",
        "clock none; reset 1 played; debug 67 25; steps 931",
        64 * KiB,
        others=(
            "clock none; reset 1 played; debug 67 25; steps 371",
            "clock none; reset 1 played; debug 67 25; steps 661",
            "clock none; reset 1 played; debug 67 25; steps 1201",
        ),
    ),
    Picture(
        "region-frost-pass",
        "view",
        "clock none; reset 1 played; debug 60 1; debug 1 8; debug 3 40; run 9",
        64 * KiB,
        others=(
            "clock none; reset 1 played; debug 60 1; debug 1 30; debug 3 40; run 9",
            "clock none; reset 1 played; debug 60 1; debug 1 9; debug 3 40; run 9",
            "clock none; reset 1 played; debug 60 1; debug 1 8; debug 3 40; run 15",
        ),
    ),
    Picture("land-first", "map", "atlas --land 0 --marks 1", 640 * KiB, others=("atlas --land 0 --marks 0",)),
)

TYPE = {"gif": ".gif", "view": ".png", "logo": ".png", "map": ".webp"}


def run(cmd: List[str], **kwargs) -> subprocess.CompletedProcess:
    try:
        return subprocess.run([str(c) for c in cmd], check=True, **kwargs)
    except FileNotFoundError:
        sys.exit(f"{cmd[0]} is not installed (make_media.py needs cmake, ffmpeg, magick and cwebp)")
    except subprocess.CalledProcessError as e:
        out = (e.stderr or b"").decode(errors="replace") if isinstance(e.stderr, bytes) else (e.stderr or "")
        sys.exit(f"failed ({e.returncode}): {' '.join(str(c) for c in cmd)}\n{out}")


def build(build_dir: Path) -> Path:
    """rb-showcase, built (configured the first time) in build_dir/tool."""
    tool_dir = build_dir / "tool"
    if not (tool_dir / "CMakeCache.txt").exists():
        generator = ["-G", "Ninja"] if shutil.which("ninja") else []
        run(["cmake", "-S", HERE, "-B", tool_dir, "-DCMAKE_BUILD_TYPE=Release", *generator], capture_output=True)
    run(["cmake", "--build", tool_dir, "--parallel"], capture_output=True)
    return tool_dir / "rb-showcase"


def clip_of(scene: str) -> Tuple[str, int]:
    """A gif scene's clip: its name and how many steps a frame (30 steps a second)."""
    for command in scene.split(";"):
        words = command.split()
        if words and words[0] == "clip":
            return words[1], int(words[3])
    sys.exit(f"no clip in the scene: {scene}")


def render(tool: Path, p: Picture, scene: str, out: Path) -> Path:
    """The scene rendered into the folder out; returns its frame (a gif's first frame)."""
    if out.exists():
        shutil.rmtree(out)
    out.mkdir(parents=True)
    if p.kind == "gif":
        run([tool, "run", "--out", out, scene], capture_output=True)
        return out / f"{clip_of(scene)[0]}-0000.ppm"
    if p.kind == "view":
        run([tool, "run", "--out", out, f"{scene}; still frame"], capture_output=True)
        return out / "frame.ppm"
    frame = out / ("logo.pam" if p.kind == "logo" else "map.ppm")
    run([tool, *scene.split(), "--out", frame], capture_output=True)
    return frame


def encode(p: Picture, scene: str, frame: Path, dest: Path) -> None:
    if p.kind == "gif":
        name, every = clip_of(scene)
        graph = (
            "scale=iw*2:ih*2:flags=neighbor,split[a][b];[a]palettegen=max_colors=256:stats_mode=full[p];"
            "[b][p]paletteuse=dither=none:diff_mode=rectangle"
        )
        source = ["-framerate", f"{30 / every:g}", "-i", frame.parent / f"{name}-%04d.ppm"]
        run(["ffmpeg", "-v", "error", "-y", *source, "-filter_complex", graph, "-loop", "0", dest])
    elif p.kind == "view":
        scale = f"{VIEW_SCALE * 100}%"
        run(["magick", frame, "-crop", VIEW_CROP, "+repage", "-sample", scale, "-strip", *PNG, f"PNG24:{dest}"])
    elif p.kind == "logo":
        run(["magick", frame, "-strip", *PNG, f"PNG32:{dest}"])
    else:
        run(["cwebp", "-quiet", "-q", "80", "-metadata", "none", frame, "-o", dest])


def pixels(path: Path) -> str:
    """What a picture shows, as one digest: its frames' sizes and delays and every pixel, decoded (8 bits RGBA)."""
    info = run(["magick", "identify", "-format", "%w %h %T;", path], capture_output=True).stdout
    h = hashlib.sha256(info)
    with subprocess.Popen(["magick", str(path), "-coalesce", "-depth", "8", "RGBA:-"], stdout=subprocess.PIPE) as proc:
        for chunk in iter(lambda: proc.stdout.read(1 << 20), b""):
            h.update(chunk)
    if proc.returncode:
        sys.exit(f"magick could not decode {path}")
    return h.hexdigest()


def make(tool: Path, pictures: List[Picture], build_dir: Path, check: bool) -> int:
    made = []
    for p in pictures:
        frame = render(tool, p, p.scene, build_dir / "raw" / p.name)
        dest = build_dir / "encoded" / f"{p.name}{TYPE[p.kind]}"
        dest.parent.mkdir(parents=True, exist_ok=True)
        encode(p, p.scene, frame, dest)
        made.append((p, dest))
    # the budgets, before anything is written
    over = []
    for p, dest in made:
        size = dest.stat().st_size
        if size > min(p.budget, FILE_CAP):
            over.append(f"{p.name}: {size} bytes, over its budget of {min(p.budget, FILE_CAP)}")
    total = 0
    for p in PICTURES:
        if p.readme:
            fresh = [dest for q, dest in made if q is p]
            committed = MEDIA / f"{p.name}{TYPE[p.kind]}"
            path = fresh[0] if fresh else committed
            total += path.stat().st_size if path.exists() else 0
    if total > README_CAP:
        over.append(f"the README's pictures: {total} bytes together, over {README_CAP}")
    for line in over:
        print(line)
    moved = []
    for p, dest in made:
        committed = MEDIA / dest.name
        same = committed.exists() and pixels(committed) == pixels(dest)
        size = (committed if same else dest).stat().st_size
        if check:
            state = "same" if same else "MOVED" if committed.exists() else "MISSING"
        else:
            state = "kept (its pixels are the same)" if same else "written"
            if not same and not over:
                MEDIA.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(dest, committed)
        if not same:
            moved.append(p.name)
        print(f"{dest.name:28} {size:9} bytes  {state}")
    print(f"the README's pictures: {total} bytes together (at most {README_CAP})")
    if over:
        print("nothing written: a picture is over its budget" if not check else "over budget")
        return 1
    if check and moved:
        print("pixels moved: " + ", ".join(moved) + " (make them again with make_media.py, in a release's commit)")
        return 1
    return 0


def label(text: str, width: int = 58) -> str:
    """A scene for a contact sheet's label: wrapped, and safe from ImageMagick's escapes."""
    return "\n".join(textwrap.wrap(text.replace("clock none; ", ""), width)).replace("%", "%%")


def sheet(tool: Path, pictures: List[Picture], build_dir: Path, out: Path) -> int:
    """A contact sheet: each picture's scene first, then the others tried, labelled with their scenes. Views at twice
    their size with the bars cut off, a clip as four of its frames, the logo and the map as they are (maps side by side
    at two thirds)."""
    work = build_dir / "sheet"
    style = ["-font", FONT, "-pointsize", "15", "-fill", "#e8e2cc", "-background", "#14161a"]
    blocks = []
    for p in pictures:
        scenes = (p.scene, *p.others)
        rows = []
        tiles = []
        for k, scene in enumerate(scenes):
            frame = render(tool, p, scene, work / p.name / str(k))
            title = label(("chosen: " if k == 0 else f"other {k}: ") + scene)
            if p.kind != "gif":
                tile = frame.with_suffix(".png")
                if p.kind == "view":
                    look = ["-crop", VIEW_CROP, "+repage", "-sample", "200%"]
                else:
                    look = ["-background", "#14161a", "-flatten", *(["-resize", "66.67%"] if p.others else [])]
                run(["magick", frame, *look, tile])
                tiles += ["-label", title, tile]
            else:
                picks = sorted(frame.parent.glob(f"{clip_of(scene)[0]}-*.ppm"))
                picks = [picks[(len(picks) - 1) * i // 3] for i in range(4)]
                row = work / p.name / f"row{k}.png"
                cells = []
                for f in picks:
                    cells += ["-label", f"frame {f.stem[-4:]}", f]
                grid = ["-filter", "point", "-geometry", "480x480+6+6", "-tile", "4x1"]
                run(["magick", "montage", *style, *cells, *grid, row])
                top = ["-gravity", "northwest", "-splice", "0x48"]
                run(["magick", row, *style, *top, "-annotate", "+8+6", title, row])
                rows.append(row)
        if tiles:
            row = work / p.name / "row.png"
            run(["magick", "montage", *style, *tiles, "-geometry", "+6+6", "-tile", f"{len(scenes)}x1", row])
            rows.append(row)
        block = work / f"{p.name}.png"
        name = f"{p.name}{TYPE[p.kind]}"
        top = ["-gravity", "northwest", "-splice", "0x34", "-pointsize", "22"]
        run(["magick", *style, *rows, "-append", *top, "-annotate", "+8+4", name, block])
        blocks.append(block)
    out.parent.mkdir(parents=True, exist_ok=True)
    run(["magick", *style, *blocks, "-gravity", "northwest", "-append", "-strip", *PNG, f"PNG24:{out}"])
    print(f"{out}: {out.stat().st_size} bytes")
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--only", action="append", metavar="NAME", help="this picture only (may be given again)")
    ap.add_argument("--sheet", metavar="NAME", help="a contact sheet of NAME's scene and the others tried (all: every)")
    ap.add_argument("--sheet-out", type=Path, metavar="PATH", help="where the contact sheet goes")
    ap.add_argument("--check", action="store_true", help="render again and list what moved; write nothing")
    ap.add_argument("--build-dir", type=Path, default=ROOT / "build-showcase", help="default: build-showcase/")
    args = ap.parse_args()
    names = {p.name for p in PICTURES}
    wanted = args.only or ([] if not args.sheet or args.sheet == "all" else [args.sheet])
    for name in wanted:
        if name not in names:
            sys.exit(f"no picture {name!r}; there are: {', '.join(sorted(names))}")
    pictures = [p for p in PICTURES if not wanted or p.name in wanted]
    build_dir = args.build_dir.resolve()
    tool = build(build_dir)
    if args.sheet:
        out = args.sheet_out or build_dir / f"sheet-{args.sheet}.png"
        return sheet(tool, pictures, build_dir, out.resolve())
    return make(tool, pictures, build_dir, args.check)


if __name__ == "__main__":
    sys.exit(main())
