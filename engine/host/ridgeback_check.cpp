// SPDX-License-Identifier: Apache-2.0
// Ridgeback's self-check on a desktop (it never ends, so it is checked for its pilot, its menus and its saved
// progress): the pilot drives the trails for minutes and finds places that pay; a played run opens its camp's menu,
// takes a job, keeps the job and the Marks through save() and load() (its progress readable at the save's end), and pays
// for paint; a save in a new land goes on from the title (resume) as reset() and load() have it, its land made once,
// and the title keeps the land. 30 steps a second with fixed seeds; exits non-zero when a check fails.
//   cmake -S host -B build-host && cmake --build build-host && build-host/ridgeback-check
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <chrono>
#include <memory>

#include "game_ridgeback.h"
#include "ridgeback.h"
#include "ridgeback_game.h"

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

// A later land's seed as new_land() makes it: the k-th of a few chains from the first land, with jobs done and
// distance driven between; *lands: how many lands on from the first (its roughness).
uint32_t later_land(int k, int *lands)
{
    uint32_t seed = games::rb::FIRST_LAND, r = 2166136261u ^ uint32_t(k) * 16777619u;
    *lands = 1 + k % 4;
    for (int i = 1; i <= *lands; ++i) {
        r = r * 1664525u + 1013904223u;
        const uint32_t jobs = r >> 27, dist = (r >> 8) % 40000;
        seed ^= (jobs + 7) * 2654435761u ^ dist ^ uint32_t(i) * 0x9E3779B9u;
    }
    return seed;
}

float land_rough(int lands)
{
    return std::min(1.f, float(lands) * 0.34f);
}

// Summit names: the first land's as they always were; a later land's each region turns its list by its own, so all
// 24 turn up (the land's low two bits once put Windmill Rise in every new land and never four of the names).
void summit_names()
{
    using games::rb::World;
    std::unique_ptr<World> w(new World);
    w->build(games::rb::FIRST_LAND, 0);
    static const char *const FIRST[] = {"Bald Knob", "Harvest Hill", "Copper Knoll", "Fiddler's Hill", "Table Mesa", "Anvil Butte", "Red Altar", "Whitecap", "Frost Dome", "Cloud Shoulder", "Lookout Ridge"};
    bool first = w->landform_count() == int(sizeof(FIRST) / sizeof(FIRST[0]));
    for (int i = 0; first && i < w->landform_count(); ++i) {
        first = !strcmp(w->summit_name(i), FIRST[i]);
    }
    char seen[24][24] = {};
    int names = 0, most = 0, count[24] = {};
    constexpr int LANDS = 16;
    for (int k = 0; k < LANDS; ++k) {
        int lands = 0;
        const uint32_t seed = later_land(k, &lands);
        w->build(seed, land_rough(lands));
        for (int i = 0; i < w->landform_count(); ++i) {
            int at = 0;
            while (at < names && strcmp(seen[at], w->summit_name(i))) {
                ++at;
            }
            if (at == names && names < 24) {
                snprintf(seen[names++], sizeof(seen[0]), "%s", w->summit_name(i));
            }
            if (at < 24) {
                most = std::max(most, ++count[at]);
            }
        }
    }
    printf("    %d of 24 summit names over %d later lands, the most often in %d\n", names, LANDS, most);
    check(first && names == 24 && most <= LANDS * 3 / 4, "summit names: the first land's as they were, every name in later lands");
}

// Where a save keeps its trail bits (found, then run: after SAVE_VERSION 15's fixed fields up to the job), the rules
// its land was laid out by (WORLD_GEN) and its records (after the last of those fields).
constexpr int TRAIL_BITS = 81 + games::rb::NPARTS + games::rb::EXPLORED_BYTES;
constexpr int SAVE_GEN = TRAIL_BITS + 54 + games::rb::MAX_SITES + games::rb::NTRUCKS * games::rb::NPARTS;
constexpr int RECORDS = SAVE_GEN + 39 + 5 * games::rb::NTRUCKS;

uint16_t get16(const uint8_t *b, int at)
{
    uint16_t v = 0;
    memcpy(&v, b + at, 2);
    return v;
}

