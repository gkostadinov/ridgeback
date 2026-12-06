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

// A part just fitted is shown on the truck for a moment (the HUD quiet), then the garage again: back to the title
// at once, or on to the next driver's run, it ends there (no garage over the title's drive or the next run).
void reveal()
{
    auto g = games::make_ridgeback();
    g->reset(1, false);
    static uint8_t blob[2048];
    const int n = g->save(blob, sizeof(blob));
    const int32_t marks = 1000;
    memcpy(blob + 12, &marks, 4);  // (the save's Marks: after its land)
    const bool loaded = g->load(blob, n);
    g->debug(7, 3);  // the garage (M_GARAGE)
    Input pick;
    pick.choice = 0;  // its engine's next tier, 400 Marks
    g->step(DT, pick);
    Hud h;
    g->hud(&h);
    check(loaded && h.quiet && h.score == 600, "a part fitted: the truck shown with it, the HUD quiet");
    bool clear[2] = {true, true};
    for (int run = 0; run < 2; ++run) {
        g->reset(1, run == 0);  // the title's drive, then a new driver's run
        for (int i = 0; i < 30 * 4; ++i) {
            g->step(DT, {});
            g->take_events();
            h = Hud{};
            g->hud(&h);
            const games::Menu *m = g->menu();
            clear[run] = clear[run] && !h.quiet && !(m && m->open && !strncmp(m->title, "Garage", 6));
        }
    }
    check(clear[0] && clear[1], "a part's reveal ends with its run: not on the title or the next driver's run");
}

constexpr int SAVE_FUEL = 460, SAVE_FOUND = 505, SAVE_OPENED = 515;  // (in the save: the fuel after the explored map; the trails found after the job; the passes open)

// A save loaded with these trails found and regions open, driven on the given day until the trail of the day is told:
// its name (and the whole message, and the save after, if asked for).
void day_told(const uint8_t *blob, int n, uint16_t found, uint8_t opened, uint32_t day, char *name, int cap, uint8_t *after, int *after_n,
              char *line = nullptr)
{
    static uint8_t b[2048];
    memcpy(b, blob, size_t(n));
    memcpy(b + SAVE_FOUND, &found, 2);
    b[SAVE_OPENED] = opened;
    auto g = games::make_ridgeback();
    g->reset(1, false);
    name[0] = 0;
    if (!g->load(b, n)) {
        return;
    }
    Input in;
    in.day = day;
    for (int i = 0; i < 30 * 30 && !name[0]; ++i) {
        g->step(DT, in);
        g->take_events();
        Hud h;
        g->hud(&h);
        const char *at = strstr(h.toast, "The trail of the day: ");
        if (at) {
            snprintf(name, size_t(cap), "%.*s", int(strcspn(at + 22, ".,")), at + 22);
            if (line) {
                snprintf(line, 96, "%s", at);
            }
        }
    }
    if (after) {
        *after_n = g->save(after, 2048);
    }
}

// The trail of the day, once told, is the day's till the day turns: passes opened after it (here: all of them, put in
// the save) don't move it, through a save and a load either. A game that never told it picks afresh from them all.
void daily_held()
{
    auto g = games::make_ridgeback();
    g->reset(1, false);
    static uint8_t first[2048], kept[2048];
    const int n = g->save(first, sizeof(first));
    int days = 0, held = 0, moved = 0;
    for (uint32_t day = 20001; day <= 20012; ++day) {
        char told[64], again[64], fresh[64];
        int nk = 0;
        day_told(first, n, 0x0003, 1, day, told, sizeof(told), kept, &nk);  // (the first region open)
        day_told(kept, nk, 0x0003, 4, day, again, sizeof(again), nullptr, nullptr);
        day_told(first, n, 0x0003, 4, day, fresh, sizeof(fresh), nullptr, nullptr);
        ++days, held += told[0] && !strcmp(told, again), moved += strcmp(told, fresh) != 0;
    }
    printf("    the trail of the day told: the same after a save on %d of %d days (picked afresh, %d would have moved)\n", held, days, moved);
    check(held == days && moved > 0, "the trail of the day told stays the day's, through a save and a load");
}

