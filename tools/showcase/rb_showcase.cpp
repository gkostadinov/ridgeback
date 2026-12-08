// SPDX-License-Identifier: Apache-2.0
// rb-showcase: Ridgeback's pictures for the docs, drawn on a desktop. The game runs through its public Game API alone
// (make_ridgeback, reset, step, debug, render, hud), driven by a short scene script; a land's map is drawn from World's
// own data; the logo and the map's words go through the app's HUD drawing (app_rb_hud's rb_draw.cpp and its baked
// Inter). Frames are PPM (the game's own 240 x 240), the logo PAM (with its alpha); a run gives the same bytes every
// time. make_media.py, beside it, turns them into the README's pictures.
//
//   rb-showcase run [--out DIR] 'SCRIPT'                      a scene, its commands split by ';' or new lines
//   rb-showcase atlas [--land N] [--marks 0|1] [--out FILE]   a land from above, 1 px a metre (land 0: the first)
//   rb-showcase logo [--scale S] [--out FILE]                 the title's emblem and name, S times their pixels
//   rb-showcase list                                          the first land's places, summits and trails, by the
//                                                             numbers the debug ops take
//
// A scene's commands:
//   clock none|fake|real    the drawing clock, before reset. none (the default): the far land held at the driving reach
//                           (112 m) from the first frame, as on the board while driving. fake: a microsecond a call,
//                           every frame quick, so the far land grows (to 224 m in a view: more than the board shows).
//                           real: the desktop's own clock (quick as well).
//   bot [0|1]               the next reset's run driven by the game's own pilot
//   reset SEED demo|played  a new game: the title's demo, or a played run with its first camp card closed as a player
//                           would close it
//   debug OP ARG            the game's developer shortcut (Ridgeback::debug); what it did printed
//   input X Y               steering held from now on (-1..1; Y the pedal)
//   look LX LY, nolook      a finger held down and dragged to LX, LY (-1..1): the view turned; the finger lifted
//   tap X Y                 a step with a quick tap at frame pixel X, Y
//   button N, choice N      a step with the HUD's button N tapped, or the card's row N (-2: closed)
//   steps N, run S          N steps more, or S seconds at 30 steps a second, each one drawn
//   quiet                   steps until no message would be showing (the app shows one 2 s and 35 ms a character)
//   still NAME              the last frame: DIR/NAME.ppm
//   clip NAME S EVERY       S seconds more, every EVERYth step's frame written: DIR/NAME-0000.ppm, NAME-0001.ppm ...
// Each still and clip prints the HUD's line and title and the far land's reach.
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <chrono>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "game_ridgeback.h"
#include "rb_draw.h"
#include "rb_icons.h"
#include "ridgeback.h"