void set16(uint8_t *b, int at, uint16_t v)
{
    memcpy(b + at, &v, 2);
}

// Loaded into a new run and kept again: its trail bits, found (high half) and run (low half).
uint32_t trail_bits_after(const uint8_t *save, int n)
{
    static uint8_t out[2048];
    auto g = games::make_ridgeback();
    g->reset(2, false);
    if (!g->load(save, n) || g->save(out, sizeof(out)) <= TRAIL_BITS + 4) {
        return 0xFFFFFFFF;
    }
    return uint32_t(get16(out, TRAIL_BITS)) << 16 | get16(out, TRAIL_BITS + 2);
}

// A save as one from before the trails' names were kept: the record taken out (the first), and laid out by these
// rules (gen 21) or older ones; its new length.
int unnamed(uint8_t *b, int n, uint16_t gen)
{
    const int rec = 3 + get16(b, RECORDS + 1);
    memmove(b + RECORDS, b + RECORDS + rec, size_t(n - RECORDS - rec));
    set16(b, SAVE_GEN, gen);
    return n - rec;
}

// Trail progress by name: a save keeps its trails' names (TAG_TRAILS), and its bits go to the trails of those names
// (a land laid out otherwise lists them in another order, or lacks one); a save from before the names keeps its bits
// in place on the first land and on a land laid out by these rules, and on a later land laid out by older ones moves
// one off a trail past a pass never opened to the nearest this side of it.
void trails_by_name()
{
    using games::rb::TAG_TRAILS;
    static uint8_t blob[2048], kept[2048];
    auto g = games::make_ridgeback();
    g->reset(1, false);
    int n = g->save(blob, sizeof(blob));
    const bool shaped = n > RECORDS + 20 && get16(blob, SAVE_GEN) == games::rb::WORLD_GEN && blob[RECORDS] == TAG_TRAILS && blob[RECORDS + 3] == 16 &&
                        blob[RECORDS + 4 + 5] == 5;
    set16(blob, TRAIL_BITS, 1 << 0 | 1 << 5 | 1 << 13), set16(blob, TRAIL_BITS + 2, 1 << 0 | 1 << 13);  // (found 0, 5, 13; run 0, 13)
    memcpy(kept, blob, size_t(n));
    blob[RECORDS + 4 + 0] = 1, blob[RECORDS + 4 + 1] = 0, blob[RECORDS + 4 + 5] = 99;  // (as kept: 0 and 1 the other way round, 5 a trail not here)
    const uint32_t named = trail_bits_after(blob, n);
    const uint32_t first = trail_bits_after(kept, unnamed(kept, n, 20));
    // a later land's save, with a trail run past its first pass (never opened) and one this side of it
    for (int i = 0; i < 30; ++i) {
        g->step(DT, {});
    }
    g->debug(7, 8);  // (the new expedition card: a new land)
    Input pick;
    pick.choice = 0;
    g->step(DT, pick);
    g->take_events();
    n = g->save(blob, sizeof(blob));
    uint32_t land = 0;
    memcpy(&land, blob + 8, 4);
    std::unique_ptr<games::rb::World> w(new games::rb::World);
    w->build(land, land_rough(1), true);  // (a new land: its places mixed)
    int here = -1, past = -1;
    for (int t = w->challenge_count() - 1; t >= 0; --t) {
        (w->challenge(t).region == 0 ? here : past) = t;  // (the first of each)
    }
    const uint16_t bits = uint16_t(1 << here | 1 << past);
    set16(blob, TRAIL_BITS, bits), set16(blob, TRAIL_BITS + 2, bits);
    memcpy(kept, blob, size_t(n));
    const uint32_t same_rules = trail_bits_after(blob, unnamed(blob, n, games::rb::WORLD_GEN));
    const uint32_t older = trail_bits_after(kept, unnamed(kept, n, 20));
    bool moved = here >= 0 && past >= 0 && __builtin_popcount(older & 0xFFFF) == 2 && (older >> here & 1) && !(older >> past & 1) && older >> 16 == (older & 0xFFFF);
    for (int t = 0; moved && t < w->challenge_count(); ++t) {
        moved = !(older >> t & 1) || w->challenge(t).region == 0;
    }
    printf("    found/run bits: named %08x; unnamed, the first land %08x, a later land by these rules %08x, by older ones %08x\n", named, first, same_rules, older);
    check(shaped && named == (uint32_t(1 << 1 | 1 << 13) << 16 | (1 << 1 | 1 << 13)) && first == (uint32_t(1 << 0 | 1 << 5 | 1 << 13) << 16 | (1 << 0 | 1 << 13)) &&
          same_rules == (uint32_t(bits) << 16 | bits) && moved,
          "trail progress by name: kept by the trails' names, a save from before them by its land's rules");
}

