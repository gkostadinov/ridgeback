#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""The README's pictures, made again from their scenes.

It builds rb-showcase (this folder) out of tree, always as a Release build, renders each picture's scene into the build
folder and encodes it into docs/media: the animation as a GIF (ffmpeg, one palette from all of its frames, no dither),
the views, the frames, the logo and the social preview as 8-bit PNGs (ImageMagick, no metadata), the map as WebP
(cwebp -q 80). Pictures are made again in a release's commit, not with every change. Four pictures in docs/media are
not made here: lampwork-template-*.png are copies of Lampwork's docs/media/template-*.png (made by Lampwork's own
tools/media/make_media.py from its four templates), for the README's section on the engine.

Where the pictures come from: the committed ones were made on arm64 macOS with Apple clang, a Release build. There a
run gives them back pixel for pixel. The engine and the game are built with -ffast-math, so another compiler, chip or
build type draws a few pixels at edges differently, and a newer encoder moves many pixels by a shade or two. So a
picture counts as the same, and its committed file is kept, when no frame has more than 0.2% of its pixels off by more
than 32 shades (of 255) in a channel, and no frame is off by more than 2 shades on average; --exact holds every pixel.
Measured on 2026-12-08 against the committed pictures: an x86_64 build and a Debug build (both Apple clang) were off
in at most 0.09% of a frame's pixels, and by at most 1.06 shades on average (the map, a lossy WebP). The social
preview's two lines of words are drawn from Inter by ImageMagick and FreeType, and that tolerance was measured on the
game's pixels only: another ImageMagick or FreeType may smooth the words' edges differently and --check call the
preview moved with the game unchanged. Look at it then, and make it again if only its words moved.

  python3 tools/showcase/make_media.py                  every picture
  python3 tools/showcase/make_media.py --only hero      one picture (or more: --only hero --only logo)
  python3 tools/showcase/make_media.py --sheet hero     a contact sheet of its scene and the others tried (or: all)
  python3 tools/showcase/make_media.py --check          render again, list the pictures whose pixels moved; writes
                                                        nothing in docs/media (exit 1 if any moved)
  python3 tools/showcase/make_media.py --only social-preview   the repository's social preview (docs/media), which the
                                                        owner uploads in the repository's Settings

