// SPDX-License-Identifier: Apache-2.0
// Ridgeback's self-check on a desktop (it never ends, so it is checked for its pilot, its menus and its saved
// progress): the pilot drives the trails for minutes and finds places that pay; a played run opens its camp's menu,
// takes a job, keeps the job and the Marks through save() and load() (its progress readable at the save's end), and pays
// for paint; a save in a new land goes on from the title (resume) as reset() and load() have it, its land made once,
// and the title keeps the land. 30 steps a second with fixed seeds; exits non-zero when a check fails.
//   cmake -S host -B build-host && cmake --build build-host && build-host/ridgeback-check
#include <stdio.h>
#include <string.h>

#include <chrono>

#include "game_ridgeback.h"
#include "games_fx.h"

namespace {

using games::Hud;
using games::Input;

constexpr float DT = 1.0f / 30;
int failures = 0;

void check(bool ok, const char *what)
{
    printf("  %s %s\n", ok ? "ok  " : "FAIL", what);
    failures += ok ? 0 : 1;
}

void pilot()
{
    auto g = games::make_ridgeback();
    g->set_bot(true);
    g->reset(1, false);
    Hud h;
    g->hud(&h);
    const int start = h.score;
    for (int i = 0; i < 30 * 300 && !g->over(); ++i) {
        g->step(DT, {});
        g->take_events();
    }
    h = Hud{};
    g->hud(&h);
    printf("    pilot: %d Marks after 5 minutes (from %d), \"%s\"\n", h.score, start, h.line);
    check(!g->over() && h.score > start, "the pilot drives on and finds places that pay");
}

void played()
{
    auto g = games::make_ridgeback();
    g->reset(1, false);
    auto step = [&](Input in) {
        g->step(DT, in);
        g->take_events();
    };
    for (int i = 0; i < 30; ++i) {
        step({});
    }
    Input tap;
    tap.action = true;
    step(tap);
    const games::Menu *m = g->menu();
    check(m && m->open && strstr(m->title, "Camp"), "a tap at the camp opens its menu");
    Input pick;
    pick.choice = 0;
    step(pick);
    check(m->open && !strcmp(m->title, "Job board"), "the job board");
    char job[64];
    snprintf(job, sizeof(job), "%s", m->row[0]);
    step(pick);
    Hud h;
    g->hud(&h);
    printf("    took \"%s\": \"%s\"\n", job, h.line);
    check(!m->open && (strstr(h.line, "Deliver") || strstr(h.line, "Scout") || strstr(h.line, "Trial")), "a job taken shows in the status line");
    static uint8_t blob[2048];
    const int n = g->save(blob, sizeof(blob));
    auto g2 = games::make_ridgeback();
    g2->reset(2, false);
    const bool loaded = g2->load(blob, n);
    Hud h2;
    g2->hud(&h2);
    printf("    saved %d bytes; loaded: \"%s\"\n", n, h2.line);
    check(n > 0 && loaded && h2.score == h.score && !strncmp(h.line, h2.line, 12), "save and load keep the job and the Marks");
    printf("    progress %d per mille; read from the save's end: %d\n", g->progress(), games::ridgeback_progress(blob, n));
    check(g->progress() >= 0 && games::ridgeback_progress(blob, n) == g->progress() && g2->progress() == g->progress(), "a save ends with its progress (for the title)");
    step(tap);
    static const int ROWS[] = {2, 2};  // the garage, its paint shop
    for (const int row : ROWS) {
        Input pick_row;
        pick_row.choice = row;
        step(pick_row);
    }
    Input buy;
    buy.choice = 1;
    step(buy);
    h = Hud{};
    g->hud(&h);
    check(!strncmp(m->title, "Paint", 5) && h.score == 0, "a new colour costs its 150 Marks");
}

// The camera's colour: the paint shop's last page asks the app for one (with a camera), the truck is painted it for
// 150 Marks, and it is kept (the truck's own) through a save.
void scanned()
{
    auto g = games::make_ridgeback();
    g->reset(1, false);
    auto step = [&](Input in) {
        in.camera = true;
        g->step(DT, in);
        g->take_events();
    };
    for (int i = 0; i < 30; ++i) {
        step({});
    }
    Input tap;
    tap.action = true;
    step(tap);
    static const int ROWS[] = {2, 2, 5, 5};  // the garage, its paint shop, its second and third pages
    for (const int row : ROWS) {
        Input pick_row;
        pick_row.choice = row;
        step(pick_row);
    }
    Input scan;
    scan.choice = 0;
    step(scan);
    Hud h;
    g->hud(&h);
    const games::Menu *m = g->menu();
    check(h.scan && m && m->open && !strcmp(m->row[0], "Scan a colour"), "the paint shop's scan asks the app for the camera");
    g->scanned(0x2060C0);
    h = Hud{};
    g->hud(&h);
    check(!h.scan && h.score == 0 && !strcmp(m->row[1], "Your colour") && (m->swatch[1] & 0xFFFFFF) == 0x2060C0, "a scanned colour costs 150 Marks and the truck wears it");
    static uint8_t blob[2048];
    const int n = g->save(blob, sizeof(blob));
    auto g2 = games::make_ridgeback();
    g2->reset(2, false);
    check(n > 0 && g2->load(blob, n) && g2->save(blob, sizeof(blob)) == n, "a save keeps the truck's own colour");
}

// A save in a new land (the new expedition card's first row), gone on with from the title by resume(): the same run as
// reset() then load() make, without the first land made on the way; back to the title, that land kept (nothing
// made); a new driver's run on the first land again.
void lands()
{
    using C = std::chrono::steady_clock;
    auto ms = [](C::time_point t0) {
        return std::chrono::duration<double, std::milli>(C::now() - t0).count();
    };
    auto g = games::make_ridgeback();
    g->reset(1, false);
    static uint8_t first[2048], blob[2048], a[2048], b[2048];
    const int nf = g->save(first, sizeof(first));
    for (int i = 0; i < 30; ++i) {
        g->step(DT, {});
    }
    g->debug(7, 8);  // the new expedition card (M_CONFIRM)
    Input pick;
    pick.choice = 0;  // a new land, same trucks
    g->step(DT, pick);
    for (int i = 0; i < 30; ++i) {
        g->step(DT, {});
    }
    const int n = g->save(blob, sizeof(blob));
    uint32_t land_first = 0, land_new = 0;
    memcpy(&land_first, first + 8, 4), memcpy(&land_new, blob + 8, 4);  // (the save's land: after its magic and version)
    check(nf > 0 && n > 0 && land_new != land_first, "the new expedition card's first row: a new land");
    auto ga = games::make_ridgeback();
    ga->reset(1, false);
    const bool la = ga->load(blob, n);
    const int na = ga->save(a, sizeof(a));
    auto gb = games::make_ridgeback();
    gb->reset(1, true);  // the title (the first land)
    auto t0 = C::now();
    const bool lb = gb->resume(1, blob, n);
    const double resumed = ms(t0);
    const int nb = gb->save(b, sizeof(b));
    check(la && lb && na == nb && !memcmp(a, b, size_t(na)), "resume() from the title: the run reset() and load() make");
    t0 = C::now();
    gb->reset(1, true);
    const double title = ms(t0);
    t0 = C::now();
    gb->resume(1, blob, n);
    const double again = ms(t0);
    printf("    resumed in %.1f ms (the save's land made), back to the title in %.1f ms, on again in %.1f ms\n", resumed, title, again);
    check(title * 3 < resumed && again * 3 < resumed, "the title keeps the land last driven, and a resume there makes none");
    gb->reset(1, false);
    const int nn = gb->save(b, sizeof(b));
    uint32_t land_driver = 0;
    memcpy(&land_driver, b + 8, 4);
    check(nn > 0 && land_driver == land_first, "a new driver's run (from that title): the first land");
}

}  // namespace