// A trail board as an older build keeps it ("RBT1", then each run: land, used, trail, leader, ghost's samples, the four
// best times, its start and its ghost), a run along a trail's flags at 7 m/s with a sample a second (0.5 m steps),
// moved east by `east` m: the driver's time (600 + the trail's number, unless given), the ghost theirs.
int board_run(uint8_t *out, uint32_t land, uint32_t used, int trail, const games::rb::Challenge &c, float east, int driver = 0, int tenths = 0)
{
    int8_t ghost[240][2];
    int n = 0;
    float x = 0, z = 0;  // (the ghost so far, off the trailhead)
    for (int f = 1; f < c.n && n < 240; ++f) {
        const float ax = c.flag[f - 1].x - c.flag[0].x, az = c.flag[f - 1].z - c.flag[0].z, bx = c.flag[f].x - c.flag[0].x, bz = c.flag[f].z - c.flag[0].z;
        const float len = sqrtf((bx - ax) * (bx - ax) + (bz - az) * (bz - az));
        for (float u = 7; n < 240; u += 7) {
            const float k = std::min(1.f, u / std::max(len, 0.1f));
            const int dx = int(lroundf((ax + (bx - ax) * k + east - x) * 2)), dz = int(lroundf((az + (bz - az) * k - z) * 2));
            ghost[n][0] = int8_t(std::clamp(dx, -127, 127)), ghost[n][1] = int8_t(std::clamp(dz, -127, 127));
            x += float(ghost[n][0]) * 0.5f, z += float(ghost[n][1]) * 0.5f;
            ++n;
            if (k >= 1) {
                break;
            }
        }
    }
    int at = 0;
    auto put = [&](const void *v, int len) {
        memcpy(out + at, v, size_t(len));
        at += len;
    };
    const uint8_t head[3] = {uint8_t(trail), uint8_t(driver), uint8_t(n)};  // (trail, leader, ghost's samples)
    uint16_t best[4] = {0, 0, 0, 0};
    best[driver] = uint16_t(tenths ? tenths : 600 + trail);
    const int8_t start[2] = {int8_t(lroundf(east * 2)), 0};
    put(&land, 4), put(&used, 4), put(head, 3), put(best, 8), put(start, 2), put(ghost, 2 * n);
    return at;
}