The build folder is build-showcase/ (ignored by git) unless --build-dir names another. It needs CMake and a C++17
compiler, ffmpeg, ImageMagick 7 (magick) and cwebp. The whole set takes well under a minute.
"""

import argparse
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

# A picture counts as the same when no frame of it has more than CLOSE of its pixels off by more than SHADE in a
# channel, and none is off by more than MEAN shades on average (a colour moved all over; see the top).
SHADE = 32
CLOSE = 0.002
MEAN = 2.0


class Picture(NamedTuple):
    name: str  # its file in docs/media, without the type
    kind: str  # "gif" (a clip), "view" (a still with its bars cut off), "frame" (a still, whole), "logo", "map",
    # "social" (the social preview)
    scene: str  # rb-showcase's run script (gif, view, frame), its arguments (logo, map), or the pictures shown (social)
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
    # The gallery: moments the game has, each set up by the game's debug ops (Ridgeback::debug) and driven on from
    # there, the frame whole (its minimap and compass too) and each pixel doubled, as the panel shows it.
    Picture(
        "thunderstorm-pine-ridge",
        "frame",
        # a storm now (it builds for a minute, its lightning from half way); 342 steps after its 40th second, a
        # strike's first instant: the bolt, and the land lit by its flash
        "clock none; reset 1 played; debug 3 45; debug 5 30; run 40; steps 342",
        64 * KiB,
        others=(
            "clock none; reset 1 played; debug 3 45; debug 5 30; run 40; steps 729",
            "clock none; reset 1 played; debug 3 45; debug 5 30; run 40; steps 1124",
            "clock none; reset 1 played; debug 3 45; debug 5 30; run 70",
        ),
    ),
    Picture(
        "blizzard-frost-pass",
        "frame",
        "clock none; reset 1 played; debug 60 1; debug 64 3; debug 3 45; debug 5 30; run 70",
        64 * KiB,
        others=("clock none; reset 1 played; debug 60 1; debug 64 2; debug 3 45; debug 5 30; run 70",),
    ),
    Picture(
        "falling-star-larch-camp",
        "frame",
        # midnight at the first camp, the view turned to the cabin; the night's first falling star comes down at 20 s
        "clock none; reset 1 played; debug 3 2; look 0.75 0; run 19; steps 63",
        64 * KiB,
        others=(
            "clock none; reset 1 played; debug 3 2; look 0.75 0; run 19; steps 55",
            "clock none; reset 1 played; debug 3 2; look 0.75 0; run 19; steps 59",
            "clock none; reset 1 played; debug 3 2; look 0.75 0; run 19; steps 66",
        ),
    ),
    Picture(
        "winch-pine-ridge",
        "frame",
        # set down on a 55% grade facing up it, then the winch (the HUD's fourth button) on the pine nearest the
        # middle of the view
        "clock none; reset 1 played; debug 3 40; debug 21 55; steps 2; button 3; run 4",
        64 * KiB,
        others=(
            "clock none; reset 1 played; debug 3 40; debug 21 25; steps 2; button 3; run 4",
            "clock none; reset 1 played; debug 60 1; debug 64 1; debug 3 40; debug 21 60; steps 2; button 3; run 4",
            "clock none; reset 1 played; debug 3 40; button 3; run 3",
        ),
    ),
    Picture(
        "falls-birch-hollow",
        "frame",
        # set down 14 m down the stream from Birch Hollow's nearest falls, facing it, and the view turned a little so
        # that the falls, its water streaking down the rock, stands clear of the truck (head on, the truck hides the
        # stream and the compass's mark sits on the rock)
        "clock none; reset 1 played; debug 60 1; debug 64 1; debug 3 40; debug 40 14; look 0.12 0.05; run 3",
        64 * KiB,
        others=(
            "clock none; reset 1 played; debug 60 1; debug 64 1; debug 3 40; debug 40 18; run 3",
            "clock none; reset 1 played; debug 60 1; debug 64 1; debug 3 40; debug 40 12; run 3",
            "clock none; reset 1 played; debug 60 1; debug 64 1; debug 3 40; debug 40 14; look 0.15 0.1; run 3",
            "clock none; reset 1 played; debug 3 40; debug 40 25; run 3",
        ),
    ),
    Picture(
        "trail-devils-backbone",
        "frame",
        # a run on Devil's Backbone (trail 14), back at its 9th flag
        "clock none; reset 1 played; debug 60 1; debug 3 40; debug 8 158; run 1.5",
        64 * KiB,
        others=(
            "clock none; reset 1 played; debug 60 1; debug 3 40; debug 8 78; run 1.5",
            "clock none; reset 1 played; debug 60 1; debug 3 40; debug 8 204; run 1.5",
        ),
    ),
    # The repository's social preview, which the owner uploads in its Settings (Social preview); not in the README.
    Picture(
        "social-preview",
        "social",
        "falling-star-larch-camp trail-devils-backbone falls-birch-hollow thunderstorm-pine-ridge",
        900 * KiB,
        readme=False,
    ),
)

TYPE = {"gif": ".gif", "view": ".png", "frame": ".png", "logo": ".png", "map": ".webp", "social": ".png"}

# The social preview: 1280 x 640 (GitHub's size for it; under its 1 MB), on the store covers' dark green. The logo 4
# times larger and two lines under it on the left; the pictures its scene names on the right, two by two, each frame
# made 280 x 280.
SOCIAL_SIZE = "1280x640"
SOCIAL_GROUND = "#141c10"
SOCIAL_LINE = "A 3D open-world off-road game for the ESP32"
SOCIAL_SUB = "On the ESP-Mosaico board (ESP32-S31).\nIts engine grew into the Lampwork 3D Engine"
SOCIAL_TILE = 280
SOCIAL_TILES = ((648, 32), (944, 32), (648, 328), (944, 328))


def run(cmd: List[str], **kwargs) -> subprocess.CompletedProcess:
    try:
        return subprocess.run([str(c) for c in cmd], check=True, **kwargs)
    except FileNotFoundError:
        sys.exit(f"{cmd[0]} is not installed (make_media.py needs cmake, ffmpeg, magick and cwebp)")
    except subprocess.CalledProcessError as e:
        out = (e.stderr or b"").decode(errors="replace") if isinstance(e.stderr, bytes) else (e.stderr or "")
        sys.exit(f"failed ({e.returncode}): {' '.join(str(c) for c in cmd)}\n{out}")


def build(build_dir: Path) -> Path:
    """rb-showcase, built in build_dir/tool. Configured on every run, as a Release build: a build folder once
    configured for Debug would otherwise be built that way again."""
    tool_dir = build_dir / "tool"
    first = not (tool_dir / "CMakeCache.txt").exists()
    generator = ["-G", "Ninja"] if first and shutil.which("ninja") else []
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
    if p.kind in ("view", "frame"):
        run([tool, "run", "--out", out, f"{scene}; still frame"], capture_output=True)
        return out / "frame.ppm"
    if p.kind == "social":
        return social(tool, scene, out)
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
    elif p.kind == "frame":
        run(["magick", frame, "-sample", "200%", "-strip", *PNG, f"PNG24:{dest}"])
    elif p.kind == "social":
        shutil.copyfile(frame, dest)
    elif p.kind == "logo":
        run(["magick", frame, "-strip", *PNG, f"PNG32:{dest}"])
    else:
        run(["cwebp", "-quiet", "-q", "80", "-metadata", "none", frame, "-o", dest])


def frames(path: Path) -> List[Tuple[str, bytes]]:
    """What a picture shows: each frame's size and delay, and its pixels, decoded (8 bits RGBA)."""
    specs = run(["magick", path, "-coalesce", "-format", "%w %h %T;", "info:"], capture_output=True).stdout.decode()
    data = run(["magick", path, "-coalesce", "-depth", "8", "RGBA:-"], capture_output=True).stdout
    out = []
    at = 0
    for spec in filter(None, specs.split(";")):
        w, h, _ = (int(v) for v in spec.split())
        out.append((spec, data[at : at + w * h * 4]))
        at += w * h * 4
    return out