// The save's records (after SAVE_VERSION 15's fields, before the title's notes): one this build doesn't know (a
// later build's) is skipped, and the rest of the save loads as it was.
void records()
{
    auto g = games::make_ridgeback();
    g->reset(1, false);
    for (int i = 0; i < 30; ++i) {
        g->step(DT, {});
        g->take_events();
    }
    static uint8_t blob[2048], more[2048];
    const int n = g->save(blob, sizeof(blob));
    const int notes_at = n > 5 ? n - 5 - blob[n - 5] : 0;  // ([notes][their length][progress][tag]: TAG_END just before)
    const uint8_t later[] = {250, 3, 0, 7, 7, 7};       // (a tag unknown here, three bytes)
    const bool shaped = notes_at > 1 && blob[notes_at - 1] == 0;
    if (shaped) {
        memcpy(more, blob, size_t(notes_at - 1));
        memcpy(more + notes_at - 1, later, sizeof(later));
        memcpy(more + notes_at - 1 + sizeof(later), blob + notes_at - 1, size_t(n - notes_at + 1));
    }
    // (each loaded afresh and saved again: the same bytes, the truck settled where it was left in both)
    static uint8_t plain[2048], skipped[2048];
    auto ga = games::make_ridgeback(), gb = games::make_ridgeback();
    ga->reset(2, false), gb->reset(2, false);
    const bool loaded = shaped && ga->load(blob, n) && gb->load(more, n + int(sizeof(later)));
    const int na = ga->save(plain, sizeof(plain)), nb = gb->save(skipped, sizeof(skipped));
    check(loaded && na == n && nb == n && !memcmp(plain, skipped, size_t(n)), "a save's records: one from a later build is skipped, the rest kept");
}