// The trail board on a land laid out anew: a run kept before trails were stamped (an older build's) stays while its
// ghost still runs the trail by every flag and ends at the last (stamped as the trail's from then), goes with its times
// when it doesn't; another land's runs wait for their own land. A trail run again on the older build (which couldn't
// find its stamped run) is one run on the board again, with each driver's best.
void board_stamps()
{
    std::unique_ptr<games::rb::World> w(new games::rb::World);
    w->build(games::rb::FIRST_LAND, 0);
    static uint8_t blob[8192], out[8192];
    const uint32_t tag = 0x31544252, other = 0x1234567;
    int n = 0;
    memcpy(blob, &tag, 4), n = 4;
    n += board_run(blob + n, games::rb::FIRST_LAND, 1, 12, w->challenge(12), 0);  // (a ridge crawl as it lies)
    n += board_run(blob + n, games::rb::FIRST_LAND, 2, 3, w->challenge(3), 40);   // (a trail laid out 40 m to the west of this run)
    n += board_run(blob + n, other, 3, 3, w->challenge(3), 40);                   // (another land's)
    n += board_run(blob + n, games::rb::FIRST_LAND, 4, 12, w->challenge(12), 0, 1, 590);  // (the crawl again, the second driver faster)
    games::rb::Challenge longer = w->challenge(0);  // (a run by all of a trail's flags that went on 75 m: a longer trail's)
    for (int k = 0; k < 3 && longer.n < games::rb::MAX_FLAGS; ++k, ++longer.n) {
        const games::V3 a = longer.flag[longer.n - 2], b = longer.flag[longer.n - 1];
        const float l = std::max(0.1f, sqrtf((b.x - a.x) * (b.x - a.x) + (b.z - a.z) * (b.z - a.z)));
        longer.flag[longer.n] = {b.x + (b.x - a.x) * 25 / l, b.y, b.z + (b.z - a.z) * 25 / l};
    }
    n += board_run(blob + n, games::rb::FIRST_LAND, 5, 0, longer, 0);
    auto g = games::make_ridgeback();
    g->reset(1, false);
    static const char *const names[4] = {"A", "B", "C", "D"};
    games::ridgeback_board_set(*g, blob, n, 0, names);
    uint32_t seq = 0;
    const int m = games::ridgeback_board_get(*g, out, sizeof(out), &seq);
    int kept = 0, stamped = 0, dropped = 1, waits = 0, longer_kept = 0;
    uint16_t crawl_best[4] = {};
    int crawl_leader = -1;
    for (int at = 4; at + 21 <= m;) {
        uint32_t land = 0;
        memcpy(&land, out + at, 4);
        const int trail = out[at + 8], ghost_n = out[at + 10];
        if (land == games::rb::FIRST_LAND && (trail & 15) == 12) {
            ++kept, stamped += trail >> 4 ? 1 : 0;
            memcpy(crawl_best, out + at + 11, sizeof(crawl_best));
            crawl_leader = out[at + 9] & 15;
        }
        dropped -= land == games::rb::FIRST_LAND && (trail & 15) == 3 ? 1 : 0;
        longer_kept += land == games::rb::FIRST_LAND && (trail & 15) == 0 ? 1 : 0;
        waits += land == other && trail == 3 ? 1 : 0;
        at += 21 + 2 * ghost_n;
    }
    printf("    board of %d bytes given, %d kept: the crawl's run %s (%d of them; bests %d and %d, the ghost the second driver's: %s), the moved trail's %s, the "
           "longer trail's %s, another land's %s\n",
           n, m, stamped ? "stamped" : kept ? "kept" : "gone", kept, crawl_best[0], crawl_best[1], crawl_leader == 1 ? "yes" : "no", dropped ? "gone" : "kept",
           longer_kept ? "kept" : "gone", waits ? "kept" : "gone");
    check(m > 4 && kept == 1 && stamped == 1 && crawl_best[0] == 612 && crawl_best[1] == 590 && crawl_leader == 1 && dropped == 1 && longer_kept == 0 && waits == 1,
          "the trail board: an old run raced only on a trail it was run on");
}

// "Back to the last flag" at every flag of the first land's trails (a save's regions all opened), as debug op 8 has it:
// the truck set down where it stands, never left to roll or slide away (from a second on, under half a metre in the
// next three). Dropped on the flag itself, as it was, 37 of the 256 rolled or slid.
void flag_set_downs()
{
    constexpr int OPENED = TRAIL_BITS + 10, TRUCK_AT = TRAIL_BITS + 17, ROLLED = TRAIL_BITS + 38 + games::rb::MAX_SITES;
    auto g = games::make_ridgeback();
    g->reset(1, false);
    static uint8_t blob[2048];
    const int n = g->save(blob, sizeof(blob));
    blob[OPENED] = uint8_t(games::rb::NREGIONS);
    const bool loaded = n > ROLLED && g->load(blob, n);
    auto run = [&](int frames) {
        for (int i = 0; i < frames; ++i) {
            g->step(DT, {});
            g->take_events();
        }
    };
    struct At {
        float x, z;
        bool rolled;  // (on its side or roof)
    };
    auto at = [&]() {  // (where the truck is, as a save keeps it)
        At a;
        g->save(blob, sizeof(blob));
        memcpy(&a.x, blob + TRUCK_AT, 4), memcpy(&a.z, blob + TRUCK_AT + 4, 4);
        a.rolled = blob[ROLLED] != 0;
        return a;
    };
    int flags = 0, bad = 0;
    for (int t = 0; t < games::rb::MAX_CHALLENGES && loaded; ++t) {
        for (int k = 1; g->debug(8, t + 16 * k); ++k) {
            run(30);
            const At a = at();
            run(90);
            const At b = at();
            ++flags;
            bad += b.rolled || (b.x - a.x) * (b.x - a.x) + (b.z - a.z) * (b.z - a.z) > 0.25f ? 1 : 0;
        }
    }
    printf("    back at %d flags: %d left to roll or slide\n", flags, bad);
    check(flags >= 200 && bad == 0, "back to the last flag: set down where the truck stands still");
}

