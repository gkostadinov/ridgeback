// SPDX-License-Identifier: Apache-2.0
// Ridgeback's self-check on a desktop (it never ends, so it is checked for its pilot, its menus and its saved
// progress): the pilot drives the trails for minutes and finds places that pay; a played run opens its camp's menu,
// takes a job, keeps the job and the Marks through save() and load() (its progress readable at the save's end), and pays
// for paint; a save in a new land goes on from the title (resume) as reset() and load() have it, its land made once,
// and the title keeps the land. 30 steps a second with fixed seeds; exits non-zero when a check fails.
//   cmake -S host -B build-host && cmake --build build-host && build-host/ridgeback-check
#include <math.h>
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

// The Trucks card: each other truck's row says how it compares to the one driven, its card what it comes with; one
// bought comes with its own part at the second tier (the Burro: its tyres), on top of the first tier of the rest.
void trucks()
{
    auto g = games::make_ridgeback();
    g->reset(1, false);
    for (int i = 0; i < 30; ++i) {
        g->step(DT, {});
        g->take_events();
    }
    g->debug(26, 8000);  // (the Burro's price in hand)
    g->debug(7, 14);     // the Trucks card (M_TRUCKS)
    const games::Menu *m = g->menu();
    const bool compared = m && m->open && !strncmp(m->sub[1], "vs Ridgeback: ", 14);
    printf("    the Burro's row: \"%s\"\n", m ? m->sub[1] : "");
    Input pick;
    pick.choice = 1;
    g->step(DT, pick);  // its card
    const bool told = strstr(m->body, "Comes with Tyres: Mud 33") != nullptr;
    for (int i = 0; i < 3; ++i) {
        g->step(DT, pick);  // bought; its card again; driven
        g->take_events();
    }
    g->debug(7, 3);  // the garage (M_GARAGE): its tyres' row, fitted (the pips) and next
    const bool fitted = m->open && (m->pips[1] & 15) == 2 && (m->pips[0] & 15) == 0;
    check(compared && told && fitted, "a new truck: how it compares, and its own part at the second tier (the Burro's tyres)");
    // whichever of the five is driven, a row tells three differences at most (a fourth runs past its line on the panel)
    int most = 0;
    for (int t = 0; t < 5; ++t) {
        g->debug(20, t);  // (driven: that truck)
        g->debug(7, 14);
        for (int r = 0; r < 5; ++r) {
            int said = strncmp(m->sub[r], "vs ", 3) ? 0 : 1;
            for (const char *c = m->sub[r]; said && *c; ++c) {
                said += *c == ',';
            }
            most = std::max(most, said);
        }
    }
    check(most > 0 && most <= 3, "each truck's row tells three differences at most, whichever is driven");
}

// Driving, each set up by the debug ops (20: the truck and its tiers, 21: set down on a steady grade, 22: where it is,
// 23: the fuel, 24: rolling, 25: rolled over): a dry truck holds on a steep slope with the pedal held, a climb lost
// stops soon after the pedal is let go, the winch reels the truck up a slope (and down one at a walking pace),
// a kitted truck at full lock slides wide rather than rolls, and rolled with no jack left, the tap is a tow.
struct Where {
    float x = 0, y = 0, z = 0, speed = 0, up = 0, nose = 0, fuel = 0;  // (up, nose: the heights of its up and its forward)
    int off = 0;                                                       // (wheels off the ground)
    float to(const Where &o) const
    {
        return sqrtf((x - o.x) * (x - o.x) + (y - o.y) * (y - o.y) + (z - o.z) * (z - o.z));
    }
};

Where where(games::Game &g)
{
    Where w;
    g.debug(22, 0);
    Hud h;
    g.hud(&h);
    sscanf(h.toast, "%f %f %f %f %f %f %f %d", &w.x, &w.y, &w.z, &w.speed, &w.up, &w.nose, &w.fuel, &w.off);
    return w;
}