// The family's trail of the day: from all the trails of the regions open, so two drivers on the land the same day
// are told the same one whichever they have found; one not found yet is to be found, told where (a camp's way).
void family_daily()
{
    auto g = games::make_ridgeback();
    g->reset(1, false);
    static uint8_t first[2048];
    const int n = g->save(first, sizeof(first));
    int days = 0, same = 0, find = 0;
    char where[96] = "";
    for (uint32_t day = 20001; day <= 20012; ++day) {
        char a[64], b[64], line[96] = "";
        day_told(first, n, 0x0000, 1, day, a, sizeof(a), nullptr, nullptr, line);  // (none found)
        day_told(first, n, 0x0005, 1, day, b, sizeof(b), nullptr, nullptr);         // (two found)
        ++days, same += a[0] && !strcmp(a, b);
        if (strstr(line, " of ") && strstr(line, "Find it")) {
            ++find, snprintf(where, sizeof(where), "%s", line);
        }
    }
    printf("    the trail of the day: the same for two drivers on %d of %d days; to be found, told where on %d (\"%s\")\n", same, days, find, where);
    check(same == days && find == days, "the family's trail of the day: the same for every driver, one not found told where to find it");
}

// A new land the same day: its trail of the day is that land's, told there afresh (the last land's, held for the day,
// would name another trail here). A driver told one on the first land and one gone on before it was told are told the
// same on the family's next land.
void new_land_daily()
{
    auto g0 = games::make_ridgeback();
    g0->reset(1, false);
    static uint8_t first[2048];
    const int n = g0->save(first, sizeof(first));
    int days = 0, before = 0, same = 0;
    char last[96] = "";
    for (uint32_t day = 20001; day <= 20012; ++day) {
        char name[2][96] = {"", ""};
        for (int k = 0; k < 2; ++k) {
            auto g = games::make_ridgeback();
            g->reset(1, false);
            g->load(first, n);
            Input in;
            in.day = day;
            for (int land = k; land < 2; ++land) {  // (the first driver: told on the first land, then on the next)
                if (land == 1) {
                    g->debug(7, 8);  // the new expedition card (M_CONFIRM)
                    Input pick = in;
                    pick.choice = 0;  // a new land, same trucks
                    g->step(DT, pick);
                }
                name[k][0] = 0;
                for (int i = 0; i < 30 * 30 && !name[k][0]; ++i) {
                    g->step(DT, in);
                    g->take_events();
                    Hud h;
                    g->hud(&h);
                    const char *at = strstr(h.toast, "The trail of the day: ");
                    if (at) {
                        snprintf(name[k], sizeof(name[k]), "%.*s", int(strcspn(at + 22, ".")), at + 22);  // (its name and where)
                    }
                }
                for (int i = 0; i < 30 * 2 && land == 0; ++i) {  // (read: a card opened at once would bring it back after)
                    g->step(DT, in);
                    g->take_events();
                }
                before += land == 0 && name[k][0];
            }
        }
        ++days, same += name[0][0] && !strcmp(name[0], name[1]);
        snprintf(last, sizeof(last), "%s", name[0]);
    }
    printf("    a new land the same day: its trail of the day told there, as to a driver gone on before being told, on %d of %d days (\"%s\")\n", same,
           days, last);
    check(before == days && same == days, "a new land the same day: its own trail of the day, told afresh");
}

// A new driver's first steps: the camp's card as the run starts, saying to take a job (none for a save gone on with);
// closed, the status line at the camp says how to open the job board; the map's first hint teaches the pin.
void first_steps()
{
    auto g = games::make_ridgeback();
    g->reset(1, false);
    g->step(DT, {});
    const games::Menu *m = g->menu();
    printf("    the first card: \"%s\", \"%s\"\n", m ? m->title : "", m ? m->body : "");
    const bool welcomed = m && m->open && !strncmp(m->body, "Start here: take a job", 22);
    Input close;
    close.choice = -2;
    g->step(DT, close);
    for (int i = 0; i < 10; ++i) {
        g->step(DT, {});
    }
    Hud h;
    g->hud(&h);
    printf("    closed, at the camp: \"%s\"\n", h.line);
    check(welcomed && !m->open && strstr(h.line, "for the job board"), "a new driver's run opens the camp's card, to take a job; then the line says how");
    Input mini;
    mini.tap_x = 31, mini.tap_y = 179;  // (the minimap: the map)
    g->step(DT, mini);
    bool pin = false;
    for (int i = 0; i < 30 * 10 && !pin; ++i) {  // (after the message before it)
        g->step(DT, {});
        h = Hud{};
        g->hud(&h);
        pin = strstr(h.toast, "Tap a place to pin it: the compass leads there") != nullptr;
    }
    check(pin, "the map's first hint: a tap pins a place for the compass");
    static uint8_t blob[2048];
    const int n = g->save(blob, sizeof(blob));
    auto g2 = games::make_ridgeback();
    g2->reset(1, true);
    const bool on = g2->resume(1, blob, n);
    g2->step(DT, {});
    check(on && !g2->menu()->open, "a save gone on with: no first card");
}