// Lands made after others: 24 later lands (as a new land's seed comes; every other one with its places mixed, as a new
// land is made now) each the same made in a world of its own, after the first land and after the land before it, and
// the first land the same again after each (World::digest); what one land left behind once made the next differ, or
// crash. ridgeback-lands does it for 500 seeds.
void land_history()
{
    using games::rb::FIRST_LAND;
    using games::rb::World;
    const auto t0 = std::chrono::steady_clock::now();
    std::unique_ptr<World> after_first(new World), after_other(new World);
    after_first->build(FIRST_LAND, 0);
    const uint64_t first = after_first->digest();
    constexpr int SEEDS = 24;
    int differ = 0;
    for (int k = 0; k < SEEDS; ++k) {
        int lands = 0;
        const uint32_t seed = later_land(k, &lands);
        const float rough = land_rough(lands);
        const bool mixed = k % 2 == 0;
        std::unique_ptr<World> fresh(new World);
        fresh->build(seed, rough, mixed);
        after_first->build(seed, rough, mixed);
        after_other->build(seed, rough, mixed);
        const uint64_t a = fresh->digest();
        differ += a != after_first->digest() || a != after_other->digest() ? 1 : 0;
        after_first->build(FIRST_LAND, 0);
        differ += after_first->digest() != first ? 1 : 0;
    }
    const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    printf("    %d lands made in %.1f s: %d came out otherwise\n", 1 + 4 * SEEDS, s, differ);
    check(differ == 0, "a land comes out the same made fresh, after the first land and after another");
}

// One sun over the whole land, by the clock: in the east at six, the south at noon and the west at six, the same in
// each region (debug op 9 says where it stands). Each region had a sun of its own once: crossing into Birch Hollow
// turned it about 150 degrees, and Pine Ridge's rose at 107 degrees and set at 147.
void one_sun()
{
    constexpr int OPENED = TRAIL_BITS + 10;
    auto g = games::make_ridgeback();
    g->reset(1, false);
    static uint8_t blob[2048];
    const int n = g->save(blob, sizeof(blob));
    blob[OPENED] = uint8_t(games::rb::NREGIONS);  // (every pass open: a trail's flag in each region to stand at)
    const bool loaded = n > OPENED && g->load(blob, n);
    std::unique_ptr<games::rb::World> w(new games::rb::World);
    w->build(games::rb::FIRST_LAND, 0);
    static const int WHEN[3] = {25, 50, 75}, WAY[3] = {90, 180, 270};
    int regions = 0, off = 0, seen[games::rb::NREGIONS][3] = {};
    for (int reg = 0; reg < games::rb::NREGIONS && loaded; ++reg) {
        int t = 0;
        while (t < w->challenge_count() && w->challenge(t).region != reg) {
            ++t;
        }
        if (t == w->challenge_count() || !g->debug(8, t + 16)) {
            continue;
        }
        ++regions;
        for (int k = 0; k < 3; ++k) {
            g->debug(3, WHEN[k]);
            g->debug(9, 0);
            Hud h;
            g->hud(&h);
            int bearing = -1, height = 0;
            const bool read = sscanf(h.toast, "sun %d %d", &bearing, &height) == 2;
            seen[reg][k] = bearing;
            off += read && (bearing - WAY[k]) * (bearing - WAY[k]) <= 1 ? 0 : 1;
        }
    }
    printf("    the sun at six, noon and six: %d, %d and %d degrees in Pine Ridge, %d, %d and %d in the snow\n", seen[0][0], seen[0][1], seen[0][2],
           seen[games::rb::NREGIONS - 1][0], seen[games::rb::NREGIONS - 1][1], seen[games::rb::NREGIONS - 1][2]);
    check(regions == games::rb::NREGIONS && off == 0, "one sun: in the east at six, the south at noon and the west at six, in every region");
}