namespace {

constexpr float DT = 1.0f / 30;

// ---- output ------------------------------------------------------------------------------------
int64_t fake_us = 0;
int64_t fake_clock()
{
    return fake_us += 1;
}
int64_t real_clock()
{
    return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// An image as PPM (3 channels) or PAM with its alpha (4).
bool write_image(const std::string &path, int w, int h, int channels, const std::vector<uint8_t> &px)
{
    FILE *o = fopen(path.c_str(), "wb");
    if (!o) {
        fprintf(stderr, "can't write %s\n", path.c_str());
        return false;
    }
    if (channels == 3) {
        fprintf(o, "P6\n%d %d\n255\n", w, h);
    } else {
        fprintf(o, "P7\nWIDTH %d\nHEIGHT %d\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n", w, h);
    }
    const bool wrote = fwrite(px.data(), 1, px.size(), o) == px.size();
    if (fclose(o) != 0 || !wrote) {
        fprintf(stderr, "can't write %s\n", path.c_str());
        return false;
    }
    return true;
}

// An RGB565 colour as the panel shows it, 8 bits a channel.
void rgb888(uint16_t c, uint8_t *px)
{
    px[0] = uint8_t(((c >> 11) & 31) * 255 / 31), px[1] = uint8_t(((c >> 5) & 63) * 255 / 63), px[2] = uint8_t((c & 31) * 255 / 31);
}

// The HUD's layer (480 x 480, as on the board), to draw into with rb_draw and read back.
struct Layer {
    std::vector<uint16_t> color = std::vector<uint16_t>(size_t(RB_OVERLAY_W) * RB_OVERLAY_H);
    std::vector<uint8_t> alpha = std::vector<uint8_t>(size_t(RB_OVERLAY_W) * RB_OVERLAY_H);
    std::vector<uint16_t> blocks = std::vector<uint16_t>(RB_OVERLAY_H);
    std::vector<uint8_t> shade = std::vector<uint8_t>(RB_OVERLAY_H, 32);
    rb_overlay_t o{color.data(), alpha.data(), blocks.data(), shade.data()};

    void clear()
    {
        std::fill(color.begin(), color.end(), 0);
        std::fill(alpha.begin(), alpha.end(), 0);
        std::fill(blocks.begin(), blocks.end(), 0);
        std::fill(shade.begin(), shade.end(), 32);
    }
    // The box round everything drawn (w 0: nothing).
    void bounds(int *x0, int *y0, int *w, int *h) const
    {
        int a = RB_OVERLAY_W, b = RB_OVERLAY_H, c = -1, d = -1;
        for (int y = 0; y < RB_OVERLAY_H; ++y) {
            for (int x = 0; x < RB_OVERLAY_W; ++x) {
                if (alpha[size_t(y) * RB_OVERLAY_W + x]) {
                    a = std::min(a, x), b = std::min(b, y), c = std::max(c, x), d = std::max(d, y);
                }
            }
        }
        *x0 = a, *y0 = b, *w = c < 0 ? 0 : c - a + 1, *h = d < 0 ? 0 : d - b + 1;
    }
};

// ---- run: a scene ------------------------------------------------------------------------------
struct Scene {
    std::string dir = ".";
    std::unique_ptr<games::Game> g;
    std::vector<uint16_t> frame = std::vector<uint16_t>(size_t(games::W) * games::H);
    games::Input held;
    bool looking = false, bot = false, clock_set = false;
    float lx = 0, ly = 0;
    long steps = 0;
    uint32_t toast_seq = 0;  // the last message, as the app would show it: from which step, for how long
    long toast_at = 0;
    float toast_for = 0;

    void step(games::Input in)
    {
        in.look = looking, in.look_x = lx, in.look_y = ly;
        in.absolute = true;  // (steering by tilt: a drag is a look)
        g->step(DT, in);
        g->take_events();
        g->render(frame.data());
        ++steps;
        games::Hud h;
        g->hud(&h);
        if (h.toast_seq != toast_seq) {
            toast_seq = h.toast_seq, toast_at = steps, toast_for = 2 + 0.035f * float(strlen(h.toast));
        }
    }
    bool message_up() const
    {
        games::Hud h;
        g->hud(&h);
        return h.toast[0] && float(steps - toast_at) * DT < toast_for;
    }
    std::vector<uint8_t> rgb() const
    {
        std::vector<uint8_t> px(size_t(games::W) * games::H * 3);
        const bool t = g->transposed();
        for (int y = 0; y < games::H; ++y) {
            for (int x = 0; x < games::W; ++x) {
                rgb888(frame[t ? size_t(x) * games::H + y : size_t(y) * games::W + x], &px[(size_t(y) * games::W + x) * 3]);
            }
        }
        return px;
    }
    // What the HUD says now and how far the land is drawn.
    void tell(const std::string &what)
    {
        games::Hud h;
        g->hud(&h);
        char prof[1024];
        g->profile(prof, sizeof(prof));
        const char *far = strstr(prof, "far ");
        printf("%s: step %ld, far %d m, line \"%s\", title \"%s\"", what.c_str(), steps, far ? atoi(far + 4) : -1, h.line, h.title);
        if (h.subtitle[0]) {
            printf(" \"%s\"", h.subtitle);
        }
        if (message_up()) {
            printf(", message \"%s\"", h.toast);
        }
        printf("\n");
    }
    bool write(const std::string &name)
    {
        return write_image(dir + "/" + name + ".ppm", games::W, games::H, 3, rgb());
    }
};

bool command(Scene &s, const std::string &line)
{
    std::istringstream is(line);
    std::string cmd;
    if (!(is >> cmd) || cmd[0] == '#') {
        return true;
    }
    if (!s.g && cmd != "clock" && cmd != "reset" && cmd != "bot") {
        fprintf(stderr, "reset first (%s)\n", cmd.c_str());
        return false;
    }
    bool ok = true;
    if (cmd == "clock") {
        std::string which;
        is >> which;
        if (s.g || (which != "none" && which != "fake" && which != "real")) {
            fprintf(stderr, "clock none|fake|real, before reset\n");
            return false;
        }
        games::clock_us = which == "real" ? real_clock : which == "fake" ? fake_clock : nullptr;
    } else if (cmd == "bot") {
        int on = 1;
        is >> on;
        s.bot = on != 0;
    } else if (cmd == "reset") {
        unsigned seed = 1;
        std::string how;
        ok = bool(is >> seed >> how) && (how == "demo" || how == "played");
        if (ok) {
            const bool demo = how == "demo";
            s.g = games::make_ridgeback();
            s.g->set_bot(s.bot);
            s.g->reset(seed, demo);
            if (!demo && !s.bot) {  // (the first camp card, closed as the player would: two steps, not drawn)
                s.g->step(DT, {});
                games::Input shut;
                shut.choice = -2;
                s.g->step(DT, shut);
                s.g->take_events();
            }
            games::Hud h;
            s.g->hud(&h);
            s.toast_seq = h.toast_seq, s.toast_at = 0, s.toast_for = 2 + 0.035f * float(strlen(h.toast));
            printf("reset %u %s%s\n", seed, how.c_str(), s.bot ? " (the bot driving)" : "");
        }
    } else if (cmd == "debug") {
        int op = 0, arg = 0;
        ok = bool(is >> op >> arg);
        if (ok) {
            const bool done = s.g->debug(op, arg);
            games::Hud h;
            s.g->hud(&h);
            printf("debug %d %d: %s", op, arg, done ? "done" : "NOT DONE");
            if (h.toast_seq != s.toast_seq && h.toast[0]) {
                printf(", message \"%s\"", h.toast);
            }
            printf("\n");
        }
    } else if (cmd == "input") {
        ok = bool(is >> s.held.x >> s.held.y);
    } else if (cmd == "look") {
        ok = bool(is >> s.lx >> s.ly);
        s.looking = true;
    } else if (cmd == "nolook") {
        s.looking = false;
    } else if (cmd == "tap" || cmd == "button" || cmd == "choice") {
        games::Input in = s.held;
        ok = cmd == "tap" ? bool(is >> in.tap_x >> in.tap_y) : cmd == "button" ? bool(is >> in.button) : bool(is >> in.choice);
        if (ok) {
            s.step(in);
        }
    } else if (cmd == "steps" || cmd == "run") {
        float n = 0;
        ok = bool(is >> n) && n >= 0;
        for (int i = 0, k = cmd == "run" ? int(n * 30 + 0.5f) : int(n); ok && i < k; ++i) {
            s.step(s.held);
        }
    } else if (cmd == "quiet") {
        for (int i = 0; i < 30 * 60 && s.message_up(); ++i) {
            s.step(s.held);
        }
    } else if (cmd == "still") {
        std::string name;
        ok = bool(is >> name) && s.write(name);
        if (ok) {
            s.tell("still " + name);
        }
    } else if (cmd == "clip") {
        std::string name;
        float secs = 0;
        int every = 0;
        ok = bool(is >> name >> secs >> every) && every > 0;
        int n = 0;
        const long first = s.steps + 1;
        for (int i = 0, k = int(secs * 30 + 0.5f); ok && i < k; ++i) {
            s.step(s.held);
            if (i % every == 0) {
                char num[16];
                snprintf(num, sizeof(num), "-%04d", n++);
                ok = s.write(name + num);
            }
        }
        if (ok) {
            char what[256];
            snprintf(what, sizeof(what), "clip %s: %d frames from step %ld, %g a second", name.c_str(), n, first, 30.0 / every);
            s.tell(what);
        }
    } else {
        fprintf(stderr, "unknown command: %s\n", cmd.c_str());
        return false;
    }
    if (!ok) {
        fprintf(stderr, "can't do: %s\n", line.c_str());
    }
    return ok;
}

int run(const std::string &dir, std::string script)
{
    for (char &c : script) {
        c = c == ';' ? '\n' : c;
    }
    Scene s;
    s.dir = dir;
    std::istringstream lines(script);
    std::string line;
    while (std::getline(lines, line)) {
        if (!command(s, line)) {
            return 1;
        }
    }
    return 0;
}

// ---- atlas: a land from above -------------------------------------------------------------------
// Drawn straight from World's own data (its cells' colours and normals, trees, rocks, water, trails, places, summits,
// passes) at 1 px a metre, turned so the journey runs left to right (z to the right, x down: the game's map turned a
// quarter clockwise), under a band with the regions' names. The places' badges are as the app's map has them; the
// camps' and summits' names go beside their badges where they cover no other name or badge, else on another side, else
// nowhere (each one dropped is printed).
using namespace games;
using namespace games::rb;

constexpr int HEAD = 56;                         // the band with the regions' names
constexpr int IW = int(WORLD_Z), IH = int(2 * HALF_W) + HEAD;
constexpr float BADGE_R = 15;
constexpr uint32_t CREAM = 0xF7F0E0, DARK = 0x1A120C, LEATHER_D = 0x2C1D12;
constexpr rb_text_size_t WORDS = RB_TEXT_28;  // (about 16 px high in a README's 830 px column)

struct Canvas {
    std::vector<float> px = std::vector<float>(size_t(IW) * IH * 3);  // RGB 0..255

    void put(int u, int v, uint32_t c, float a = 1)
    {
        if (u < 0 || v < 0 || u >= IW || v >= IH) {
            return;
        }
        float *p = &px[(size_t(v) * IW + u) * 3];
        p[0] += (float(c >> 16 & 255) - p[0]) * a, p[1] += (float(c >> 8 & 255) - p[1]) * a, p[2] += (float(c & 255) - p[2]) * a;
    }
    void disc(float cu, float cv, float rad, uint32_t c, float a)
    {
        for (int v = int(cv - rad - 1); v <= int(cv + rad + 1); ++v) {
            for (int u = int(cu - rad - 1); u <= int(cu + rad + 1); ++u) {
                const float cov = std::clamp(rad - hypotf(float(u) + 0.5f - cu, float(v) + 0.5f - cv) + 0.5f, 0.f, 1.f);
                if (cov > 0) {
                    put(u, v, c, a * cov);
                }
            }
        }
    }
    void icon(float cu, float cv, int id, uint32_t ink, uint32_t tone, int sc)
    {
        const int x0 = int(cu) - 6 * sc, y0 = int(cv) - 6 * sc;
        for (int y = 0; y < rb_icons::SIZE; ++y) {
            for (int x = 0; x < rb_icons::SIZE; ++x) {
                const char c = rb_icons::ART[id][y][x];
                for (int k = 0; (c == '#' || c == '+') && k < sc * sc; ++k) {
                    put(x0 + x * sc + k % sc, y0 + y * sc + k / sc, c == '#' ? ink : tone);
                }
            }
        }
    }
    std::vector<uint8_t> bytes() const
    {
        std::vector<uint8_t> out(px.size());
        for (size_t i = 0; i < px.size(); ++i) {
            out[i] = uint8_t(std::clamp(px[i] + 0.5f, 0.f, 255.f));
        }
        return out;
    }
};

void to_img(float x, float z, float *u, float *v)
{
    *u = z, *v = x + HALF_W + HEAD;
}

// Words in the app's Inter, as coverage: tight round the ink (lines split by '\n', centred on each other).
struct Words {
    int w = 0, h = 0;
    std::vector<uint8_t> a;
};
Words words(rb_text_size_t size, const char *text)
{
    static Layer layer;
    layer.clear();
    rb_text(&layer.o, size, 0, 0, RB_OVERLAY_W, RB_ALIGN_CENTER, 0xFFFFFF, 255, 1, 3, text);
    int x0, y0;
    Words out;
    layer.bounds(&x0, &y0, &out.w, &out.h);
    out.a.resize(size_t(out.w) * out.h);
    for (int y = 0; y < out.h; ++y) {
        for (int x = 0; x < out.w; ++x) {
            out.a[size_t(y) * out.w + x] = layer.alpha[size_t(y0 + y) * RB_OVERLAY_W + x0 + x];
        }
    }
    return out;
}

// Words in cream on a dark halo (they read over snow and over woods alike).
void stamp(Canvas &c, const Words &t, int x, int y, uint32_t ink, uint32_t halo)
{
    constexpr int R = 2;
    for (int j = -R; j < t.h + R; ++j) {
        for (int i = -R; i < t.w + R; ++i) {
            int cov = 0;
            for (int dy = -R; dy <= R; ++dy) {
                for (int dx = -R; dx <= R; ++dx) {
                    const int u = i + dx, v = j + dy;
                    if (dx * dx + dy * dy <= R * R + 1 && u >= 0 && v >= 0 && u < t.w && v < t.h) {
                        cov = std::max<int>(cov, t.a[size_t(v) * t.w + u]);
                    }
                }
            }
            c.put(x + i, y + j, halo, 0.8f * float(cov) / 255);
        }
    }
    for (int j = 0; j < t.h; ++j) {
        for (int i = 0; i < t.w; ++i) {
            c.put(x + i, y + j, ink, float(t.a[size_t(j) * t.w + i]) / 255);
        }
    }
}

struct Box {
    int x0, y0, x1, y1;  // [x0, x1) x [y0, y1)
    bool meets(const Box &b) const
    {
        return x0 < b.x1 && b.x0 < x1 && y0 < b.y1 && b.y0 < y1;
    }
};
struct Mark {
    float u, v;
    const char *name;  // (null: none shown)
};

int atlas(int land, bool marks, const std::string &out)
{
    std::unique_ptr<World> w(new World);
    const uint32_t seed = family_land(land);
    w->build(seed, land == 0 ? 0.f : std::min(1.f, 0.34f * float(land)), land != 0);  // (as the game makes each land)
    Canvas c;
    // the ground: each 2 m cell's two triangles in their own colours, lit by a sun low in the north-west of the picture
    const V3 L = norm(V3{-0.8f, 1.1f, -1.0f});
    for (int v = HEAD; v < IH; ++v) {
        for (int u = 0; u < IW; ++u) {
            const float z = float(u) + 0.5f, x = float(v - HEAD) + 0.5f - HALF_W;
            const int ci = int(floorf(x / CELL)), cj = int(floorf(z / CELL));
            const CellInfo &cell = w->cell(ci, cj);
            const float fx = x / CELL - float(ci), fz = z / CELL - float(cj);
            const int k = fx >= fz ? 0 : 1;  // (p00 p10 p11 | p00 p11 p01)
            uint32_t col = cell.col[k];
            const V3 n = cell.n[k];
            // (relief from the ground 3 m either way, heights doubled: the land's shape reads from above)
            const float e = 3, hx = w->ground(x + e, z) - w->ground(x - e, z), hz = w->ground(x, z + e) - w->ground(x, z - e);
            const V3 m = norm(V3{-hx * 2 / (2 * e), 1, -hz * 2 / (2 * e)});
            const float sun = std::max(0.f, m.x * L.x + m.y * L.y + m.z * L.z), flat = L.y;
            float lit = std::clamp(0.92f + 1.1f * (sun - flat), 0.45f, 1.25f) * (0.9f + 0.1f * std::max(0.f, n.x * L.x + n.y * L.y + n.z * L.z));
            if (cell.wet) {
                col = palette(region_at(z)).water, lit = 0.95f;
            }
            float *p = &c.px[(size_t(v) * IW + u) * 3];
            p[0] = std::min(255.f, float(col >> 16 & 255) * lit), p[1] = std::min(255.f, float(col >> 8 & 255) * lit);
            p[2] = std::min(255.f, float(col & 255) * lit);
        }
    }
    // rocks and trees, their shadows first (down and to the right of the picture, away from the sun)
    for (int pass = 0; pass < 2; ++pass) {
        for (int cj = 0; cj < int(WORLD_Z / CELL); ++cj) {
            for (int ci = int(-HALF_W / CELL); ci < int(HALF_W / CELL); ++ci) {
                const CellInfo &cell = w->cell(ci, cj);
                if (!cell.rock) {
                    continue;
                }
                float u, v;
                to_img(cell.rk.c.x, cell.rk.c.z, &u, &v);
                if (pass == 0) {
                    c.disc(u + cell.rk.r * 0.6f, v + cell.rk.r * 0.6f, cell.rk.r, 0x000000, 0.3f);
                } else {
                    c.disc(u, v, cell.rk.r, palette(cell.rk.region).rock[0], 1);
                }
            }
        }
        for (int bj = 0; bj < int(WORLD_Z / (CELL * 3)); ++bj) {
            for (int bi = int(-HALF_W / (CELL * 3)) - 1; bi <= int(HALF_W / (CELL * 3)); ++bi) {
                Tree t;
                if (!w->tree_in(bi, bj, &t)) {
                    continue;
                }
                float u, v;
                to_img(t.base.x, t.base.z, &u, &v);
                const float rad = (t.kind == 2 || t.kind == 3 ? 0.55f : 0.33f) * t.h * (t.kind == 3 ? 1.2f : 0.75f);
                if (pass == 0) {
                    c.disc(u + t.h * 0.45f, v + t.h * 0.45f, rad, 0x000000, 0.28f);
                } else {
                    c.disc(u, v, rad, t.tone, 1);
                    c.disc(u - rad * 0.3f, v - rad * 0.3f, rad * 0.45f, 0xFFFFFF, t.kind == 4 ? 0.55f : 0.12f);  // (snow on a snowy pine; a sunlit side)
                }
            }
        }
    }
    // the regions' names over their bands
    for (int v = 0; v < HEAD; ++v) {
        for (int u = 0; u < IW; ++u) {
            c.put(u, v, LEATHER_D);
        }
    }
    for (int r = 0; r < NREGIONS; ++r) {
        const Words t = words(WORDS, region_name(r));
        stamp(c, t, int(BAND * (float(r) + 0.5f)) - t.w / 2, (HEAD - t.h) / 2, CREAM, LEATHER_D);
    }
    int placed = 0, dropped = 0;
    if (marks) {
        // a badge as the app's map has them: a ring, a cream face, the picture
        std::vector<Mark> all;
        const auto badge = [&](V3 p, int id, uint32_t ring, const char *name) {
            float u, v;
            to_img(p.x, p.z, &u, &v);
            c.disc(u + 1.5f, v + 2.f, BADGE_R, 0x000000, 0.35f);
            c.disc(u, v, BADGE_R, ring, 1);
            c.disc(u, v, BADGE_R - 3, CREAM, 1);
            c.icon(u, v, id, 0x2A2017, 0xA08A6A, 2);
            all.push_back({u, v, name});
        };
        for (int k = 0; k + 1 < NREGIONS; ++k) {
            badge(w->gate(k), games::ICON_SIGN, 0x5F7F35, nullptr);
        }
        for (int i = 0; i < w->challenge_count(); ++i) {
            badge(w->challenge(i).flag[0], games::ICON_FLAG, 0xC4622D, nullptr);
        }
        for (int i = 0; i < w->landform_count(); ++i) {
            badge(w->summit(i), games::ICON_PEAK, 0x6B5944, w->summit_name(i));
        }
        static const uint8_t KIND_ICON[NKINDS] = {games::ICON_TENT, games::ICON_PIN, games::ICON_LAMP, games::ICON_HOUSE, games::ICON_TRUCK,
                                                  games::ICON_ARCH, games::ICON_WATER, games::ICON_TREE, games::ICON_WATER, games::ICON_CAMERA
                                                 };
        for (int s = 0; s < w->site_count(); ++s) {
            const Site &site = w->site(s);
            badge(site.p, KIND_ICON[site.kind % NKINDS], site.kind == CAMP ? 0xE0AC48 : 0x2A2017, site.kind == CAMP ? site_name(site.name) : nullptr);
        }
        // the names: the camps first, then the summits, each where it covers no other name or badge
        std::vector<Box> taken;
        for (const Mark &m : all) {
            taken.push_back({int(m.u - BADGE_R - 1), int(m.v - BADGE_R - 1), int(m.u + BADGE_R + 3), int(m.v + BADGE_R + 4)});
        }
        std::vector<size_t> order;
        for (int pass = 0; pass < 2; ++pass) {
            for (size_t i = 0; i < all.size(); ++i) {
                const bool camp = i >= size_t(NREGIONS - 1 + w->challenge_count() + w->landform_count());
                if (all[i].name && camp == (pass == 0)) {
                    order.push_back(i);
                }
            }
        }
        for (size_t i : order) {
            const Mark &m = all[i];
            // on one line, else on two (split where the longer is shortest)
            std::vector<std::string> forms = {m.name};
            const std::string name = m.name;
            size_t split = std::string::npos;
            for (size_t k = name.find(' '); k != std::string::npos; k = name.find(' ', k + 1)) {
                const auto longer = [&](size_t at) {
                    return std::max(rb_text_width(WORDS, name.substr(0, at).c_str()), rb_text_width(WORDS, name.substr(at + 1).c_str()));
                };
                split = split == std::string::npos || longer(k) < longer(split) ? k : split;
            }
            if (split != std::string::npos) {
                forms.push_back(name.substr(0, split) + "\n" + name.substr(split + 1));
            }
            // (within its own region's band first, so it is read as one of that region's, a little over its edge at most)
            const int band = region_at(m.u), b0 = int(BAND * float(band)) - 16, b1 = int(BAND * float(band + 1)) + 16;
            bool done = false;
            for (size_t f = 0; f < 2 * forms.size() && !done; ++f) {
                const bool anywhere = f >= forms.size();
                const Words t = words(WORDS, forms[f % forms.size()].c_str());
                // (beside it, right then left; under it, over it; then the same slid along that side; then a little
                // further out)
                const int cu = int(m.u), cv = int(m.v);
                struct Spot {
                    int x, y;
                    const char *side;
                };
                std::vector<Spot> spots;
                for (int far = 0; far < 3; ++far) {
                    const int gap = int(BADGE_R) + 6 + 10 * far;
                    for (int slide = 0; slide < 3; ++slide) {
                        const int dy = slide == 0 ? 0 : slide == 1 ? -(t.h / 2 + 4) : t.h / 2 + 4;
                        const int dx = slide == 0 ? 0 : slide == 1 ? t.w / 2 - 14 : 14 - t.w / 2;
                        spots.push_back({cu + gap, cv - t.h / 2 + dy, "right of"});
                        spots.push_back({cu - gap - t.w, cv - t.h / 2 + dy, "left of"});
                        spots.push_back({cu - t.w / 2 + dx, cv + gap, "below"});
                        spots.push_back({cu - t.w / 2 + dx, cv - gap - t.h, "above"});
                    }
                }
                for (const Spot &at : spots) {
                    const Box b{at.x - 4, at.y - 4, at.x + t.w + 4, at.y + t.h + 4};
                    bool clear = b.x0 >= 0 && b.x1 <= IW && b.y0 >= HEAD && b.y1 <= IH && (anywhere || (b.x0 >= b0 && b.x1 <= b1));
                    for (size_t j = 0; clear && j < taken.size(); ++j) {
                        clear = j == i || !b.meets(taken[j]);
                    }
                    if (clear) {
                        taken.push_back(b);
                        stamp(c, t, at.x, at.y, CREAM, DARK);
                        printf("name: %s (%s its badge at %d, %d%s%s)\n", m.name, at.side, cu, cv, f % forms.size() ? ", on two lines" : "",
                               anywhere ? ", past its region's edge" : "");
                        done = true;
                        break;
                    }
                }
            }
            if (!done) {
                printf("dropped: %s (no room round its badge at %d, %d)\n", m.name, int(m.u), int(m.v));
            }
            (done ? placed : dropped) += 1;
        }
    }
    if (!write_image(out, IW, IH, 3, c.bytes())) {
        return 1;
    }
    printf("land %d (seed %08x): %d places, %d summits, %d trails, %d passes; %d names, %d dropped; %s %d x %d\n", land, unsigned(seed),
           w->site_count(), w->landform_count(), w->challenge_count(), NREGIONS - 1, placed, dropped, out.c_str(), IW, IH);
    return 0;
}

// ---- logo: the title's emblem and name ----------------------------------------------------------
// As the title draws them (rb_play.cpp: the badge, the name beside it, its middle level with the badge's), through
// rb_draw, one pixel a pixel of their art; then scale times larger, on a clear background.
int logo(int scale, const std::string &out)
{
    Layer l;
    l.clear();
    constexpr int NAME_X = rb_icons::LOGO_SIZE + 9;  // (the title's gap, 29 panel pixels at 3x, near enough)
    rb_bitmap_pal(&l.o, 0, 0, 1, rb_icons::LOGO, rb_icons::LOGO_SIZE, rb_icons::LOGO_KEYS, rb_icons::LOGO_COLOURS, 255);
    rb_bitmap_pal(&l.o, NAME_X, (rb_icons::LOGO_SIZE - rb_icons::WORDMARK_H) / 2, 1, rb_icons::WORDMARK, rb_icons::WORDMARK_H,
                  rb_icons::WORDMARK_KEYS, rb_icons::WORDMARK_COLOURS, 255);
    int x0, y0, w, h;
    l.bounds(&x0, &y0, &w, &h);
    if (w == 0 || scale < 1) {
        return 1;
    }
    std::vector<uint8_t> px(size_t(w) * scale * h * scale * 4);
    for (int y = 0; y < h * scale; ++y) {
        for (int x = 0; x < w * scale; ++x) {
            const size_t s = size_t(y0 + y / scale) * RB_OVERLAY_W + x0 + x / scale;
            uint8_t *p = &px[(size_t(y) * w * scale + x) * 4];
            rgb888(l.color[s], p);
            p[3] = l.alpha[s];
        }
    }
    if (!write_image(out, w * scale, h * scale, 4, px)) {
        return 1;
    }
    printf("logo: %d x %d art pixels at %dx: %s %d x %d (crisp on a 2x screen at width=\"%d\")\n", w, h, scale, out.c_str(), w * scale, h * scale,
           w * scale / 2);
    return 0;
}

// ---- list: the numbers the debug ops take ------------------------------------------------------
int list()
{
    std::unique_ptr<World> w(new World);
    w->build(FIRST_LAND, 0, false);
    // op 44's: the places with a look of their own, in the game's order, found by setting the truck down before each one
    // (every pass open) and seeing which place it faces
    std::vector<int> look(size_t(w->site_count()), -1);
    {
        auto g = games::make_ridgeback();
        g->reset(1, false);
        g->debug(61, 0);
        for (int k = 0; k < MAX_SITES && g->debug(44, k); ++k) {
            g->debug(22, 0);
            games::Hud h;
            g->hud(&h);
            float x = 0, y = 0, z = 0;
            int best = -1;
            float nearest = 25;
            for (int s = 0; sscanf(h.toast, "%f %f %f", &x, &y, &z) == 3 && s < w->site_count(); ++s) {
                const float d = hypotf(w->site(s).p.x - x, w->site(s).p.z - z);
                if (d < nearest) {
                    nearest = d, best = s;
                }
            }
            if (best >= 0) {
                look[size_t(best)] = k;
            } else {
                printf("(op 44 %d: no place within 25 m of the truck)\n", k);
            }
        }
    }
    printf("places (debug 67 N, debug 68 N: place N, not a camp; debug 44 K: the Kth with a look of its own, every pass open)\n");
    for (int s = 0; s < w->site_count(); ++s) {
        const Site &site = w->site(s);
        printf("  %2d  %-12s  %-9s  %-24s", s, region_name(site.region), site_kind_name(site.kind), site_name(site.name));
        if (look[size_t(s)] >= 0) {
            printf("  44: %d", look[size_t(s)]);
        }
        printf("\n");
    }
    printf("summits (debug 1 K: the Kth of the summits in the open regions, K %% how many, the truck turned K * 1.3 rad):\n");
    printf("          every pass open (debug 60 1) | only the regions up to its own\n");
    for (int i = 0; i < w->landform_count(); ++i) {
        const int r = w->landform(i).region;
        int k = 0, n = 0;
        for (int j = 0; j < w->landform_count(); ++j) {
            n += w->landform(j).region <= r;
            k += j < i && w->landform(j).region <= r;
        }
        printf("  %2d  %-12s  %-16s  1: %2d                  | 1: %d (of %d)\n", i, region_name(r), w->summit_name(i), i, k, n);
    }
    printf("trails (debug 8 T + 16 * F: a run on trail T, back at its flag F):\n");
    for (int i = 0; i < w->challenge_count(); ++i) {
        const Challenge &ch = w->challenge(i);
        printf("  %2d  %-12s  level %d  %-22s %d flags\n", i, region_name(ch.region), ch.level, challenge_name(ch.name), ch.n);
    }
    return 0;
}

int usage()
{
    fprintf(stderr, "usage: rb-showcase run [--out DIR] 'SCRIPT' | atlas [--land N] [--marks 0|1] [--out FILE] |\n"
            "       logo [--scale S] [--out FILE] | list\n");
    return 2;
}

}  // namespace

int main(int argc, char **argv)
{
    if (argc < 2) {
        return usage();
    }
    const std::string mode = argv[1];
    std::string out, script;
    int land = 0, marks = 1, scale = 7;
    for (int i = 2; i < argc; ++i) {
        const std::string a = argv[i];
        const bool more = i + 1 < argc;
        if (a == "--out" && more) {
            out = argv[++i];
        } else if (a == "--land" && more) {
            land = atoi(argv[++i]);
        } else if (a == "--marks" && more) {
            marks = atoi(argv[++i]);
        } else if (a == "--scale" && more) {
            scale = atoi(argv[++i]);
        } else if (mode == "run" && script.empty()) {
            script = a;
        } else {
            return usage();
        }
    }
    const auto t0 = std::chrono::steady_clock::now();
    int r;
    if (mode == "run" && !script.empty()) {
        r = run(out.empty() ? "." : out, script);
    } else if (mode == "atlas") {
        r = atlas(land, marks != 0, out.empty() ? "land-" + std::to_string(land) + ".ppm" : out);
    } else if (mode == "logo") {
        r = logo(scale, out.empty() ? "logo.pam" : out);
    } else if (mode == "list") {
        r = list();
    } else {
        return usage();
    }
    fflush(stdout);
    fprintf(stderr, "(%.2f s)\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
    return r;
}