// The compass's arrow in a frame: its pixels in the bright colour (a target) and in the dimmer one (a suggestion).
void compass_pixels(games::Game &g, int *bright, int *dim)
{
    static uint16_t fb[games::W * games::H];
    g.render(fb);
    auto c565 = [](int r, int gr, int b) {
        return uint16_t(((r & 0xF8) << 8) | ((gr & 0xFC) << 3) | (b >> 3));
    };
    *bright = *dim = 0;
    for (int y = 78 - 14; y <= 78 + 14; ++y) {  // (the compass: in the middle, under the status line)
        for (int x = games::W / 2 - 14; x <= games::W / 2 + 14; ++x) {
            *bright += fb[y * games::W + x] == c565(255, 170, 70);
            *dim += fb[y * games::W + x] == c565(160, 120, 75);
        }
    }
}

// The compass's arrow: where its pixels of the bright colour are, as a bit set over the box round it.
void compass_shape(games::Game &g, uint64_t shape[16])
{
    static uint16_t fb[games::W * games::H];
    g.render(fb);
    memset(shape, 0, 16 * sizeof(uint64_t));
    const uint16_t bright = uint16_t(((255 & 0xF8) << 8) | ((170 & 0xFC) << 3) | (70 >> 3));
    for (int y = 0; y < 29; ++y) {
        for (int x = 0; x < 29; ++x) {
            if (fb[(78 - 14 + y) * games::W + games::W / 2 - 14 + x] == bright) {
                const int b = y * 29 + x;
                shape[b >> 6] |= uint64_t(1) << (b & 63);
            }
        }
    }
}

// With nothing to follow, the compass suggests (dimmer): the trail of the day's sign, or below a quarter tank the
// nearest camp, which the fuel's warning names; with a job, it points at the job.
void compass_hints()
{
    auto g = games::make_ridgeback();
    g->reset(1, false);
    static uint8_t blob[2048], low[2048];
    const int n = g->save(blob, sizeof(blob));
    const uint16_t found = 1;  // (the first trail found: the trail of the day)
    const float fuel = 9;      // (of 50 L)
    memcpy(blob + SAVE_FOUND, &found, 2);
    memcpy(low, blob, size_t(n));
    memcpy(low + SAVE_FUEL, &fuel, 4);
    int bright[3], dim[3];
    bool named = false;
    for (int k = 0; k < 2; ++k) {
        auto gk = games::make_ridgeback();
        gk->reset(2, false);
        gk->load(k ? low : blob, n);
        Input drive;
        drive.y = 1;
        for (int i = 0; i < 30 * 4; ++i) {  // (away from the camp, then stopped)
            gk->step(DT, i < 30 * 3 ? drive : Input{});
            gk->take_events();
            Hud h;
            gk->hud(&h);
            named = named || (k && strstr(h.toast, "Fuel low: the nearest fuel is at "));
        }
        compass_pixels(*gk, &bright[k], &dim[k]);
    }
    Input pick;
    pick.choice = 0;  // the first card's job board, its first job
    g->step(DT, {});
    g->step(DT, pick);
    g->step(DT, pick);
    for (int i = 0; i < 10; ++i) {
        g->step(DT, {});
    }
    compass_pixels(*g, &bright[2], &dim[2]);
    printf("    the compass's pixels, bright and dim: the trail of the day %d, %d; low fuel %d, %d; a job %d, %d\n", bright[0], dim[0], bright[1], dim[1],
           bright[2], dim[2]);
    check(dim[0] > 10 && !bright[0] && dim[1] > 10 && !bright[1] && named, "nothing to follow: the compass suggests, dimmer (the trail of the day; low, a camp: named)");
    check(bright[2] > 10 && !dim[2], "a job: the compass points at it");
}