// A record's bytes in a save (the records start at RECORDS: tag, length, bytes), or nullptr; *at: where its tag sits.
const uint8_t *save_record(const uint8_t *b, int n, int tag, int *at)
{
    for (int p = RECORDS; p + 3 <= n && b[p] != 0;) {
        const int len = b[p + 1] | b[p + 2] << 8;
        if (b[p] == tag && p + 3 + len <= n) {
            *at = p;
            return b + p + 3;
        }
        p += 3 + len;
    }
    return nullptr;
}

// Later lands: from the fourth new land on each has its weather by its seed (named on the new-land card, and as it is
// reached), before it none; a new land's places drawn from all of each region's names (each name the kind it always
// was), how the land was made kept in the save, a save from before that made as then; the first land as it was.
void land_weather_and_places()
{
    using games::rb::FIRST_LAND;
    using games::rb::land_temper;
    using games::rb::Site;
    using games::rb::Temper;
    using games::rb::World;
    const Temper *kinds[4] = {};
    int count[4] = {}, early = 0, odd = 0;
    uint32_t seed = FIRST_LAND;
    for (int k = 0; k < 400; ++k) {
        seed = seed * 1664525u + 1013904223u;
        early += land_temper(seed, 1 + k % 3) != nullptr ? 1 : 0;
        const Temper *t = land_temper(seed, 4 + k % 40);
        int i = 0;
        while (i < 3 && kinds[i] && kinds[i] != t) {
            ++i;
        }
        odd += !t || (kinds[i] && kinds[i] != t) ? 1 : 0;
        kinds[i] = t, ++count[i];
    }
    const int least = *std::min_element(count, count + 4), most = *std::max_element(count, count + 4);
    // the card on the third new land names the fourth's weather; the land reached says it too
    static uint8_t blob[2048], again[2048];
    auto g = games::make_ridgeback();
    g->reset(1, false);
    for (int i = 0; i < 30; ++i) {
        g->step(DT, {});
    }
    int n = g->save(blob, sizeof(blob));
    const bool shaped = n > RECORDS && get16(blob, SAVE_GEN) == games::rb::WORLD_GEN && blob[SAVE_GEN + 2] == 0;
    blob[SAVE_GEN + 2] = 2;  // (two new lands crossed to: the next is rougher)
    auto gr = games::make_ridgeback();
    gr->reset(2, false);
    gr->load(blob, n);
    gr->debug(7, 8);  // the new expedition card (M_CONFIRM)
    const bool rougher = !strcmp(gr->menu()->sub[0], "Rougher: more mud, rock and ravines");
    blob[SAVE_GEN + 2] = 3;  // (three: the next is the fourth new land)
    auto gw = games::make_ridgeback();
    gw->reset(2, false);
    gw->load(blob, n);
    gw->debug(7, 8);
    const Temper *named = nullptr;
    for (const Temper *t : kinds) {
        named = t && !strcmp(gw->menu()->sub[0], t->card) ? t : named;
    }
    Input pick;
    pick.choice = 0;  // a new land, same trucks
    gw->step(DT, pick);
    Hud h;
    gw->hud(&h);
    n = gw->save(blob, sizeof(blob));
    uint32_t land = 0;
    memcpy(&land, blob + 8, 4);
    const bool reached = named && blob[SAVE_GEN + 2] == 4 && land_temper(land, 4) == named && strstr(h.toast, named->name);
    printf("    4 weathers over 400 later lands (%d to %d of them each), none before the fourth new land; the card: \"%s\", then \"%s\"\n", least, most,
           named ? named->card : "", h.toast);
    check(early == 0 && odd == 0 && kinds[3] && least >= 60 && most <= 160 && shaped && rougher && reached,
          "a later land's weather: from the fourth new land, by its seed, named on the new-land card and on arrival");
    // that land's places mixed, kept so through a save, and a save from before that made as then
    int at = 0;
    const uint8_t *made = save_record(blob, n, games::rb::TAG_LAND, &at);
    auto g2 = games::make_ridgeback();
    g2->reset(2, false);
    const bool kept = made && made[0] == 1 && g2->load(blob, n);
    const int n2 = g2->save(again, sizeof(again));
    const uint8_t *made2 = save_record(again, n2, games::rb::TAG_LAND, &at);
    bool mixed_again = kept && made2 && made2[0] == 1;
    save_record(blob, n, games::rb::TAG_LAND, &at);
    memmove(blob + at, blob + at + 4, size_t(n - at - 4));  // (the record taken out: a save from before it)
    auto g3 = games::make_ridgeback();
    g3->reset(2, false);
    const bool older = made && g3->load(blob, n - 4);
    const int n3 = g3->save(again, sizeof(again));
    const uint8_t *made3 = save_record(again, n3, games::rb::TAG_LAND, &at);
    const bool as_then = older && made3 && made3[0] == 0;
    // each name's kind as the lands made before have them (the first land and 24 later ones), then 24 mixed lands
    std::unique_ptr<World> w(new World), plain(new World);
    uint8_t kind_of[256];
    memset(kind_of, 0xFF, sizeof(kind_of));
    w->build(FIRST_LAND, 0, true);  // (asked mixed: the first land is never)
    plain->build(FIRST_LAND, 0);
    const bool first = !w->mixed() && w->digest() == plain->digest();
    constexpr int LANDS = 24, NR = games::rb::NREGIONS, NK = games::rb::NKINDS;
    static int was[LANDS][NR][NK];  // (each land's regions as made before: what kinds they hold)
    memset(was, 0, sizeof(was));
    int unlike = 0, twice = 0, no_cabin = 0, lookouts = 0, own = 0, regions = 0;
    for (int k = -1; k < LANDS; ++k) {
        int lands = 0;
        const uint32_t s = k < 0 ? FIRST_LAND : later_land(k, &lands);
        plain->build(s, k < 0 ? 0 : land_rough(lands));
        for (int i = 0; i < plain->site_count(); ++i) {
            const Site &st = plain->site(i);
            unlike += kind_of[st.name] != 0xFF && kind_of[st.name] != st.kind ? 1 : 0;
            kind_of[st.name] = st.kind;
            if (k >= 0) {
                ++was[k][st.region][st.kind];
            }
        }
    }
    for (int k = 0; k < LANDS; ++k) {
        int lands = 0;
        const uint32_t s = later_land(k, &lands);
        w->build(s, land_rough(lands), true);
        uint8_t names[256] = {};
        for (int reg = 0; reg < NR; ++reg) {
            int mix[NK] = {};
            for (int i = 0; i < w->site_count(); ++i) {
                const Site &st = w->site(i);
                if (st.region == reg) {
                    twice += names[st.name]++ ? 1 : 0;
                    unlike += kind_of[st.name] != st.kind ? 1 : 0;
                    ++mix[st.kind];
                }
            }
            no_cabin += mix[games::rb::CABIN] == 0 ? 1 : 0;
            lookouts += mix[games::rb::TOWER] + mix[games::rb::OVERLOOK] > 4 ? 1 : 0;
            own += memcmp(mix, was[k][reg], sizeof(mix)) ? 1 : 0;
            ++regions;
        }
    }
    printf("    mixed places: %d of %d regions hold a mix of their own, %d places unlike their name, %d names twice, %d regions without a cabin\n", own, regions,
           unlike, twice, no_cabin);
    check(mixed_again && as_then && first && unlike == 0 && twice == 0 && no_cabin == 0 && lookouts == 0 && own * 4 >= regions * 3,
          "a new land's places mixed, each name its own kind, kept so in a save; a save from before and the first land as made then");
}

int main()
{
    printf("Ridgeback:\n");
    pilot();
    played();
    scanned();
    lands();
    records();
    summit_names();
    trails_by_name();
    board_stamps();
    flag_set_downs();
    land_history();
    land_weather_and_places();
    one_sun();
    printf(failures ? "%d checks failed\n" : "all checks passed\n", failures);
    return failures ? 1 : 0;
}