void driving()
{
    std::unique_ptr<games::Game> g;
    auto run = [&](float s, Input in) {
        for (int i = 0; i < int(s * 30 + 0.5f); ++i) {
            g->step(DT, in);
            g->take_events();
        }
    };
    auto fresh = [&](int truck, int grade) {  // a new run's truck, set down on that grade
        g = games::make_ridgeback();
        g->reset(1, false);
        run(1, {});
        g->debug(20, truck);
        const bool found = g->debug(21, grade);
        run(0.5f, {});
        return found;
    };
    Input pedal;
    pedal.y = 1;
    float held[2] = {99, 99}, grade[2] = {};  // (a stock Ridgeback on a steady 38% grade, facing up it and down it)
    for (int d = 0; d < 2; ++d) {
        if (fresh(0, d ? -38 : 38)) {
            g->debug(23, 0);
            const Where a = where(*g);
            run(10, pedal);
            held[d] = where(*g).to(a), grade[d] = 100 * fabsf(a.nose) / sqrtf(1 - a.nose * a.nose);
        }
    }
    printf("    dry on a 38%% grade, the pedal held 10 s: moved %.2f m facing up it, %.2f m facing down (the body pitched %.0f%%, %.0f%%)\n", double(held[0]),
           double(held[1]), double(grade[0]), double(grade[1]));
    check(held[0] < 0.5f && held[1] < 0.5f, "a dry truck holds on a steep slope, the pedal held");
    float back = 0, stop = 99;  // (a stock Ridgeback up a steady 45% grade, a climb lost: rolling back at 10 km/h, the pedal held, then let go)
    if (fresh(0, 45)) {
        run(1, pedal);
        g->debug(24, -10);
        run(0.3f, pedal);
        const Where b = where(*g);
        run(5, {});
        back = -b.speed * 3.6f, stop = where(*g).to(b);
    }
    printf("    a climb lost on a 45%% grade: rolling back at %.1f km/h, %.2f m from letting the pedal go to a stop\n", double(back), double(stop));
    check(back > 5 && stop < 3, "a climb lost stops within 3 m of letting the pedal go");
    float reeled = 0;  // (a stock Ridgeback on a steady 15% grade, a stake 12 m up it, the winch reeling it in)
    if (fresh(0, 15)) {
        const Where a = where(*g);
        g->debug(7, 7);  // the field card (M_FIELD)
        Input stake;
        stake.choice = 3;  // (a stake where the view points, 12 m out, and the winch to it)
        g->step(DT, stake);
        run(10, {});
        reeled = where(*g).to(a);
    }
    printf("    the winch on a 15%% grade: reeled %.1f m up it in 10 s\n", double(reeled));
    check(reeled > 5, "the winch reels the truck up a slope, its own brakes off");
    float came = 0, top = 99;  // (and facing down a steady 38% grade, the stake 12 m down it)
    if (fresh(0, -38)) {
        const Where a = where(*g);
        g->debug(7, 7);
        Input stake;
        stake.choice = 3;
        g->step(DT, stake);
        top = 0;
        for (int i = 0; i < 300; ++i) {
            g->step(DT, {});
            g->take_events();
            top = std::max(top, fabsf(where(*g).speed) * 3.6f);
        }
        came = where(*g).to(a);
    }
    printf("    and down a 38%% grade: reeled %.1f m down it in 10 s, %.1f km/h at most\n", double(came), double(top));
    check(came > 5 && top < 7, "reeled down a slope, the truck comes at a walking pace");
    float upright = 1;  // (the Jackal, kitted, at 40 km/h up a gentle 5% grade: full lock and the pedal down for 2 s)
    int lifted = 9;
    if (fresh(3 + 8 * 3, 5)) {
        g->debug(24, 40);
        Input lock;
        lock.x = 1, lock.y = 1;
        lifted = 0;
        for (int i = 0; i < 60; ++i) {
            g->step(DT, lock);
            g->take_events();
            const Where w = where(*g);
            upright = std::min(upright, w.up), lifted = std::max(lifted, w.off);
        }
    }
    printf("    a kitted Jackal at full lock at 40 km/h: its up at least %.2f high, %d wheels up at most\n", double(upright), lifted);
    check(upright > 0.6f && lifted < 2, "a kitted truck at full lock slides wide, its wheels down");
    bool told = false, winch = true, towed = false;  // (rolled onto its roof on a gentle 5% grade, no jack left)
    if (fresh(0, 5)) {
        g->debug(25, 0);
        for (int i = 0; i < 90 && !told; ++i) {
            g->step(DT, {});
            g->take_events();
            Hud h;
            g->hud(&h);
            told = strstr(h.toast, "No jack left") != nullptr;
            winch = strstr(h.toast, "winch") != nullptr;
        }
        Input tap;
        tap.action = true;
        g->step(DT, tap);
        const games::Menu *m = g->menu();
        towed = m && m->open && !strcmp(m->title, "Call for help");
    }
    check(told && !winch && towed, "on its roof with no jack left: the prompt and the tap are a tow (a winch only drags it)");
    // the speed over the minimap, a setting off at first: two runs alike but for it, their frames differ there alone
    std::unique_ptr<games::Game> bare = games::make_ridgeback(), shown = games::make_ridgeback();
    Input speed = pedal;
    speed.show_speed = true;
    bare->reset(1, false), shown->reset(1, false);
    for (int i = 0; i < 90; ++i) {
        bare->step(DT, pedal), shown->step(DT, speed);
        bare->take_events(), shown->take_events();
    }
    static uint16_t fa[games::W * games::H], fb[games::W * games::H];
    bare->render(fa), shown->render(fb);
    int over = 0, elsewhere = 0;  // (over: the strip above the minimap's disc, 27 px round 31, 179)
    for (int i = 0; i < games::W * games::H; ++i) {
        const int x = i % games::W, y = i / games::W;
        (x >= 8 && x < 56 && y >= 138 && y < 152 ? over : elsewhere) += fa[i] != fb[i];
    }
    printf("    the speed shown: %d pixels changed over the minimap, %d elsewhere\n", over, elsewhere);
    check(!Input{}.show_speed && over > 40 && elsewhere == 0, "the speed, a setting off at first, is drawn over the minimap alone");
}

int main()
{
    printf("Ridgeback:\n");
    pilot();
    played();
    scanned();
    lands();
    records();
    trucks();
    driving();
    printf(failures ? "%d checks failed\n" : "all checks passed\n", failures);
    return failures ? 1 : 0;
}