def compare(a: Path, b: Path) -> Tuple[bool, float, float]:
    """Whether b shows every pixel of a; if not, the largest share of a frame's pixels off by more than SHADE in a
    channel, and the most a frame is off on average, in shades (1.0 and 255 when the number of frames, their sizes or
    their delays differ)."""
    fa, fb = frames(a), frames(b)
    if [spec for spec, _ in fa] != [spec for spec, _ in fb]:
        return False, 1.0, 255.0
    exact = True
    share = mean = 0.0
    for (_, x), (_, y) in zip(fa, fb):
        if x == y:
            continue
        exact = False
        off = set()
        total = 0
        for at in range(0, len(x), 256):  # (runs of 64 pixels: most are the same, and are passed over whole)
            u, v = x[at : at + 256], y[at : at + 256]
            if u != v:
                d = [abs(s - t) for s, t in zip(u, v)]
                total += sum(d)
                off.update((at + i) >> 2 for i, e in enumerate(d) if e > SHADE)
        share = max(share, len(off) / (len(x) // 4))
        mean = max(mean, total / len(x))
    return exact, share, mean


def social(tool: Path, names: str, work: Path) -> Path:
    """The social preview, made in the folder work (out of the pictures its scene names, each rendered there afresh);
    returns it."""
    logo = render(tool, Picture("logo", "logo", "", 0), "logo --scale 4", work / "logo")
    words = ["-background", "none", "-font", FONT]
    cmd = ["magick", "-size", SOCIAL_SIZE, f"xc:{SOCIAL_GROUND}", logo, "-geometry", "+52+168", "-composite"]
    cmd += ["(", "-size", "540x", *words, "-pointsize", "36", "-fill", "#e8e2cc", f"caption:{SOCIAL_LINE}", ")"]
    cmd += ["-geometry", "+60+318", "-composite"]
    cmd += ["(", "-size", "520x", *words, "-pointsize", "22", "-fill", "#a29e8e", f"caption:{SOCIAL_SUB}", ")"]
    cmd += ["-geometry", "+60+440", "-composite"]
    pictures = {p.name: p for p in PICTURES}
    for name, (x, y) in zip(names.split(), SOCIAL_TILES):
        p = pictures[name]
        frame = render(tool, p, p.scene, work / name)
        look = ["-sample", "200%", "-filter", "box", "-resize", f"{SOCIAL_TILE}x{SOCIAL_TILE}"]
        cmd += ["(", frame, *look, ")", "-geometry", f"+{x}+{y}", "-composite"]
    dest = work / "social.png"
    run([*cmd, "-strip", *PNG, f"PNG24:{dest}"])
    return dest


def make(tool: Path, pictures: List[Picture], build_dir: Path, check: bool, exact: bool) -> int:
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
        identical, share, mean = compare(committed, dest) if committed.exists() else (False, 1.0, 255.0)
        same = identical or (share <= CLOSE and mean <= MEAN and not exact)
        size = (committed if same else dest).stat().st_size
        note = ""
        if committed.exists() and not identical:
            off = "under 0.01%" if share < 0.0001 else f"{share:.2%}"
            note = f" ({off} of a frame's pixels off, {mean:.2f} shades on average)"
            note = note if mean < 255 else " (its frames differ in number, size or delay)"
        if check:
            state = ("same" if same else "MOVED" if committed.exists() else "MISSING") + note
        else:
            state = ("kept" if same else "written") + note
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
        if p.kind == "social":  # (made of the others: no scenes of its own)
            continue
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
                elif p.kind == "frame":
                    look = ["-sample", "200%"]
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
    if not blocks:
        sys.exit("no contact sheet for the social preview: it is made of the other pictures")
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
    ap.add_argument("--exact", action="store_true", help="a picture is the same only when every pixel is")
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
    return make(tool, pictures, build_dir, args.check, args.exact)


if __name__ == "__main__":
    sys.exit(main())