// On Easy the compass leads along the trails (its way found over a few frames): for a job taken at the first camp, the
// arrow turns from the straight one Normal shows, for one of the three jobs at least, and is drawn for all of them.
void easy_way()
{
    int drawn = 0, turned = 0;
    for (int j = 0; j < 3; ++j) {
        auto g = games::make_ridgeback();
        g->reset(1, false);
        Input easy, normal, pick;
        easy.level = 0, normal.level = 1;
        g->step(DT, easy);  // (the first card)
        pick.choice = 0, pick.level = 0;
        g->step(DT, pick);  // its job board
        pick.choice = j;
        g->step(DT, pick);
        for (int i = 0; i < 20; ++i) {
            g->step(DT, easy);
        }
        uint64_t a[16], b[16];
        compass_shape(*g, a);
        g->step(DT, normal);
        compass_shape(*g, b);
        int na = 0;
        for (const uint64_t w : a) {
            na += __builtin_popcountll(w);
        }
        drawn += na > 10;
        turned += memcmp(a, b, sizeof(a)) != 0;
    }
    printf("    Easy's compass for the first camp's three jobs: drawn for %d, turned from the straight arrow for %d\n", drawn, turned);
    check(drawn == 3 && turned > 0, "on Easy the compass leads along the trails");
}

// The pause card's goal (the game's words): the achievement nearest done, as the title's notes have it.
void goal_line()
{
    auto g = games::make_ridgeback();
    g->set_bot(true);
    g->reset(1, false);
    for (int i = 0; i < 30 * 120; ++i) {  // (the pilot's two minutes: some progress)
        g->step(DT, {});
        g->take_events();
    }
    char goal[64], notes[3][64], want[64] = "";
    games::ridgeback_goal(*g, goal, sizeof(goal));
    static uint8_t blob[2048];
    const int n = g->save(blob, sizeof(blob));
    const int k = games::ridgeback_notes(blob, n, notes, 3);
    const char *colon = k > 0 && !strncmp(notes[0], "Next achievement, ", 18) ? strchr(notes[0], ':') : nullptr;
    if (colon) {  // ("Next achievement, Summiteer: 3 of 5 summits": "Next: Summiteer, 3 of 5 summits")
        snprintf(want, sizeof(want), "Next: %.*s,%s", int(colon - notes[0] - 18), notes[0] + 18, colon + 1);
    }
    printf("    the pause card's goal: \"%s\" (the title's note: \"%s\")\n", goal, k > 0 ? notes[0] : "");
    check(want[0] && !strcmp(goal, want), "the pause card's goal: the achievement nearest done");
}

// On Easy, stuck: low range goes in by itself, and the tyres go down with it if they were up; rolling freely again it
// comes out, and the tyres are pumped up only if it let them down (the driver's own are left down).
void easy_air()
{
    int cycles[2] = {0, 0}, right[2] = {0, 0};
    for (int k = 0; k < 2; ++k) {
        auto g = games::make_ridgeback();
        g->reset(1, false);
        Input in;
        in.level = 0;
        g->step(DT, in);  // (the first card)
        in.choice = -2;
        g->step(DT, in);
        in.choice = -1, in.button = k ? 2 : -1;  // (the driver's own: the tyres let down)
        g->step(DT, in);
        in.button = -1, in.x = 0.3f, in.y = 1;
        bool low = false, ok = true;
        for (int i = 0; i < 30 * 120 && cycles[k] < 2; ++i) {
            g->step(DT, in);
            g->take_events();
            Hud h;
            g->hud(&h);
            if (h.button[0].on != low) {
                low = h.button[0].on;
                ok = ok && h.button[2].on == (low || k == 1);  // (in: down; out: up again, or the driver's still down)
                cycles[k] += !low;
            }
        }
        right[k] = ok;
    }
    printf("    Easy's low range by itself: in and out %d times with the tyres up first, %d with the driver's own down\n", cycles[0], cycles[1]);
    check(cycles[0] > 0 && right[0], "on Easy, stuck: low range and the tyres down by themselves; rolling, high range and the tyres pumped up");
    check(cycles[1] > 0 && right[1], "the driver's own tyres let down stay down when low range comes out by itself");
}