// Under a card or the map, nothing behind it moving, the frame is kept (the game says so; the app draws it no more, so
// a board left on a card runs cool): drawn again it is the same, for every card. A choice, a drag on the map or the
// card closed draws it anew.
void held()
{
    auto g = games::make_ridgeback();
    g->reset(1, false);
    static uint16_t a[games::W * games::H], b[games::W * games::H];
    auto step = [&](Input in) {
        in.absolute = true;
        g->step(DT, in);
        g->take_events();
    };
    for (int i = 0; i < 30; ++i) {
        step({});
        g->render(a);
    }
    const bool driving = !g->still();
    Input tap;
    tap.action = true;
    step(tap);
    const bool fresh = !g->still();
    g->render(a);
    step({});
    const bool kept = g->still();
    g->render(b);
    check(driving && fresh && kept && !memcmp(a, b, sizeof(a)), "under a card the frame is kept, the same drawn again");
    Input pick;
    pick.choice = 0;  // (the job board)
    step(pick);
    const bool chose = !g->still();
    g->render(a);
    Input close;
    close.choice = -2;
    step(close);
    check(chose && !g->still(), "a card's choice, and the card closed, draw it anew");
    int cards = 0, same = 0;
    for (int k = 1; g->debug(7, k); ++k) {
        step({});
        g->render(a);
        step({});
        const bool still = g->still();
        g->render(b);
        ++cards, same += still && !memcmp(a, b, sizeof(a));
    }
    printf("    %d of %d cards kept, the same drawn again\n", same, cards);
    check(cards > 15 && same == cards, "every card keeps the frame behind it");
    for (int i = 0; i < 4 && g->menu()->open; ++i) {
        step(close);  // (a card's page goes back to the one it came from)
    }
    Input mini;
    mini.tap_x = 31, mini.tap_y = 179;  // (the minimap)
    step(mini);
    Hud h;
    g->hud(&h);
    g->render(a);
    step({});
    const bool map_kept = h.map && g->still();
    g->render(b);
    Input drag;
    drag.look = true, drag.look_x = 0.2f;
    step(drag);
    check(map_kept && !memcmp(a, b, sizeof(a)) && !g->still(), "the map is kept until it is dragged");
}

// Dust and snow powder are soft puffs, not cotton balls: the ground shows through the middle, they fade out towards
// the edge, and nothing is drawn past it.
void puffs()
{
    static uint16_t f[games::W * games::H];
    const uint16_t ground = games::rgb(40, 90, 40);
    for (uint16_t &p : f) {
        p = ground;
    }
    const games::C3 lit{240, 220, 190}, shade{200, 180, 150};
    games::cloud_soft(f, 120, 120, 30, lit, shade, 0.7f, games::P2{0, -1}, 1, 0.4f, lit, 0, false);
    auto px = [&](int x, int y) {
        return f[y * games::W + x];
    };
    auto off = [&](int x) {  // how far from the ground's colour, along the middle row
        const uint16_t p = px(x, 120);
        return abs((p >> 11) - (ground >> 11)) + abs(((p >> 5) & 63) - ((ground >> 5) & 63)) + abs((p & 31) - (ground & 31));
    };
    const int green = (px(120, 120) >> 5) & 63, under = (ground >> 5) & 63, own = (games::to565(games::mixc(shade, lit, 0.5f)) >> 5) & 63;
    printf("    along its middle row, from the ground: %d %d %d %d %d\n", off(120), off(132), off(140), off(146), off(152));
    check(green > under + 4 && green < own - 4, "a puff's middle lets the ground show through");
    check(off(132) <= off(120) && off(140) < off(132) && off(146) < off(140) && off(152) < off(146), "it fades out towards its edge");
    check(px(165, 120) == ground && px(80, 120) == ground && px(120, 88) == ground, "nothing is drawn past its edge");
}

// The map's land (its ground, woods, rock and bogs, by its relief) is made the first time the map opens on a land
// (about 0.3 s on the board, every time before): opened again it comes at once, the same.
void mapped()
{
    auto g = games::make_ridgeback();
    g->reset(1, false);
    static uint16_t a[games::W * games::H], b[games::W * games::H];
    auto step = [&](Input in) {
        in.absolute = true;
        g->step(DT, in);
        g->take_events();
    };
    for (int i = 0; i < 30; ++i) {
        step({});
    }
    using C = std::chrono::steady_clock;
    auto open = [&](uint16_t *f) {
        Input mini;
        mini.tap_x = 31, mini.tap_y = 179;  // (the minimap)
        const C::time_point t0 = C::now();
        step(mini);
        const double ms = std::chrono::duration<double, std::milli>(C::now() - t0).count();
        Hud h;
        g->hud(&h);
        g->render(f);
        Input close;
        close.action = true;
        step(close);
        return h.map ? ms : -1;
    };
    const double first = open(a), again = open(b);
    printf("    the map opened in %.2f ms, again in %.3f ms\n", first, again);
    check(first > 0 && again >= 0 && again * 4 < first && !memcmp(a, b, sizeof(a)), "the map's land is made once: opened again at once, the same");
}

int main()
{
    printf("Ridgeback:\n");
    pilot();
    played();
    scanned();
    lands();
    records();
    held();
    puffs();
    mapped();
    printf(failures ? "%d checks failed\n" : "all checks passed\n", failures);
    return failures ? 1 : 0;
}