// The family's lands: "a new land, same trucks" is the land number's own, so two drivers on their second land are on
// the same land (its trail board and ghosts theirs together) and going from one's run to the other's makes none; "a land
// of your own" is another. (Each driver has gone their own way first: the distance would seed lands apart.)
void family_lands()
{
    using C = std::chrono::steady_clock;
    static uint8_t blob[3][2048];
    int n[3] = {};
    uint32_t seed[3] = {};
    for (int k = 0; k < 3; ++k) {
        auto g = games::make_ridgeback();
        g->reset(1, false);
        Input in;
        g->step(DT, in);  // (the first card)
        in.choice = -2;
        g->step(DT, in);
        in.choice = -1, in.y = 1;
        for (int i = 0; i < 30 * (k + 1); ++i) {
            g->step(DT, in);
            g->take_events();
        }
        g->debug(7, 8);  // the new expedition card (M_CONFIRM)
        Input pick;
        pick.choice = k == 2 ? 2 : 0;  // a new land, same trucks; a land of your own
        g->step(DT, pick);
        for (int i = 0; i < 10; ++i) {
            g->step(DT, {});
        }
        n[k] = g->save(blob[k], 2048);
        memcpy(&seed[k], blob[k] + 8, 4);
    }
    check(n[0] > 0 && n[1] > 0 && seed[0] == seed[1] && seed[2] != seed[0], "a new land, same trucks: the family's next (two drivers, one land); a land of your own: another");
    auto g = games::make_ridgeback();
    g->reset(1, true);  // the title (the first land)
    auto t0 = C::now();
    const bool a = g->resume(1, blob[0], n[0]);
    const double first = std::chrono::duration<double, std::milli>(C::now() - t0).count();
    t0 = C::now();
    const bool b = g->resume(1, blob[1], n[1]);
    const double next = std::chrono::duration<double, std::milli>(C::now() - t0).count();
    printf("    the family's second land: one driver's run on it in %.1f ms (made), the other's after it in %.1f ms\n", first, next);
    check(a && b && next * 3 < first, "from one driver's run to another's on the same land: none made");
}

// A driver's best time on a trail beaten by another: a line for the one beaten ("Hawk beat your time on ..."), once for
// each time beaten (faster again says nothing more; beaten back, the other hears). The board passed between the
// drivers' runs as the app keeps it.
void beaten()
{
    static const char *const names[4] = {"Fox", "Hawk", "Bear", "Elk"};
    static uint8_t board[games::RIDGEBACK_BOARD_CAP];
    auto g = games::make_ridgeback();
    g->reset(1, false);
    int len = 0, got[4] = {};
    char lines[4][48], first[48] = "", back[48] = "";
    const int runs[4][2] = {{0, 1200}, {1, 1100}, {1, 1000}, {0, 900}};  // (whose, in tenths: Fox, Hawk faster, Hawk faster still, Fox fastest)
    for (int i = 0; i < 4; ++i) {
        games::ridgeback_board_set(*g, board, len, runs[i][0], names);
        g->debug(8, runs[i][1] * 16);  // (the first trail's run ends)
        got[i] = games::ridgeback_beaten(*g, lines);
        if (got[i] && (i == 1 || i == 3)) {
            snprintf(i == 1 ? first : back, 48, "%s", lines[__builtin_ctz(unsigned(got[i]))]);
        }
        uint32_t seq = 0;
        len = games::ridgeback_board_get(*g, board, sizeof(board), &seq);
    }
    printf("    times beaten: \"%s\" for Fox, \"%s\" for Hawk (whose: %d %d %d %d)\n", first, back, got[0], got[1], got[2], got[3]);
    check(got[0] == 0 && got[1] == 1 && got[2] == 0 && got[3] == 2 && !strncmp(first, "Hawk beat your time on ", 23) && !strncmp(back, "Fox beat your time on ", 22),
          "a time beaten by another driver: a line for the one beaten, once");
}

int main()
{
    printf("Ridgeback:\n");
    pilot();
    played();
    scanned();
    lands();
    records();
    reveal();
    daily_held();
    family_daily();
    first_steps();
    compass_hints();
    goal_line();
    easy_way();
    easy_air();
    family_lands();
    beaten();
    new_land_daily();
    printf(failures ? "%d checks failed\n" : "all checks passed\n", failures);
    return failures ? 1 : 0;
}
