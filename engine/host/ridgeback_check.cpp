// SPDX-License-Identifier: Apache-2.0
// Ridgeback's self-check on a desktop (it never ends, so it is checked for its pilot, its menus and its saved
// progress): the pilot drives the trails for minutes and finds places that pay; a played run opens its camp's menu,
// takes a job, keeps the job and the Marks through save() and load() (its progress readable at the save's end), and
// pays for paint; a save in a new land goes on from the title (resume) as reset() and load() have it, its land made
// once, and the title keeps the land; a landing is felt as hard as it was. Its sound, rendered as the board's audio
// task would: what a small speaker gives back of the low sounds, the effects by weight, thunder near and far, a falling
// star's and a radio call's own sounds, sand, rain and the tyres' air each its own, the winch's clicks and creak, the
// engine's misses, stall and starter, a run's pulse quickening with the truck and its flags' chimes (rising ahead of
// the ghost, falling behind), each land's own bed, and animals heard near and far and bolting. 30 steps a second with
// fixed seeds; exits non-zero when a check fails.
//   cmake -S host -B build-host && cmake --build build-host && build-host/ridgeback-check
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <chrono>
#include <memory>
#include <string>
#include <vector>

#include "game_ridgeback.h"
#include "games_audio.h"
#include "games_fx.h"
#include "ridgeback.h"
#include "ridgeback_game.h"
#if __has_include("../../components/app_rb_hud/rb_font_data.h")  // the app's font, beside the engine in Ridgeback's repo
#include "../../components/app_rb_hud/rb_font_data.h"
#define APP_FONT 1
#endif
#if __has_include("../../components/app_rb_play/rb_settings_note.h")  // (and the settings card's note, RB_SETTINGS_NOTE)
#include "../../components/app_rb_play/rb_settings_note.h"
#endif
#if __has_include("../../main/rb_log_ring.h")  // (and main.c's ring, where the game's log lines wait for app_main)
#include "../../main/rb_log_ring.h"
#define APP_LOG_RING 1
#endif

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

// A new driver's first card (the camp's, on the run's first step) closed as the player would: the world goes on.
void welcomed(games::Game &g)
{
    g.step(DT, {});
    Input shut;
    shut.choice = -2;
    g.step(DT, shut);
    g.take_events();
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
    g->step(DT, pick);  // (tapped again: it ends this expedition)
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

// ---- jobs, tows and rewards: a save's fields where SAVE_VERSION 15 put them (they stay put), changed to set a scene

constexpr int AT_MARKS = 12, AT_REP = 20, AT_TIERS = 24, AT_FOUND = 38, AT_DISTANCE = 472, AT_JOBS = 476, AT_OPENED = 515, AT_OWED = 517;
constexpr int AT_CH_FOUND = 505, AT_JACKS = 590, AT_ROLLED = 591, AT_FEATS = 677, AT_TOWS = 689, AT_RECORDS = 721;  // (the records: after the fields)
constexpr int AT_CH_DONE = 507, F_CLEAN = 7, F_SELF = 18, TAG_SINCE_TOW = 30, TAG_TRAIL_PAY = 31, TAG_PENNANT = 32;  // (the game's Feats and SaveTags)
constexpr int M_PAINT3 = 20;  // (the game's MenuKind: the paint shop's last page)

template <class T>
void poke(uint8_t *b, int at, T v)
{
    memcpy(b + at, &v, sizeof(T));
}
template <class T>
T peek(const uint8_t *b, int at)
{
    T v;
    memcpy(&v, b + at, sizeof(T));
    return v;
}

// Where a record's bytes start in a save (-1: none of that tag), and the save without it (as a build before it wrote it).
int record_at(const uint8_t *b, int n, int tag)
{
    for (int at = AT_RECORDS; at + 3 <= n && b[at] != 0; at += 3 + peek<uint16_t>(b, at + 1)) {
        if (b[at] == tag) {
            return at + 3;
        }
    }
    return -1;
}
int strip_record(uint8_t *b, int n, int tag)
{
    const int at = record_at(b, n, tag);
    if (at < 0) {
        return n;
    }
    const int len = 3 + peek<uint16_t>(b, at - 2);
    memmove(b + at - 3, b + at - 3 + len, size_t(n - (at - 3 + len)));
    return n - len;
}
// The save with a record of that tag put in (in place of its own), the last of the records: its new length.
int put_record_in(uint8_t *b, int n, int tag, const uint8_t *rec, int len)
{
    n = strip_record(b, n, tag);
    int at = AT_RECORDS;
    while (at + 3 <= n && b[at] != 0) {
        at += 3 + peek<uint16_t>(b, at + 1);
    }
    memmove(b + at + 3 + len, b + at, size_t(n - at));
    b[at] = uint8_t(tag);
    poke<uint16_t>(b, at + 1, uint16_t(len));
    memcpy(b + at + 3, rec, size_t(len));
    return n + 3 + len;
}

// A run at the first camp, its save (to change), and a game that loads it (afresh: what the load said is the message).
struct Scene {
    uint8_t blob[2048];
    int n = 0;
    std::unique_ptr<games::Game> g;
    Scene()
    {
        auto a = games::make_ridgeback();
        a->reset(1, false);
        for (int i = 0; i < 30; ++i) {
            a->step(DT, {});
            a->take_events();
        }
        n = a->save(blob, sizeof(blob));
    }
    bool load(int level = 1)
    {
        g = games::make_ridgeback();
        g->reset(2, false);
        games::ridgeback_level(*g, level);  // (the driver's, as the app gives it before a save loads)
        return g->load(blob, n);
    }
    void step(Input in = {})
    {
        g->step(DT, in);
        g->take_events();
    }
    Hud hud() const
    {
        Hud h;
        g->hud(&h);
        return h;
    }
    int save(uint8_t *out)
    {
        return g->save(out, 2048);
    }
};

// A storm's bonus is pay like any other: half of it goes to the slate while there is one.
void storm_pay()
{
    Scene s;
    poke<int32_t>(s.blob, AT_OWED, 400);
    s.load();
    s.g->set_bot(true);   // (driven on the trails through it)
    s.g->debug(5, 12);  // a storm now, four minutes long
    static uint8_t was[2048], now[2048];
    struct Paid {
        int marks, slate;
    } paid[64] = {};  // (each step's pay: Marks and the slate paid off; its message may wait behind others)
    int n_paid = 0, pay = 0, slate = -1;
    uint32_t seq = 0;
    s.save(was);
    for (int i = 0; i < 30 * 300 && !pay; ++i) {
        s.step();
        s.save(now);
        const int marks = peek<int32_t>(now, AT_MARKS) - peek<int32_t>(was, AT_MARKS), off = peek<int32_t>(was, AT_OWED) - peek<int32_t>(now, AT_OWED);
        if (marks + off > 0) {
            paid[n_paid++ % 64] = {marks, off};
        }
        memcpy(was, now, sizeof(was));
        const Hud h = s.hud();
        if (h.toast_seq != seq) {
            seq = h.toast_seq;
            const char *at = strstr(h.toast, "Weathered");
            pay = at && strstr(at, ": +") ? atoi(strstr(at, ": +") + 3) : 0;
        }
    }
    for (int k = 0; k < std::min(n_paid, 64) && pay > 0; ++k) {
        slate = paid[k].marks + paid[k].slate == pay ? paid[k].slate : slate;
    }
    printf("    weathered the storm: +%d Marks, %d of them to the slate\n", pay, slate);
    check(pay > 0 && slate == pay / 2, "a storm's bonus pays the slate first, as other pay does");
}

// Late in an expedition (every place found, every pass open) every slot on a camp's job board offers work (a quarter
// said "No work here": a place to scout, with none left to find).
void job_slots()
{
    Scene s;
    poke<uint64_t>(s.blob, AT_FOUND, ~uint64_t(0));
    poke<int32_t>(s.blob, AT_REP, 2000);
    s.blob[AT_OPENED] = 4;
    int slots = 0, work = 0;
    for (uint32_t jobs = 0; jobs < 12; ++jobs) {  // (the boards change with the jobs done)
        poke<uint32_t>(s.blob, AT_JOBS, jobs);
        s.load();
        Input tap, pick;
        tap.action = true, pick.choice = 0;
        s.step(tap);   // the camp
        s.step(pick);  // its job board
        const games::Menu *m = s.g->menu();
        for (int r = 0; r < 3 && m && m->open; ++r) {
            ++slots;
            work += m->enabled[r] && strcmp(m->row[r], "No work here") != 0;
        }
    }
    printf("    %d of %d slots offer work\n", work, slots);
    check(slots == 36 && work == slots, "late in an expedition, every job slot offers work");
}

// A tow made as a save is loaded (left on its roof, no jack): it says what it took as a tow in play does (here the
// slate: no Marks), and counts as a tow: one more, and Self-reliant counts from it. It goes by the driver's level,
// given before the load (the title's demo before it drives at Normal): on Easy at half price, on Hard never past its
// shorter slate.
void tow_on_load()
{
    Scene s;
    s.blob[AT_ROLLED] = 1, s.blob[AT_JACKS] = 0;
    poke<int32_t>(s.blob, AT_MARKS, 0);
    poke<float>(s.blob, AT_DISTANCE, 5000);
    const bool loaded = s.load();
    const Hud h = s.hud();
    static uint8_t b[2048];
    const int n = s.save(b), since = record_at(b, n, TAG_SINCE_TOW);
    printf("    \"%s\"\n", h.toast);
    check(loaded && strstr(h.toast, "Left on its roof. Towed to") && strstr(h.toast, "on your slate") && !strstr(h.toast, "Marks") &&
          peek<uint16_t>(b, AT_TOWS) == 1 && since > 0 && peek<float>(b, since) < 1,
          "a tow as a save loads: said as it went (the slate), and counted as a tow");
    int cost[3] = {}, owed[3] = {};  // (each level: what it cost with 5000 Marks; what is owed after it with none, 200 owed)
    for (int level = 0; level < 3; ++level) {
        Scene rich, broke;
        rich.blob[AT_ROLLED] = broke.blob[AT_ROLLED] = 1, rich.blob[AT_JACKS] = broke.blob[AT_JACKS] = 0;
        poke<int32_t>(rich.blob, AT_MARKS, 5000);
        rich.load(level);
        rich.save(b);
        cost[level] = 5000 - peek<int32_t>(b, AT_MARKS);
        poke<int32_t>(broke.blob, AT_MARKS, 0);
        poke<int32_t>(broke.blob, AT_OWED, 200);
        broke.load(level);
        broke.save(b);
        owed[level] = peek<int32_t>(b, AT_OWED);
    }
    printf("    by level (Easy, Normal, Hard): %d, %d and %d Marks; with none and 200 owed, %d, %d and %d owed after\n", cost[0], cost[1], cost[2], owed[0],
           owed[1], owed[2]);
    check(cost[1] > 0 && abs(2 * cost[0] - cost[1]) <= 10 && cost[2] == cost[1] && owed[1] > games::rb::DEBT_MAX / 2 && owed[2] <= games::rb::DEBT_MAX / 2,
          "a tow as a save loads: at the driver's level (Easy half price, Hard's shorter slate)");
}

// The messages said from now on (the one showing first), each once, any card that comes up closed as the player
// would: up to max of them, within seconds.
int messages(Scene &s, char (*out)[96], int max, float seconds = 10)
{
    int n = 0;
    Hud h = s.hud();
    uint32_t seq = h.toast_seq;
    if (h.toast[0] && max > 0) {
        snprintf(out[n++], 96, "%s", h.toast);
    }
    for (int i = 0; i < int(seconds * 30) && n < max; ++i) {
        const games::Menu *m = s.g->menu();
        Input in;
        in.choice = m && m->open ? -2 : -1;
        s.step(in);
        h = s.hud();
        if (h.toast[0] && h.toast_seq != seq && (n == 0 || strcmp(h.toast, out[n - 1]) != 0)) {
            snprintf(out[n++], 96, "%s", h.toast);
        }
        seq = h.toast_seq;
    }
    return n;
}

// A part handed over for a tow, worth more than the tow: the difference back, off the slate first, the rest in Marks.
void tow_change()
{
    Scene s;
    static const uint8_t TIERS[10] = {3};  // (the turbo V6, worth 1300 handed over; nothing else above stock)
    memcpy(s.blob + AT_TIERS, TIERS, sizeof(TIERS));
    poke<int32_t>(s.blob, AT_MARKS, 0);
    poke<int32_t>(s.blob, AT_OWED, 100);
    s.load();
    s.g->debug(7, 17);  // the tow card (M_TOW)
    const games::Menu *m = s.g->menu();
    const int cost = atoi(m->note[0]);
    const bool offered = !strcmp(m->row[2], "Trade in the engine") && strstr(m->sub[2], "change");
    Input pick;
    pick.choice = 2;
    s.step(pick);
    const Hud h = s.hud();
    static uint8_t b[2048];
    s.save(b);
    char msg[2][96] = {};  // (what went, then the Marks and the slate)
    messages(s, msg, 2);
    printf("    a %d-Mark tow for the 1300 turbo, 100 owed: \"%s\", \"%s\"\n", cost, msg[0], msg[1]);
    check(offered && cost > 0 && h.score == 1300 - cost - 100 && peek<int32_t>(b, AT_OWED) == 0 && b[AT_TIERS] == 2 && strstr(msg[1], "100 off your slate"),
          "a part worth more than its tow: the difference back, off the slate first");
}

// Self-reliant: 30 km since the last tow. A save from before the count: never towed, all its distance counts; towed,
// from then on. With the count, the title says how far, and the last few metres earn it.
void self_reliant()
{
    static uint8_t b[2048];
    auto earned = [&](Scene & s) {
        for (int i = 0; i < 30 * 4; ++i) {  // (achievements are looked at once a second)
            s.step();
        }
        s.save(b);
        return (peek<uint32_t>(b, AT_FEATS) >> F_SELF & 1) != 0;
    };
    Scene never, towed, near;
    never.n = strip_record(never.blob, never.n, TAG_SINCE_TOW);
    poke<float>(never.blob, AT_DISTANCE, 31000);
    never.load();
    const bool never_earns = earned(never);
    towed.n = strip_record(towed.blob, towed.n, TAG_SINCE_TOW);
    poke<float>(towed.blob, AT_DISTANCE, 31000);
    poke<uint16_t>(towed.blob, AT_TOWS, 1);
    towed.load();
    const bool towed_earns = earned(towed);
    const int since = record_at(b, towed.save(b), TAG_SINCE_TOW);
    const float from = since > 0 ? peek<float>(b, since) : -1;
    const int at = record_at(near.blob, near.n, TAG_SINCE_TOW);
    poke<float>(near.blob, AT_DISTANCE, 40000);
    poke<uint16_t>(near.blob, AT_TOWS, 2);
    if (at > 0) {
        poke<float>(near.blob, at, 29995);  // (5 m to go)
    }
    near.load();
    char notes[3][64] = {};
    games::ridgeback_notes(b, near.save(b), notes, 3);
    Input go;
    go.y = 1;
    for (int i = 0; i < 30 * 5; ++i) {
        near.step(go);
    }
    const bool near_earns = earned(near);
    printf("    \"%s\"\n", notes[0]);
    check(never_earns && !towed_earns && from >= 0 && from < 50, "a save from before the count: never towed, all of it counts; towed, from then");
    check(at > 0 && strstr(notes[0], "Self-reliant: 29 of 30 km since the last tow") && near_earns, "Self-reliant: 30 km since the last tow");
}

// Standing (reputation past 750, all of it at 1,500): the job board offers more fragile loads, each paying more, and
// says so; the trail of the day pays half as much again; a radio call asks for you by name and pays more.
void standing()
{
    struct Board {
        int fragile = 0, pay[20][3] = {};
        bool frag[20][3] = {}, says = false;
    };
    auto boards = [](int rep) {
        Board b;
        Scene s;
        poke<uint64_t>(s.blob, AT_FOUND, ~uint64_t(0));
        poke<int32_t>(s.blob, AT_REP, rep);
        s.blob[AT_OPENED] = 4;
        for (uint32_t jobs = 0; jobs < 20; ++jobs) {
            poke<uint32_t>(s.blob, AT_JOBS, jobs);
            s.load();
            Input tap, pick;
            tap.action = true, pick.choice = 0;
            s.step(tap);
            s.step(pick);
            const games::Menu *m = s.g->menu();
            b.says = b.says || (m && strstr(m->body, "Known as you are, fragile loads pay +70%, not the usual +30%."));
            for (int r = 0; r < 3 && m && m->open; ++r) {
                b.frag[jobs][r] = strstr(m->sub[r], " fragile crate") != nullptr;  // (the row is the place; the load under it)
                b.pay[jobs][r] = atoi(m->note[r] + 1);
                b.fragile += b.frag[jobs][r];
            }
        }
        return b;
    };
    static Board plain, known;  // (750: none yet; 1,500: all of it)
    plain = boards(750), known = boards(1500);
    float ratio = 0;
    int both = 0;
    for (int j = 0; j < 20; ++j) {
        for (int r = 0; r < 3; ++r) {
            if (plain.frag[j][r] && known.frag[j][r] && plain.pay[j][r] > 0) {
                ratio += float(known.pay[j][r]) / float(plain.pay[j][r]), ++both;
            }
        }
    }
    ratio /= float(std::max(1, both));
    printf("    fragile loads on 20 boards: %d at 750 reputation, %d at 1,500, paying %.2f times as much\n", plain.fragile, known.fragile, double(ratio));
    check(!plain.says && known.says && known.fragile > plain.fragile && both > 0 && fabsf(ratio - 1.7f / 1.3f) < 0.01f,
          "standing: more fragile loads, paying more, and the job board says so");

    auto daily = [](int rep) {  // (what the trail of the day is said to pay, a few seconds out)
        Scene s;
        poke<int32_t>(s.blob, AT_REP, rep);
        poke<uint16_t>(s.blob, AT_CH_FOUND, 0xFFFF);
        s.blob[AT_OPENED] = 4;
        s.load();
        uint32_t seq = 0;
        for (int i = 0; i < 30 * 30; ++i) {
            s.step();
            const Hud h = s.hud();
            const char *at = h.toast_seq != seq ? strstr(h.toast, "Run it today for ") : nullptr;
            seq = h.toast_seq;
            if (at) {
                return atoi(at + 17);
            }
        }
        return 0;
    };
    const int d0 = daily(750), d1 = daily(1500);
    printf("    the trail of the day: %d Marks at 750 reputation, %d at 1,500\n", d0, d1);
    check(d0 > 0 && abs(2 * d1 - 3 * d0) <= 3, "standing: the trail of the day pays half as much again");

    Scene s;  // (the first call comes six minutes in)
    poke<int32_t>(s.blob, AT_REP, 1500);
    s.blob[AT_OPENED] = 4;
    s.load();
    const games::Menu *m = nullptr;
    for (int i = 0; i < 30 * 400 && !(m && m->open); ++i) {
        s.step();
        m = s.g->menu();
    }
    printf("    \"%s\" %s\n", m && m->open ? m->body : "", m && m->open ? m->note[0] : "");
    check(m && m->open && strstr(m->body, "asks for you by name") && strstr(m->body, "50% more"), "standing: a radio call asks for you by name, for more");
}

// What finished trails have paid (leaders beaten, clean bonuses, the day of a best's bonus) is kept through a save. A
// save from before it: no leader beaten; with a clean finish ever made, the trails done count as paid (none twice).
void trail_pay()
{
    static uint8_t b[2048];
    Scene kept;
    const int at = record_at(kept.blob, kept.n, TAG_TRAIL_PAY);
    if (at > 0) {
        poke<uint16_t>(kept.blob, at, 0x21), poke<uint16_t>(kept.blob, at + 2, 0x05), poke<uint32_t>(kept.blob, at + 4, 0x80000003u);
    }
    kept.load();
    const int k = record_at(b, kept.save(b), TAG_TRAIL_PAY);
    const bool same = at > 0 && k > 0 && peek<uint16_t>(b, k) == 0x21 && peek<uint16_t>(b, k + 2) == 0x05 && peek<uint32_t>(b, k + 4) == 0x80000003u;
    uint16_t clean[2] = {};
    for (int ever = 0; ever < 2; ++ever) {
        Scene old;
        old.n = strip_record(old.blob, old.n, TAG_TRAIL_PAY);
        poke<uint16_t>(old.blob, AT_CH_DONE, 0x0C);
        const uint32_t feats = peek<uint32_t>(old.blob, AT_FEATS);
        poke<uint32_t>(old.blob, AT_FEATS, ever ? feats | 1u << F_CLEAN : feats & ~(1u << F_CLEAN));
        old.load();
        const int o = record_at(b, old.save(b), TAG_TRAIL_PAY);
        clean[ever] = o > 0 && peek<uint16_t>(b, o) == 0 ? peek<uint16_t>(b, o + 2) : 0xFFFF;
    }
    printf("    an older save's clean bonuses counted paid: %x with no clean finish ever, %x with one (trails done: c)\n", clean[0], clean[1]);
    check(same && clean[0] == 0 && clean[1] == 0x0C, "what finished trails have paid: kept through a save; an older save's, none paid twice");
}

// A pennant for the aerial: a driver well known (750 reputation) buys a new colour on the paint shop's last page, and
// it flies at once (a few pixels of the frame change, nothing else), is kept through a save, and the others are theirs
// to switch between; a driver not yet known can't buy one.
void pennant()
{
    auto shop = [](int rep, int pick, uint16_t *frame) {
        static Scene s;
        s = Scene();
        poke<int32_t>(s.blob, AT_REP, rep);
        poke<int32_t>(s.blob, AT_MARKS, 500);
        s.load();
        s.g->debug(7, M_PAINT3);
        Input in;
        in.choice = pick;
        s.step(in);
        if (frame) {
            s.g->render(frame);
        }
        return &s;
    };
    static uint16_t orange[480 * 480], red[480 * 480];
    shop(800, -1, orange);
    Scene *s = shop(800, 3, red);
    const games::Menu *m = s->g->menu();
    const Hud h = s->hud();
    int changed = 0;
    for (int i = 0; i < 480 * 480; ++i) {
        changed += orange[i] != red[i];
    }
    static uint8_t b[2048];
    const int at = record_at(b, s->save(b), TAG_PENNANT);
    const bool bought = m && !strcmp(m->row[2], "Pennant: Red") && m->enabled[2] && !strcmp(m->row[3], "New pennant: Yellow") && h.score == 380 &&
                        at > 0 && b[at] == 1 && b[at + 1] == 3;
    memcpy(s->blob, b, sizeof(b));
    s->n = s->save(s->blob);
    s->load();
    s->g->debug(7, M_PAINT3);
    const bool kept = !strcmp(s->g->menu()->row[2], "Pennant: Red");
    Input back;
    back.choice = 2;
    s->step(back);
    const bool switched = !strcmp(s->g->menu()->row[2], "Pennant: Orange") && s->hud().score == 380;
    s = shop(700, 3, nullptr);
    m = s->g->menu();
    const bool unknown = m && !m->enabled[3] && !strcmp(m->note[3], "750 rep") && s->hud().score == 500 && !strcmp(m->row[2], "Pennant: Orange");
    printf("    a red pennant for 120 Marks: %d pixels of the frame changed\n", changed);
    check(bought && changed > 0 && changed < 400 && kept && switched && unknown, "a pennant for the aerial: bought when well known, flown, kept, switched");
}

// A save from a newer build (its version past this one's): read as one without loading it, refused by resume() and
// load(), and the run played in its place saves nothing over it; so is one that isn't a save, or one cut short. A new
// expedition begun by choice (the title's "Start a new one": reset) saves again.
void newer_save()
{
    auto g = games::make_ridgeback();
    g->reset(1, false);
    for (int i = 0; i < 30; ++i) {
        g->step(DT, {});
        g->take_events();
    }
    static uint8_t blob[2048], out[2048], junk[64];
    const int n = g->save(blob, sizeof(blob));
    const int was = games::ridgeback_save_state(blob, n);
    uint16_t version = 0;
    const uint16_t later = 16;
    memcpy(&version, blob + 4, 2);  // (after the magic)
    memcpy(blob + 4, &later, 2);
    auto refused = [&](const uint8_t *save, int len) {  // (Play from the title: resume(); and a load() after a reset)
        auto t = games::make_ridgeback();
        t->reset(1, true);
        bool taken = t->resume(2, save, len);
        int wrote = t->save(out, sizeof(out));
        for (int i = 0; i < 90; ++i) {  // (played on a while: still nothing)
            t->step(DT, {});
            t->take_events();
        }
        wrote += t->save(out, sizeof(out));
        auto l = games::make_ridgeback();
        l->reset(2, false);
        taken = taken || l->load(save, len);
        wrote += l->save(out, sizeof(out));
        return !taken && wrote == 0;
    };
    printf("    a save marked version 16: read as %d (a newer build's: %d), its progress %d\n", games::ridgeback_save_state(blob, n), games::RIDGEBACK_SAVE_NEWER,
           games::ridgeback_progress(blob, n));
    check(was == games::RIDGEBACK_SAVE_READABLE && games::ridgeback_save_state(blob, n) == games::RIDGEBACK_SAVE_NEWER && refused(blob, n),
          "a save from a newer build: refused by resume() and load(), nothing saved over it");
    auto f = games::make_ridgeback();
    f->reset(1, true);
    const bool taken = f->resume(2, blob, n);
    f->reset(3, false);  // (a new one, as the title's Start a new one begins it)
    const int fresh = f->save(out, sizeof(out));
    check(!taken && fresh > 0 && games::ridgeback_save_state(out, fresh) == games::RIDGEBACK_SAVE_READABLE, "a new expedition begun in its place saves again");
    memset(junk, 0x5A, sizeof(junk));
    memcpy(blob + 4, &version, 2);
    check(games::ridgeback_save_state(nullptr, 0) == games::RIDGEBACK_SAVE_NONE && games::ridgeback_save_state(junk, sizeof(junk)) == games::RIDGEBACK_SAVE_DAMAGED &&
          refused(junk, sizeof(junk)) && refused(blob, 100) && !refused(blob, n),
          "one that isn't a save, or is cut short: refused the same");
}

// The new expedition card's rows (the family's next land, a land of your own, start over) end an expedition only on
// a second tap within 5 s: the first says so and has it saved as it stands (the app sets that save aside as the last
// expedition when ridgeback_ended() says, once); a tap after 5 s, or after the card was closed, is a first tap again.
void ending()
{
    auto g = games::make_ridgeback();
    g->reset(1, false);
    for (int i = 0; i < 30; ++i) {
        g->step(DT, {});
        g->take_events();
    }
    static uint8_t blob[2048];
    auto land = [&]() {  // (the land the expedition is in: after the save's magic and version)
        uint32_t seed = 0;
        if (g->save(blob, sizeof(blob)) > 12) {
            memcpy(&seed, blob + 8, 4);
        }
        return seed;
    };
    const uint32_t first = land();
    Input over, closed, none;
    over.choice = 2, closed.choice = -2;  // start over from scratch; the card's way out
    auto tap = [&](const Input & in) {
        g->step(DT, in);
        return g->take_events();
    };
    g->debug(7, 8);  // the new expedition card (M_CONFIRM)
    const uint32_t ev = tap(over);
    const games::Menu *m = g->menu();
    const bool asked = m && m->open && !strcmp(m->note[2], "Tap again") && (ev & games::EV_SAVE) && land() == first && !games::ridgeback_ended(*g);
    for (int i = 0; i < 6 * 30; ++i) {  // (6 s, the card up: the tap waited for goes)
        tap(none);
    }
    const bool lapsed = !m->note[2][0];
    tap(over);
    tap(closed);
    g->debug(7, 8);
    tap(over);
    const bool kept = land() == first && !games::ridgeback_ended(*g);  // (a tap after 5 s, then one after the card closed: first taps)
    const uint32_t ev2 = tap(over);
    const bool ended = land() != first && (ev2 & games::EV_SAVE) && games::ridgeback_ended(*g) && !games::ridgeback_ended(*g);
    auto ends = [&](int row) {  // (the rows that make a new land: the same two taps)
        Input pick;
        pick.choice = row;
        const uint32_t was = land();
        g->debug(7, 8);
        const uint32_t once = tap(pick);
        const bool waits = land() == was && (once & games::EV_SAVE) && !games::ridgeback_ended(*g);
        const uint32_t twice = tap(pick);
        return waits && land() != was && (twice & games::EV_SAVE) && games::ridgeback_ended(*g) && !games::ridgeback_ended(*g);
    };
    const bool next = ends(0), own = ends(1);
    printf("    asked %d, lapsed %d, kept %d, ended %d; the family's next land %d, a land of your own %d\n", asked, lapsed, kept, ended, next, own);
    check(asked && lapsed && kept && ended && next && own, "every row that ends the expedition does so only on a second tap within 5 s");
}

// The trail board keeps each trail's best times apart from the ghosts (16 of them, the least lately run going): runs
// on later lands never push the first land's times out. Read back, it is written the same; a board from before the
// times were kept apart (0.3.0's: ghosts only, their times with them) keeps those times.
void board_times()
{
    auto g = games::make_ridgeback();
    g->reset(1, false);
    const char *const names[4] = {"Fox", "Hawk", "Bear", "Elk"};
    games::ridgeback_board_set(*g, nullptr, 0, 0, names);
    static uint8_t save[2048], board[games::RIDGEBACK_BOARD_CAP], again[games::RIDGEBACK_BOARD_CAP];
    uint32_t first = 0;
    if (g->save(save, sizeof(save)) > 12) {
        memcpy(&first, save + 8, 4);  // (the first land: after the save's magic and version)
    }
    struct Seen {
        int ghosts = 0, times = 0, first = 0, ghosts_end = 0;
    };
    auto walk = [&](const uint8_t *b, int n) {  // (the board's entries: ghosts, then the times in chunks with used 0)
        Seen s;
        int at = 4;
        while (at + 21 <= n) {
            uint32_t seed = 0, used = 0, item = 0;
            uint16_t count = 0;
            memcpy(&seed, b + at, 4), memcpy(&used, b + at + 4, 4), memcpy(&count, b + at + 11, 2);
            for (int i = 0; !used && i < count; ++i) {
                memcpy(&item, b + at + 21 + 13 * i, 4);
                ++s.times, s.first += item == first;
            }
            s.ghosts += used != 0;
            at += 21 + 2 * b[at + 10];
            s.ghosts_end = used ? at : s.ghosts_end;
        }
        return s;
    };
    Input pick;
    pick.choice = 0;  // (the new expedition card: a new land)
    int first_trails = 0, runs = 0;
    for (int land = 0; land < 8; ++land) {  // (each trail of the first land and seven more, a run of a minute or so)
        for (int t = 0; t < 16 && g->debug(10, (600 + t) * 16 + t); ++t) {  // (each trail: 16 at most)
            first_trails += land == 0, ++runs;
        }
        g->debug(7, 8);
        g->step(DT, pick);
        g->step(DT, pick);
        g->take_events();
    }
    uint32_t seq = 0;
    const int n = games::ridgeback_board_get(*g, board, sizeof(board), &seq);
    const Seen s = walk(board, n);
    printf("    %d runs on 8 lands: a board of %d bytes, %d ghosts, %d trails' times, %d of the first land's %d\n", runs, n, s.ghosts, s.times, s.first,
           first_trails);
    check(first_trails > 0 && s.ghosts == 16 && s.times == 96 && s.first == first_trails, "runs on later lands never push the first land's best times out");
    auto g2 = games::make_ridgeback();
    g2->reset(1, false);
    games::ridgeback_board_set(*g2, board, n, 1, names);
    seq = 0;
    const int n2 = games::ridgeback_board_get(*g2, again, sizeof(again), &seq);
    check(n2 == n && !memcmp(board, again, size_t(n)), "the board read back is written the same");
    games::ridgeback_board_set(*g2, board, s.ghosts_end, 1, names);  // (0.3.0's: the ghosts alone)
    seq = 0;
    const int n3 = games::ridgeback_board_get(*g2, again, sizeof(again), &seq);
    const Seen s3 = walk(again, n3);
    check(s3.ghosts == 16 && s3.times == 16 && !memcmp(board, again, size_t(s.ghosts_end)), "a board of ghosts alone (0.3.0's) keeps their times");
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
                    g->step(DT, pick);  // (tapped again: it ends this expedition)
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
    check(welcomed && !m->open && strstr(h.line, "job board"), "a new driver's run opens the camp's card, to take a job; then the line says how");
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

// With nothing to follow, the compass suggests (dimmer): the trail of the day's sign, or below a fifth of a tank the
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
        // (round in circles till it sticks and comes free: where that is turns on the truck's physics, so a wider or
        // tighter circle if two minutes of one don't do it)
        static const float TURN[4] = {0.3f, 0.4f, 0.2f, 0.5f};
        bool ok = true;
        for (int s = 0; s < 4 && cycles[k] < 2; ++s) {
            auto g = games::make_ridgeback();
            g->reset(1, false);
            Input in;
            in.level = 0;
            g->step(DT, in);  // (the first card)
            in.choice = -2;
            g->step(DT, in);
            in.choice = -1, in.button = k ? 2 : -1;  // (the driver's own: the tyres let down)
            g->step(DT, in);
            in.button = -1, in.x = TURN[s], in.y = 1;
            bool low = false;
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
        pick.choice = k == 2 ? 1 : 0;  // a new land, same trucks; a land of your own
        g->step(DT, pick);
        g->step(DT, pick);  // (tapped again: it ends this expedition)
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
        g->debug(10, runs[i][1] * 16);  // (the first trail's run ends)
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
    Input shut;
    shut.choice = -2;
    step({}), step(shut);  // (a new driver's first card, the camp's: closed)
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
    for (int i = 0; i < 8 && g->menu()->open; ++i) {
        step(close);  // (a card's page goes back to the one it came from: the postcards' to the album, the records...)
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
    Input shut;
    shut.choice = -2;
    step({}), step(shut);  // (a new driver's first card, the camp's: closed)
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
    const double first = open(a);
    double again = 1e9;
    for (int k = 0; k < 3; ++k) {  // (the quickest of three: a busy machine's pause is not the map's)
        again = std::min(again, open(b));
    }
    printf("    the map opened in %.2f ms, again in %.3f ms\n", first, again);
    check(first > 0 && again >= 0 && again * 4 < first && !memcmp(a, b, sizeof(a)), "the map's land is made once: opened again at once, the same");
}

#ifdef APP_FONT
// How wide the app draws s (to end) in its font: size 0 is its 13 px, 1 its 16, 2 its 20 (UTF-8: its few marks past
// ASCII).
int text_width(int size, const char *s, const char *end)
{
    const rb_font_t &f = RB_FONTS[size];
    int w = 0;
    while (s < end && *s) {
        uint32_t cp = uint8_t(*s++);
        if (cp >= 0x80) {
            const int n = cp >= 0xF0 ? 3 : cp >= 0xE0 ? 2 : 1;
            cp &= 0x3Fu >> n;
            for (int k = 0; k < n && (uint8_t(*s) & 0xC0) == 0x80; ++k) {
                cp = cp << 6 | (uint8_t(*s++) & 0x3F);
            }
        }
        int g = cp >= RB_FONT_FIRST && cp < RB_FONT_ASCII_END ? int(cp - RB_FONT_FIRST) : -1;
        for (int k = 0; g < 0 && k < int(sizeof(RB_FONT_EXTRA) / sizeof(RB_FONT_EXTRA[0])); ++k) {
            g = RB_FONT_EXTRA[k] == cp ? RB_FONT_ASCII_END - RB_FONT_FIRST + k : -1;
        }
        w += g < 0 ? f.space : int(f.glyphs[g][1]);
    }
    return w;
}

// Whether the app draws all of s in lines w pixels wide, at most lines of them (as rb_text breaks them: at the last
// space that fits, and at a newline; else an ellipsis, or a word split).
bool fits(int size, int w, int lines, const char *s)
{
    for (int n = 0; *s; ++n) {
        const char *end = s + strcspn(s, "\n"), *stop = nullptr;
        for (const char *q = s; q <= end && text_width(size, s, q) <= w; ++q) {
            if (q == end || *q == ' ') {
                stop = q;
            }
        }
        if (n >= lines || !stop) {
            return false;
        }
        for (s = stop; *s == ' ' || *s == '\n'; ++s) {
        }
    }
    return true;
}

// A card's first words cut, as the app lays a card out (rb_play.cpp's draw_menu): the title up to the close tab, the
// words in three lines, a row's line beside its picture and note, the line under it, a note in 150 pixels; a title, a
// row or the line under it that fills its buffer was cut there, mid-word. Null: none.
const char *card_cut(const games::Menu &m)
{
    constexpr int CARD_X = 18, CARD_W = 444, CLOSE_W = 150, ROW_W = 408;  // (the app's)
    auto wide = [](int size, const char *s) {
        return text_width(size, s, s + strlen(s));
    };
    const int cw = std::min(CLOSE_W - 14, wide(1, m.close) + 50), cx = CARD_X + CARD_W - 16 - cw;
    const int tx = CARD_X + (m.title_icon > games::ICON_NONE ? 54 : 22);
    if (strlen(m.title) + 1 >= sizeof(m.title) || !fits(2, cx - 10 - tx, 1, m.title)) {
        return m.title;
    }
    if (wide(1, m.close) > cw - 44) {
        return m.close;
    }
    if (!fits(0, ROW_W - 8, 3, m.body)) {
        return m.body;
    }
    for (int i = 0; i < games::MENU_ROWS; ++i) {
        const int pic = (m.swatch[i] >> 24) || m.icon[i] > games::ICON_NONE ? 52 : 14;
        const int nw = m.note[i][0] ? std::min(150, wide(0, m.note[i])) + 36 : 0;
        if (strlen(m.row[i]) + 1 >= sizeof(m.row[i]) || !fits(1, ROW_W - pic - nw - 12, 1, m.row[i])) {
            return m.row[i];
        }
        if (strlen(m.sub[i]) + 1 >= sizeof(m.sub[i]) || !fits(0, ROW_W - pic - 14 - (m.pips[i] ? 52 : 0), 1, m.sub[i])) {
            return m.sub[i];
        }
        if (wide(0, m.note[i]) > 150) {
            return m.note[i];
        }
    }
    return nullptr;
}

// Whether a message is drawn whole on the app's note (rb_play.cpp's note: one line or two of its 16 px as the words
// break, else three of its 13), and was whole in the game's buffer.
bool note_fits(const char *s)
{
    return strlen(s) + 1 < sizeof(Hud{}.toast) && (fits(1, 400 - 32, 2, s) || fits(0, 400 - 32, 3, s));
}
#endif

// Every card's words, and the status line, as the app draws them (its font, its card), in eight lands made anew (their
// places' names on the job board, the logbook, the camp's card), and every place's name on its own card: none cut, at
// its buffer's end or by the app (no ellipsis, no word split). With them a new driver's first card, the new expedition
// card's rows waiting for their second tap, the status line at a camp as each way to drive has it, a ninth land crossed
// with everything found (its card, its best times and postcards page by page, the passport), the trucks card as each
// truck driven compares the others (and each other's own card), and a driver well known: the job board, the paint
// shop's pennants, a part handed over for a tow with change, a call on the radio. And every message said meanwhile (a
// tow on a save's load, a roll's prompt with a jack and with none, too), whole on the app's note.
void words()
{
#ifdef APP_FONT
    int names = 0, cards = 0, cut = 0;
    char first[200] = "";
    auto look = [&](const games::Menu & m, const char *where) {
        const char *c = card_cut(m);
        ++cards, cut += c != nullptr;
        if (c && !first[0]) {
            snprintf(first, sizeof(first), "%s: \"%s\"", where, c);
        }
    };
    for (int i = 0; i == 0 || games::rb::site_name(i) != games::rb::site_name(i - 1); ++i, ++names) {  // (past the last, the last again)
        games::Menu m;  // every place's own card: its pin, "Drive on" beside it
        m.open = true, m.title_icon = games::ICON_PIN;
        snprintf(m.title, sizeof(m.title), "%s", games::rb::site_name(i));
        snprintf(m.close, sizeof(m.close), "Drive on");
        look(m, "a place's card");
    }
    int said = 0, said_cut = 0;
    auto heard = [&](games::Game & on, uint32_t *seq) {  // (a message new since: whole on the app's note?)
        Hud h;
        on.hud(&h);
        if (h.toast[0] && h.toast_seq != *seq) {
            ++said;
            if (!note_fits(h.toast)) {
                ++said_cut;
                if (!first[0]) {
                    snprintf(first, sizeof(first), "a message: \"%s\"", h.toast);
                }
            }
        }
        *seq = h.toast_seq;
    };
    auto g = games::make_ridgeback();
    g->reset(1, false);
    uint32_t seq = 0;
    auto step = [&](Input in) {
        g->step(DT, in);
        g->take_events();
        heard(*g, &seq);
    };
    Input pick, shut;
    pick.choice = 0, shut.choice = -2;
    step({});
    look(*g->menu(), "the welcome card");  // (a new driver's first, the camp's)
    step(shut);
    int lines = 0, lines_cut = 0, at_camp = 0;
    auto line = [&](const char *where) {  // (the status line: whole, and whether it names the job board)
        Hud h;
        g->hud(&h);
        ++lines;
        if (strlen(h.line) + 1 >= sizeof(h.line) || !fits(0, 480 - 120 - 28, 1, h.line)) {
            ++lines_cut;
            if (!first[0]) {
                snprintf(first, sizeof(first), "%s: \"%s\"", where, h.line);
            }
        }
        return strstr(h.line, "job board") != nullptr;
    };
    for (int land = 0; land < 8; ++land) {
        for (int i = 0; i < 10; ++i) {
            step({});
        }
        for (int way = 0; way < 3; ++way) {  // idle at the camp: its job board, as a controller, a tilt and thumbs open it
            Input how;
            how.pad = way == 0, how.absolute = way == 1;
            step(how);
            at_camp += line("the status line at a camp");
        }
        for (int k = 1; k <= games::rb::M_POSTCARDS; ++k) {  // every card by its kind (the camp's first: it puts up the board's jobs)
            g->debug(7, k);
            look(*g->menu(), "a card");
        }
        for (int k = 1; k <= 4; k *= 2) {  // (a finished job's card: a delivery, a scouting, a recovery)
            g->debug(4, k);
            look(*g->menu(), "a finished job's card");
        }
        g->debug(7, 19);  // the achievements, page by page
        for (int p = 0; p < 6; ++p) {
            Input next;
            next.choice = 5;
            step(next);
            look(*g->menu(), "the achievements");
        }
        g->debug(7, 1), g->debug(7, 2);  // a job from the board: the status line, and the truck's card, name it
        step(pick);
        line("the status line with a job");
        g->debug(7, 7);
        look(*g->menu(), "the truck's card, with a job");
        g->debug(7, 2);
        Input drop;
        drop.choice = 4;  // (abandoned)
        step(drop);
        for (int row = 1; row <= 2; ++row) {  // (a land of your own, start over: waiting for the second tap, then closed)
            Input once;
            once.choice = row;
            g->debug(7, 8);
            step(once);
            look(*g->menu(), "the new expedition card, a row waiting");
            step(shut);
        }
        g->debug(7, 8);  // a new land, same trucks
        step(pick);
        look(*g->menu(), "the new expedition card, a row waiting");
        step(pick);  // (tapped again: it ends this expedition)
    }
    // the ninth land crossed with everything in it found: its card, its trails' best times and its places' postcards
    // page by page, the passport with its gold stamp
    g->debug(61, 0);
    g->debug(60, 0);
    bool crossed = false;
    for (int t = 0; t < 600 && !crossed; ++t) {
        step({});
        crossed = g->menu()->open && !strcmp(g->menu()->title, "Expedition complete");
    }
    for (int k = games::rb::M_END; k <= games::rb::M_POSTCARDS; ++k) {
        g->debug(7, k);
        for (int page = 0; page < 10; ++page) {  // (the next page a tap on the last row)
            look(*g->menu(), "a land crossed, its cards");
            Input next;
            next.choice = 5;
            if (k == games::rb::M_TIMES || k == games::rb::M_POSTCARDS) {
                step(next);
            }
        }
    }
    // the trucks card as each truck driven has it (every other's row: how it compares), and each other truck's own card,
    // tapped once (what it comes with; what opens it, short of the Marks); then rolled onto its roof away from the camp
    // (whose jacks would be its own), with a jack left and with none, as each way to drive words the prompt
    int prompts = 0;
    for (int rich = 0; rich < 2; ++rich) {
        auto t = games::make_ridgeback();
        t->reset(1, false);
        welcomed(*t);
        uint32_t tseq = 0;
        auto tap = [&](int c) {
            Input in;
            in.choice = c;
            t->step(DT, in);
            t->take_events();
            heard(*t, &tseq);
        };
        for (int v = 0; v < 5; ++v) {
            t->debug(26, rich ? 40000 : 0);
            t->debug(20, v);  // (driven: that truck)
            t->debug(7, 14);
            look(*t->menu(), "the trucks card");
            for (int r = 0; r < 5; ++r) {
                if (r != v) {
                    tap(v);  // (the one driven: no other's card open)
                    tap(r);
                    look(*t->menu(), "a truck's card, tapped once");
                }
            }
        }
        for (int way = 0; way < 3; ++way) {
            Input how;
            how.pad = way == 0, how.absolute = way == 1;
            t->debug(21, 5);
            t->step(DT, how);
            t->debug(25, rich);
            bool told = false;
            for (int i = 0; i < 30 * 12 && !told; ++i) {  // (its prompt, behind any message said before it)
                t->step(DT, how);
                t->take_events();
                Hud h;
                t->hud(&h);
                told = h.toast_seq != tseq && (!strncmp(h.toast, "Rolled!", 7) || !strncmp(h.toast, "No jack left", 12));
                heard(*t, &tseq);
            }
            prompts += told;
        }
    }
    // a driver well known (1,500 reputation), the turbo V6 fitted and no Marks: the job board, the paint shop's pages,
    // the tow card (the engine worth more than the tow), then the first call on the radio, six minutes in
    Scene known;
    static const uint8_t TURBO[10] = {3};
    poke<int32_t>(known.blob, AT_REP, 1500);
    poke<int32_t>(known.blob, AT_MARKS, 0);
    known.blob[AT_OPENED] = 4;
    memcpy(known.blob + AT_TIERS, TURBO, sizeof(TURBO));
    known.load();
    static const int KINDS[4] = {2, 10, M_PAINT3, 17};  // (the job board, the paint shop's second page, its last page, the tow card)
    for (int k : KINDS) {
        known.g->debug(7, k);
        look(*known.g->menu(), "a well-known driver's card");
    }
    Input trade;
    trade.choice = 2;  // (the engine handed over for the tow: what it says)
    known.step(trade);
    seq = 0;
    heard(*known.g, &seq);
    Scene rolled;  // (left on its roof, no jack, 60 Marks, the slate near full: towed as the save loads, the tyres handed over)
    static const uint8_t TYRES[10] = {0, 1};
    rolled.blob[AT_ROLLED] = 1, rolled.blob[AT_JACKS] = 0;
    poke<int32_t>(rolled.blob, AT_MARKS, 60);
    poke<int32_t>(rolled.blob, AT_OWED, 540);
    memcpy(rolled.blob + AT_TIERS, TYRES, sizeof(TYRES));
    rolled.load();
    seq = 0;
    heard(*rolled.g, &seq);
    known.load();
    const games::Menu *call = nullptr;
    seq = 0;
    for (int i = 0; i < 30 * 400 && !(call && call->open); ++i) {  // (the trail of the day told on the way)
        known.step();
        call = known.g->menu();
        if (i % 15 == 0) {
            heard(*known.g, &seq);
        }
    }
    const bool called = call && call->open && strstr(call->body, "by name");
    if (called) {
        look(*call, "a call on the radio");
    }
    printf("    %d places' names, %d cards in 8 lands and a ninth crossed, the trucks' and a well-known driver's, %d status lines (%d at a camp naming its job board), %d messages (%d "
           "a roll's prompt): %d cut%s%s\n",
           names, cards - names, lines, at_camp, said, prompts, cut + lines_cut + said_cut, first[0] ? ", the first " : "", first);
    check(names > 100 && at_camp == 24 && called && crossed && said > 20 && prompts == 6 && cut + lines_cut + said_cut == 0,
          "no card's words are cut, nor the status line or a message (as the app draws them)");
#else
    printf("    (the app's font is not beside the engine: the words not measured)\n");
#endif
}

// A landing felt as hard as it was (Hud::thud, the motor's strength): a hop light, a long drop full (the truck dropped
// where it stands, as the developer's command 94 has it).
void landings()
{
    auto g = games::make_ridgeback();
    g->reset(1, false);
    welcomed(*g);
    auto settle = [&] {
        for (int i = 0; i < 60; ++i) {
            g->step(DT, {});
            g->take_events();
        }
    };
    settle();
    auto drop = [&](int tenths) {  // (its first thud, as it lands)
        g->debug(94, tenths);
        float thud = 0;
        for (int i = 0; i < 90 && thud == 0; ++i) {
            g->step(DT, {});
            const bool landed = g->take_events() & games::EV_THUD;
            Hud h;
            g->hud(&h);
            thud = landed ? h.thud : 0;
        }
        settle();
        return thud;
    };
    const float hop = drop(10), jump = drop(30), fall = drop(80);
    printf("    a landing's strength: from 1 m %.2f, from 3 m %.2f, from 8 m %.2f\n", hop, jump, fall);
    check(hop > 0.3f && hop < 0.55f && jump > hop + 0.15f && fall > 0.95f, "a landing is felt as hard as it was: a hop light, a long drop full");
}

// ---- the sound (the mixer, rendered here as the board's audio task would) ----

// The share of a sound's energy above hz (a second-order high-pass): above 300 Hz, what a small speaker gives back.
double above(const int16_t *x, int n, double hz = 300)
{
    const double w = 2 * 3.14159265358979 * hz / 48000, al = sin(w) / (2 * 0.7071), c = cos(w), a0 = 1 + al;
    const double b0 = (1 + c) / 2 / a0, b1 = -(1 + c) / a0, a1 = -2 * c / a0, a2 = (1 - al) / a0;
    double x1 = 0, x2 = 0, y1 = 0, y2 = 0, all = 0, high = 0;
    for (int i = 0; i < n; ++i) {
        const double v = x[i], y = b0 * v + b1 * x1 + b0 * x2 - a1 * y1 - a2 * y2;
        x2 = x1, x1 = v, y2 = y1, y1 = y;
        all += v * v, high += y * y;
    }
    return all > 0 ? high / all : 0;
}

// The mixer held at a state (handed it every 256 samples, as the board's audio task does) for n samples, from its start
// (an effect played as it starts, if one is given).
games::Mixer mixer;
int16_t sound[96000];
void render(const games::AudioState &st, int n = 96000, int effect = -1)
{
    mixer = games::Mixer{};
    mixer.init(18000);
    if (effect >= 0) {
        mixer.play(games::Sound(effect));
    }
    for (int at = 0; at < n; at += 256) {
        mixer.set(st);
        mixer.mix(sound + at, std::min(256, n - at));
    }
}

double rms(const int16_t *x, int n)
{
    double e = 0;
    for (int i = 0; i < n; ++i) {
        e += double(x[i]) * x[i];
    }
    return n > 0 ? sqrt(e / n) : 0;
}

// The sounds heard most sit low (a landing, a knock, the mud's suck at 100-150 Hz): each rings through its harmonics
// too, so a good share of it is where the board's small speaker plays.
void low_sounds()
{
    static games::Mixer m;
    static int16_t buf[48000];
    auto effect = [&](games::Sound s) {
        m = games::Mixer{};
        m.init(18000);
        m.play(s);
        m.mix(buf, 24000);
        return above(buf, 24000);
    };
    const double thud = effect(games::SND_THUD), hit = effect(games::SND_HIT);
    m = games::Mixer{};
    m.init(18000);
    games::AudioState mud;
    mud.crunch = 0.8f, mud.ground = 3;
    for (int at = 0; at < 48000; at += 256) {
        m.set(mud);
        m.mix(buf + at, std::min(256, 48000 - at));
    }
    const double sucks = above(buf, 48000);
    printf("    above 300 Hz: a landing %.0f%%, a knock %.0f%%, mud %.0f%%\n", thud * 100, hit * 100, sucks * 100);
    check(thud > 0.2 && hit > 0.2 && sucks > 0.2, "a landing, a knock and the mud are heard on a small speaker (a fifth of each above 300 Hz)");
}

// The effects by weight: a weightier one cuts a lighter one short (a knock over the thunder), a lighter one never
// takes the turn of a weightier one waiting (a pickup after a landing), and the one waiting plays when a voice is free.
void ranked()
{
    static games::Mixer m;
    static int16_t buf[12000];
    m = games::Mixer{};
    m.init(18000);
    m.play(games::SND_FANFARE), m.play(games::SND_THUNDER);
    m.mix(buf, 480);
    m.play(games::SND_HIT);
    m.mix(buf, 480);  // (the thunder's 4 ms fade, then the knock in its voice)
    const bool cut = m.sounding(games::SND_HIT) && m.sounding(games::SND_FANFARE) && !m.sounding(games::SND_THUNDER);
    m.play(games::SND_THUD), m.play(games::SND_PICKUP);
    const bool kept = m.sounding(games::SND_THUD) && !m.sounding(games::SND_PICKUP);
    m.mix(buf, 12000);  // (250 ms: the knock done)
    const bool turn = m.sounding(games::SND_THUD) && !m.sounding(games::SND_HIT);
    printf("    a knock over the thunder: %s; a pickup after a landing waiting: %s; the landing's turn: %s\n", cut ? "cut in" : "waited",
           kept ? "dropped" : "in its place", turn ? "taken" : "lost");
    check(cut && kept && turn, "the effects by weight: a knock cuts the thunder short, a pickup never takes a landing's turn");
}

// A storm's thunder: near by, a crack then the roll; far off (a late one), only a low rumble, dull but heard.
void thunder()
{
    auto g = games::make_ridgeback();
    g->reset(1, false);
    welcomed(*g);
    for (int i = 0; i < 30; ++i) {
        g->step(DT, {});
        g->take_events();
    }
    g->debug(5, 18);  // a storm now, raging three minutes
    int near = 0, far = 0;
    for (int i = 0; i < 30 * 240; ++i) {
        g->step(DT, {});
        const uint32_t ev = g->take_events();
        near += (ev & games::EV_THUNDER) && !(ev & games::EV_RUMBLE), far += (ev & games::EV_THUNDER) && (ev & games::EV_RUMBLE);
    }
    static games::Mixer m;
    static int16_t buf[96000];
    auto render = [&](games::Sound s, int16_t *peak) {
        m = games::Mixer{};
        m.init(18000);
        m.play(s);
        m.mix(buf, 96000);
        *peak = *std::max_element(buf, buf + 1920);  // (its first 40 ms: a crack or not)
        return std::pair<double, double>(above(buf, 96000), above(buf, 96000, 1200));
    };
    int16_t crack = 0, soft = 0;
    const auto n = render(games::SND_THUNDER, &crack), f = render(games::SND_RUMBLE, &soft);
    printf("    a storm: %d near, %d far; near: a crack of %d, %.0f%% over 1.2 kHz; far: %d at first, %.0f%% over 300 Hz, %.0f%% over 1.2 kHz\n", near,
           far, crack, n.second * 100, soft, f.first * 100, f.second * 100);
    check(near > 0 && far > 0 && crack > 4 * soft && n.second > 3 * f.second && f.first > 0.2,
          "thunder near by cracks; far off it only rumbles (low, still heard on a small speaker)");
}

// A falling star and a radio call have their own sounds (EV_STAR, EV_RADIO, each with EV_POWER for apps that know only
// that): the star's whistle falls away before its far thump; the radio's squelch opens on a two-tone call, rising.
void star_and_radio()
{
    auto g = games::make_ridgeback();
    g->reset(1, false);
    welcomed(*g);
    g->debug(3, 0);  // midnight: falling stars
    int stars = 0, calls = 0;
    for (int i = 0; i < 30 * 370; ++i) {  // (the first call some six minutes in)
        g->step(DT, {});
        const uint32_t ev = g->take_events();
        stars += (ev & games::EV_STAR) && (ev & games::EV_POWER), calls += (ev & games::EV_RADIO) && (ev & games::EV_POWER);
    }
    static games::Mixer m;
    static int16_t buf[48000];
    auto hz = [&](int from_ms, int to_ms) {  // (a tone's pitch, by its zero crossings)
        int n = 0;
        for (int i = from_ms * 48 + 1; i < to_ms * 48; ++i) {
            n += (buf[i - 1] < 0) != (buf[i] < 0);
        }
        return double(n) * 1000 / (to_ms - from_ms) / 2;
    };
    m = games::Mixer{};
    m.init(18000);
    m.play(games::SND_STAR);
    m.mix(buf, 48000);
    const double whistle = hz(20, 120), away = hz(800, 900);
    m = games::Mixer{};
    m.init(18000);
    m.play(games::SND_RADIO);
    m.mix(buf, 24000);
    const double first = hz(180, 260), second = hz(320, 440);
    printf("    %d falling stars, %d radio calls; the star's whistle %.0f Hz, falling to %.0f; the call's tones %.0f and %.0f Hz\n", stars, calls,
           whistle, away, first, second);
    check(stars > 0 && calls > 0 && whistle > 2 * away && second > 1.2 * first, "a falling star whistles down, a radio call beeps: each its own sound");
}

// Sand, rain and the tyres' air were one hiss: sand is a shush (most of it 0.5-2.4 kHz) swelling as the wheels spin,
// light rain separate drops (quiet between them; a hiss only in a downpour), the air let out still a high hiss.
void hisses()
{
    auto quiet = [&]() {  // the share of 5 ms spans under a tenth of the loudest one (after the first half second)
        double loud = 0, level[300];
        for (int w = 0; w < 300; ++w) {
            level[w] = rms(sound + 24000 + w * 240, 240), loud = std::max(loud, level[w]);
        }
        return double(std::count_if(level, level + 300, [&](double l) {
            return l < loud / 10;
        })) / 300;
    };
    games::AudioState sand;
    sand.crunch = 0.8f, sand.ground = 4;
    render(sand);
    const double shush = above(sound + 24000, 72000, 500) - above(sound + 24000, 72000, 2400), rolling = rms(sound + 24000, 72000);
    sand.slip = 1;
    render(sand);
    const double spinning = rms(sound + 24000, 72000);
    games::AudioState rain;
    rain.bed = true, rain.rain = 0.3f;
    render(rain);
    const double light = quiet();
    rain.rain = 1;
    render(rain);
    const double pour = quiet();
    games::AudioState air;
    air.hiss = 0.55f;
    render(air);
    const double high = above(sound + 24000, 72000, 5000);
    printf("    sand: %.0f%% at 0.5-2.4 kHz, %.1fx as loud spinning; rain quiet between drops %.0f%% of the time, in a downpour %.0f%%; "
           "the air %.0f%% over 5 kHz\n", shush * 100, spinning / rolling, light * 100, pour * 100, high * 100);
    check(shush > 0.5 && spinning > 1.8 * rolling && light > 0.4 && pour < 0.1 && high > 0.7,
          "sand shushes (more as the wheels spin), rain falls in drops, the tyres' air hisses: each its own");
}

// The winch: its ratchet's clicks a pawl's clack (~6 ms each, not a 2 ms tick); a strained cable's creak heard over
// the motor's whine (which sits back a little as it strains), none while the pull is light.
void winch()
{
    int clicks = 0, long_ms = 0;
    {
        games::AudioState reel;
        reel.reel = 0.5f;
        render(reel);
        double env[1500], peak = 0;  // (1 ms spans, after the first half second)
        for (int w = 0; w < 1500; ++w) {
            env[w] = rms(sound + 24000 + w * 48, 48), peak = std::max(peak, env[w]);
        }
        for (int w = 0, run = 0; w < 1500; ++w) {
            run = env[w] > peak / 10 ? run + 1 : 0;
            clicks += run == 1, long_ms += run > 0;
        }
    }
    auto spread = [&](float strain, double * median) { // the loudest 50 ms of a pull over its median (creaks stand out)
        games::AudioState pull;
        pull.engine = true, pull.revs = 0.6f, pull.load = 0.5f, pull.whine = 1, pull.reel = 0.4f, pull.strain = strain;
        render(pull);
        double level[36];
        for (int w = 0; w < 36; ++w) {
            level[w] = rms(sound + 24000 + w * 2000, 2000);
        }
        std::sort(level, level + 36);
        *median = level[18];
        return level[35] / level[18];
    };
    double light_median = 0, strained_median = 0;
    const double light = spread(0.3f, &light_median), strained = spread(1, &strained_median);
    const double each = clicks ? double(long_ms) / clicks : 0;
    printf("    the winch: %d clicks, %.1f ms each; its loudest over its median, a light pull %.2f, strained %.2f (the whine %.0f%% as loud)\n",
           clicks, each, light, strained, 100 * strained_median / light_median);
    check(clicks > 0 && each > 5 && light < 1.1 && strained > 1.3 && strained_median < light_median,
          "the winch's clicks clack, a strained cable creaks over the whine");
}

// The engine: under half a litre its firings miss; out of fuel it coughs and stalls (under its idle, then quiet);
// wrecked it dies with a clank (EV_WRECK, in the step of the blow that wrecked it, so the app plays it in the knock's
// place); it starts again with the starter (EV_CRANK), the mixer holding it silent while the starter turns, then
// catching.
void engine()
{
    auto g = games::make_ridgeback();
    g->reset(1, false);
    welcomed(*g);
    for (int i = 0; i < 30; ++i) {
        g->step(DT, {});
        g->take_events();
    }
    Hud h;
    g->debug(92, 3);  // 0.3 L
    g->step(DT, {});
    g->take_events();
    g->hud(&h);
    const float miss = h.engine_miss;
    g->debug(92, 0);  // empty
    float lowest = 1;
    bool quiet = false;
    for (int i = 0; i < 45; ++i) {  // (1.5 s)
        g->step(DT, {});
        g->take_events();
        h = Hud{};
        g->hud(&h);
        lowest = h.engine >= 0 ? std::min(lowest, h.engine) : lowest, quiet = h.engine < 0;
    }
    g->debug(92, 100);  // 10 L
    g->step(DT, {});
    const bool crank = g->take_events() & games::EV_CRANK;
    g->debug(93, 0);  // wrecked
    g->step(DT, {});
    const bool wreck = g->take_events() & games::EV_WRECK;
    // a blow that wrecks it (at 1%, dropped 12 m): its clank comes in the step of its knock, in the knock's place
    g->debug(93, 100);
    g->step(DT, {});
    const bool mended = g->take_events() & games::EV_CRANK;
    g->debug(93, 1);
    g->debug(94, 120);
    uint32_t blow = 0;
    for (int i = 0; i < 150 && !(blow & games::EV_HIT); ++i) {
        g->step(DT, {});
        blow = g->take_events();
    }
    // the mixer: missed firings leave gaps (spans of a firing's time under 40% of the median); the starter
    games::AudioState idle;
    idle.engine = true, idle.revs = 0.14f, idle.engine_kind = 1;  // (a four at 800 rpm: a firing every 37.5 ms)
    auto gaps = [&](float m) {
        idle.miss = m;
        render(idle);
        double level[40], sorted[40];
        for (int w = 0; w < 40; ++w) {
            level[w] = sorted[w] = rms(sound + 24000 + w * 1800, 1800);
        }
        std::sort(sorted, sorted + 40);
        return int(std::count_if(level, level + 40, [&](double l) {
            return l < 0.4 * sorted[20];
        }));
    };
    const int steady = gaps(0), stumbling = gaps(0.65f);
    idle.miss = 0;
    static int16_t held[96000];
    render(idle, 96000, games::SND_CRANK);
    memcpy(held, sound, sizeof(held));
    render(games::AudioState{}, 96000, games::SND_CRANK);
    int same = 0;
    while (same < 96000 && held[same] == sound[same]) {
        ++same;
    }
    for (int i = 0; i < 96000; ++i) {
        held[i] = int16_t(held[i] - sound[i]);  // (the engine alone, after the starter)
    }
    const double caught = rms(held + 40000, 24000);
    printf("    0.3 L: %.0f%% of its firings missed; empty: down to %.2f (under its idle), quiet after %s; refuelled: %s; wrecked: %s\n",
           miss * 100, lowest, quiet ? "1.5 s" : "-", crank ? "the starter" : "-", wreck ? "a clank" : "-");
    printf("    gaps in its beat: %d of 40, missing two in three %d; the starter alone for %.0f ms, then the engine (%.0f)\n", steady,
           stumbling, same / 48.0, caught);
    printf("    mended: %s; a blow that wrecks it: %s\n", mended ? "the starter" : "-",
           !(blow & games::EV_HIT) ? "no knock" : blow & games::EV_WRECK ? "its clank with its knock" : "a knock, the clank a step later");
    check(miss > 0.2f && lowest < 0.05f && quiet && crank && wreck && steady == 0 && stumbling >= 6 && same > 48 * 600 && caught > 500,
          "the engine stumbles near empty, coughs and stalls, dies wrecked, and starts again with the starter");
    check(mended && (blow & games::EV_HIT) && (blow & games::EV_WRECK), "a blow that wrecks the truck: its clank in the step of its knock");
}

// A trail run's mood: a soft pulse under the music, its beat quicker as the truck goes faster (66 to 144 a minute), heard
// on a small speaker too; a flag passed ahead of the ghost chimes rising, one behind it falling.
void run_mood()
{
    static games::Mixer m;
    static int16_t buf[192000];
    double high = 0;
    auto beats = [&](float pace) {  // (in 4 s: each a rise past 40% of the loudest 10 ms)
        m = games::Mixer{};
        m.init(18000);
        games::AudioState st;
        st.pulse = pace;  // (no music: the pulse alone)
        for (int at = 0; at < 192000; at += 256) {
            m.set(st);
            m.mix(buf + at, 256);
        }
        double level[400], top = 0;
        for (int w = 0; w < 400; ++w) {
            level[w] = rms(buf + w * 480, 480), top = std::max(top, level[w]);
        }
        int n = 0;
        for (int w = 1; w < 400; ++w) {
            n += level[w] > 0.4 * top && level[w - 1] <= 0.4 * top;
        }
        high = above(buf, 192000);
        return n;
    };
    const int slow = beats(0.01f), fast = beats(1);
    auto pitch = [&](int from_ms, int to_ms) {  // (a tone's zero crossings: twice its pitch)
        int n = 0;
        for (int i = from_ms * 48 + 1; i < to_ms * 48; ++i) {
            n += (sound[i] < 0) != (sound[i - 1] < 0);
        }
        return n * 1000.0 / 2 / (to_ms - from_ms);
    };
    render(games::AudioState{}, 24000, games::SND_AHEAD);
    const double a0 = pitch(5, 60), a1 = pitch(190, 280);
    render(games::AudioState{}, 24000, games::SND_BEHIND);
    const double b0 = pitch(5, 60), b1 = pitch(190, 280);
    printf("    the pulse: %d beats in 4 s stopped, %d flat out (%.0f%% of it above 300 Hz); a flag ahead %.0f -> %.0f Hz, behind %.0f -> %.0f Hz\n", slow,
           fast, high * 100, a0, a1, b0, b1);
    check(slow == 4 && fast == 9 && high > 0.2 && a1 > a0 * 1.4 && b1 < b0 / 1.4,
          "a run's pulse quickens with the truck; its flags chime rising ahead of the ghost, falling behind it");
}

// The lands' beds: the desert's insects by day (its hiss over 4 kHz up from the wind's alone) and a hawk far off now
// and then; the snow's wind sifting snow (the same) and a tree creaking now and then. The animals about: each call
// heard on a small speaker (a fifth of it over 300 Hz), one 100 m off about a fifth as loud as one near by, a nearer
// one taking the voice from a far one; and the pilot's ten minutes in the woods: deer heard, near and far, and the
// hooves of those it scares off.
void wild_sounds()
{
    static games::Mixer m;
    static int16_t buf[48000 * 60];
    int hawks = 0, creaks = 0;
    auto bed = [&](int land, float life, int *calls) {  // (a minute of it: the share over 4 kHz, the land's own calls)
        m = games::Mixer{};
        m.init(18000);
        games::AudioState st;
        st.bed = true, st.wind = 0.5f, st.birds = life, st.land = uint8_t(land);
        bool was = false;
        for (int at = 0; at < 48000 * 60; at += 256) {
            m.set(st);
            m.mix(buf + at, 256);
            const bool on = m.calling(land == 1 ? games::CALL_HAWK : games::CALL_CREAK);
            *calls += on && !was;
            was = on;
        }
        return above(buf, 48000 * 60, 4000);
    };
    int none = 0;
    const double wind = bed(0, 0, &none), desert = bed(1, 0.6f, &hawks), snow = bed(2, 0, &creaks);
    // the calls: alone, near (256) and 100 m off (46)
    bool heard = true;
    double far_ratio = 0;
    for (int c = 0; c < games::CALL_HAWK; ++c) {
        double level[2];
        for (int k = 0; k < 2; ++k) {
            m = games::Mixer{};
            m.init(18000);
            m.call(games::Call(c), k ? 46 : 256);
            m.mix(buf, 48000);
            level[k] = rms(buf, 48000);
            heard = heard && (k || above(buf, 48000) > 0.2);
        }
        far_ratio = std::max(far_ratio, level[1] / level[0]);
    }
    m = games::Mixer{};
    m.init(18000);
    m.call(games::CALL_DEER, 46);
    m.mix(buf, 2400);
    m.call(games::CALL_GOAT, 200);
    m.mix(buf, 480);  // (the far bark's 4 ms fade, then the bleat)
    const bool nearer = m.calling(games::CALL_GOAT) && !m.calling(games::CALL_DEER);
    // the pilot in the woods
    auto g = games::make_ridgeback();
    g->set_bot(true);
    g->reset(1, false);
    int deer = 0, hooves = 0;
    float nearest = 0, farthest = 1;
    for (int i = 0; i < 30 * 600; ++i) {
        g->step(DT, {});
        if (g->take_events() & games::EV_CALL) {
            Hud h;
            g->hud(&h);
            deer += h.call == games::CALL_DEER, hooves += h.call == games::CALL_HOOVES;
            nearest = std::max(nearest, h.call_level), farthest = std::min(farthest, h.call_level);
        }
    }
    printf("    over 4 kHz: the wind %.0f%%, the desert by day %.0f%% (hawks in a minute: %d), the snow %.0f%% (creaks: %d)\n", wind * 100,
           desert * 100, hawks, snow * 100, creaks);
    printf("    the calls on a small speaker: %s; 100 m off at most %.2f of near; a nearer one %s; the pilot heard %d deer (%.2f..%.2f), %d bolting\n",
           heard ? "each" : "not all", far_ratio, nearer ? "cut in" : "waited", deer, farthest, nearest, hooves);
    check(desert > wind + 0.08 && hawks >= 1 && snow > wind + 0.05 && creaks >= 2 && heard && far_ratio < 0.25 && nearer && deer >= 5 && hooves >= 3 &&
          farthest < 0.3f && nearest > 0.9f,
          "the desert's insects and hawk, the snow's sifting and creaks; animals heard near and far, and bolting");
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
    const bool told = strstr(m->body, "Comes with tyres: Mud 33.") != nullptr;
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
    welcomed(*bare), welcomed(*shown);  // (the new driver's first card closed: the truck drives)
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
    int bright = 0, dim = 0;  // (the compass's arrow, in the frames that differ nowhere else: drawn, clear of the speed)
    compass_pixels(*shown, &bright, &dim);
    printf("    the speed shown at %.0f km/h: %d pixels changed over the minimap, %d elsewhere (the compass's arrow: %d pixels)\n",
           double(fabsf(where(*shown).speed) * 3.6f), over, elsewhere, bright + dim);
    check(!Input{}.show_speed && over > 40 && elsewhere == 0 && bright + dim > 40, "the speed, a setting off at first, is drawn over the minimap alone, clear of the compass");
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
    g->step(DT, pick);  // (tapped again: it ends this expedition)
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

// What a save keeps by trail besides the found and run bits goes to the trails by name with them: what finished trails
// paid (a lead beaten, a clean finish) and the trail of the day told, which goes with a trail the land lacks (picked
// afresh). A save from before the names (laid out by older rules, on a later land) with a clean finish ever made and
// no record of what was paid has its run trails counted paid where their bits move.
void trail_records_by_name()
{
    using games::rb::TAG_DAILY;
    using games::rb::TAG_TRAILS;
    static uint8_t blob[2048], b[2048], out[2048];
    auto g = games::make_ridgeback();
    g->reset(1, false);
    const int n = g->save(blob, sizeof(blob));
    const int names = record_at(blob, n, TAG_TRAILS), pay = record_at(blob, n, TAG_TRAIL_PAY), daily = record_at(blob, n, TAG_DAILY);
    uint16_t done[2] = {}, beaten[2] = {}, clean[2] = {};
    int told[2] = {-2, -2};
    for (int k = 0; k < 2 && names > 0 && pay > 0 && daily > 0; ++k) {
        memcpy(b, blob, size_t(n));
        std::swap(b[names + 1], b[names + 2]);  // (as kept: trails 0 and 1 the other way round, 5 a trail not here)
        b[names + 1 + 5] = 99;
        poke<uint16_t>(b, AT_CH_FOUND, 0x29), poke<uint16_t>(b, AT_CH_DONE, 0x29);  // (0, 3 and 5 run)
        poke<uint16_t>(b, pay, 0x21), poke<uint16_t>(b, pay + 2, 0x09);           // (0 and 5 past a lead, 0 and 3 clean)
        poke<int8_t>(b, daily, int8_t(k ? 5 : 0)), poke<uint32_t>(b, daily + 1, 20001u);  // (told: 0; then 5)
        auto gl = games::make_ridgeback();
        gl->reset(2, false);
        const int m = gl->load(b, n) ? gl->save(out, sizeof(out)) : 0;
        const int p = record_at(out, m, TAG_TRAIL_PAY), d = record_at(out, m, TAG_DAILY);
        done[k] = peek<uint16_t>(out, AT_CH_DONE);
        beaten[k] = p > 0 ? peek<uint16_t>(out, p) : 0xFFFF, clean[k] = p > 0 ? peek<uint16_t>(out, p + 2) : 0xFFFF;
        told[k] = d > 0 ? peek<int8_t>(out, d) : -2;
    }
    // an older save on a later land: a trail run this side of the first pass and one past it (never opened)
    for (int i = 0; i < 30; ++i) {
        g->step(DT, {});
    }
    g->debug(7, 8);  // (the new expedition card: a new land)
    Input pick;
    pick.choice = 0;
    g->step(DT, pick);
    g->step(DT, pick);  // (tapped again: it ends this expedition)
    int m = g->save(b, sizeof(b));
    uint32_t land = 0;
    memcpy(&land, b + 8, 4);
    std::unique_ptr<games::rb::World> w(new games::rb::World);
    w->build(land, land_rough(1), true);
    int here = -1, past = -1;
    for (int t = w->challenge_count() - 1; t >= 0; --t) {
        (w->challenge(t).region == 0 ? here : past) = t;
    }
    poke<uint16_t>(b, AT_CH_FOUND, uint16_t(1 << here | 1 << past)), poke<uint16_t>(b, AT_CH_DONE, uint16_t(1 << here | 1 << past));
    poke<uint32_t>(b, AT_FEATS, peek<uint32_t>(b, AT_FEATS) | 1u << F_CLEAN);
    m = unnamed(b, strip_record(b, m, TAG_TRAIL_PAY), 20);
    auto go = games::make_ridgeback();
    go->reset(2, false);
    const int mo = here >= 0 && past >= 0 && go->load(b, m) ? go->save(out, sizeof(out)) : 0;
    const int po = record_at(out, mo, TAG_TRAIL_PAY);
    const uint16_t done_o = peek<uint16_t>(out, AT_CH_DONE), clean_o = po > 0 ? peek<uint16_t>(out, po + 2) : 0xFFFF;
    printf("    by name: run %x, past a lead %x, clean %x, the trail of the day %d (one not here: %d); an older later land's run %x, counted paid %x\n", done[0],
           beaten[0], clean[0], told[0], told[1], done_o, clean_o);
    check(done[0] == 0x0A && beaten[0] == 0x02 && clean[0] == 0x0A && told[0] == 1 && told[1] == -1 && done_o == clean_o && (done_o >> here & 1) &&
          !(done_o >> past & 1) && __builtin_popcount(done_o) == 2,
          "what finished trails paid and the trail of the day told go with the trails' names, an older save's with the run bits");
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

// The trail board's best times carry their trail's shape as its ghosts do: given a board whose times for this land's
// trails are of another shape, or from before shapes were kept, with no run to tell, they are never said at a trail's
// sign and they go; those of a trail as it lies stay, and another land's wait for it.
void board_times_by_shape()
{
    struct Item {
        uint32_t seed;
        int trail, stamp;
        uint16_t best;
    };
    auto items = [](const uint8_t *b, int n, Item * out, int cap) {  // (the times in a board as written: in chunks, used 0)
        int k = 0;
        for (int at = 4; at + 21 <= n; at += 21 + 2 * b[at + 10]) {
            uint32_t seed = 0, used = 0;
            uint16_t count = 0;
            memcpy(&seed, b + at, 4), memcpy(&used, b + at + 4, 4), memcpy(&count, b + at + 11, 2);
            for (int i = 0; seed == 0x54544252u && !used && i < count && k < cap; ++i) {
                const uint8_t *p = b + at + 21 + 13 * i;
                memcpy(&out[k].seed, p, 4), memcpy(&out[k].best, p + 5, 2);
                out[k].trail = p[4] & 15, out[k].stamp = p[4] >> 4, ++k;
            }
        }
        return k;
    };
    static const char *const names[4] = {"Fox", "Hawk", "Bear", "Elk"};
    static uint8_t board[games::RIDGEBACK_BOARD_CAP];
    auto g = games::make_ridgeback();
    g->reset(1, false);
    games::ridgeback_board_set(*g, nullptr, 0, 0, names);
    for (int t = 0; t < 3; ++t) {
        g->debug(10, 700 * 16 + t);  // (trails 0, 1 and 2 run in 1:10.0)
    }
    uint32_t seq = 0, land = 0;
    Item it[8];
    const int k = items(board, games::ridgeback_board_get(*g, board, sizeof(board), &seq), it, 8);
    int stamp[3] = {};
    for (int i = 0; i < k; ++i) {
        stamp[it[i].trail] = it[i].stamp;
    }
    static uint8_t blob[2048];
    if (g->save(blob, sizeof(blob)) > 12) {
        memcpy(&land, blob + 8, 4);
    }
    // given: trail 1's times of the trail as it lies, 2's of another shape, 0's from before shapes; another land's 2
    uint8_t given[4 + 21 + 4 * 13] = {'R', 'B', 'T', '1', 'R', 'B', 'T', 'T', 0, 0, 0, 0, 1, 0xFF, 26, 4};
    const int shape[4] = {stamp[1], stamp[2] % 15 + 1, 0, 5}, trail[4] = {1, 2, 0, 2};
    for (int i = 0; i < 4; ++i) {
        uint8_t *p = given + 25 + 13 * i;
        const uint32_t seed = i < 3 ? land : 0x1234567;
        memcpy(p, &seed, 4), p[4] = uint8_t(trail[i] | shape[i] << 4), p[5] = 0xBC, p[6] = 0x02;  // (Fox's 1:10.0)
    }
    Item kept[8];
    int kn = 0;
    Hud said[3];
    for (int t = 0; t < 3; ++t) {
        auto g2 = games::make_ridgeback();
        g2->reset(1, false);
        games::ridgeback_board_set(*g2, given, sizeof(given), 0, names);
        seq = 0;
        kn = items(board, games::ridgeback_board_get(*g2, board, sizeof(board), &seq), kept, 8);
        g2->debug(8, t + 16);  // (a run on trail t, back at its first flag: its sign's line, the board's times)
        g2->hud(&said[t]);
    }
    const bool as_lies = kn == 2 && kept[0].seed == land && kept[0].trail == 1 && kept[0].stamp == stamp[1] && kept[0].best == 700;
    const bool waits = kn == 2 && kept[1].seed == 0x1234567 && kept[1].trail == 2 && kept[1].stamp == 5;
    printf("    stamps %d %d %d; given 4 trails' times, kept %d; at the signs: \"%s\", \"%s\", \"%s\"\n", stamp[0], stamp[1], stamp[2], kn, said[1].toast,
           said[2].toast, said[0].toast);
    check(k == 3 && stamp[0] && stamp[1] && stamp[2] && as_lies && waits && strstr(said[1].toast, "Best: you 1:10.0") && !strstr(said[2].toast, "Best") &&
          !strstr(said[0].toast, "Best"),
          "the trail board's best times by their trail's shape: another shape's never said, and gone");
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

// Salvage: an old wreck hooked on the winch from 13 m (debug 27) and reeled in, the pedal left alone: the truck holds
// while the cable drags the wreck free, in about four seconds (let roll, the truck was reeled to the wreck instead,
// and the winch let go of it).
void salvage()
{
    auto g = games::make_ridgeback();
    g->reset(1, false);
    welcomed(*g);
    const bool hooked = g->debug(27, 13);
    const Where a = where(*g);
    float freed = -1;
    Hud h;
    for (int i = 0; i < 30 * 10 && freed < 0; ++i) {
        Input in;
        in.choice = g->menu() && g->menu()->open ? -2 : -1;  // (the wreck's card, found as the truck nears it: closed)
        g->step(DT, in);
        g->take_events();
        g->hud(&h);
        freed = strncmp(h.line, "Towing to ", 10) ? freed : float(i + 1) * DT;
    }
    const float moved = where(*g).to(a);
    printf("    the first land's nearest wreck, hooked from 13 m: %s after %.1f s, the truck moved %.1f m\n", freed > 0 ? "free" : "not free", double(freed),
           double(moved));
    check(hooked && freed > 0 && freed < 6 && moved < 2, "an old wreck reeled in is dragged free, the truck held, the pedal left alone");
}

// The family's lands end at the 200th: on the 199th, the new-land card's first row makes the driver's own land (the
// same as "A land of your own") and says so, not the family's.
void family_end()
{
    static uint8_t blob[2048];
    auto g = games::make_ridgeback();
    g->reset(1, false);
    for (int i = 0; i < 30; ++i) {
        g->step(DT, {});
    }
    const int n = g->save(blob, sizeof(blob));
    char line[2][48] = {};
    for (int k = 0; k < 2; ++k) {
        blob[SAVE_GEN + 2] = uint8_t(198 + k);  // (198, then 199 new lands crossed to)
        auto c = games::make_ridgeback();
        c->reset(2, false);
        c->load(blob, n);
        c->debug(7, 8);  // the new expedition card (M_CONFIRM)
        snprintf(line[k], sizeof(line[k]), "%s", c->menu()->sub[0]);
    }
    printf("    the new-land card's first row, 198 lands on: \"%s\"; 199: \"%s\"\n", line[0], line[1]);
    check(strstr(line[0], "the family's") && strstr(line[1], "your own") && !strstr(line[1], "family"),
          "the family's lands end at the 200th: the card's first row says the next is the driver's own");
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
    // the card on the third new land names the fourth's weather for each row that makes it (the family's next and one
    // of your own: two lands, a distance on found where their weathers differ); the land reached says it too, and its
    // places are mixed, as are Start over's
    static uint8_t blob[2048], again[2048], reach[3][2048];
    auto g = games::make_ridgeback();
    g->reset(1, false);
    for (int i = 0; i < 30; ++i) {
        g->step(DT, {});
    }
    const int n = g->save(blob, sizeof(blob));
    const bool shaped = n > RECORDS && get16(blob, SAVE_GEN) == games::rb::WORLD_GEN && blob[SAVE_GEN + 2] == 0;
    blob[SAVE_GEN + 2] = 2;  // (two new lands crossed to: the next is rougher)
    auto gr = games::make_ridgeback();
    gr->reset(2, false);
    gr->load(blob, n);
    gr->debug(7, 8);  // the new expedition card (M_CONFIRM)
    const bool rougher =
        !strcmp(gr->menu()->sub[0], "Rougher; the family's next, their times shared") && !strcmp(gr->menu()->sub[1], "Same trucks, rougher; no one else drives it");
    blob[SAVE_GEN + 2] = 3;  // (three: the next is the fourth new land)
    auto card = [&](const Temper * named[3]) {
        auto gw = games::make_ridgeback();
        gw->reset(2, false);
        gw->load(blob, n);
        gw->debug(7, 8);
        named[0] = named[1] = nullptr;
        for (const Temper *t : kinds) {
            if (!t) {
                continue;
            }
            char line[2][48];
            snprintf(line[0], sizeof(line[0]), "%c%s weather; the family's, times shared", toupper(t->name[0]), t->name + 1);
            snprintf(line[1], sizeof(line[1]), "Same trucks, %s weather; no one else's", t->name);
            named[0] = !strcmp(gw->menu()->sub[0], line[0]) ? t : named[0];
            named[1] = !strcmp(gw->menu()->sub[1], line[1]) ? t : named[1];
        }
    };
    const Temper *named[3] = {};
    float dist = 1000;
    for (card(named); named[0] == named[1] && dist < 1400; card(named)) {
        poke<float>(blob, AT_DISTANCE, dist += 37);
    }
    bool reached = named[0] && named[1] && named[0] != named[1], mixed_all = true;
    int reach_n[3] = {};
    uint32_t land[3] = {};
    Hud h[3];
    for (int row = 0; row < 3; ++row) {
        auto gw = games::make_ridgeback();
        gw->reset(2, false);
        gw->load(blob, n);
        gw->debug(7, 8);
        Input pick;
        pick.choice = row;  // a new land, same trucks; a land of your own; start over
        gw->step(DT, pick);
        gw->step(DT, pick);  // (tapped again: it ends this expedition)
        gw->hud(&h[row]);
        reach_n[row] = gw->save(reach[row], sizeof(reach[row]));
        memcpy(&land[row], reach[row] + 8, 4);
        int at = 0;
        const uint8_t *made = save_record(reach[row], reach_n[row], games::rb::TAG_LAND, &at);
        mixed_all = mixed_all && made && made[0] == 1 && land[row] != FIRST_LAND;
        if (row != 2) {
            reached = reached && reach[row][SAVE_GEN + 2] == 4 && land_temper(land[row], 4) == named[row] && strstr(h[row].toast, named[row]->name);
        }
    }
    reached = reached && reach[2][SAVE_GEN + 2] == 0 && land[0] != land[1];
    printf("    4 weathers over 400 later lands (%d to %d of them each), none before the fourth new land; the card, at %.0f m: \"%s\" and \"%s\", then\n"
           "    \"%s\" and \"%s\"\n",
           least, most, double(dist), named[0] ? named[0]->name : "", named[1] ? named[1]->name : "", h[0].toast, h[1].toast);
    check(early == 0 && odd == 0 && kinds[3] && least >= 60 && most <= 160 && shaped && rougher && reached,
          "a later land's weather: from the fourth new land, by its seed, named on the new-land card for each row's land and on arrival");
    // that land's places mixed (the family's next, one of your own, Start over), kept so through a save, and a save from
    // before that made as then
    int at = 0;
    const uint8_t *made = save_record(reach[0], reach_n[0], games::rb::TAG_LAND, &at);
    auto g2 = games::make_ridgeback();
    g2->reset(2, false);
    const bool kept = mixed_all && made && made[0] == 1 && g2->load(reach[0], reach_n[0]);
    const int n2 = g2->save(again, sizeof(again));
    const uint8_t *made2 = save_record(again, n2, games::rb::TAG_LAND, &at);
    bool mixed_again = kept && made2 && made2[0] == 1;
    // (a save from before the record: one of your own land's. The family's are made one way only: one of theirs
    // without it went through an older build, and comes back as it was, older_build()'s)
    const uint8_t *own_made = save_record(reach[1], reach_n[1], games::rb::TAG_LAND, &at);
    memmove(reach[1] + at, reach[1] + at + 4, size_t(reach_n[1] - at - 4));  // (the record taken out: a save from before it)
    auto g3 = games::make_ridgeback();
    g3->reset(2, false);
    const bool older = own_made && g3->load(reach[1], reach_n[1] - 4);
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

// The family's later land through an older build (0.3.0, or another app on the same save): it keeps the save's fields
// but none of its records, how the land was made among them. The family's lands are made one way only, so it comes
// back the same land, its trails as they were (their names in order, in the save again), and every driver's times
// on them kept on the board (another land's trails would have them gone, as of another shape).
void older_build()
{
    static uint8_t blob[2048], old[2048], again[2048], board[games::RIDGEBACK_BOARD_CAP], after[games::RIDGEBACK_BOARD_CAP];
    auto g = games::make_ridgeback();
    g->reset(1, false);
    welcomed(*g);
    g->debug(7, 8);  // the new expedition card (M_CONFIRM)
    Input pick;
    pick.choice = 0;  // a new land, same trucks: the family's next
    g->step(DT, pick);
    g->step(DT, pick);  // (tapped again: it ends this expedition)
    g->take_events();
    for (int t = 0; t < 3; ++t) {
        g->debug(10, (600 + 50 * t) * 16 + t);  // (a run on each of its first three trails: a minute and more)
    }
    uint32_t seq = 0;
    const int bn = games::ridgeback_board_get(*g, board, sizeof(board), &seq);
    const int n = g->save(blob, sizeof(blob)), notes_at = n > 5 ? n - 5 - blob[n - 5] : 0;
    int at = 0;
    const uint8_t *made = save_record(blob, n, games::rb::TAG_LAND, &at), *names = save_record(blob, n, games::rb::TAG_TRAILS, &at);
    const bool family = made && made[0] == 1 && names && blob[SAVE_GEN + 2] == 1 && notes_at > RECORDS && bn > 0;
    // as an older build keeps it: its fields and the title's notes, no records, laid out by its rules (gen 20)
    memcpy(old, blob, RECORDS);
    memcpy(old + RECORDS, blob + notes_at, size_t(n - notes_at));
    const int on = RECORDS + n - notes_at;
    set16(old, SAVE_GEN, 20);
    auto h = games::make_ridgeback();
    const bool loaded = family && h->resume(1, old, on);
    static const char *const DRIVERS[4] = {"Fox", "Hawk", "Owl", "Wolf"};
    uint32_t seen = ~games::ridgeback_board_set(*h, board, bn, 0, DRIVERS);  // (the board given as the app gives it, after the load)
    const int an = games::ridgeback_board_get(*h, after, sizeof(after), &seen);
    const int n2 = h->save(again, sizeof(again));
    const uint8_t *made2 = save_record(again, n2, games::rb::TAG_LAND, &at), *names2 = save_record(again, n2, games::rb::TAG_TRAILS, &at);
    const bool same = loaded && made2 && made2[0] == 1 && names2 && names2[0] == names[0] && !memcmp(names2, names, size_t(names[0]) + 1);
    const bool kept = an == bn && !memcmp(after, board, size_t(bn));
    printf("    the family's first later land, its records gone (gen 20): %s, its %d trails %s; the board %d of %d bytes kept\n", same ? "made mixed" : "made otherwise",
           names ? names[0] : 0, same ? "the same" : "not the same", kept ? an : 0, bn);
    check(family && same && kept, "the family's later land through an older build: the same land, its trails' times kept on the board");
}

// A damaged save's numbers (a NaN, an infinity or a huge one where a float is kept) are never let into the game, where
// they would be made ints (undefined: the sanitizer build stops on it): the truck that would be off the land is at its
// camp, the pin is taken off, and the tank is full, the truck mended, the morning, none driven, the storm as a new game's.
void damaged_numbers()
{
    // (SAVE_VERSION 15's)
    constexpr int AT_FUEL = 460, AT_COND = 464, AT_TOD = 468, AT_SPOT_X = 522, AT_SPOT_Z = 526, AT_PIN_ON = 648, AT_PIN_X = 649, AT_PIN_Z = 653,
                  AT_STORM = 668, AT_NIGHT = 681;
    const int ats[] = {AT_FUEL, AT_COND, AT_TOD, AT_DISTANCE, AT_SPOT_X, AT_SPOT_Z, AT_PIN_X, AT_PIN_Z, AT_STORM, AT_NIGHT};
    const float bads[] = {NAN, INFINITY, -1e30f};
    int kept = 0;
    for (const float bad : bads) {
        Scene s;
        s.blob[AT_PIN_ON] = 1;
        for (const int at : ats) {
            poke<float>(s.blob, at, bad);
        }
        const bool loaded = s.load();
        const Hud h = s.hud();
        static uint8_t b[2048];
        const int n = s.save(b);
        const float fuel = peek<float>(b, AT_FUEL), tod = peek<float>(b, AT_TOD), storm = peek<float>(b, AT_STORM);
        const bool camp = loaded && n > 0 && !strncmp(h.toast, "Back at ", 8) && b[AT_PIN_ON] == 0;
        kept += camp && fuel > 1 && fuel < 1000 && peek<float>(b, AT_COND) == 1 && tod >= 0 && tod < 1 && peek<float>(b, AT_DISTANCE) == 0 && storm > 0 &&
                storm < 1e6f && peek<float>(b, AT_NIGHT) == 0;
        if (std::isnan(bad)) {
            printf("    fuel, wear, time of day, distance, the truck's spot, the pin, the storm and the night's metres all NaN: \"%s\", %.0f L, %.2f of the day\n",
                   h.toast, double(fuel), double(tod));
        }
    }
    check(kept == 3, "a damaged save's numbers (NaN, infinite, huge) never reach the game: at its camp, none driven, a full tank");
}

// The starter waiting its turn (both effect voices busy as the truck starts, with sounds weightier than it): the
// engine is held silent while it waits, as while it turns, and catches after it, never heard a moment before it.
void crank_waits()
{
    static games::Mixer m;
    static int16_t with[64000], without[64000];
    auto run = [&](bool engine, int16_t *out) {
        m = games::Mixer{};
        m.init(18000);
        m.play(games::SND_HIT);  // (230 ms)
        m.play(games::SND_THUD);
        m.play(games::SND_CRANK);  // (waits for the knock to end)
        games::AudioState st;
        st.engine = engine, st.revs = 0.14f, st.engine_kind = 1;
        for (int at = 0; at < 64000; at += 256) {
            m.set(st);
            m.mix(out + at, 256);
        }
    };
    run(true, with);
    run(false, without);
    int same = 0;
    while (same < 64000 && with[same] == without[same]) {
        ++same;
    }
    for (int i = 0; i < 64000; ++i) {
        with[i] = int16_t(with[i] - without[i]);  // (the engine alone)
    }
    const double caught = rms(with + 48000, 16000);
    printf("    the starter waiting 230 ms for a voice: the engine silent for %.0f ms, then caught (%.0f)\n", same / 48.0, caught);
    check(same > 48 * 850 && caught > 500, "the engine is held while the starter waits its turn, then catches after it");
}

// A message showing as a card comes up waits for the card and is shown again after it; a new land made from that card
// (the new expedition card's row, tapped twice) leaves the last land's waiting messages behind: none naming its places
// shows on the new land.
void new_land_messages()
{
    auto g = games::make_ridgeback();
    g->reset(1, false);
    welcomed(*g);
    Input in;
    in.day = 20001;
    char old[96] = "";
    for (int i = 0; i < 30 * 30 && !old[0]; ++i) {
        g->step(DT, in);
        g->take_events();
        Hud h;
        g->hud(&h);
        if (strstr(h.toast, "The trail of the day: ")) {
            snprintf(old, sizeof(old), "%s", h.toast);
        }
    }
    g->debug(7, 8);  // the new expedition card (M_CONFIRM), opened as the message shows: the message waits for it
    Input pick = in;
    pick.choice = 0;  // a new land, same trucks
    g->step(DT, pick);
    g->step(DT, pick);  // (tapped again: it ends this expedition)
    int shown = 0, again = 0;
    char last[96] = "", land[96] = "";
    for (int i = 0; i < 30 * 40; ++i) {
        g->step(DT, in);
        g->take_events();
        Hud h;
        g->hud(&h);
        if (h.toast[0] && strcmp(h.toast, last)) {
            snprintf(last, sizeof(last), "%s", h.toast);
            ++shown, again += !strcmp(h.toast, old);
            if (!land[0]) {
                snprintf(land, sizeof(land), "%s", h.toast);
            }
        }
    }
    printf("    \"%s\" waiting behind the card; on the new land %d messages (\"%s\" first), the waiting one %d times\n", old, shown, land, again);
    check(old[0] && shown > 0 && again == 0, "a new land: messages still waiting from the last land never show there");
}

// A save says which build wrote it (TAG_BUILD): one from another build (an older one, with no such record or none at
// all, or its land laid out by older rules; a newer one) is known as such as it loads, so the app keeps it aside
// before this build first writes over it; this build's own, a new run and the title's are not. Kept again, it is
// this build's.
void other_build()
{
    using games::rb::TAG_BUILD;
    auto g = games::make_ridgeback();
    g->reset(1, false);
    welcomed(*g);
    for (int i = 0; i < 30; ++i) {
        g->step(DT, {});
        g->take_events();
    }
    const bool fresh = games::ridgeback_other_build(*g);
    static uint8_t own[2048], older[2048], none[2048], newer[2048], gen[2048], again[2048];
    const int n = g->save(own, sizeof(own)), at = record_at(own, n, TAG_BUILD);
    memcpy(older, own, size_t(n)), memcpy(newer, own, size_t(n)), memcpy(gen, own, size_t(n));
    const int n_older = strip_record(older, n, TAG_BUILD);  // (as the build before this one wrote it)
    const int notes_at = n - 5 - own[n - 5];
    memcpy(none, own, size_t(RECORDS));  // (no records at all: as 0.3.0 wrote it)
    memcpy(none + RECORDS, own + notes_at - 1, size_t(n - notes_at + 1));
    const int n_none = RECORDS + n - notes_at + 1;
    if (at >= 0) {
        poke<uint16_t>(newer, at, uint16_t(peek<uint16_t>(own, at) + 1));
    }
    set16(gen, SAVE_GEN, uint16_t(games::rb::WORLD_GEN - 1));
    int loaded = 0;
    auto other = [&](const uint8_t *b, int len) {
        auto h = games::make_ridgeback();
        h->reset(1, true);  // (the title's run first, as the board has it)
        const bool title = games::ridgeback_other_build(*h);
        loaded += h->resume(2, b, len);
        return !title && games::ridgeback_other_build(*h);
    };
    const bool o_own = other(own, n), o_older = other(older, n_older), o_none = other(none, n_none), o_newer = other(newer, n), o_gen = other(gen, n);
    auto h = games::make_ridgeback();
    h->reset(1, false);
    h->load(older, n_older);
    const int m = h->save(again, sizeof(again));
    auto k = games::make_ridgeback();
    k->reset(1, false);
    k->load(again, m);
    printf("    the record %d bytes; other builds' saves: own %d, the build before %d, none of the records %d, a newer one %d, older land "
           "rules %d (%d of 5 loaded); kept again here: %d\n", at >= 0 ? 3 + peek<uint16_t>(own, at - 2) : 0, int(o_own), int(o_older), int(o_none),
           int(o_newer), int(o_gen), loaded, int(games::ridgeback_other_build(*k)));
    check(at >= 0 && !fresh && !o_own && o_older && o_none && o_newer && o_gen && loaded == 5 && !games::ridgeback_other_build(*k),
          "a save from another build (older or newer) is known as one as it loads; this build's own and a new run's are not");
}

// A trail board this build can't keep whole (another build's kind, or longer than it keeps) is known as one, so the app
// keeps it as it is (never given to the game, never written over), as it keeps a newer build's save.
void board_kept()
{
    auto g = games::make_ridgeback();
    g->reset(1, false);
    static uint8_t b[games::RIDGEBACK_BOARD_CAP + 64];
    uint32_t seq = 0xFFFFFFFF;
    games::ridgeback_board_set(*g, nullptr, 0, 0, nullptr);
    const int n = games::ridgeback_board_get(*g, b, games::RIDGEBACK_BOARD_CAP, &seq);
    const int own = games::ridgeback_board_state(b, n), empty = games::ridgeback_board_state(nullptr, 0);
    b[3] = '2';  // ("RBT2": a kind this build doesn't know)
    const int kind = games::ridgeback_board_state(b, n);
    b[3] = '1';
    const int longer = games::ridgeback_board_state(b, games::RIDGEBACK_BOARD_CAP + 1);
    printf("    boards: this build's %d, none %d, another kind %d, longer than %d bytes %d (0 none, 1 read, 2 kept as it is)\n", own, empty, kind,
           games::RIDGEBACK_BOARD_CAP, longer);
    check(n >= 4 && own == games::RIDGEBACK_SAVE_READABLE && empty == games::RIDGEBACK_SAVE_NONE && kind == games::RIDGEBACK_SAVE_NEWER &&
          longer == games::RIDGEBACK_SAVE_NEWER, "a trail board of another kind, or longer than this build keeps, is known as one to keep as it is");
}

// The truck's speed on the HUD (the app pauses a board set down with the truck stopped): stopped as a run starts, the
// truck's own speed under the pedal.
void hud_speed()
{
    auto g = games::make_ridgeback();
    g->reset(1, false);
    welcomed(*g);
    auto run = [&](float s, const Input & in) {
        for (int i = 0; i < int(s * 30 + 0.5f); ++i) {
            g->step(DT, in);
            g->take_events();
        }
        Hud h;
        g->hud(&h);
        return h.speed;
    };
    const float stopped = run(3, {});
    Input pedal;
    pedal.y = 1;
    const float going = run(4, pedal);
    const Where w = where(*g);
    printf("    the HUD's speed: %.2f m/s stopped, %.2f under the pedal (the truck's %.2f)\n", double(stopped), double(going), double(w.speed));
    check(stopped < 0.3f && going > 1 && fabsf(going - fabsf(w.speed)) < 0.05f, "the HUD tells the truck's speed: stopped, and going");
}

// A part handed over for a tow is said by what it is and what it went back to, as the tow card has it ("your winch,
// back to the hand winch"), never by its spec ("your 9 kN, 18 m"): every part at each tier (the engines on every
// truck), on the tow card and as a save loads (on its roof, the slate full); the Marks and the slate said after it,
// when they moved; each message whole on the app's note.
void tow_parts_said()
{
    using namespace games::rb;
    constexpr int AT_VEHICLE = 512, AT_VEHICLES = 513;  // (the truck driven, the trucks owned)
    Scene base;
    uint8_t blob[2048];
    memcpy(blob, base.blob, sizeof(blob));
    int tows = 0, named = 0, specs = 0, settled = 0, cut = 0, rows = 0;
    char first[240] = "";
    for (int v = 0; v < NTRUCKS; ++v) {
        for (int p = 0; p < NPARTS; ++p) {
            for (int t = 1; t <= 3 && (v == 0 || p == P_ENGINE); ++t) {
                char what[24], back[24], want[64];
                snprintf(what, sizeof(what), "%s", p == P_LOCKERS ? PARTS[p].what[t] : PARTS[p].name);
                snprintf(back, sizeof(back), "%s%s", p == P_ENGINE ? "the " : "", p == P_ENGINE ? ENGINES[v][t - 1] : PART_BACK[p][t - 1]);
                what[0] = char(tolower(what[0]));
                back[p == P_ENGINE ? 4 : 0] = char(tolower(back[p == P_ENGINE ? 4 : 0]));
                snprintf(want, sizeof(want), "your %s, back to %s", what, back);
                const char *spec = p == P_ENGINE ? ENGINES[v][t] : PARTS[p].what[t];
                for (int on_load = 0; on_load < 2; ++on_load) {
                    Scene &s = base;
                    memcpy(s.blob, blob, sizeof(blob));
                    uint8_t tiers[NPARTS] = {};
                    tiers[p] = uint8_t(t);
                    memcpy(s.blob + AT_TIERS, tiers, NPARTS);
                    s.blob[AT_VEHICLE] = uint8_t(v), s.blob[AT_VEHICLES] = 31;
                    poke<int32_t>(s.blob, AT_MARKS, 0);
                    if (on_load) {  // (on its roof, no jack, the slate full: the part pays)
                        s.blob[AT_ROLLED] = 1, s.blob[AT_JACKS] = 0;
                        poke<int32_t>(s.blob, AT_OWED, DEBT_MAX);
                    }
                    s.load();
                    if (!on_load) {  // the tow card: its row says the same, then the part handed over
                        s.g->debug(7, 17);
                        const games::Menu *m = s.g->menu();
                        char row[48];
                        snprintf(row, sizeof(row), "Trade in the %s", what);
                        bool ok = m && !strcmp(m->row[2], row) && m->enabled[2] && !strncmp(m->sub[2], "Back to ", 8) && !strncmp(m->sub[2] + 8, back, strlen(back));
#ifdef APP_FONT
                        ok = ok && !card_cut(*m);
#endif
                        rows += ok;
                        Input pick;
                        pick.choice = 2;
                        s.step(pick);
                    }
                    static uint8_t b[2048];
                    s.save(b);
                    const bool moved = peek<int32_t>(b, AT_MARKS) != 0 || peek<int32_t>(b, AT_OWED) != (on_load ? DEBT_MAX : 0);
                    char msg[3][96] = {};
                    const int n = messages(s, msg, 3, 8);
                    ++tows;
                    named += n > 0 && strstr(msg[0], want) && b[AT_TIERS + p] == t - 1;
                    settled += moved ? n > 1 && !strncmp(msg[1], "Settled: ", 9) : n < 2 || strncmp(msg[1], "Settled: ", 9) != 0;
                    for (int k = 0; k < n; ++k) {
                        specs += strstr(msg[k], spec) != nullptr;
#ifdef APP_FONT
                        const bool whole = note_fits(msg[k]);
#else
                        const bool whole = strlen(msg[k]) + 1 < sizeof(msg[k]);
#endif
                        cut += !whole;
                        if ((!whole || strstr(msg[k], spec) || (k == 0 && !strstr(msg[k], want))) && !first[0]) {
                            snprintf(first, sizeof(first), "%s (%s): \"%s\"", want, on_load ? "on load" : "the tow card", msg[k]);
                        }
                    }
                    if (v == 4 && t == 2 && p == P_ENGINE) {  // (the longest said)
                        printf("    %s: \"%s\"%s%s%s\n", on_load ? "on load" : "the tow card", msg[0], n > 1 ? ", \"" : "", n > 1 ? msg[1] : "", n > 1 ? "\"" : "");
                    }
                }
            }
        }
    }
    printf("    %d tows: %d said the part and what it went back to, %d by its spec, %d the Marks and the slate after it as they moved, %d cut; the "
           "card's row %d of %d%s%s\n",
           tows, named, specs, settled, cut, rows, tows / 2, first[0] ? "; first: " : "", first);
    check(tows == 84 && named == tows && specs == 0 && settled == tows && cut == 0 && rows == tows / 2,
          "a part handed over for a tow is said by what it is and what it went back to, the Marks and the slate after it");
}

// A count of one said with the plural ("1 tows"): where in s, else null (not part of a bigger number, "11 tows" or
// "2.1 km"; nor a word that ends so anyway, "1 is").
const char *one_plural(const char *s)
{
    static const char *const SINGLE[] = {"is", "was", "has", "this", "its", "as", "us", "plus", "across"};
    for (const char *p = strstr(s, "1 "); p; p = strstr(p + 1, "1 ")) {
        if (p > s && (isdigit(uint8_t(p[-1])) || p[-1] == '.' || p[-1] == ',')) {
            continue;
        }
        int n = 0;
        while (isalpha(uint8_t(p[2 + n]))) {
            ++n;
        }
        bool single = n < 2 || p[1 + n] != 's';
        for (const char *w : SINGLE) {
            single = single || (int(strlen(w)) == n && !strncmp(p + 2, w, size_t(n)));
        }
        if (!single) {
            return p;
        }
    }
    return nullptr;
}

// Every count said to the player reads right for one ("1 tow", "1 job", "1 Mark": the records card said "1 tows"): a
// driver with one of everything (a day, a trail run, a place found and its postcard, a passport whose stamps have one of
// each and one land before them), on every card, the status line, the title's notes and the pause card's goal, and the
// messages of a tow paid with one Mark and of a service for one. And the logbook's last row says what the new
// expedition card behind it offers (it said "A new land, rougher: or all from scratch").
void counted_one()
{
    constexpr int AT_LIFETIME = 16, AT_METEORS = 514, AT_HOOKS = 685, AT_FLIPS = 687, AT_DAYS = 711, AT_DAILIES = 719;
    Scene s;
    poke<int32_t>(s.blob, AT_MARKS, 1);
    poke<int32_t>(s.blob, AT_LIFETIME, 1);
    poke<int32_t>(s.blob, AT_REP, 1);
    poke<uint32_t>(s.blob, AT_JOBS, 1);
    s.blob[AT_METEORS] = 1, s.blob[AT_JACKS] = 1;
    poke<uint16_t>(s.blob, AT_HOOKS, 1);
    poke<uint16_t>(s.blob, AT_FLIPS, 1);
    poke<uint16_t>(s.blob, AT_TOWS, 1);
    poke<uint32_t>(s.blob, AT_DAYS, 1);
    poke<uint16_t>(s.blob, AT_DAILIES, 1);
    poke<uint16_t>(s.blob, AT_CH_FOUND, 1), poke<uint16_t>(s.blob, AT_CH_DONE, 1);
    {
        std::unique_ptr<games::rb::World> w(new games::rb::World);
        w->build(games::rb::FIRST_LAND, 0, false);
        int place = 0;
        while (w->site(place).kind == games::rb::CAMP) {
            ++place;
        }
        poke<uint64_t>(s.blob, AT_FOUND, uint64_t(1) << place);
        uint8_t cards[10];  // (its postcard taken, one in all)
        poke<uint64_t>(cards, 0, uint64_t(1) << place), poke<uint16_t>(cards, 8, 1);
        s.n = put_record_in(s.blob, s.n, games::rb::TAG_POSTCARDS, cards, sizeof(cards));
        uint8_t pass[5 + 12 * 5];  // (six lands stamped, five kept, one gold: each one day, 1 km, one tow, one trail)
        poke<uint16_t>(pass, 0, 6), poke<uint16_t>(pass, 2, 1), pass[4] = 5;
        for (int i = 0; i < 5; ++i) {
            uint8_t *st = pass + 5 + 12 * i;
            poke<uint32_t>(st, 0, i ? games::rb::family_land(i) : games::rb::FIRST_LAND);
            poke<uint16_t>(st, 4, 1), poke<uint16_t>(st, 6, 10);
            st[8] = uint8_t(i), st[9] = 1, st[10] = 1, st[11] = i == 0;
        }
        s.n = put_record_in(s.blob, s.n, games::rb::TAG_PASSPORT, pass, sizeof(pass));
    }
    int texts = 0, wrong = 0;
    char first[200] = "";
    auto read = [&](const char *t, const char *where) {
        ++texts;
        const char *at = one_plural(t);
        wrong += at != nullptr;
        if (at && !first[0]) {
            snprintf(first, sizeof(first), "%s: \"%.40s\"", where, at);
        }
    };
    auto card = [&](const games::Menu & m, const char *where) {
        read(m.title, where), read(m.body, where);
        for (int r = 0; r < games::MENU_ROWS; ++r) {
            read(m.row[r], where), read(m.sub[r], where), read(m.note[r], where);
        }
    };
    s.load();
    s.step();  // (a new driver's first card: the camp's, with where to start)
    card(*s.g->menu(), "the first card");
    int ones = 0;  // (the land's card, its best times, the passport and the postcards: each with its one)
    for (int k = 1; k <= games::rb::M_POSTCARDS; ++k) {
        s.g->debug(7, k);
        char where[24];
        snprintf(where, sizeof(where), "card %d", k);
        const games::Menu &m = *s.g->menu();
        card(m, where);
        ones += (k == games::rb::M_END && !strcmp(m.row[0], "1 day on the road") && !strcmp(m.note[1], "1")) ||
                (k == games::rb::M_TIMES && !strcmp(m.title, "Best times \xC2\xB7 1 trail")) ||
                (k == games::rb::M_PASSPORT && !strcmp(m.sub[0], "1 day, 1.0 km, 1 tow, 1 trail") && !strcmp(m.row[5], "And 1 land before")) ||
                (k == games::rb::M_POSTCARDS && !strncmp(m.title, "Postcards \xC2\xB7 1 of ", 18) && strstr(m.body, " 1 in all lands"));
    }
    s.g->debug(7, 6);  // the logbook: its last row, as the new expedition card has it
    games::Menu log = *s.g->menu();
    s.g->debug(7, 8);
    const games::Menu &end = *s.g->menu();
    const bool offers = strstr(log.sub[5], "next land") && strstr(log.sub[5], "yours") && strstr(log.sub[5], "start over") && strstr(end.row[0], "new land") &&
                        strstr(end.row[1], "of your own") && strstr(end.row[2], "Start over");
    Input shut;
    shut.choice = -2;
    s.step(shut);
    read(s.hud().line, "the status line");
    static uint8_t b[2048];
    const int n = s.save(b);
    char notes[3][64] = {};
    const int nn = games::ridgeback_notes(b, n, notes, 3);
    for (int i = 0; i < nn; ++i) {
        read(notes[i], "the title's notes");
    }
    char goal[96] = "";
    games::ridgeback_goal(*s.g, goal, sizeof(goal));
    read(goal, "the pause card's goal");
    s.g->debug(7, 17);  // the tow card: pay what you have (one Mark), the rest on the slate
    Input pick;
    pick.choice = 1;
    s.step(pick);
    char msg[2][96] = {};
    messages(s, msg, 1, 1);
    read(msg[0], "a tow paid with one Mark");
    const bool tow = strstr(msg[0], "-1 Mark,") != nullptr;
    Scene easy;  // (on Easy: no spare kits to buy) a tank half a litre short, one Mark: a service for one
    poke<int32_t>(easy.blob, AT_MARKS, 1);
    easy.load(0);
    easy.g->debug(93, 100);
    easy.g->debug(92, 495);
    easy.g->debug(7, 1);
    pick.choice = 1;
    easy.step(pick);
    messages(easy, msg, 1, 1);
    read(msg[0], "a service for one Mark");
    const bool service = !strcmp(msg[0], "Filled up and fixed: -1 Mark");
    printf("    %d texts with one of everything (%d of the land's end cards with their one): %d with a plural%s%s; a tow \"%s\"; the logbook's last row "
           "\"%s\"\n",
           texts, ones, wrong, first[0] ? ", the first " : "", first, tow ? "-1 Mark" : "?", log.sub[5]);
    check(texts > 400 && ones == 4 && wrong == 0 && tow && service, "every count said reads right for one (1 tow, 1 job, 1 Mark, 1 day, 1 land)");
    check(offers, "the logbook's last row says what the new expedition card offers");
}

// The grip dots say how each wheel holds by their shape as well as their colour (red, amber and green alone left some
// drivers guessing): standing at the camp all four filled; dropped from 8 m, in the air, each a speck. (Hollow near the
// limit and blinking when slipping: the probe's.) Stopped on a 45% grade, the tilt gauge up beside the minimap, each dot
// still shows in a wheel's colour (the gauge covered them all).
void grip_dots()
{
    using games::rb::GRIP_X, games::rb::GRIP_Y;
    auto g = games::make_ridgeback();
    g->reset(1, false);
    welcomed(*g);
    for (int i = 0; i < 60; ++i) {
        g->step(DT, {});
        g->take_events();
    }
    static uint16_t fb[games::W * games::H];
    auto lit = [&](int k, bool middle) {  // (wheel k's dot: its pixels lit, or those of its middle four)
        const int gx = GRIP_X + (k & 1) * 6, gy = GRIP_Y + (k >> 1) * 8;
        int n = 0;
        for (int q = middle; q < 4 - middle; ++q) {
            for (int e = middle; e < 4 - middle; ++e) {
                const uint16_t c = fb[(gy + q) * games::W + gx + e];
                n += ((c >> 11) << 3) + (((c >> 5) & 63) << 2) + ((c & 31) << 3) > 200;
            }
        }
        return n;
    };
    auto hued = [&](int k) {  // (wheel k's dot: its pixels in a wheel's colour, grey, green, amber or red)
        auto c565 = [](int r, int gr, int b) {
            return uint16_t(((r & 0xF8) << 8) | ((gr & 0xFC) << 3) | (b >> 3));
        };
        const int gx = GRIP_X + (k & 1) * 6, gy = GRIP_Y + (k >> 1) * 8;
        int n = 0;
        for (int q = 0; q < 4; ++q) {
            for (int e = 0; e < 4; ++e) {
                const uint16_t c = fb[(gy + q) * games::W + gx + e];
                n += c == c565(90, 90, 90) || c == c565(90, 210, 90) || c == c565(240, 190, 60) || c == c565(240, 70, 50);
            }
        }
        return n;
    };
    g->render(fb);
    int filled = 0, specks = 0, leaning = 0;
    for (int k = 0; k < 4; ++k) {
        filled += lit(k, false) == 16;
    }
    g->debug(94, 80);
    for (int i = 0; i < 9; ++i) {
        g->step(DT, {});
        g->take_events();
    }
    g->render(fb);
    for (int k = 0; k < 4; ++k) {
        specks += lit(k, false) == 4 && lit(k, true) == 4;
    }
    const bool grade = g->debug(21, 45);
    for (int i = 0; i < 30; ++i) {
        g->step(DT, {});
        g->take_events();
    }
    g->render(fb);
    for (int k = 0; k < 4; ++k) {
        leaning += hued(k) >= 4;
    }
    printf("    standing: %d of 4 dots filled; in the air: %d of 4 a speck; on a 45%% grade (found %d), the tilt gauge up: %d of 4 shown\n", filled, specks,
           grade, leaning);
    check(filled == 4 && specks == 4, "the grip dots say it by their shape: filled holding, a speck in the air");
    check(grade && leaning == 4, "the grip dots clear of the tilt gauge: on a steep grade, every wheel's dot still shows");
}

// Forests go on past the land's reach as trees in outline on the far land, 64 a frame at most, and only while the
// frames have time to spare: at the camp and on every summit some, never more; with the far land's reach at its least
// (where slow frames hold it) none, and half way to where they are all in, half as many at most. None stands over the
// world's rim, where no far land is drawn (looking out over the land's south end they stood in the sky).
void far_outlines()
{
    auto g = games::make_ridgeback();
    g->reset(1, false);
    welcomed(*g);
    static uint16_t fb[games::W * games::H];
    auto outlines = [&]() {  // (a frame's, as debug op 30 says)
        g->step(DT, {});
        g->take_events();
        g->render(fb);
        g->debug(30, 0);
        Hud h;
        g->hud(&h);
        int n = -1;
        sscanf(h.toast, "outlines %d", &n);
        return n;
    };
    int least = 1 << 30, most = -1, slow = -1, half = -1;
    for (int s = -1; s < 6; ++s) {  // the camp, then the first six summits
        if (s >= 0) {
            g->debug(1, s);
        }
        g->debug(31, 112);
        for (int i = 0; i < 20; ++i) {
            const int n = outlines();
            least = i < 3 ? least : std::min(least, n), most = std::max(most, n);  // (first the far land under them, a block a frame here)
        }
        g->debug(31, 64);
        slow = std::max(slow, outlines());
        g->debug(31, 72);
        half = std::max(half, outlines());
    }
    g->debug(32, 30);
    g->debug(31, 112);
    int rim = 0;
    for (int i = 0; i < 10; ++i) {
        rim = std::max(rim, outlines());
    }
    printf("    trees in outline a frame: %d to %d; the reach least, %d; half way, %d at most; over the world's rim, %d\n", least, most, slow, half, rim);
    check(least > 0 && most <= 64 && slow == 0 && half > 0 && half <= 32 && rim == 0,
          "forests go on past the land as outlines: 64 a frame at most, none while slow, none over the world's rim");
}

// "Back to the last flag" in a storm at its height (each region's own: a gale's gusts shove hardest), at every flag of
// the first land's trails and the family's second land's: set down where the truck stands against the storm's
// strongest gust (from a second on, under half a metre in the next three), as it stands in calm weather.
void flag_set_downs_in_storms()
{
    constexpr int OPENED = TRAIL_BITS + 10, TRUCK_AT = TRAIL_BITS + 17, ROLLED = TRAIL_BITS + 38 + games::rb::MAX_SITES;
    int flags = 0, bad = 0;
    for (int land = 0; land < 2; ++land) {
        auto g = games::make_ridgeback();
        g->reset(1, false);
        welcomed(*g);
        if (land == 1) {
            g->debug(7, 8);  // the new expedition card: a new land, same trucks (tapped twice)
            Input pick;
            pick.choice = 0;
            g->step(DT, pick);
            g->step(DT, pick);
            welcomed(*g);
        }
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
            bool rolled;
        };
        auto at = [&]() {
            At a;
            g->save(blob, sizeof(blob));
            memcpy(&a.x, blob + TRUCK_AT, 4), memcpy(&a.z, blob + TRUCK_AT + 4, 4);
            a.rolled = blob[ROLLED] != 0;
            return a;
        };
        int here = 0;
        for (int t = 0; t < games::rb::MAX_CHALLENGES && loaded; ++t) {
            for (int k = 1; g->debug(8, t + 16 * k); ++k, ++here) {
                if (here % 120 == 0) {  // a storm (twelve minutes long), at its height a minute on
                    g->debug(5, 60);
                    run(30 * 62);
                    g->debug(8, t + 16 * k);
                }
                run(30);
                const At a = at();
                run(90);
                const At b = at();
                ++flags;
                bad += b.rolled || (b.x - a.x) * (b.x - a.x) + (b.z - a.z) * (b.z - a.z) > 0.25f ? 1 : 0;
            }
        }
    }
    printf("    back at %d flags of two lands in storms: %d left to roll or slide\n", flags, bad);
    check(flags >= 400 && bad == 0, "back to the last flag in a storm: set down where the truck stands against its strongest gust");
}

// The falls: each turned to face its river (where the river's line passes nearest), its stream running from the pool
// at its foot into the river's water or, where the river runs dry, to a pool on its bed by its line, never over ground
// much above the foot (a falls in a hollow: only its pool, sunk level); the pool and the stream's end its water on the
// land's cells. A falls stood any way once (site_yaw), a dark box on flat grass.
void falls_by_their_rivers()
{
    using games::rb::World;
    std::unique_ptr<World> w(new World);
    int falls = 0, facing = 0, into = 0, bed = 0, hollow = 0, ends = 0, watered = 0;
    float longest = 0;
    for (int k = -1; k < 24; ++k) {
        int lands = 0;
        const uint32_t seed = k < 0 ? games::rb::FIRST_LAND : later_land(k, &lands);
        w->build(seed, k < 0 ? 0 : land_rough(lands), k % 2 == 0);
        for (int s = 0; s < w->site_count(); ++s) {
            const games::rb::Site &site = w->site(s);
            if (site.kind != games::rb::FALLS) {
                continue;
            }
            ++falls;
            float best = 1e18f, bx = 0, bz = 0;  // (the river's line nearest, a metre at a time 24 m either way)
            for (int i = -24; i <= 24; ++i) {
                const float x = site.p.x + float(i), z = w->river_z(site.region, x), d = (x - site.p.x) * (x - site.p.x) + (z - site.p.z) * (z - site.p.z);
                if (d < best) {
                    best = d, bx = x, bz = z;
                }
            }
            const float yaw = w->place_yaw(s);
            facing += (sinf(yaw) * (bx - site.p.x) + cosf(yaw) * (bz - site.p.z)) / sqrtf(best) > 0.99f ? 1 : 0;
            for (int m = 0; m < w->stream_count(); ++m) {
                const World::Stream &st = w->stream(m);
                if (st.site != s) {
                    continue;
                }
                const games::V3 e = st.p[World::Stream::N - 1];
                const float len = sqrtf((e.x - site.p.x) * (e.x - site.p.x) + (e.z - site.p.z) * (e.z - site.p.z)), h = w->ground(e.x, e.z);
                float high = -1e9f;
                for (const games::V3 &q : st.p) {
                    high = std::max(high, w->ground(q.x, q.z));
                }
                longest = std::max(longest, len);
                bool ok = high < site.p.y + 0.8f;
                if (!st.dry) {
                    ++into, ok = ok && h < w->river_top(site.region, e.x);
                } else if (len > 6.5f) {
                    ++bed, ok = ok && h < site.p.y + 0.1f && fabsf(e.z - w->river_z(site.region, e.x)) < 5;
                } else {
                    ++hollow, ok = ok && h < site.p.y + 0.4f;
                }
                ends += ok ? 1 : 0;
                const float px = site.p.x + sinf(yaw) * 0.9f, pz = site.p.z + cosf(yaw) * 0.9f;  // (the pool's middle)
                const games::rb::CellInfo &pool = w->cell(int(floorf(px / games::rb::CELL)), int(floorf(pz / games::rb::CELL)));
                const games::rb::CellInfo &end = w->cell(int(floorf(e.x / games::rb::CELL)), int(floorf(e.z / games::rb::CELL)));
                watered += pool.stream == m + 1 && (end.stream == m + 1 || end.wet) ? 1 : 0;
            }
        }
    }
    printf("    %d falls in 25 lands: %d face their rivers; %d streams run into the water, %d to a pool on a dry bed, %d only a pool "
           "(in a hollow); %d end where they should, %d with their pools and ends wet; up to %.0f m long\n", falls, facing, into, bed, hollow,
           ends, watered, longest);
    check(falls >= 40 && facing == falls && into + bed + hollow == falls && into > 0 && hollow * 3 < falls && ends == falls && watered == falls,
          "each falls faces its river, its stream running from its pool down to the river (or a pool on its dry bed)");
}

// A falls heard: the sound bed's roar as near as the falls is (the hud's: all of it within 14 m, a third at 40 m, none
// past 120 m; debug op 40 sets the truck down by one), and the mixer's roar steady (each quarter second within a fifth
// of the rest), louder than the wind beside it, a good share of it over 300 Hz for the small speaker; none without it.
// A falls made no sound once.
void falls_heard()
{
    auto g = games::make_ridgeback();
    g->reset(1, false);
    welcomed(*g);
    static const int AT[4] = {9, 40, 100, 160};
    float level[4] = {-1, -1, -1, -1};
    for (int k = 0; k < 4; ++k) {
        if (g->debug(40, AT[k])) {
            g->step(DT, {});
            g->take_events();
            games::Hud h;
            g->hud(&h);
            level[k] = h.ambient_falls;
        }
    }
    games::AudioState st;
    st.bed = true, st.wind = 0.5f;
    render(st);
    const double wind = rms(sound + 24000, 72000);
    st.wind = 0, st.falls = 1;
    render(st);
    const double roar = rms(sound + 24000, 72000), high = above(sound + 24000, 72000);
    double lo = 1e9, hi = 0;
    for (int q = 2; q < 8; ++q) {
        const double r = rms(sound + q * 12000, 12000);
        lo = std::min(lo, r), hi = std::max(hi, r);
    }
    st.falls = 0;
    render(st);
    const double none = rms(sound + 24000, 72000);
    printf("    a falls heard %.2f at 9 m, %.2f at 40 m, %.2f at 100 m, %.2f at 160 m; its roar %.0f (the wind at a half %.0f, "
           "none %.0f), each quarter second %.0f-%.0f, %.0f%% of it above 300 Hz\n", level[0], level[1], level[2], level[3], roar, wind, none,
           lo, hi, high * 100);
    check(level[0] > 0.95f && level[1] > 0.25f && level[1] < 0.45f && level[2] < level[1] && level[3] == 0 && roar > 1.3 * wind &&
          hi < 1.2 * lo && high > 0.2 && none == 0, "a falls is heard as near as it is: a steady roar over the wind, silent without one");
}

// A storm coming: in its last two minutes its front comes up the sky upwind (west-southwest, where the wind comes from),
// the sky dark that way and not the other; it is said once, as the front shows (not again as it breaks), and in a
// thunderstorm its far lightning is heard as soft rumbles (no crack) before it breaks.
void storm_front()
{
    constexpr int TRUCK_AT = TRAIL_BITS + 17;
    static uint16_t fb[games::W * games::H];
    auto sky = [&](games::Game & g) { // (the frame's top third: how bright)
        g.render(fb);
        double sum = 0;
        for (int i = 0; i < games::W * games::H / 3; ++i) {
            sum += double((fb[i] >> 11) & 31) * 2 + double((fb[i] >> 5) & 63) * 2 + double(fb[i] & 31);
        }
        return sum / (games::W * games::H / 3);
    };
    double drop[2] = {};
    for (int way = 0; way < 2; ++way) {  // facing it, then away
        auto g = games::make_ridgeback();
        g->reset(1, false);
        static uint8_t blob[2048];
        const int n = g->save(blob, sizeof(blob));
        const float yaw = atan2f(-1.1f, -0.35f) + (way ? games::PI : 0.f);
        memcpy(blob + TRUCK_AT + 8, &yaw, 4);
        if (n <= TRUCK_AT + 12 || !g->load(blob, n)) {
            break;
        }
        welcomed(*g);
        g->debug(3, 50);    // noon
        g->debug(41, 600);  // a storm due in ten minutes: no front yet
        for (int i = 0; i < 30; ++i) {
            g->step(DT, {});
            g->take_events();
        }
        const double clear = sky(*g);
        g->debug(41, 8);  // due in eight seconds: its front all but up
        for (int i = 0; i < 15; ++i) {
            g->step(DT, {});
            g->take_events();
        }
        drop[way] = 1 - sky(*g) / clear;
    }
    auto g = games::make_ridgeback();
    g->reset(1, false);
    welcomed(*g);
    g->debug(41, 125);
    int said = 0, said_late = 0, rumbles = 0, cracks = 0;
    uint32_t seq = 0;
    for (int i = 0; i < 30 * 130; ++i) {  // (to five seconds after it breaks)
        g->step(DT, {});
        const uint32_t ev = g->take_events();
        games::Hud h;
        g->hud(&h);
        if (h.toast_seq != seq) {
            seq = h.toast_seq;
            const bool coming = strstr(h.toast, "storm is coming") != nullptr;
            said += coming, said_late += coming && i > 30 * 20;
        }
        if (i < 30 * 124) {
            rumbles += (ev & games::EV_RUMBLE) && !(ev & games::EV_THUNDER), cracks += (ev & games::EV_THUNDER) != 0;
        }
    }
    printf("    the sky's top third %.0f%% darker facing a storm's front, %.0f%% facing away; said %d time(s) (%d late), %d rumbles "
           "and %d cracks before it broke\n", drop[0] * 100, drop[1] * 100, said, said_late, rumbles, cracks);
    check(drop[0] > 0.12 && fabs(drop[1]) < 0.04 && said == 1 && said_late == 0 && rumbles >= 3 && cracks == 0,
          "a storm's front comes up the sky upwind before it breaks, said as it shows, its lightning far off rumbling");
}

// A gale (an autumn storm) leaves a tree down across a woodland trail near the truck, said where: its middle on the
// trail, its ends off it, trees by it. The truck can't drive through it; hooked from too close (where it would swing
// round into the truck) it is said so; from 15 m the winch swings it off the trail for a small pay (once), and the trail
// is open again. It is kept in the save, there the same day, gone the morning after once the truck is away; what is
// said of it fits the app's note. Storms left no trace once.
void gale_trunk()
{
    using games::V3;
    using games::rb::World;
    constexpr int OPENED = TRAIL_BITS + 10, SPOT = TRAIL_BITS + 16, TRUCK_AT = TRAIL_BITS + 17, TAG_FALLEN = 80;
    std::unique_ptr<World> w(new World);
    w->build(games::rb::FIRST_LAND, 0, false);
    const V3 *pts = w->trail_points();
    auto flat = [](V3 a, V3 b) {
        return sqrtf((a.x - b.x) * (a.x - b.x) + (a.z - b.z) * (a.z - b.z));
    };
    V3 spot{0, 0, -1};
    for (int i = 0; i < w->trail_count() && spot.z < 0; ++i) {  // (on a trail in the autumn woods, away from places)
        float level;
        bool clear = games::rb::region_at(pts[i].z) == games::rb::AUTUMN && fabsf(pts[i].x) < games::rb::HALF_W - 60 && !w->water(pts[i].x, pts[i].z, &level);
        for (int s = 0; clear && s < w->site_count(); ++s) {
            clear = flat(w->site(s).p, pts[i]) > 40;
        }
        spot = clear ? pts[i] : spot;
    }
    auto g = games::make_ridgeback();
    g->reset(1, false);
    welcomed(*g);
    static uint8_t blob[2048];
    int n = g->save(blob, sizeof(blob));
    blob[OPENED] = uint8_t(games::rb::NREGIONS), blob[SPOT] = 1;
    poke<float>(blob, TRUCK_AT, spot.x), poke<float>(blob, TRUCK_AT + 4, spot.z);
    if (spot.z < 0 || !g->load(blob, n)) {
        check(false, "a gale leaves a tree down across a woodland trail");
        return;
    }
    welcomed(*g);
    struct Down {
        bool on;
        V3 root, top, truck;
        int marks, swung, kind;
    };
    auto down = [&]() {  // (the save's record of it, the truck's spot, the Marks)
        n = g->save(blob, sizeof(blob));
        const int at = record_at(blob, n, TAG_FALLEN);
        Down d{at >= 0 && blob[at] != 0, {}, {}, {peek<float>(blob, TRUCK_AT), 0, peek<float>(blob, TRUCK_AT + 4)}, peek<int32_t>(blob, AT_MARKS), 0, 0};
        if (d.on) {
            d.root = {peek<float>(blob, at + 1), 0, peek<float>(blob, at + 5)}, d.top = {peek<float>(blob, at + 9), 0, peek<float>(blob, at + 13)};
            d.swung = blob[at + 21], d.kind = blob[at + 22];
        }
        return d;
    };
    uint32_t seq = 0;
    char said[1024] = "";  // (what was said, in turn)
    int unfit = 0;
    auto run = [&](int frames, Input in) {
        for (int i = 0; i < frames; ++i) {
            g->step(DT, in);
            g->take_events();
            in.button = -1;
            Hud h;
            g->hud(&h);
            if (h.toast[0] && h.toast_seq != seq) {
                const size_t l = strlen(said);
                snprintf(said + l, sizeof(said) - l, "%s|", h.toast);
#ifdef APP_FONT
                unfit += note_fits(h.toast) ? 0 : 1;
#endif
            }
            seq = h.toast_seq;
        }
    };
    const bool before = down().on;
    g->debug(3, 40);  // mid-morning
    g->debug(5, 1);   // a gale now, its shortest (two minutes and ten seconds)
    said[0] = 0;
    run(30 * 140, {});
    const Down a = down();
    char told[160] = "";
    const char *at = strstr(said, "The gale brought");
    snprintf(told, sizeof(told), "%.*s", at ? int(strcspn(at, "|")) : 0, at ? at : "");
    // across the trail in the woods, its middle 50-260 m from the truck, in the way it was said to be
    const V3 m = a.root + (a.top - a.root) * (4.2f / 9.8f);
    V3 way{0, 0, 1};
    const float on_trail = w->trail_distance(m.x, m.z, &way), root_off = w->trail_distance(a.root.x, a.root.z), top_off = w->trail_distance(a.top.x, a.top.z);
    const float len = flat(a.root, a.top), slant = fabsf(((a.top.x - a.root.x) * way.x + (a.top.z - a.root.z) * way.z) / std::max(len, 0.1f));
    int trees = 0;
    for (int bj = int(floorf((m.z - 16) / 6)); bj <= int(floorf((m.z + 16) / 6)); ++bj) {
        for (int bi = int(floorf((m.x - 16) / 6)); bi <= int(floorf((m.x + 16) / 6)); ++bi) {
            games::rb::Tree t;
            trees += w->tree_in(bi, bj, &t) && t.kind != 2 && t.kind != 3 && flat(t.base, m) < 16 ? 1 : 0;
        }
    }
    static const char *const WAY[8] = {"north", "north-east", "east", "south-east", "south", "south-west", "west", "north-west"};
    char where[48];
    const V3 mid = (a.root + a.top) * 0.5f;
    snprintf(where, sizeof(where), "to the %s:", WAY[int(fmodf(atan2f(mid.x - a.truck.x, mid.z - a.truck.z) / games::TAU * 8 + 8.5f, 8))]);
    const float off = flat(mid, a.truck);
    const bool lies = a.on && on_trail < 1 && root_off > 2.5f && top_off > 2.5f && len > 9 && len < 10.5f && slant < 0.1f && trees >= 3 && off >= 50 &&
                      off <= 260 && strstr(told, where) != nullptr && !before;
    // driven at from 6 m (in low range: a woodland trail can be steep): held off it
    auto along = [&](const Down & d) {
        return (d.truck.x - m.x) * way.x + (d.truck.z - m.z) * way.z;
    };
    Input go;
    go.button = 0;
    run(1, go);
    go.button = -1, go.y = 1;
    g->debug(43, 6);
    const float from = along(down());
    float nearest = 1e9f;
    for (int k = 0; k < 5 * 3; ++k) {
        run(10, go);
        nearest = std::min(nearest, fabsf(along(down())));
    }
    const bool held_off = from * along(down()) > 0 && nearest > 1.8f;
    // the winch from 6 m: too close (said, not hooked); from 15 m: swung off the trail, paid; then driven past
    Input tap;
    tap.button = 3;
    g->debug(43, 6);
    run(10, {});
    said[0] = 0;
    run(1, tap);
    run(30 * 3, {});
    const bool too_close = strstr(said, "Too close to swing") != nullptr && strstr(said, "A chain round") == nullptr;
    g->debug(43, 15);
    run(10, {});
    const int marks0 = down().marks;
    said[0] = 0;
    run(1, tap);
    for (int k = 0; k < 20 && !strstr(said, "trail is clear"); ++k) {
        run(30, {});
    }
    const Down b = down();
    const int pay = b.marks - marks0;
    const bool paid = strstr(said, "A chain round the fallen trunk") && strstr(said, "trail is clear");
    float cleared = 1e9f;
    for (int k = 0; k <= 10; ++k) {  // (all along it)
        const V3 p = b.root + (b.top - b.root) * (float(k) / 10);
        cleared = std::min(cleared, w->trail_distance(p.x, p.z));
    }
    g->debug(43, 6);
    const float from2 = along(down());
    run(30 * 5, go);
    const bool past = from2 * along(down()) < 0;
    g->debug(43, 15);  // (tried again, from the other side: no more pay)
    run(10, {});
    const int marks1 = down().marks;
    run(1, tap);
    run(30 * 10, {});
    const int again = down().marks - marks1;
    // kept in the save; there the same day, far off; gone the next morning, once the truck is away
    static uint8_t kept[2048];
    const int kn = g->save(kept, sizeof(kept));
    auto h = games::make_ridgeback();
    h->reset(2, false);
    const int ka = h->load(kept, kn) ? record_at(kept, kn, TAG_FALLEN) : -1;
    uint8_t back[2048];
    const int bn = h->save(back, sizeof(back)), ba = record_at(back, bn, TAG_FALLEN);
    const bool saved = ka >= 0 && ba >= 0 && kept[ka] == 1 && memcmp(kept + ka, back + ba, 23) == 0 && back[ba + 21] == 255;
    auto far_off = [&]() {  // (back at the spot it started from, or a trail point well away)
        n = g->save(blob, sizeof(blob));
        V3 p = spot;
        for (int i = 0; i < w->trail_count() && flat(p, m) < 80; ++i) {
            p = games::rb::region_at(pts[i].z) == games::rb::AUTUMN && flat(pts[i], m) > 80 && flat(pts[i], m) < 200 ? pts[i] : p;
        }
        poke<float>(blob, TRUCK_AT, p.x), poke<float>(blob, TRUCK_AT + 4, p.z), blob[SPOT] = 1;
        g->load(blob, n);
        run(5, {});
    };
    far_off();
    const bool same_day = down().on;
    g->debug(43, 12);  // (by it again)
    g->debug(3, 99);   // to past midnight
    run(30 * 16, {});
    g->debug(3, 30);  // the next morning
    run(5, {});
    const bool next_day_near = down().on;  // (left while the truck is near it)
    far_off();
    const bool gone = !down().on;
    printf("    after a gale: a %s trunk %.1f m long, its middle %.1f m off a trail %.0f m %s (ends %.1f and %.1f m off, "
           "%.2f slant, %d trees by it); driven at from %.0f m it held the truck %.1f m off; hooked from 6 m: too close %s; "
           "from 15 m: +%d Marks, the trunk %.1f m off the trail, driven past %s; again +%d; saved %s, there the same day %s, "
           "the next morning %s by it, %s away; %d message(s) too long\n",
           a.kind ? "birch" : "pine", len, on_trail, off, where, root_off, top_off, slant, trees, fabsf(from), nearest, too_close ? "said" : "not said",
           pay, cleared, past ? "yes" : "no", again, saved ? "yes" : "no", same_day ? "yes" : "no", next_day_near ? "there" : "gone", gone ? "gone" : "there",
           unfit);
    check(lies && held_off && too_close && paid && pay > 0 && pay < 100 && cleared > 2.4f && past && again == 0 && saved && same_day && next_day_near &&
          gone && unfit == 0,
          "a gale leaves a tree down across a woodland trail: in the way till the winch swings it off, for small pay; gone the next day");
}

// A gale's tree down stays in its own land: on to the next one (the new expedition card's family's next land and a land
// of your own, the land's end card's next land) none lies there, nor is saved with it (the last land's lay where it had
// lain, in the way and paid for when winched off).
void trunk_stays_behind()
{
    using namespace games::rb;
    constexpr int TAG_FALLEN = 80;
    static const char *const WAYS[3] = {"the family's next land", "a land of your own", "the land's end card's next land"};
    int felled = 0, left = 0;
    char first[64] = "";
    for (int way = 0; way < 3; ++way) {
        auto g = games::make_ridgeback();
        g->reset(1, false);
        welcomed(*g);
        bool down = false;
        for (int dice = 0; dice < 16 && !down; ++dice) {
            down = g->debug(42, dice);
        }
        felled += down && g->debug(43, 15);  // (by it)
        Input tap;
        if (way < 2) {
            g->debug(7, M_CONFIRM);
            tap.choice = way == 0 ? 0 : 1;
        } else {
            g->debug(60, 0);  // (the land crossed at Frost Pass's top: its card)
            for (int t = 0; t < 600 && !(g->menu()->open && !strcmp(g->menu()->title, "Expedition complete")); ++t) {
                g->step(DT, {});
                g->take_events();
            }
            tap.choice = 4;
        }
        for (int k = 0; k < 2; ++k) {  // (two taps)
            g->step(DT, tap);
            g->take_events();
        }
        static uint8_t b[2048];
        const int n = g->save(b, sizeof(b)), at = record_at(b, n, TAG_FALLEN);
        const bool gone = games::ridgeback_ended(*g) && !g->menu()->open && !g->debug(43, 15) && at >= 0 && b[at] == 0;
        left += gone;
        if (!gone && !first[0]) {
            snprintf(first, sizeof(first), ", not after %s", WAYS[way]);
        }
    }
    printf("    a tree down felled in %d of 3 lands; on to the next, none there nor saved in %d of 3%s\n", felled, left, first);
    check(felled == 3 && left == 3, "a gale's tree down stays in its own land: none in the next one, nor in its save");
}

// A later build's animals (kinds this one hasn't, in its save's album record) go through this build: never shown or
// counted here, written back as they came; a new land here leaves behind only the last land's, the album keeps them.
void album_later_kinds()
{
    using namespace games::rb;
    constexpr uint16_t LATER = 0xFC00;  // (kinds 10-15)
    Scene s;
    s.load();
    static uint8_t b[2048], again[2048];
    int n = s.save(b), at = 0;
    const bool had = save_record(b, n, TAG_ALBUM, &at) != nullptr;
    for (int k = 0; had && k < 4; ++k) {  // (the album's seen and photographed, the land's)
        poke<uint16_t>(b, at + 3 + 2 * k, uint16_t(peek<uint16_t>(b, at + 3 + 2 * k) | LATER));
    }
    auto later = [&](int n2, int k) {  // (the later kinds in the save's record: field k)
        int a = 0;
        return save_record(again, n2, TAG_ALBUM, &a) ? peek<uint16_t>(again, a + 3 + 2 * k) & LATER : -1;
    };
    auto g = games::make_ridgeback();
    g->reset(2, false);
    const bool loaded = g->load(b, n);
    g->debug(7, M_RECORDS);
    const int shown = atoi(g->menu()->note[1]);  // (the album's row: "0 of 10")
    n = g->save(again, sizeof(again));
    const bool kept = later(n, 0) == LATER && later(n, 1) == LATER && later(n, 2) == LATER && later(n, 3) == LATER;
    Input pick;
    pick.choice = 0;
    g->debug(7, M_CONFIRM);  // (a new land, the family's next: two taps)
    g->step(DT, pick);
    g->step(DT, pick);
    g->take_events();
    n = g->save(again, sizeof(again));
    const bool next = later(n, 0) == LATER && later(n, 1) == LATER && later(n, 2) == 0 && later(n, 3) == 0;
    printf("    a later build's six kinds in the album: %d shown here; saved again %s; after a new land here %s\n", shown, kept ? "all kept" : "lost",
           next ? "the album's kept, the last land's left" : "wrong");
    check(had && loaded && shown == 0 && kept && next, "a later build's animals go through this build in the album, never shown here");
}

// The passport's rows whole as the app draws them: every land a stamp names, to the last (Land 201), in each weather, the
// family's and the driver's own, gold or stamped, with the most days, km, tows and trails a stamp holds (a driver's own
// showery land was cut from Land 20 on).
void passport_rows()
{
#ifdef APP_FONT
    using namespace games::rb;
    static const char *const WEATHER[4] = {"settled", "showery", "stormy", "wild"};
    uint32_t own[4] = {};  // (a land of the driver's own in each weather)
    for (uint32_t seed = 2; seed < 1000; ++seed) {
        const Temper *t = land_temper(seed, 4);
        for (int k = 0; k < 4; ++k) {
            own[k] = !own[k] && t && !strcmp(t->name, WEATHER[k]) ? seed : own[k];
        }
    }
    uint8_t stamps[201 * 5][12];
    int ns = 0;
    for (int lands = 0; lands <= 200; ++lands) {
        for (int k = -1; k < 4; ++k) {  // (the family's, then the driver's own in each weather)
            uint8_t *st = stamps[ns++];
            poke<uint32_t>(st, 0, k < 0 ? (lands ? family_land(lands) : FIRST_LAND) : own[k]);
            poke<uint16_t>(st, 4, 65535), poke<uint16_t>(st, 6, 65535);
            st[8] = uint8_t(lands), st[9] = 255, st[10] = MAX_CHALLENGES, st[11] = 0;
        }
    }
    Scene s;
    s.load();
    static uint8_t base[2048], b[2048];
    const int n0 = s.save(base);
    int rows = 0, cut = 0, cards = 0;
    char first[64] = "";
    for (int gold = 0; gold < 2; ++gold) {
        for (int i = 0; i < ns; i += 5) {
            const int k = std::min(5, ns - i);
            uint8_t rec[5 + 12 * 5];
            poke<uint16_t>(rec, 0, 999), poke<uint16_t>(rec, 2, uint16_t(gold * 999)), rec[4] = uint8_t(k);
            for (int j = 0; j < k; ++j) {
                memcpy(rec + 5 + 12 * j, stamps[i + j], 12);
                rec[5 + 12 * j + 11] = uint8_t(gold);
            }
            memcpy(b, base, size_t(n0));
            const int n = put_record_in(b, n0, TAG_PASSPORT, rec, 5 + 12 * k);
            Input pick, shut;
            pick.choice = 2, shut.choice = -2;
            if (!s.g->load(b, n)) {
                continue;
            }
            s.g->debug(7, M_RECORDS);
            s.step(pick);  // (its third row: the passport)
            const games::Menu &m = *s.g->menu();
            if (strncmp(m.title, "Passport", 8) != 0) {
                continue;
            }
            ++cards, rows += k;
            const char *c = card_cut(m);
            cut += c != nullptr;
            if (c && !first[0]) {
                snprintf(first, sizeof(first), ", the first \"%s\"", c);
            }
            for (int t = 0; t < 4 && s.g->menu()->open; ++t) {
                s.step(shut);
            }
        }
    }
    printf("    %d passports, %d stamps (Land 1 to 201, each weather, the family's and the driver's own, gold or not): %d cut%s\n", cards, rows, cut, first);
    check(cards == 2 * ((ns + 4) / 5) && rows == 2 * ns && cut == 0, "the passport's rows are whole: every land, its weather, the driver's own, gold or not");
#else
    printf("    (the app's font is not beside the engine: the words not measured)\n");
#endif
}

// The land's card closes back to where it came from: up at Frost Pass's top, to the drive; opened again from the
// passport (the records', then this land's stamp), to the passport, its best times card on the way back to it (it
// closed the whole logbook).
void land_card_back()
{
    using namespace games::rb;
    Scene s;
    s.load();
    char way[400] = "";
    auto title = [&](Input in, const char *said) {  // (the card after a tap or a close, said after the way so far: "-" none)
        s.step(in);
        const size_t l = strlen(way);
        snprintf(way + l, sizeof(way) - l, "%s%s", said, s.g->menu()->open ? s.g->menu()->title : "-");
    };
    s.g->debug(60, 0);
    for (int t = 0; t < 600 && !(s.g->menu()->open && !strcmp(s.g->menu()->title, "Expedition complete")); ++t) {
        s.step();
    }
    Input shut, to;
    shut.choice = -2;
    snprintf(way, sizeof(way), "%s", s.g->menu()->open ? s.g->menu()->title : "-");
    title(shut, ", closed: ");
    s.g->debug(7, M_RECORDS);
    for (const int c : {
                2, 0, 2
            }) {  // (the passport, this land's stamp: its card; its trails' best times)
        to.choice = c;
        title(to, " > ");
    }
    for (int k = 0; k < 3; ++k) {
        title(shut, " < ");
    }
    printf("    at the top: %s\n", way);
    check(!strncmp(way, "Expedition complete, closed: - > Passport \xC2\xB7 1 land > Expedition complete > Best times", 86) &&
          strstr(way, "< Expedition complete < Passport \xC2\xB7 1 land < Records"),
          "the land's card closes back to the passport when opened from it, to the drive at the top");
}

// A clock for the game's frame timing, by the frame: a frame's drawing takes frame_us, however often it is read (its
// first two readings, the profile's and the drawing's own start, the frame's start; every other frame_us on). Read
// otherwise, the frames take no time and the check fails.
int64_t frame_at = 0, frame_us = 0;
int frame_reads = 0;
int64_t frame_clock()
{
    return ++frame_reads <= 2 ? frame_at : frame_at + frame_us;
}

// The far land's trees in outline are the first of its detail to go while frames run slow (they cost about what 30 m of
// its reach does, and went last): with the reach at its most, all of them within a second of slow frames (30 ms of
// drawing by the clock, just over the line while driving), the reach kept whole meanwhile; off then while the truck stays
// where it got slow, even as frames are quick again (10 ms: no coming and going), the reach still whole; back once it
// has moved on (a summit). Slow frames that go on without them (35 ms in the view): the reach steps back then, a second
// after the last of them went. A view's frames far over the line (45 ms on another summit, more than the outlines could
// give back): the reach steps back at once, as they go. Where the truck is set down while the reach waits on them (gone
// where it was, 300 m off), it doesn't wait on: frames still slow there, the reach steps back at once. And driving at
// 112 m, set down 300 m off, the first frame there slow as its land is made (200 ms) and the next 16 over the line (28
// ms): the driving reach rides that out whole while the outlines go, and keeps it after.
void outlines_go_first()
{
    auto g = games::make_ridgeback();
    g->reset(1, false);
    welcomed(*g);
    static uint16_t fb[games::W * games::H];
    auto outlines = [&]() {  // (a frame's, as debug op 30 says)
        g->step(DT, {});
        g->take_events();
        frame_at += 100000, frame_reads = 0;  // (a frame begun)
        g->render(fb);
        g->debug(30, 0);
        Hud h;
        g->hud(&h);
        int n = -1;
        sscanf(h.toast, "outlines %d", &n);
        return n;
    };
    auto far = [&]() {  // (the far land's reach, as the profile line says it)
        char line[1024];
        g->profile(line, sizeof(line));
        const char *f = strstr(line, " items; far ");
        return f ? atof(f + strlen(" items; far ")) : -1.0;
    };
    auto in = [&](int us, int frames) {  // (frames of us each: the most trees in outline drawn)
        frame_us = us;
        int most = 0;
        for (int i = 0; i < frames; ++i) {
            most = std::max(most, outlines());
        }
        return most;
    };
    // frames of us each until the outlines are gone (*gone: how many) and, if back, until the reach steps back
    auto slow = [&](int us, int *gone, int *back) {
        frame_us = us;
        double most = far();
        *gone = -1;
        for (int i = 0; i < 150 && (back ? *back < 0 : *gone < 0); ++i) {
            const int n = outlines();
            const double now = far();
            *gone = *gone < 0 && n == 0 ? i + 1 : *gone;
            if (back) {
                *back = now < most ? i + 1 : -1;
            }
            most = std::max(most, now);
        }
    };
    games::clock_us = frame_clock;
    g->debug(31, 112);
    int gone = -1, gone2 = -1, back = -1, gone3 = -1, back3 = -1, gone4 = -1, gone5 = -1, back5 = -1;
    const int quick = in(20000, 30);
    slow(30000, &gone, nullptr);
    const double held = far();
    const int again = in(10000, 90);
    const double kept = far();
    g->debug(1, 0);
    g->debug(31, 112);
    const int moved = in(20000, 90);
    const double grown = far();  // (on a summit: grown out into its view)
    slow(35000, &gone2, &back);  // (and slow frames that go on without them)
    g->debug(1, 1);  // (another summit: frames far over the line there)
    const int moved2 = in(20000, 90);
    const double grown2 = far();
    slow(45000, &gone3, &back3);
    g = games::make_ridgeback();  // (begun again: just slow at the start until they're gone, then set down 300 m off)
    g->reset(1, false);
    welcomed(*g);
    g->debug(31, 112);
    const int moved3 = in(20000, 30);
    slow(30000, &gone4, nullptr);
    g->debug(44, 0);
    slow(30000, &gone5, &back5);
    g = games::make_ridgeback();  // (begun again, driving at 112 m: set down 300 m off, its first frames slow)
    g->reset(1, false);
    welcomed(*g);
    g->debug(31, 112);
    const int moved4 = in(20000, 30);
    g->debug(44, 0);
    in(200000, 1);
    in(28000, 16);
    in(16000, 120);
    const double rode = far();
    games::clock_us = nullptr;
    printf("    reach 112 m, quick frames: %d trees in outline; slow: none after %d frames, the reach %.0f m; quick again there: %d at most, "
           "the reach %.0f m; moved on: %d (the reach %.0f m); slow on: none after %d frames, the reach back after %d\n",
           quick, gone, held, again, kept, moved, grown, gone2, back);
    printf("    far over on another summit (%d trees, the reach %.0f m): the reach back after %d frames, none left after %d; begun again, slow (%d "
           "trees): none after %d, then set down 300 m off: the reach back after %d\n", moved2, grown2, back3, gone3, moved3, gone4, back5);
    printf("    driving at 112 m (%d trees), set down 300 m off, its first frame 200 ms and 16 at 28 ms: the reach %.1f m after\n", moved4, rode);
    check(quick > 0 && gone > 0 && gone <= 30 && held == 112 && again == 0 && kept == 112 && moved > 0 && gone2 > 0 && back >= gone2 + 25 &&
          back <= gone2 + 40,
          "the far land's trees in outline go first while frames run slow, its reach whole meanwhile, and stay off there till the "
          "truck moves on");
    check(moved2 > 0 && back3 > 0 && back3 <= 15 && gone3 < 0 && moved3 > 0 && gone4 > 0 && back5 > 0 && back5 <= 5,
          "a view's frames far over the line: the far land's reach steps back at once, as its outlines go; and a place moved to doesn't "
          "wait on the outlines gone where the truck was");
    check(moved4 > 0 && rode == 112, "a set-down's slow first frames don't cost the driving reach: it waits while the outlines go, as ever");
}

// The settings card's note (rb_play.cpp's draw_settings: whose the settings are, and the AI key) whole in its two lines
// of the app's 13 px, 352 pixels wide, with each driver's name (Hawk's lost the note's last word).
void settings_note()
{
#if defined(APP_FONT) && defined(RB_SETTINGS_NOTE) && defined(RB_DRIVER_NAMES)
    static const char *const names[] = RB_DRIVER_NAMES;  // (the app's)
    constexpr int N = int(sizeof(names) / sizeof(names[0]));
    int whole = 0;
    for (const char *name : names) {
        char note[112];  // (the app's buffer)
        whole += snprintf(note, sizeof(note), RB_SETTINGS_NOTE, name) < int(sizeof(note)) && fits(0, 400 - 48, 2, note);
    }
    printf("    the settings card's note: whole for %d of the %d drivers\n", whole, N);
    check(N == 4 && whole == N, "the settings card's note is whole in its two lines with every driver's name");
#else
    printf("    (the app's font or its settings note is not beside the engine: the note not measured)\n");
#endif
}

// The settings card's Vibe Mode button: its words (as it is, tapped once, and dimmed in test mode) in one line of the
// app's 16 px between its rounded ends.
void vibe_button()
{
#if defined(APP_FONT) && defined(RB_VIBE_WORDS)
    static const char *const words[] = RB_VIBE_WORDS;  // (the app's)
    constexpr int N = int(sizeof(words) / sizeof(words[0])), INSIDE = RB_VIBE_W - RB_VIBE_H;
    int in = 0, widest = 0;
    for (const char *w : words) {
        in += fits(1, INSIDE, 1, w);
        widest = std::max(widest, text_width(1, w, w + strlen(w)));
    }
    printf("    the Vibe Mode button's words: %d of %d within its %d pixels between the rounded ends (the widest %d)\n", in, N, INSIDE, widest);
    check(N == 3 && in == N, "the Vibe Mode button's words, the test mode's too, fit between its rounded ends");
#else
    printf("    (the app's font or the Vibe Mode button's words are not beside the engine: not measured)\n");
#endif
}

// A driver's photo not kept, in the app's words: with each driver's name whole on the title's ribbon (with a full stop:
// two lines of 13 px, 356 pixels wide) and on the pause card (two of 360, as it is and as it leaves); on their photo
// card, whose title names them, in its one line of 360 under the camera.
void photo_lines()
{
#if defined(APP_FONT) && defined(RB_PHOTO_NOT_KEPT) && defined(RB_PHOTO_CARD_NOT_KEPT) && defined(RB_DRIVER_NAMES)
    static const char *const names[] = RB_DRIVER_NAMES, *const lines[] = RB_PHOTO_NOT_KEPT, *const card[] = RB_PHOTO_CARD_NOT_KEPT;
    int whole = 0, n = 0, in = 0;
    for (const char *name : names) {
        for (const char *line : lines) {
            char s[96], going[128];  // (the app's buffers)
            const int len = snprintf(s, sizeof(s), line, name);
            snprintf(going, sizeof(going), "%s. Going to the title screen...", s);
            const std::string stop = std::string(s) + ".";
            whole += len + 1 < int(sizeof(s)) && fits(0, 356, 2, stop.c_str()) && fits(0, 360, 2, s) && fits(0, 360, 2, going);
            ++n;
        }
    }
    for (const char *c : card) {
        in += fits(0, 360, 1, c);
    }
    printf("    a photo not kept: whole with the driver's name on the ribbon and the pause card in %d of %d (drivers by reasons), on the "
           "photo card in %d of 2\n",
           whole, n, in);
    check(n == 8 && whole == n && in == 2, "a driver's photo not kept is said whole: with their name on the ribbon and the pause card, in one line on "
          "their photo card");
#else
    printf("    (the app's font or its words for a photo not kept are not beside the engine: not measured)\n");
#endif
}

// The pause card's line for a write that didn't go through (a save, the trail board, a last expedition, a copy of the
// old save, the settings; the storage full, or an error), in the app's words: whole in its two lines of 13 px, 360
// pixels wide, as it is and as it leaves (with ". Going to the title screen...", in the app's buffer).
void unsaved_lines()
{
#if defined(APP_FONT) && defined(RB_UNSAVED_WORDS)
    static const char *const words[][2] = RB_UNSAVED_WORDS;
    constexpr int N = int(sizeof(words) / sizeof(words[0]));
    int whole = 0;
    for (const auto &kind : words) {
        for (const char *w : kind) {
            char going[128];  // (the app's buffer)
            const int len = snprintf(going, sizeof(going), "%s. Going to the title screen...", w);
            whole += len < int(sizeof(going)) && fits(0, 360, 2, w) && fits(0, 360, 2, going);
        }
    }
    printf("    a write that didn't go through: said whole on the pause card, as it is and as it leaves, in %d of %d (kinds by reasons)\n", whole,
           2 * N);
    check(N == 5 && whole == 2 * N, "the pause card says whole each write that didn't go through, the settings too, as it is and as it leaves");
#else
    printf("    (the app's font or its words for a write that didn't go through are not beside the engine: not measured)\n");
#endif
}

// main.c's ring, where the game's and the speaker's log lines wait for app_main to print them: lines of every length,
// put and taken out over many turns of a small ring (an odd size: each line and its two length bytes split over its end
// in every way), come out whole, byte for byte and in order; one there's no room for isn't kept, none of it, and is
// counted; a line longer than its buffer is cut, still ending its line.
void log_ring()
{
#ifdef APP_LOG_RING
    char buf[61];
    rb_log_ring_t r = {buf, sizeof(buf), 0, 0, 0};
    std::vector<std::string> waiting;  // (what the ring should hold, oldest first)
    unsigned seed = 12345, lost = 0;
    int put = 0, taken = 0, wrong = 0, splits = 0, len_splits = 0;
    auto next = [&seed](int n) {
        seed = seed * 1103515245u + 12345u;
        return int(seed >> 16) % n;
    };
    size_t used = 0;  // (the bytes the lines waiting take, their lengths with them)
    for (int i = 0; i < 20000; ++i) {
        if (next(3) > 0) {
            std::string line;
            const int n = 1 + next(40);
            for (int k = 0; k < n; ++k) {
                line += char('a' + (put + k) % 26);
            }
            const size_t end = (r.at + r.used) % r.cap;
            const bool room = used + 2 + line.size() <= r.cap;
            if (rb_log_ring_put(&r, line.data(), line.size()) != room) {
                ++wrong;
            }
            if (room) {
                waiting.push_back(line), used += 2 + line.size(), ++put;
                len_splits += end == r.cap - 1;
                splits += end + 2 < r.cap && end + 2 + line.size() > r.cap;
            } else {
                ++lost;
            }
        } else {
            char out[64];
            const size_t n = rb_log_ring_take(&r, out, sizeof(out));
            if (waiting.empty()) {
                wrong += n != 0;
                continue;
            }
            wrong += std::string(out, n) != waiting.front();
            used -= 2 + waiting.front().size();
            waiting.erase(waiting.begin());
            ++taken;
        }
    }
    wrong += r.used != used || r.lost != lost;
    const std::string longer = "a line longer than its buffer\n";
    char line[16], small[16];  // (as vsnprintf leaves them)
    const size_t cut = rb_log_line_len(line, snprintf(line, sizeof(line), "%s", longer.c_str()), sizeof(line));
    const size_t whole = rb_log_line_len(small, snprintf(small, sizeof(small), "%s", "short\n"), sizeof(small));
    const bool cut_ok = cut == sizeof(line) - 1 && !strcmp(line, "a line longer \n") && whole == 6 && !strcmp(small, "short\n");
    printf("    the log's ring (61 bytes): %d lines put and %d taken out whole, %u with no room counted, %d wrong; %d split over its "
           "end, %d with their length split; a line too long %s\n",
           put, taken, lost, wrong, splits, len_splits, cut_ok ? "cut to its buffer, ending its line" : "not cut as it should be");
    check(wrong == 0 && taken > 1000 && lost > 100 && splits > 100 && len_splits > 10 && cut_ok,
          "the log's waiting lines come out whole and in order, through the ring's end; one with no room is counted, a long one cut");
#else
    printf("    (main.c's ring for the log's lines is not beside the engine: not checked)\n");
#endif
}

// Places that look as their names say: The Snowcat, The Lost Bus and The Hay Wain each their own (all three were the
// same teal pickup), Old Windpump a windpump (a fire lookout), Ivy Bridge its own bridge (the desert's red arch), a
// lookout still a lookout; every look some name's. In the first land and 24 more (half of mixed places) each place's
// look is its name's, the looks a land's places have built for it and no others (built again, the first land holds
// what it held), the first land's in about 32 KB, any land's in 60 KB. Debug op 44 sets the truck down before each.
void named_looks()
{
    using games::rb::Scenery;
    using games::rb::site_look;
    using games::rb::site_name;
    auto named = [](const char *name) {  // a name's look (-1: no such name)
        for (int i = 0; i == 0 || site_name(i) != site_name(i - 1); ++i) {
            if (!strcmp(site_name(i), name)) {
                return site_look(i);
            }
        }
        return -1;
    };
    const int snowcat = named("The Snowcat"), bus = named("The Lost Bus"), wain = named("The Hay Wain"), windpump = named("Old Windpump"),
              ivy = named("Ivy Bridge"), lookout = named("Bear Hill Lookout");
    bool used[Scenery::NLOOKS] = {}, seen[Scenery::NLOOKS] = {};
    int names = 0, with_look = 0;
    for (int i = 0; i == 0 || site_name(i) != site_name(i - 1); ++i, ++names) {
        used[site_look(i)] = true;
        with_look += site_look(i) != 0 ? 1 : 0;
    }
    std::unique_ptr<games::rb::World> w(new games::rb::World);
    std::unique_ptr<Scenery> sc(new Scenery);
    int places = 0, own = 0, wrong = 0, first_own = 0;
    size_t first_bytes = 0, most = 0, least = 1 << 30, sum = 0;
    for (int k = -1; k < 24; ++k) {
        int lands = 0;
        const uint32_t seed = k < 0 ? games::rb::FIRST_LAND : later_land(k, &lands);
        w->build(seed, k < 0 ? 0 : land_rough(lands), k % 2 == 0);
        sc->build(*w);
        int here = 0;
        for (int s = 0; s < w->site_count(); ++s) {
            const int look = site_look(w->site(s).name);
            ++places, wrong += sc->look(s) == look ? 0 : 1;
            if (look != 0) {
                ++here, seen[look] = true;
            }
        }
        own += here;
        const size_t bytes = sc->look_bytes();
        if (k < 0) {
            first_own = here, first_bytes = bytes;
        }
        most = std::max(most, bytes), least = std::min(least, bytes), sum += bytes;
    }
    w->build(games::rb::FIRST_LAND, 0);
    sc->build(*w);
    const size_t again = sc->look_bytes();
    int unused = 0, unseen = 0;
    for (int k = 1; k < Scenery::NLOOKS; ++k) {
        unused += used[k] ? 0 : 1, unseen += seen[k] ? 0 : 1;
    }
    auto g = games::make_ridgeback();  // (a new game: its first region open)
    g->reset(1, false);
    welcomed(*g);
    int set = 0, near = 0, open = 0;
    for (int s = 0; s < w->site_count(); ++s) {
        if (sc->look(s) == 0 || w->site(s).region != 0) {
            continue;
        }
        const games::rb::Site &site = w->site(s);
        const bool tall = site.kind == games::rb::TOWER || site.kind == games::rb::ARCH || site.kind == games::rb::GIANT;
        if (g->debug(44, open++)) {
            const Where at = where(*g);
            const float d = sqrtf((at.x - site.p.x) * (at.x - site.p.x) + (at.z - site.p.z) * (at.z - site.p.z));
            ++set, near += fabsf(d - (tall ? 18.f : 10.f)) < 1.5f && fabsf(at.speed) < 0.3f && at.up > 0.9f ? 1 : 0;
        }
    }
    const bool past = g->debug(44, open);
    printf("    %d of %d names have a look of their own (%d looks, %d used by none): The Snowcat %d, The Lost Bus %d, The Hay Wain %d, "
           "Old Windpump %d, Ivy Bridge %d, Bear Hill Lookout %d; %d of %d places in 25 lands with their own (%d unlike their names', "
           "%d looks never met); the first land's %d in %zu B (again %zu B), any land's %zu-%zu B (%zu mean); op 44 set down before "
           "%d of the first region's %d (%d at rest out in front), none past them %s\n",
           with_look, names, Scenery::NLOOKS - 1, unused, snowcat, bus, wain, windpump, ivy, lookout, own, places, wrong, unseen, first_own, first_bytes,
           again, least, most, sum / 25, set, open, near, past ? "no" : "yes");
    check(snowcat > 0 && bus > 0 && wain > 0 && snowcat != bus && bus != wain && wain != snowcat && windpump > 0 && ivy > 0 && lookout == 0 &&
          unused == 0 && wrong == 0 && unseen == 0 && first_own >= 10 && first_bytes <= 36000 && again == first_bytes && most <= 60000 && open >= 2 &&
          set == open && near == open && !past,
          "named places look as their names say (a snowcat, a bus, a hay wain, a windpump, an ivy bridge), each land's looks built for it alone");
}

// ---- albums and the expedition's end

// The rarer animals: each one's call and its bolting heard on a small speaker (a fifth of each above 300 Hz; 100 m off
// at most a quarter as loud as near by). An elk met at dawn in the pines and not at noon, a lynx on the snow by night
// and not by day, a tortoise on the mesas in a shower and not when long dry, nor for the next driver after the last
// one's shower (the truck stopped, those about sent off every ten seconds so others come); each heard as the game says
// it (EV_CALL, Hud::call): one 40 m off its own call, one close by its bolting (an elk's hooves, a lynx's quick feet, a
// tortoise's hiss into its shell).
void rare_animals()
{
    using namespace games::rb;
    static games::Mixer m;
    static int16_t buf[48000 * 3];
    bool small = true;
    double far_ratio = 0;
    for (int c = games::CALL_ELK; c < games::CALL_COUNT; ++c) {
        double level[2] = {};
        for (int k = 0; k < 2; ++k) {
            m = games::Mixer{};
            m.init(18000);
            m.call(games::Call(c), k ? 46 : 256);
            m.mix(buf, 48000 * 3);
            level[k] = rms(buf, 48000 * 3);
            small = small && (k || (level[0] > 200 && above(buf, 48000 * 3) > 0.2));
        }
        far_ratio = std::max(far_ratio, level[1] / std::max(level[0], 1.0));
    }
    struct Meet {
        int region, hour, rain, kind, call, bolt, off_hour;
    };
    static const Meet MEETS[3] = {{PINE, 26, 0, ELK, games::CALL_ELK, games::CALL_HOOVES, 50}, {SNOW, 2, 0, LYNX, games::CALL_LYNX, games::CALL_PATTER, 50},
        {DESERT, 45, 1, TORTOISE, games::CALL_SHELL, games::CALL_HISS, 45}
    };
    auto about = [](Scene & s, int kind, int seconds) {  // (the seconds one of this kind is about, each one counted)
        int n = 0;
        for (int t = 0; t < 30 * seconds; ++t) {
            s.g->step(DT, {});
            s.g->take_events();
            if (t % 30 == 29) {
                s.g->debug(65, t % 300 == 299);  // (every tenth second: sent off)
                const Hud h = s.hud();
                int k = -1, at = 7, used = 0;
                while (sscanf(h.toast + at, " %d%n", &k, &used) == 1) {
                    n += k == kind, at += used;
                }
            }
        }
        return n;
    };
    int met[3][2] = {}, called[3] = {}, bolted[3] = {};
    bool set = true;
    for (int i = 0; i < 3; ++i) {
        const Meet &w = MEETS[i];
        for (int off = 0; off < 2; ++off) {  // (at its time, then not)
            Scene s;
            s.blob[AT_OPENED] = 4;
            if (!s.load() || !s.g->debug(64, w.region)) {
                set = false;
                continue;
            }
            s.g->debug(3, off ? w.off_hour : w.hour);
            s.g->debug(63, off ? 0 : w.rain);
            met[i][off] = about(s, w.kind, 100);
            if (!off) {  // (one 40 m off: its call; one close by: it bolts)
                s.g->debug(66, w.kind + 16 * 40);
                for (int t = 0; t < 60; ++t) {
                    s.g->step(DT, {});
                    called[i] += (s.g->take_events() & games::EV_CALL) && s.hud().call == w.call;
                }
                s.g->debug(66, w.kind + 16 * 3);
                for (int t = 0; t < 10; ++t) {
                    s.g->step(DT, {});
                    bolted[i] += (s.g->take_events() & games::EV_CALL) && s.hud().call == w.bolt;
                }
            }
        }
    }
    int left = -1;
    {
        // (the next driver on the same game, as the app has it: a shower over the mesas, the title, then their save, in
        // the mesas by day with no rain of their own: no tortoise, the last driver's shower not theirs)
        Scene s;
        s.blob[AT_OPENED] = 4;
        if (s.load() && s.g->debug(64, DESERT)) {
            s.g->debug(63, 1);
            s.step();
            s.g->reset(7, true);
            s.step();
            s.g->resume(9, s.blob, s.n);
            s.g->debug(64, DESERT);
            s.g->debug(3, 45);
            left = about(s, TORTOISE, 80);
        }
    }
    printf("    the rarer calls on a small speaker: %s; 100 m off at most %.2f of near\n", small ? "each" : "not all", far_ratio);
    printf("    met (seconds about in 100, at its time and not): an elk at dawn %d, at noon %d; a lynx by night %d, by day %d; a tortoise in a shower %d, "
           "dry %d (the next driver after a shower, in 80: %d); their calls heard %d, %d, %d; bolting %d, %d, %d\n",
           met[0][0], met[0][1], met[1][0], met[1][1], met[2][0], met[2][1], left, called[0], called[1], called[2], bolted[0], bolted[1], bolted[2]);
    check(small && far_ratio < 0.25 && set && met[0][0] > 0 && met[1][0] > 0 && met[2][0] > 0 && !met[0][1] && !met[1][1] && !met[2][1] && !left &&
          called[0] == 1 && called[1] == 1 && called[2] == 1 && bolted[0] == 1 && bolted[1] == 1 && bolted[2] == 1,
          "the rarer animals at their times and weather (an elk at dawn, a lynx by night, a tortoise after rain, not the last driver's), heard calling and bolting");
}

// An animal of the woods by a falls (a deer, a fox, a boar, an elk, and one bolting off on its hooves) heard over its
// roar at its fullest (within 14 m), the call as near as the game says (within 18 m): in the call's loudest 50 ms its
// own at least a quarter of the roar's level, the two together never clipped. (A small one's patter is lost in it, as
// it would be; the mesas' and the snow's animals have no falls.)
void calls_over_falls()
{
    static games::Mixer bed, both;
    static int16_t a[48000 * 3], b[48000 * 3];
    games::AudioState st;
    st.bed = true, st.wind = 0.4f, st.falls = 1;
    auto run = [&](games::Mixer & m, int16_t *out, int n) {
        for (int at = 0; at < n; at += 256) {
            m.set(st);
            m.mix(out + at, std::min(256, n - at));
        }
    };
    static const games::Call WOODS[5] = {games::CALL_DEER, games::CALL_FOX, games::CALL_BOAR, games::CALL_ELK, games::CALL_HOOVES};
    double least = 1e9;
    int loudest = 0;
    for (games::Call c : WOODS) {
        bed = games::Mixer{}, both = games::Mixer{};
        bed.init(18000), both.init(18000);
        run(bed, a, 48000);  // (the roar settled, the same in both)
        run(both, b, 48000);
        both.call(c, 252);  // (the board's loudest: 7 of its levels, 36 each)
        run(bed, a, 48000 * 3);
        run(both, b, 48000 * 3);
        double own = 0, roar = 1;
        for (int w = 0; w + 2400 <= 48000 * 3; w += 2400) {
            double e = 0, r = 0;
            for (int i = w; i < w + 2400; ++i) {
                e += double(b[i] - a[i]) * (b[i] - a[i]), r += double(a[i]) * a[i];
            }
            if (e > own * own * 2400) {
                own = sqrt(e / 2400), roar = sqrt(r / 2400);
            }
        }
        least = std::min(least, own / roar);
        for (int i = 0; i < 48000 * 3; ++i) {
            loudest = std::max(loudest, abs(int(b[i])));
        }
    }
    printf("    by a falls at its loudest, the woods' calls at their nearest: each at least %.2f of the roar's level; the loudest sample %d\n", least,
           loudest);
    check(least > 0.25 && loudest < 32767, "an animal's call is heard over a falls' roar, the two together not clipped");
}

// The message said in the next steps (as the HUD shows each, after those before it) that begins with these words, if
// one does (else the last said).
Hud said_next(games::Game &g, const char *words, int steps = 30 * 15)
{
    Hud h, said;
    g.hud(&h);
    uint32_t seq = h.toast_seq;
    for (int t = 0; t < steps; ++t) {
        g.hud(&h);
        if (h.toast_seq != seq || t == 0) {
            seq = h.toast_seq, said = h;
            if (!strncmp(h.toast, words, strlen(words))) {
                return h;
            }
        }
        g.step(DT, {});
        g.take_events();
    }
    return said;
}

// The album kept: a rarer animal photographed goes in it (said new), and a new land keeps it (its own logbook afresh:
// that kind's photo pays there again, not new to the album); the save keeps it, in a record (the fields an older build
// reads hold the land's first seven kinds); a save without the record (an older build's) gives the land's own. The
// album card tells this land's photos (what its % and gold count) from another's, and the photo's message counts them.
void album_kept()
{
    using namespace games::rb;
    constexpr int AT_PHOTOS = SAVE_GEN - 10;  // (the land's kinds photographed, a byte: just before the pin)
    Scene s;
    s.blob[AT_OPENED] = 4;
    Input act, pick;
    act.action = true, pick.choice = 0;
    auto photo = [&]() {  // (a tortoise 20 m ahead on the mesas by day, the view settled behind the truck; a tap)
        s.g->debug(64, DESERT);
        s.g->debug(3, 45);
        s.g->debug(66, TORTOISE + 16 * 20);
        for (int t = 0; t < 30; ++t) {
            s.step();
        }
        s.step(act);
    };
    auto album = [](games::Game & g) {  // (the records card's album row: "1 of 10")
        g.debug(7, M_RECORDS);
        const int n = atoi(g.menu()->note[1]);
        Input shut;
        shut.choice = -2;
        g.step(DT, shut);
        g.step(DT, shut);
        g.take_events();
        return n;
    };
    auto tortoise = [](games::Game & g, char *out) {  // (the album card's tortoise: its row's last word, "photo" or "here")
        g.debug(7, M_ALBUM);
        const char *n = g.menu()->note[TORTOISE / 2], *w = strrchr(n, ' ');
        snprintf(out, 20, "%s", w ? w + 1 : n);
        Input shut;
        shut.choice = -2;
        g.step(DT, shut);
        g.step(DT, shut);
        g.take_events();
    };
    const bool loaded = s.load();
    photo();
    const Hud first = said_next(*s.g, "A photo of");
    const int one = album(*s.g);
    s.g->debug(7, M_CONFIRM);  // a new land, the family's next (two taps)
    s.step(pick);
    s.step(pick);
    const int kept = album(*s.g);
    char elsewhere[20], here[20];
    tortoise(*s.g, elsewhere);
    photo();
    const Hud again = said_next(*s.g, "A photo of a desert tortoise!");  // (the first's message, put off by a card, may come again first)
    tortoise(*s.g, here);
    static uint8_t b[2048];
    const int n = s.save(b);
    int at = 0;
    const bool field = n > 0 && b[AT_PHOTOS] == 0 && save_record(b, n, TAG_ALBUM, &at);  // (the tortoise: the eighth kind on, none in the field)
    auto back = games::make_ridgeback();
    back->reset(2, false);
    const bool reloaded = back->load(b, n);
    const int after = album(*back);
    const int n2 = strip_record(b, n, TAG_ALBUM);
    auto old = games::make_ridgeback();
    old->reset(2, false);
    const bool old_loaded = old->load(b, n2);
    const int older = album(*old);
    printf("    \"%s\"; in the album %d, after a new land %d (its row: %s); there again: \"%s\" (%s); saved and loaded %d, without the record %d\n",
           first.toast, one, kept, elsewhere, again.toast, here, after, older);
#ifdef APP_FONT
    const bool whole = note_fits(first.toast) && note_fits(again.toast);
#else
    const bool whole = true;
#endif
    check(loaded && strstr(first.toast, "new in the album") && one == 1 && kept == 1 && !strcmp(elsewhere, "photo") &&
          !strncmp(again.toast, "A photo of a desert tortoise!", 29) && strstr(again.toast, "(1 of 10 here)") && !strcmp(here, "here") && field && reloaded &&
          after == 1 && old_loaded && older == 0 && whole,
          "the album kept from land to land and in the save (a rarer one in a record an older build skips), this land's photos told apart");
}

// The land's end: Frost Pass open is not it, nor a summit short of its own; its summit reached is. The card comes up
// after the view from the top (its days, km, tows, trails and stamp, its words whole), once; the passport (the
// records' third row) has its stamp, gold once everything is found (said). Saved and loaded: kept, and not shown again;
// a save without its records (an older build's) stamps it afresh. The card's next land takes two taps (the expedition
// ended: the app keeps it aside), the passport going on with it; a new driver's is empty.
void expedition_complete()
{
    using namespace games::rb;
    auto is_end = [](games::Game & g) {
        return g.menu() && g.menu()->open && !strcmp(g.menu()->title, "Expedition complete");
    };
    auto card_after = [&](games::Game & g, int steps) {  // (the step the card came up at, -1: none)
        for (int t = 0; t < steps; ++t) {
            g.step(DT, {});
            g.take_events();
            if (is_end(g)) {
                return t;
            }
        }
        return -1;
    };
    auto passport = [](games::Game & g, games::Menu * out) {  // (the records card's third row, then shut: back up to none)
        g.debug(7, M_RECORDS);
        Input pick, shut;
        pick.choice = 2, shut.choice = -2;
        g.step(DT, pick);
        *out = *g.menu();
        for (int k = 0; k < 6 && g.menu()->open; ++k) {
            g.step(DT, shut);
        }
        g.take_events();
    };
    Scene s;
    poke<float>(s.blob, AT_DISTANCE, 52300);  // (the land's counts: 52.3 km driven, three tows)
    poke<uint16_t>(s.blob, AT_TOWS, 3);
    const bool loaded = s.load();
    s.g->debug(60, 1);  // (the passes open, the truck where it was)
    const int early = card_after(*s.g, 90);
    s.g->debug(1, 0);  // (a summit, not Frost Pass's)
    const int other = card_after(*s.g, 300);
    s.g->debug(60, 0);
    const int at = card_after(*s.g, 600);
    const games::Menu end = *s.g->menu();
    bool whole = true;
    Input shut;
    shut.choice = -2;
    s.step(shut);
    const int again = card_after(*s.g, 120);
    games::Menu pass;
    passport(*s.g, &pass);
    s.g->debug(61, 0);  // (everything found)
    const Hud gold = said_next(*s.g, "Everything in the land found");
    games::Menu pass_gold;
    passport(*s.g, &pass_gold);
    {
        // the best times card (from the card, again by the passport's row): runs on the board, one another driver's
        // (the longest name, the longest time) and one of this driver's
        std::unique_ptr<World> w(new World);
        w->build(FIRST_LAND, 0);
        static uint8_t blob[8192];
        const uint32_t tag = 0x31544252;
        int bn = 4;
        memcpy(blob, &tag, 4);
        bn += board_run(blob + bn, FIRST_LAND, 1, 0, w->challenge(0), 0, 1, 65000);
        bn += board_run(blob + bn, FIRST_LAND, 2, 1, w->challenge(1), 0, 0, 1234);
        const char *const names[4] = {"Fox", "Abcdefghijk", "Bear", "Elk"};
        games::ridgeback_board_set(*s.g, blob, bn, 0, names);
    }
    s.g->debug(7, M_RECORDS);
    Input to;
    for (const int c : {
                2, 0, 2
            }) {  // (the passport, this land's stamp: its card; its trails)
        to.choice = c;
        s.step(to);
    }
    const games::Menu times = *s.g->menu();
    for (int k = 0; k < 8 && s.g->menu()->open; ++k) {
        s.step(shut);
    }
    static uint8_t b[2048];
    const int n = s.save(b);
    int at_end = 0, at_pass = 0;
    const bool records = save_record(b, n, TAG_LAND_END, &at_end) && save_record(b, n, TAG_PASSPORT, &at_pass);
    const int bytes = 3 + (b[at_end + 1] | b[at_end + 2] << 8) + 3 + (b[at_pass + 1] | b[at_pass + 2] << 8);
    auto back = games::make_ridgeback();
    back->reset(2, false);
    const bool reloaded = back->load(b, n);
    const int shown_again = card_after(*back, 120);
    games::Menu pass_back;
    passport(*back, &pass_back);
    // the next land, from the card again (the passport's row for this land): two taps
    back->debug(7, M_RECORDS);
    Input pick;
    pick.choice = 2;
    back->step(DT, pick);
    pick.choice = 0;
    back->step(DT, pick);
    const bool reopened = is_end(*back);
    pick.choice = 4;
    back->step(DT, pick);
    Hud tap;
    back->hud(&tap);
    const bool waits = is_end(*back) && !strcmp(back->menu()->note[4], "Tap again") && !games::ridgeback_ended(*back);
    back->step(DT, pick);
    back->take_events();
    const bool ended = games::ridgeback_ended(*back) && !back->menu()->open;
    games::Menu pass_next;
    passport(*back, &pass_next);
    back->debug(60, 0);  // (the next land crossed at once: its own counts, from nought)
    const int next_at = card_after(*back, 600);
    const games::Menu end2 = *back->menu();
    games::Menu pass2;
    passport(*back, &pass2);
    // an older build's save: no records, the land crossed (its stamp afresh, the expedition's counts)
    const int n2 = strip_record(b, strip_record(b, n, TAG_PASSPORT), TAG_LAND_END);
    auto old = games::make_ridgeback();
    old->reset(2, false);
    const bool old_loaded = old->load(b, n2);
    const int old_card = card_after(*old, 120);
    // a new driver
    auto fresh = games::make_ridgeback();
    fresh->reset(3, false);
    games::Menu pass_fresh;
    passport(*fresh, &pass_fresh);
    printf("    a summit short of it: card %d; Frost Pass's: up after %.1f s: \"%s\" (%s, %s; %s, %s; %s, %s; %s, %s), whole %d; again %d\n", other,
           double(at) / 30, end.title, end.row[0], end.note[0], end.row[1], end.note[1], end.row[2], end.note[2], end.row[3], end.note[3], whole, again);
    printf("    the passport: \"%s\" (%s, %s, %s); everything found: \"%s\", %s; saved (%d bytes of records) and loaded: %s, card %d; next land: "
           "%d %d %d, \"%s\" (%s); without the records: card %d; a new driver's: \"%s\"\n",
           pass.title, pass.row[0], pass.note[0], pass.sub[0], gold.toast, pass_gold.note[0], bytes, pass_back.note[0], shown_again, reopened, waits, ended,
           pass_next.title, pass_next.enabled[0] ? "this land's" : "a land before", old_card, pass_fresh.title);
#ifdef APP_FONT
    whole = whole && !card_cut(end) && !card_cut(end2) && !card_cut(times) && !card_cut(pass_gold) && !card_cut(pass2) && note_fits(gold.toast) &&
            note_fits(tap.toast) && !strncmp(tap.toast, "Tap again", 9);
#endif
    printf("    the best times: \"%s\": %s, %s (%s); %s, %s (%s)\n", times.title, times.row[0], times.note[0], times.sub[0], times.row[1], times.note[1],
           times.sub[1]);
    printf("    the next land crossed: card %d (%s, %s; %s, %s); the passport: \"%s\" (%s; %s)\n", next_at, end2.row[0], end2.note[0], end2.row[1], end2.note[1],
           pass2.title, pass2.row[0], pass2.row[1]);
    check(loaded && early < 0 && other < 0 && at > 0 && !strncmp(times.title, "Best times", 10) && !strcmp(times.note[0], "-") &&
          !strcmp(times.sub[0], "Abcdefghijk leads: 108:20.0") && !strcmp(times.note[1], "2:03.4") && !strcmp(times.sub[1], "The family's best") && !strcmp(end.row[1], "Tows called") && !strcmp(end.note[0], "52.3 km") && !strcmp(end.note[1], "3") &&
          !strcmp(end.row[3], "Stamped") && next_at > 0 && !strcmp(end2.note[0], "0.0 km") && !strcmp(end2.note[1], "0") &&
          !strcmp(pass2.title, "Passport \xC2\xB7 2 lands") && !strcmp(pass2.row[0], "Land 2") && !strcmp(pass2.row[1], "The first land") &&
          whole && again < 0 && !strcmp(pass.title, "Passport \xC2\xB7 1 land") && !strcmp(pass.row[0], "The first land") && !strcmp(pass.note[0], "stamped") &&
          !strncmp(gold.toast, "Everything in the land found", 28) && !strcmp(pass_gold.note[0], "gold") && records && bytes < 100 && reloaded &&
          shown_again < 0 && !strcmp(pass_back.note[0], "gold") && reopened && waits && ended && !strcmp(pass_next.title, "Passport \xC2\xB7 1 land") &&
          !pass_next.enabled[0] && old_loaded && old_card >= 0 && !strcmp(pass_fresh.title, "Passport \xC2\xB7 0 lands"),
          "the land's end: Frost Pass's summit, its card once, its stamp in the passport (gold when all is found), kept; the next land in two taps");
}

// The land's numbers alike on every card: a land crossed 44.47 km in reads 44.5 km on its card, on its stamp in the
// passport, in the records and in the logbook (the stamp cut its km down to the tenth: the passport said 44.4), its
// days, tows and trails the stamp's on its card; driven on to 45.2 km, its card opened from the passport keeps them.
// And its trails row stays the way to the best times on every trail run by now: a third run since is said and listed;
// a land crossed with none run, two since, still has it (the row went by the stamp's none: the best times were out of
// reach, their row off).
void land_numbers_alike()
{
    using namespace games::rb;
    constexpr int AT_DAYS = 711;
    auto card = [](games::Game & g, int kind, int pick, games::Menu * out) {  // (a card, a row of it picked if any; then shut)
        g.debug(7, kind);
        Input in;
        if (pick >= 0) {
            in.choice = pick;
            g.step(DT, in);
        }
        *out = *g.menu();
        in.choice = -2;
        for (int k = 0; k < 6 && g.menu()->open; ++k) {
            g.step(DT, in);
        }
        g.take_events();
    };
    Scene s;
    poke<float>(s.blob, AT_DISTANCE, 44470);
    poke<uint32_t>(s.blob, AT_DAYS, 3);
    poke<uint16_t>(s.blob, AT_TOWS, 2);
    poke<uint16_t>(s.blob, AT_CH_DONE, 5);  // (two trails run)
    s.load();
    s.g->debug(60, 0);  // (the passes open, the truck at Frost Pass's summit)
    for (int t = 0; t < 600 && !(s.g->menu()->open && !strcmp(s.g->menu()->title, "Expedition complete")); ++t) {
        s.step();
    }
    const games::Menu end = *s.g->menu();
    Input shut;
    shut.choice = -2;
    for (int k = 0; k < 6 && s.g->menu()->open; ++k) {
        s.step(shut);
    }
    games::Menu pass, rec, log;
    card(*s.g, M_RECORDS, 2, &pass);
    card(*s.g, M_RECORDS, -1, &rec);
    card(*s.g, M_LOG, -1, &log);
    static uint8_t b[2048];
    const int n = s.save(b);
    poke<float>(b, AT_DISTANCE, 45200);  // (driven on)
    poke<uint16_t>(b, AT_CH_DONE, 7);    // (a third trail run since)
    auto on = games::make_ridgeback();
    on->reset(2, false);
    const bool loaded = on->load(b, n);
    on->debug(7, M_RECORDS);
    Input pick;
    for (const int c : {
                2, 0
            }) {  // (the passport, this land's stamp: its card)
        pick.choice = c;
        on->step(DT, pick);
    }
    const games::Menu end_on = *on->menu();
    pick.choice = 2;  // (its trails: their best times)
    on->step(DT, pick);
    const games::Menu times_on = *on->menu();
    for (int k = 0; k < 6 && on->menu()->open; ++k) {
        on->step(DT, shut);
    }
    // a land crossed with no trail run, two run since: its card from the passport still the way to their best times
    // (the only one), its count the stamp's
    Scene z;
    poke<float>(z.blob, AT_DISTANCE, 30000);
    const bool z_loaded = z.load();
    z.g->debug(60, 0);
    for (int t = 0; t < 600 && !(z.g->menu()->open && !strcmp(z.g->menu()->title, "Expedition complete")); ++t) {
        z.step();
    }
    const games::Menu end_none = *z.g->menu();
    for (int k = 0; k < 6 && z.g->menu()->open; ++k) {
        z.step(shut);
    }
    z.n = z.save(z.blob);
    poke<uint16_t>(z.blob, AT_CH_DONE, 5);
    const bool z_reloaded = z.load();
    z.g->debug(7, M_RECORDS);
    for (const int c : {
                2, 0
            }) {
        pick.choice = c;
        z.step(pick);
    }
    const games::Menu end_later = *z.g->menu();
    pick.choice = 2;
    z.step(pick);
    const games::Menu times_later = *z.g->menu();
    bool whole = true;
#ifdef APP_FONT
    whole = !card_cut(end_on) && !card_cut(end_later);
#endif
    games::Menu rec_on;
    card(*on, M_RECORDS, -1, &rec_on);
    printf("    the card: %s, %s; %s, %s; %s, %s; the passport: \"%s\"\n    the records: \"%s\"\n    the logbook: \"%s\"\n", end.row[0], end.note[0],
           end.row[1], end.note[1], end.row[2], end.note[2], pass.sub[0], rec.body, log.body);
    printf("    driven on, a trail more: the card: %s, %s; %s (%s, \"%s\": \"%s\"); the records: \"%.14s\"\n", end_on.row[0], end_on.note[0], end_on.note[2],
           end_on.enabled[2] ? "on" : "off", end_on.sub[2], times_on.title, rec_on.body);
    printf("    crossed with no trail run, two since: the card: %s (%s, \"%s\"); from the passport: %s (%s, \"%s\": \"%s\")\n", end_none.note[2],
           end_none.enabled[2] ? "on" : "off", end_none.sub[2], end_later.note[2], end_later.enabled[2] ? "on" : "off", end_later.sub[2], times_later.title);
    check(!strcmp(end.title, "Expedition complete") && !strcmp(end.note[0], "44.5 km") && !strcmp(end.row[0], "3 days on the road") && !strcmp(end.note[1], "2") &&
          !strncmp(end.note[2], "2 of ", 5) && !strcmp(pass.sub[0], "3 days, 44.5 km, 2 tows, 2 trails") && !strncmp(rec.body, "44.5 km driven", 14) &&
          strstr(rec.body, "2 tows") && strstr(log.body, "  44.5 km  ") && !strncmp(log.body, end.note[2], strlen(end.note[2])) && loaded &&
          !strcmp(end_on.title, "Expedition complete") && !strcmp(end_on.note[0], "44.5 km") && !strcmp(end_on.row[0], "3 days on the road") &&
          !strcmp(end_on.note[2], end.note[2]) && !strncmp(rec_on.body, "45.2 km driven", 14),
          "a land's days, km, tows and trails alike on its card, its stamp, the records and the logbook (km to the tenth), kept as stamped");
    check(end_on.enabled[2] && !strcmp(end_on.sub[2], "1 more since the top; your best times: tap") && !strcmp(times_on.title, "Best times \xC2\xB7 3 trails") &&
          z_loaded && !strcmp(end_none.title, "Expedition complete") && !strncmp(end_none.note[2], "0 of ", 5) && !end_none.enabled[2] &&
          !strcmp(end_none.sub[2], "None run in this land") && z_reloaded && !strcmp(end_later.title, "Expedition complete") &&
          !strcmp(end_later.note[2], end_none.note[2]) && end_later.enabled[2] && !strcmp(end_later.sub[2], "2 more since the top; your best times: tap") &&
          !strcmp(times_later.title, "Best times \xC2\xB7 2 trails") && whole,
          "a land's card keeps its stamp's trails and is the way to the best times on all run since (crossed with none: still there)");
}

// Postcards: every place found in the first land, the truck stopped 30 m off facing it at its moment (each kind's: dusk,
// dawn, night, the region's weather, fresh snow), is said ("stop facing it and tap up top": the action as the thumbs
// have it; a falls "stop at its foot") and a tap takes its postcard, once; at noon in clear weather none (the tap is the
// usual tap); a falls from behind its lip none, the way round to its foot said (its white water seen only from before
// it). In a storm a place's weather is the storm, by its name. The album's row counts them, the postcards card (its words whole) has
// each found place's moment and the taken ones; saved and loaded, kept; a new land's places none taken yet, the album's
// count kept; a save without the record (an older build's): none.
void postcards_taken()
{
    using namespace games::rb;
    Scene s;
    const bool loaded = s.load();
    Input tap;
    tap.action = true;
    auto closed = [](games::Game & g) {
        Input out;
        out.choice = -2;
        for (int k = 0; k < 8 && g.menu()->open; ++k) {
            g.step(DT, out);
        }
        g.take_events();
    };
    auto album = [&](games::Game & g, games::Menu * cards) {  // (the album's postcards row; its card's first page)
        g.debug(7, M_ALBUM);
        const int n = atoi(g.menu()->note[5]);
        Input pick;
        pick.choice = 5;
        g.step(DT, pick);
        *cards = *g.menu();
        closed(g);
        return n;
    };
    // (the messages said in the next steps, in turn, as the HUD shows them: whether one has these words; it, if so)
    auto told = [](games::Game & g, const char *words, int steps, char *out = nullptr) {
        Hud h;
        g.hud(&h);
        uint32_t seq = h.toast_seq;
        for (int t = 0; t < steps; ++t) {
            g.step(DT, {});
            g.take_events();
            g.hud(&h);
            if (h.toast_seq != seq) {
                seq = h.toast_seq;
                if (strstr(h.toast, words)) {
                    if (out) {
                        snprintf(out, sizeof(Hud{}.toast), "%s", h.toast);
                    }
                    return true;
                }
            }
        }
        return false;
    };
    auto count = [&](games::Game & g) {  // (the postcards taken in all, as the album says)
        games::Menu m;
        return album(g, &m);
    };
    // (taps, a second apart, till its postcard is said: the first may only end a view out over a drop, the camera turned
    // from the place; the card a tap opens shut)
    auto tapped = [&](char *got) {
        for (int k = 0; k < 3; ++k) {
            s.step(tap);
            closed(*s.g);
            if (told(*s.g, "A postcard: ", k < 2 ? 30 : 600, got)) {
                return true;
            }
        }
        return false;
    };
    static const char *const MOMENTS[] = {"at dawn", "at dusk", "by night", "in the rain", "in the blowing dust", "in falling snow", "in fresh snow"};
    int places = 0, taken = 0, hinted = 0, how = 0, again = -1, noon = -1, seen = 0, fits = 1, falls = 0, behind = 0, weather = -1;
    for (int i = 0; i < 48; ++i) {
        if (!s.g->debug(67, i)) {
            continue;
        }
        if (noon < 0) {  // (the first at noon first, the sky clear: nothing said, no postcard, the tap the usual tap)
            s.g->debug(67, i + 64);
            noon = told(*s.g, "for a postcard", 90);
            tapped(nullptr);
            noon += count(*s.g);
            s.g->debug(67, i);
        }
        const int had = count(*s.g);
        const bool fall = s.g->debug(67, i + 128);  // (a falls, from behind its lip: said, but no postcard; then before it)
        if (fall) {
            ++falls;
            const bool said = told(*s.g, ": go round to the river side and tap up top for a postcard", 600);
            tapped(nullptr);
            behind += said && count(*s.g) == had;
            s.g->debug(67, i);
        }
        ++places;
        char hint[sizeof(Hud{}.toast)] = "", got[sizeof(Hud{}.toast)] = "";
        hinted += told(*s.g, "and tap up top for a postcard", 600, hint);  // (said as it stands there)
        how += strstr(hint, fall ? ": stop at its foot and" : ": stop facing it and") != nullptr;
        if (!tapped(got)) {
            continue;
        }
        ++taken;
        for (int k = 0; k < 7; ++k) {
            seen |= (strstr(got, MOMENTS[k]) != nullptr) << k;
            weather = weather < 0 && k >= 3 && k <= 5 && strstr(got, MOMENTS[k]) ? i : weather;
        }
#ifdef APP_FONT
        fits = fits && note_fits(got) && note_fits(hint);
#endif
        if (again < 0) {  // (the same place again at its moment: once a land)
            const int had = count(*s.g);
            s.g->debug(67, i);
            tapped(nullptr);
            again = count(*s.g) - had;
        }
    }
    games::Menu cards;
    const int counted = album(*s.g, &cards);
    bool whole = true;
#ifdef APP_FONT
    whole = !card_cut(cards);
#endif
    // (a place of the weather's, afresh, a storm breaking over it: its postcard in the storm, by its name)
    char stormy[sizeof(Hud{}.toast)] = "";
    Scene w;
    if (weather >= 0 && w.load() && w.g->debug(67, weather) && w.g->debug(41, 1)) {
        for (int t = 0; t < 45; ++t) {
            w.step();
        }
        for (int k = 0; k < 3 && !stormy[0]; ++k) {  // (as tapped(): a tap a second, the card a tap opens shut)
            w.step(tap);
            closed(*w.g);
            told(*w.g, "A postcard: ", k < 2 ? 30 : 600, stormy);
        }
    }
    static const char *const STORMS[] = {" in the thunderstorm! ", " in the gale! ", " in the sandstorm! ", " in the blizzard! "};
    bool storm_named = false;
    for (const char *k : STORMS) {
        storm_named = storm_named || strstr(stormy, k);
    }
#ifdef APP_FONT
    fits = fits && note_fits(stormy);
#endif
    static uint8_t b[2048];
    const int n = s.save(b);
    auto back = games::make_ridgeback();
    back->reset(2, false);
    const bool reloaded = back->load(b, n);
    games::Menu cards_back;
    const int kept = album(*back, &cards_back);
    back->debug(7, M_CONFIRM);  // (a new land: two taps)
    Input pick;
    pick.choice = 0;
    back->step(DT, pick);
    back->step(DT, pick);
    back->take_events();
    games::Menu cards_next;
    const int next = album(*back, &cards_next);
    const int n2 = strip_record(b, n, TAG_POSTCARDS);
    auto old = games::make_ridgeback();
    old->reset(2, false);
    const bool old_loaded = old->load(b, n2);
    games::Menu cards_old;
    const int older = album(*old, &cards_old);
    printf("    %d places, %d said at their moment (%d saying how), %d postcards (", places, hinted, how, taken);
    for (int k = 0; k < 7; ++k) {
        printf("%s%s", seen >> k & 1 ? MOMENTS[k] : "-", k < 6 ? ", " : ")");
    }
    printf("; %d falls, %d said from behind, none taken; again %d, at noon %d; in a storm \"%s\"\n", falls, behind, again, noon, stormy);
    printf("    the album %d, \"%s\" (%s, %s), whole %d; loaded %d \"%s\"; a new land %d \"%s\"; without the record %d\n", counted, cards.title,
           cards.row[0], cards.sub[0], whole, kept, cards_back.title, next, cards_next.title, older);
    check(loaded && places > 20 && taken == places && hinted == places && how == places && seen == 127 && falls > 0 && behind == falls && again == 0 &&
          noon == 0 && storm_named && counted == places && whole && fits && reloaded && kept == places && strstr(cards_back.title, "Postcards") &&
          next == places && strstr(cards_next.title, "\xC2\xB7 0 of") && old_loaded && older == 0,
          "postcards: each place found at its moment (dusk, dawn, night, its weather, fresh snow; a falls from before it; a storm by its name), once a "
          "land, in the album; kept, a new land's afresh");
}

// A falls' postcard from where its trail ends, in the family's next three lands: about half the falls' trails end behind
// them (a falls faces its river, its trail the way World::build lays it). Stopped there behind one, the way round to its
// foot is said ("go round to the river side") and a tap takes none; stopped there before one, its foot is said and a tap
// takes it; any not taken, from before it (op 67's spot) a tap does. Each message whole on the app's note.
void falls_trail_ends()
{
    using namespace games::rb;
    auto g = games::make_ridgeback();
    g->reset(1, false);
    welcomed(*g);
    Input tap, pick;
    tap.action = true;
    pick.choice = 0;
    auto closed = [&]() {
        Input out;
        out.choice = -2;
        for (int k = 0; k < 8 && g->menu()->open; ++k) {
            g->step(DT, out);
        }
        g->take_events();
    };
    auto quiet = [&]() {  // (the messages said meanwhile all shown: none new for four seconds)
        Hud h;
        g->hud(&h);
        uint32_t seq = h.toast_seq;
        for (int t = 0, still = 0; t < 1800 && still < 120; ++t, ++still) {
            g->step(DT, {});
            g->take_events();
            g->hud(&h);
            still = h.toast_seq != seq ? 0 : still;
            seq = h.toast_seq;
        }
    };
    // (this falls' postcard message said in the next steps, any other passed over: its words; who, its name and moment
    // as said before, or any falls' when empty)
    auto told = [&](char *out, const char *who) {
        Hud h;
        g->hud(&h);
        uint32_t seq = h.toast_seq;
        for (int t = 0; t < 600; ++t) {
            g->step(DT, {});
            g->take_events();
            g->hud(&h);
            if (h.toast_seq != seq) {
                seq = h.toast_seq;
                const char *colon = strchr(h.toast, ':');
                if (colon && strstr(h.toast, " for a postcard") &&
                        (strstr(h.toast, ": stop at its foot and") || strstr(h.toast, ": go round to the river side and")) &&
                        (!*who || (colon - h.toast == (long)strlen(who) && strncmp(h.toast, who, strlen(who)) == 0))) {
                    snprintf(out, sizeof(Hud{}.toast), "%s", h.toast);
                    return;
                }
            }
        }
    };
    auto cards = [&]() {  // (the postcards taken in all, as the album's row counts them)
        g->debug(7, M_ALBUM);
        const int n = atoi(g->menu()->note[5]);
        closed();
        return n;
    };
    auto tapped = [&]() {  // (taps a second apart, as postcards_taken's: whether a postcard was taken)
        const int had = cards();
        for (int k = 0; k < 3; ++k) {
            g->step(DT, tap);
            closed();
            for (int t = 0; t < 30; ++t) {
                g->step(DT, {});
                g->take_events();
            }
            if (cards() > had) {
                return true;
            }
        }
        return false;
    };
    int falls = 0, behind = 0, none = 0, before = 0, there = 0, taken = 0, fits = 1;
    for (int land = 1; land <= 3; ++land) {
        g->debug(7, M_CONFIRM);  // (the family's next land: two taps)
        g->step(DT, pick);
        g->step(DT, pick);
        g->take_events();
        closed();
        for (int s = 0; s < 64; ++s) {
            if (!g->debug(67, s + 128)) {  // (a falls, found, its moment come: none other has a behind)
                continue;
            }
            ++falls;
            char who[sizeof(Hud{}.toast)] = "", end[sizeof(Hud{}.toast)] = "";
            told(who, "");  // (from behind its lip, said: its name and moment)
            if (char *colon = strchr(who, ':')) {
                *colon = 0;
            }
            quiet();
            g->debug(68, s);  // (where its trail ends, facing it)
            told(end, who);
            bool took = false;
            if (strstr(end, ": go round to the river side and")) {
                ++behind;
                took = tapped();
                none += !took;
            } else if (strstr(end, ": stop at its foot and")) {
                ++before;
                took = tapped();
                there += took;
            }
#ifdef APP_FONT
            fits = fits && note_fits(end);
#endif
            if (!took) {
                g->debug(67, s);
                took = tapped();
            }
            taken += took;
        }
    }
    printf("    the family's lands 1-3: %d falls; at the trail's end behind %d (the way round said, a tap took none %d), before %d (its foot said, "
           "a tap took it %d); taken in the end %d\n",
           falls, behind, none, before, there, taken);
    check(falls > 0 && behind > 0 && before > 0 && none == behind && before + behind == falls && there == before && taken == falls && fits,
          "a falls' postcard where its trail ends: behind it the way round to its foot said, a tap none; before it, a tap takes it");
}

// A wreck's postcard once it is hauled away. Its card not taken, it leaves the land's set: nothing said there at its
// moment, a tap takes none, the postcards card counts one fewer and lists it as hauled away. Taken before, it stays in
// the set, taken. (The same wreck not hauled away: said, and taken.)
void wreck_hauled_card()
{
    using namespace games::rb;
    std::unique_ptr<World> w(new World);
    w->build(FIRST_LAND, 0, false);
    int wreck = -1, all = 0;
    for (int i = 0; i < w->site_count(); ++i) {
        all += w->site(i).kind != CAMP;
        wreck = wreck < 0 && w->site(i).kind == WRECK ? i : wreck;
    }
    constexpr int AT_SALVAGED = SAVE_GEN + 3;  // (the wrecks hauled away, by place: after the land's make and count)
    Input tap;
    tap.action = true;
    auto closed = [](games::Game & g) {
        Input out;
        out.choice = -2;
        for (int k = 0; k < 8 && g.menu()->open; ++k) {
            g.step(DT, out);
        }
        g.take_events();
    };
    auto told = [](games::Game & g, const char *words, int steps) {  // (a message with these words said in the next steps)
        Hud h;
        g.hud(&h);
        uint32_t seq = h.toast_seq;
        for (int t = 0; t < steps; ++t) {
            g.step(DT, {});
            g.take_events();
            g.hud(&h);
            if (h.toast_seq != seq) {
                seq = h.toast_seq;
                if (strstr(h.toast, words)) {
                    return true;
                }
            }
        }
        return false;
    };
    auto visit = [&](games::Game & g, bool * said) { // (stopped facing it at its moment: said; taps a second apart, taken)
        g.debug(67, wreck);
        *said = told(g, " for a postcard", 600);
        for (int k = 0; k < 3; ++k) {
            g.step(DT, tap);
            closed(g);
            if (told(g, "A postcard: ", k < 2 ? 30 : 600)) {
                return true;
            }
        }
        return false;
    };
    struct Card {
        char title[32], sub[48], note[20];
        bool whole;
    };
    auto card = [&](games::Game & g) {  // (the postcards card's title, and the wreck's row on its first page; its words whole)
        g.debug(7, M_POSTCARDS);
        Card c{};
        snprintf(c.title, sizeof(c.title), "%s", g.menu()->title);
#ifdef APP_FONT
        c.whole = !card_cut(*g.menu());
#else
        c.whole = true;
#endif
        for (int r = 0; r < 5; ++r) {
            if (!strcmp(g.menu()->row[r], site_name(w->site(wreck).name))) {
                snprintf(c.sub, sizeof(c.sub), "%s", g.menu()->sub[r]);
                snprintf(c.note, sizeof(c.note), "%s", g.menu()->note[r]);
            }
        }
        closed(g);
        return c;
    };
    bool said = false, said_hauled = true;
    Scene a;
    const bool loaded = a.load();
    const bool took = visit(*a.g, &said);
    const Card before = card(*a.g);
    static uint8_t b[2048];
    const int n = a.save(b);
    poke<uint64_t>(b, AT_SALVAGED, uint64_t(1) << wreck);  // (taken, then hauled away)
    auto g = games::make_ridgeback();
    g->reset(2, false);
    const bool reloaded = g->load(b, n);
    const Card kept = card(*g);
    Scene c;
    poke<uint64_t>(c.blob, AT_SALVAGED, uint64_t(1) << wreck);  // (hauled away before)
    const bool loaded2 = c.load();
    const bool took_hauled = visit(*c.g, &said_hauled);
    const Card gone = card(*c.g);
    char one[32], none[32];
    snprintf(one, sizeof(one), "Postcards \xC2\xB7 1 of %d", all);
    snprintf(none, sizeof(none), "Postcards \xC2\xB7 0 of %d", all - 1);
    printf("    the first land's first wreck: said %d, taken %d, \"%s\"; then hauled away: \"%s\" (%s, %s); hauled away first: said %d, taken %d, \"%s\" "
           "(%s, \"%s\")\n",
           said, took, before.title, kept.title, kept.sub, kept.note, said_hauled, took_hauled, gone.title, gone.sub, gone.note);
    check(wreck >= 0 && loaded && said && took && !strcmp(before.title, one) && reloaded && !strcmp(kept.title, one) && !strcmp(kept.note, "taken") &&
          loaded2 && !said_hauled && !took_hauled && !strcmp(gone.title, none) && !strncmp(gone.sub, "Hauled away", 11) && !gone.note[0] && gone.whole &&
          kept.whole,
          "a wreck hauled away untaken leaves the land's postcards (none said or taken there, counted one fewer); taken before, it stays");
}

// An animal counts as in sight only as the frame draws it: a deer 34 m ahead of the truck on open desert (the camera
// behind it, past the depth animals are drawn to) is not photographed by a tap, one 20 m ahead in the pines is; a
// tortoise 4 m ahead, hidden by the truck's own bonnet and cab, is neither seen (no pay) nor photographed. And one
// photographed is drawn whole: a lynx, a fox or a hare 15 m ahead of the Ox fitted out (its rack loaded) in the pines
// changes about as much of the frame as one 14 m ahead (the far half of the 4 m cell it stood on, drawn after it, hid
// its legs and body: a lynx 14 px of 39, a fox 4 of 29, a hare 1 of 10, each told of and photographed). Nor is one
// behind the truck photographed through a slit in it narrower than a pixel: a hare 13 m ahead of the Bison in the
// desert, its middle's line between the roof and the rack over it (5 cm apart), changes no pixel (it was photographed);
// 18 m ahead, over the rack, it shows and is.
void animals_as_drawn()
{
    using namespace games::rb;
    Input tap;
    tap.action = true;
    auto here = [](games::Game & g) {  // (this land's kinds photographed, as the records card says)
        g.debug(7, M_RECORDS);
        const int n = atoi(g.menu()->sub[1]);
        Input shut;
        shut.choice = -2;
        g.step(DT, shut);
        g.step(DT, shut);
        g.take_events();
        return n;
    };
    auto seen_it = [](games::Game & g, int kind) {  // (the album card's row: its word for this kind, "-" not seen)
        g.debug(7, M_ALBUM);
        const char *n = g.menu()->note[kind / 2], *dot = strstr(n, " \xC2\xB7 ");
        const bool seen = (kind & 1) ? dot && strcmp(dot + 4, "-") : strncmp(n, "- ", 2);
        Input shut;
        shut.choice = -2;
        g.step(DT, shut);
        g.step(DT, shut);
        g.take_events();
        return seen;
    };
    auto meet = [&](int kind, int region, int metres, bool * seen) {  // (stopped by day, one of a kind ahead: photographed?)
        Scene s;
        s.load();
        s.g->debug(64, region);
        s.g->debug(3, 45);
        s.g->debug(66, kind + 16 * metres);
        for (int t = 0; t < 30; ++t) {
            s.step();
        }
        *seen = seen_it(*s.g, kind);
        const int had = here(*s.g);
        s.step(tap);
        for (int t = 0; t < 30; ++t) {
            s.step();
        }
        return here(*s.g) > had;
    };
    bool seen_far = false, seen_near = false, seen_hidden = true;
    const bool far = meet(DEER, DESERT, 34, &seen_far), near = meet(DEER, PINE, 20, &seen_near), hidden = meet(TORTOISE, DESERT, 4, &seen_hidden);
    printf("    a deer 34 m ahead: seen %d, photographed %d; 20 m ahead: seen %d, photographed %d; a tortoise 4 m ahead, behind the bonnet: seen %d, "
           "photographed %d\n",
           seen_far, far, seen_near, near, seen_hidden, hidden);
    check(!far && near && seen_near && !seen_hidden && !hidden,
          "an animal in sight only as it is drawn: none past the depth animals are drawn to, nor behind the truck's own body");
    Input shut;
    shut.choice = -2;
    Scene ox;  // (the Ox, its engine, tyres, suspension and lockers two tiers up, a rack and its load bought)
    ox.load();
    ox.g->debug(20, 4 + 8 * 2);
    ox.g->debug(26, 5000);
    ox.g->debug(7, M_GARAGE2);
    Input rack;
    rack.choice = 4;
    ox.step(rack);
    for (int t = 0; t < 300 && (ox.hud().quiet || ox.g->menu()->open); ++t) {  // (the rack shown on the truck, then the garage: closed)
        ox.step(shut);
    }
    ox.n = ox.save(ox.blob);
    static uint16_t with[games::W * games::H], again[games::W * games::H], none[games::W * games::H];
    // (stopped at noon in a region, one ahead: photographed? the pixels it changes)
    auto drawn = [&](Scene & sc, int region, int kind, int metres, bool * photo) {
        sc.load();
        sc.g->debug(64, region);
        sc.g->debug(3, 50);
        sc.g->debug(63, 0);
        sc.g->debug(66, kind + 16 * metres);
        for (int t = 0; t < 30; ++t) {
            sc.step();
        }
        const int had = here(*sc.g);
        sc.step(tap);
        for (int t = 0; t < 160; ++t) {  // (the viewfinder's corners gone, the needle solid again: only the animal changes the frame)
            sc.step();
        }
        *photo = here(*sc.g) > had;
        for (int k = 0; k < 20 && (k < 2 || memcmp(again, with, sizeof(with))); ++k) {  // (drawn till the frame stands still)
            memcpy(again, with, sizeof(with));
            sc.g->render(with);
        }
        sc.g->debug(65, 1);
        sc.g->render(none);
        int n = 0;
        for (int i = 0; i < games::W * games::H; ++i) {
            n += with[i] != none[i];
        }
        return n;
    };
    static const uint8_t KINDS[3] = {LYNX, FOX, HARE};
    int whole = 0, photos = 0;
    for (int k = 0; k < 3; ++k) {
        bool photo_near = false, photo = false;
        const int near = drawn(ox, PINE, KINDS[k], 14, &photo_near), px = drawn(ox, PINE, KINDS[k], 15, &photo);
        printf("    %s 14 m ahead of the Ox fitted out: photographed %d, %d px; 15 m ahead: photographed %d, %d px\n", species_name(KINDS[k]), photo_near,
               near, photo, px);
        whole += px * 10 >= near * 6;
        photos += photo_near && photo;
    }
    check(whole == 3 && photos == 3, "an animal photographed 15 m ahead is drawn whole: about as much of the frame as one a metre nearer");
    Scene bison;  // (the Bison two tiers up: the rack on its roof, a bag on the rack, a light bar)
    bison.load();
    bison.g->debug(20, BISON + 8 * 2);
    bison.n = bison.save(bison.blob);
    bool slit = true, over = false;
    const int slit_px = drawn(bison, DESERT, HARE, 13, &slit), over_px = drawn(bison, DESERT, HARE, 18, &over);
    printf("    a hare 13 m ahead of the Bison, its middle seen between the roof and the rack: photographed %d, %d px; 18 m ahead: photographed %d, %d px\n",
           slit, slit_px, over, over_px);
    check(!slit && slit_px == 0 && over && over_px > 0, "nor through a slit in the truck narrower than a pixel, none of the animal drawn");
}

// The compass needle sits where the player centres things: drawn see-through over a deer 20 m ahead that a tap would
// photograph, solid again once it is photographed; and so before a place found, at its moment for a postcard (at noon,
// not its moment: solid).
void needle_over_subject()
{
    using namespace games::rb;
    Scene s;
    s.load();
    s.g->debug(64, PINE);
    s.g->debug(3, 45);
    s.g->debug(66, DEER + 16 * 20);
    for (int t = 0; t < 30; ++t) {
        s.step();
    }
    int bright[4], dim[4];
    compass_pixels(*s.g, &bright[0], &dim[0]);
    Input tap;
    tap.action = true;
    s.step(tap);
    for (int t = 0; t < 30; ++t) {
        s.step();
    }
    compass_pixels(*s.g, &bright[1], &dim[1]);
    Scene p;
    p.load();
    int at = 0;
    while (at < 48 && !p.g->debug(67, at)) {
        ++at;
    }
    for (int k = 0; k < 2; ++k) {
        p.g->debug(67, at + 64 * k);
        for (int t = 0; t < 30; ++t) {
            p.step();
        }
        compass_pixels(*p.g, &bright[2 + k], &dim[2 + k]);
    }
    printf("    the compass's solid pixels (bright, dim): a deer 20 m ahead to photograph %d, %d; once photographed %d, %d; a place at its moment %d, %d; "
           "at noon %d, %d\n",
           bright[0], dim[0], bright[1], dim[1], bright[2], dim[2], bright[3], dim[3]);
    check(!bright[0] && !dim[0] && bright[1] + dim[1] > 10 && !bright[2] && !dim[2] && bright[3] + dim[3] > 10,
          "the compass needle see-through over an animal a tap would photograph or a place it would take the postcard of; solid otherwise");
}

// The job board speaks of standing once it pays: to 768 reputation a fragile load pays +30%, as it does every driver,
// and nothing is said; from 769 it pays more, and the board says how much over the usual.
void standing_said()
{
    constexpr int REPS[] = {751, 768, 769, 1500};
    static char said[4][160];
    for (int k = 0; k < 4; ++k) {
        Scene s;
        poke<int32_t>(s.blob, AT_REP, REPS[k]);
        s.blob[AT_OPENED] = 4;
        s.load();
        Input tap, pick;
        tap.action = true, pick.choice = 0;
        s.step(tap);
        s.step(pick);
        const games::Menu *m = s.g->menu();
        snprintf(said[k], sizeof(said[k]), "%s", m && m->open && !strcmp(m->title, "Job board") ? m->body : "");
        printf("    %d: \"%s\"\n", REPS[k], said[k]);
    }
    check(said[0][0] && said[1][0] && !strstr(said[0], "Known") && !strstr(said[1], "Known") &&
          strstr(said[2], " Known as you are, fragile loads pay +31%, not the usual +30%.") &&
          strstr(said[3], " Known as you are, fragile loads pay +70%, not the usual +30%."),
          "the job board names what standing adds to fragile pay, and says nothing while it adds none");
}

// Test mode (the app's debug 50, until 51): the board's tests run on the game as it was kept, nothing written; at the
// end the app makes the game anew and loads the kept save and trail board into it as Play does. Whatever the tests
// changed (the debug ops of each kind, a trail run, a new land) is gone: it comes back as a game that loaded the same
// save before them, driven on the same; its board as kept and not given back as changed, no expedition ended (the app
// would keep the test's last save as the driver's last expedition) and no card up.
void test_mode()
{
    using namespace games::rb;
#ifdef RB_DRIVER_NAMES
    static const char *const NAMES[4] = RB_DRIVER_NAMES;  // (the app's)
#else
    static const char *const NAMES[4] = {"A", "B", "C", "D"};  // (the app's names are not beside the engine)
#endif
    // every debug op the game has in 1-10, 20-27, 30-32, 40-44, 60-68 and 92-94 (there is no 62), mixed
    constexpr int OPS[][2] = {{3, 80}, {5, 6}, {63, 1}, {41, 30}, {20, 19}, {21, 10}, {26, 5000}, {23, 2}, {92, 30}, {93, 40}, {94, 15}, {31, 150},
        {24, 30}, {25, 0}, {42, 3}, {43, 10}, {64, 2}, {65, 0}, {66, 129}, {61, 0}, {1, 0}, {67, 5}, {68, 5}, {10, 500 * 16 + 1}, {27, 12}, {40, 20},
        {44, 1}, {32, 10}, {60, 0}, {8, 16}, {22, 0}, {30, 0}, {2, 0}, {9, 0}, {4, 1}, {6, 0}, {7, M_RECORDS}
    };
    Input go;
    go.y = 1, go.x = 0.3f;
    auto drive = [&](games::Game & g, int frames) {  // (a card that comes up: closed)
        for (int i = 0; i < frames; ++i) {
            Input shut;
            shut.choice = -2;
            g.step(DT, g.menu() && g.menu()->open ? shut : go);
            g.take_events();
        }
    };
    auto g = games::make_ridgeback();
    g->reset(1, false);
    welcomed(*g);
    drive(*g, 30 * 8);
    g->debug(10, 600 * 16);  // (a run of the first trail: a time on the board)
    g->take_events();
    static uint8_t kept[2048], board[games::RIDGEBACK_BOARD_CAP], now[2048], board_now[games::RIDGEBACK_BOARD_CAP], other[2048];
    const int n = g->save(kept, sizeof(kept));  // (debug 50: the game kept as it is)
    uint32_t seq = ~0u, given = 0;
    const int bn = games::ridgeback_board_get(*g, board, sizeof(board), &seq);
    auto load = [&]() {  // (as the app's Play: the driver's level, their save, the board)
        auto f = games::make_ridgeback();
        games::ridgeback_level(*f, 1);
        const bool ok = f->resume(77, kept, n);
        given = games::ridgeback_board_set(*f, board, bn, 0, NAMES);
        f->take_events();
        if (!ok) {
            f.reset();
        }
        return f;
    };
    auto before = load();
    int done = 0;
    for (const auto &op : OPS) {
        done += g->debug(op[0], op[1]);
        drive(*g, 10);
    }
    g->debug(7, M_CONFIRM);  // (a new land, the family's next: two taps)
    Input pick;
    pick.choice = 0;
    g->step(DT, pick);
    g->step(DT, pick);
    g->take_events();
    drive(*g, 30 * 3);
    const int tn = g->save(now, sizeof(now));
    seq = ~0u;
    const int tbn = games::ridgeback_board_get(*g, board_now, sizeof(board_now), &seq);
    const bool tested = (tn != n || memcmp(now, kept, size_t(n))) && (tbn != bn || memcmp(board_now, board, size_t(bn))) && games::ridgeback_ended(*g);
    auto after = load();  // (debug 51)
    bool same = false, driven = false, as_kept = false, quiet = false, clean = false;
    int left = -1;
    if (before && after) {
        const int na = after->save(now, sizeof(now)), nb = before->save(other, sizeof(other));
        same = na == nb && !memcmp(now, other, size_t(na));
        seq = given;
        quiet = games::ridgeback_board_get(*after, board_now, sizeof(board_now), &seq) == 0;
        seq = ~0u;
        as_kept = games::ridgeback_board_get(*after, board_now, sizeof(board_now), &seq) == bn && !memcmp(board_now, board, size_t(bn));
        clean = !games::ridgeback_ended(*after) && !(after->menu() && after->menu()->open) && !games::ridgeback_other_build(*after);
        games::ridgeback_level(*g, 1);  // (the tested game itself loaded again instead, for the log)
        const int ng = g->resume(77, kept, n) ? g->save(now, sizeof(now)) : 0;
        left = ng != nb;
        for (int i = 0; i < std::min(ng, nb); ++i) {
            left += now[i] != other[i];
        }
        drive(*after, 30 * 5);
        drive(*before, 30 * 5);
        const int na2 = after->save(now, sizeof(now)), nb2 = before->save(other, sizeof(other));
        driven = na2 == nb2 && !memcmp(now, other, size_t(na2));
    }
    printf("    the tests: %d of %d debug ops done, then a new land; the save, the board and the expedition changed %d\n", done, int(sizeof(OPS) / sizeof(OPS[0])),
           tested);
    printf("    made anew: as a game that loaded the kept save before them %d, driven 5 s on %d; the board as kept %d, not given back %d; nothing "
           "ended or up %d (the tested game loaded again instead: %d bytes of its save differ)\n", same, driven, as_kept, quiet, clean, left);
    check(tested && same && driven && as_kept && quiet && clean,
          "test mode: the game made anew from the kept save and trail board comes back as it was kept, whatever the tests changed");
}

// The marks on the ground (tracks, mud, ripples) are found by their cells, keyed by the cells' numbers, and south of
// the land's south end those run below nought. Driven towards it, frames drawn with that ground in sight: under the
// sanitizer build, every key is made as defined (a negative number's signed shift was not).
void marks_past_nought()
{
    auto g = games::make_ridgeback();
    g->reset(1, false);
    welcomed(*g);
    g->debug(32, 30);  // (30 m in from the land's south end, facing out over the world's rim)
    Input go;
    go.y = 1;
    static uint16_t fb[games::W * games::H];
    float nearest = 1e9f;
    for (int i = 0; i < 30 * 4; ++i) {
        g->step(DT, go);
        g->take_events();
        if (i % 5 == 0) {
            g->render(fb);
            nearest = std::min(nearest, where(*g).z);
        }
    }
    printf("    frames drawn with the truck down to %.1f m from the land's south end, its tracks behind it\n", double(nearest));
    check(nearest < 25, "the ground's marks are drawn where the land's cells run below nought, each found by its cell as defined");
}

// A step of no time (0 s, less, or NaN, as a host's tool may give): the world waits, nothing in it turns NaN, and it
// goes on as before when time runs again.
void no_time_steps()
{
    auto g = games::make_ridgeback();
    g->reset(1, false);
    welcomed(*g);
    Input go;
    go.y = 1;
    auto drive = [&](float dt, int frames) {
        for (int i = 0; i < frames; ++i) {
            g->step(dt, go);
            g->take_events();
        }
    };
    drive(DT, 60);
    const Where a = where(*g);
    const float NONE[] = {0.f, -DT, -0.f, NAN, -NAN};
    for (const float dt : NONE) {
        drive(dt, 3);
    }
    const Where b = where(*g);
    drive(DT, 60);
    const Where c = where(*g);
    static uint8_t blob[2048];
    const int n = g->save(blob, sizeof(blob));
    auto h = games::make_ridgeback();
    const bool loads = n > 0 && h->resume(1, blob, n);
    const bool finite = std::isfinite(c.x) && std::isfinite(c.y) && std::isfinite(c.z) && std::isfinite(c.up);
    printf("    driving at %.1f m/s; after 15 steps of no time moved %.2f m, then %.1f m in 2 s (finite %d, its save loads %d)\n", double(a.speed),
           double(b.to(a)), double(c.to(b)), finite, loads);
    check(b.to(a) == 0 && finite && c.to(b) > 5 && loads, "a step of no time (none, less, NaN): the world waits and goes on as before");
}

// Stuck with the boards' tip due (a fallen trunk ahead, low range and the lockers in), in each way to drive: the tip
// begins its sentence with a capital ("Stuck? Tap ..."). Every fragile load the job boards offer, taken: its message,
// the board's "In hand" and the field card name it as the board's row does ("1 fragile crate"). Each whole, as the app
// draws it.
void two_lines()
{
    constexpr const char *WAYS[3] = {"touch", "tilt", "a controller"};
    int seen = 0, caps = 0, whole = 0;
    for (int way = 0; way < 3; ++way) {
        auto g = games::make_ridgeback();
        g->reset(1, false);
        welcomed(*g);
        g->debug(20, 8);  // (the first truck, its parts at their first tier: lockers to put in)
        g->debug(42, 0);  // (a gale's trunk down across a trail near the camp, and the truck 4 m before it)
        g->debug(43, 4);
        Input go;
        go.y = 1, go.absolute = way == 1, go.pad = way == 2;
        for (int b = 0; b < 2; ++b) {  // (low range, the lockers in)
            Input in = go;
            in.button = b;
            g->step(DT, in);
        }
        char said[96] = "";
        uint32_t seq = 0;
        for (int i = 0; i < 30 * 10 && !said[0]; ++i) {
            g->step(DT, go);
            g->take_events();
            Hud h;
            g->hud(&h);
            if (h.toast_seq != seq && !strncmp(h.toast, "Stuck? ", 7)) {
                snprintf(said, sizeof(said), "%s", h.toast);
            }
            seq = h.toast_seq;
        }
        seen += said[0] != 0, caps += said[0] && isupper(uint8_t(said[7]));
#ifdef APP_FONT
        whole += said[0] && note_fits(said);
#else
        whole += said[0] != 0;
#endif
        printf("    %s: \"%s\"\n", WAYS[way], said);
    }
    int loads = 0, worded = 0, fit = 0, most = 0;
    char first[3][160] = {};
    for (uint32_t jobs = 0; jobs < 20; ++jobs) {
        for (int r = 0; r < 3; ++r) {
            Scene s;
            poke<uint64_t>(s.blob, AT_FOUND, ~uint64_t(0));
            poke<int32_t>(s.blob, AT_REP, 1500);  // (well known: fragile loads offered oftener)
            s.blob[AT_OPENED] = 4;
            s.blob[AT_TIERS + games::rb::P_RACK] = uint8_t(jobs % 4);  // (and loads of one crate to four)
            poke<uint32_t>(s.blob, AT_JOBS, jobs);
            s.load();
            Input tap, pick, take;
            tap.action = true, pick.choice = 0, take.choice = r;
            s.step(tap);
            s.step(pick);
            const games::Menu *m = s.g->menu();
            if (!m || !m->open || !strstr(m->sub[r], " fragile crate")) {
                continue;
            }
            s.step(take);
            char said[8][96];
            const int n = messages(s, said, 8, 3);
            const char *took = "";
            for (int k = 0; k < n; ++k) {
                took = strstr(said[k], ": follow the compass") ? said[k] : took;
            }
            char got[3][160];
            snprintf(got[0], sizeof(got[0]), "%s", took);
            s.g->debug(7, games::rb::M_JOBS);
            snprintf(got[1], sizeof(got[1]), "%s", s.g->menu()->body + (strncmp(s.g->menu()->body, "In hand: ", 9) ? 0 : 9));
            bool cards_whole = true;
#ifdef APP_FONT
            cards_whole = card_cut(*s.g->menu()) == nullptr;
#endif
            s.g->debug(7, games::rb::M_FIELD);
            snprintf(got[2], sizeof(got[2]), "%s", s.g->menu()->body);
#ifdef APP_FONT
            cards_whole = cards_whole && card_cut(*s.g->menu()) == nullptr && note_fits(got[0]);
#endif
            int ok = 0;
            for (int k = 0; k < 3; ++k) {
                int crates = 0, at = 0;
                ok += sscanf(got[k], "%d fragile crate%n", &crates, &at) == 1 && at > 0 && crates > 0;
                most = std::max(most, crates);
            }
            ++loads, worded += ok == 3, fit += cards_whole;
            if (loads == 1) {
                memcpy(first, got, sizeof(first));
            }
        }
    }
    printf("    a fragile load taken: \"%s\"; the board: \"In hand: %s\"; the field card: \"%.40s...\"\n", first[0], first[1], first[2]);
    printf("    the boards' tip seen %d of 3, with a capital %d, whole %d; fragile loads taken %d (up to %d crates): worded as the row %d, whole %d\n",
           seen, caps, whole, loads, most, worded, fit);
    check(seen == 3 && caps == 3 && whole == 3 && loads > 0 && worded == loads && fit == loads, "\"Stuck? Tap ...\" begins with a capital, and a fragile load taken is named as the board's row has it, each whole");
}

// A delivery's knocks are told from 5% of its worth lost. Knocks short of that (drops in place), and the load given
// up; the next load taken and knocked till it is told: at 95% of the pay at the most (the last load's untold knocks
// were added: "98% of the pay"). The same for a driver's save loaded into the game after another's knocked load (the
// app's Play keeps the one game).
void knock_reports()
{
    auto take = [](Scene & s) {  // (the camp's job board: its first delivery)
        Input tap, pick;
        tap.action = true, pick.choice = 0;
        s.step(tap);
        s.step(pick);
        const games::Menu *m = s.g->menu();
        Input row;
        for (int r = 0; r < 3 && m && m->open; ++r) {
            row.choice = row.choice < 0 && strstr(m->sub[r], "crate") ? r : row.choice;
        }
        s.step(row);
        return s.hud().cargo == 1.f;
    };
    auto knock = [](Scene & s, int *said) {  // (a drop in place, then 2 s: the worth a report gave)
        s.g->debug(94, 4);  // (0.4 m: 0.3% to 0.6% of its worth)
        for (int i = 0; i < 60; ++i) {
            const uint32_t seq = s.hud().toast_seq;
            s.step();
            const Hud h = s.hud();
            const char *at = h.toast_seq != seq ? strstr(h.toast, "of the pay") : nullptr;
            *said = at && !*said ? atoi(strrchr(h.toast, ':') + 1) : *said;
        }
        return s.hud().cargo;
    };
    int untold[2] = {-1, -1}, told[2] = {0, 0};
    float lost[2] = {0, 0};
    for (int k = 0; k < 2; ++k) {
        Scene s;
        s.load();
        uint8_t fresh[2048];
        if (!take(s)) {
            continue;
        }
        const int n = s.save(fresh);
        untold[k] = 0;
        float worth = 1;
        for (int d = 0; d < 20 && worth > 0.97f; ++d) {
            worth = knock(s, &untold[k]);
        }
        lost[k] = 1 - worth;
        if (k == 0) {  // the load given up, the next one taken
            s.g->debug(7, games::rb::M_JOBS);
            Input give_up, shut;
            give_up.choice = 4, shut.choice = -2;
            s.step(give_up);
            s.step(shut);
            take(s);
        } else {  // a driver's save with a load just taken, loaded into the same game
            s.g->resume(9, fresh, n);
            s.g->take_events();
        }
        for (int d = 0; d < 40 && !told[k]; ++d) {
            knock(s, &told[k]);
        }
    }
    printf("    a load knocked %.1f%% untold (said %d%%), given up, the next one knocked till told: said %d%%; a save with a fresh load "
           "loaded after %.1f%% untold (said %d%%), knocked till told: said %d%%\n", double(lost[0] * 100), untold[0], told[0], double(lost[1] * 100),
           untold[1], told[1]);
    check(untold[0] == 0 && untold[1] == 0 && lost[0] >= 0.03f && lost[1] >= 0.03f && told[0] > 0 && told[0] <= 95 && told[1] > 0 && told[1] <= 95,
          "a load's knocks are told from its own: the first report at 95% of the pay at the most, the last load's untold knocks not added");
}

// Owing 590 on Normal (its slate's limit 600), broke, near empty and battered at a camp, the level turned to Hard (its
// limit half): "Refuel and repair" helps out on the slate as far as it has room, and never cuts the debt back to Hard's
// limit; back on Normal, still no less owed. Staying on Normal, the same help adds to it up to the limit.
void slate_kept()
{
    auto serviced = [](int level, int *owed_after, int *owed_back) {
        Scene s;
        poke<int32_t>(s.blob, AT_OWED, 590);
        s.load(1);
        s.g->debug(26, 10);  // (10 Marks, 4 L in the tank, the truck at 10%)
        s.g->debug(23, 4);
        s.g->debug(93, 10);
        Input in;
        in.level = uint8_t(level);
        s.step(in);  // (the driver's level, from this step on)
        in.action = true;
        s.step(in);
        in.action = false;
        const games::Menu *m = s.g->menu();
        bool done = false;
        for (int r = 0; r < games::MENU_ROWS && m && m->open && !done; ++r) {
            if (strstr(m->row[r], "Refuel and repair") && m->enabled[r]) {
                in.choice = r;
                s.step(in);
                done = true;
            }
        }
        in.choice = -2;
        s.step(in);
        uint8_t b[2048];
        s.save(b);
        *owed_after = peek<int32_t>(b, AT_OWED);
        in.level = 1, in.choice = -1;  // (back on Normal)
        for (int i = 0; i < 30; ++i) {
            s.step(in);
        }
        s.save(b);
        *owed_back = peek<int32_t>(b, AT_OWED);
        return done;
    };
    int hard = 0, hard_back = 0, normal = 0, normal_back = 0;
    const bool on_hard = serviced(2, &hard, &hard_back), on_normal = serviced(1, &normal, &normal_back);
    printf("    owing 590 on Normal, broke at a camp: refuelled and repaired on Hard, owing %d (back on Normal %d); on Normal, owing %d\n", hard,
           hard_back, normal);
    check(on_hard && on_normal && hard >= 590 && hard_back >= hard && normal > 590 && normal <= 600,
          "a camp's help on the slate never cuts a debt back to a lower level's limit, and adds up to the limit");
}

// Summits reached are kept a bit each, by the land's order of them. A save with bits past the land's summits (an older
// build's later land, made with other summits: up to 16 of them) loads with those cleared: the Logbook never says more
// reached than the land has, nor after the save written next is loaded again. That save keeps those bits as they came,
// for the older build: going back to it, the summits reached there are all still marked (written cleared, the last of
// them were lost to it).
void summits_in_the_land()
{
    constexpr int AT_SUMMITS = AT_ROLLED + 1;  // (a bit each, 16 of them)
    Scene s;
    poke<uint16_t>(s.blob, AT_SUMMITS, 0xFFFF);
    int reached[2] = {-1, -1}, summits[2] = {-1, -1};
    uint8_t b[2048];
    uint16_t kept = 0;
    for (int k = 0; k < 2; ++k) {  // (the save as it came, then the one written next)
        if (k == 1) {
            memcpy(s.blob, b, sizeof(b));
        }
        s.load();
        s.g->debug(7, games::rb::M_LOG);
        int trails = 0, all_trails = 0;
        const games::Menu *m = s.g->menu();
        if (m && m->open) {
            sscanf(m->body, "%d of %d trails  \xC2\xB7  %d of %d summits", &trails, &all_trails, &reached[k], &summits[k]);
        }
        s.n = s.save(b);
        kept = k == 0 ? peek<uint16_t>(b, AT_SUMMITS) : kept;
    }
    printf("    all 16 bits set: the Logbook says %d of %d summits, %d of %d from the save written next, which keeps 0x%04x\n", reached[0], summits[0], reached[1], summits[1],
           unsigned(kept));
    check(summits[0] > 0 && reached[0] == summits[0] && reached[1] == summits[1], "summits reached past the land's own are cleared as a save loads: never more than the land has");
    check(kept == 0xFFFF, "the save written next keeps the bits past the land's summits as they came, for the older build");
}

// Debug 68 (set down where a place's trail ends) at every place of a new driver's first land, most of them past the
// closed pass: the truck stays where it is set down, at rest (it was shot back out of the ridge by the pass's bar).
void trail_ends_past_passes()
{
    int places = 0, rested = 0;
    float worst = 0, fastest = 0;
    for (int s = 0; s < games::rb::MAX_SITES; ++s) {
        auto g = games::make_ridgeback();
        g->reset(1, false);
        welcomed(*g);
        if (!g->debug(68, s)) {
            continue;
        }
        const Where at = where(*g);
        float moved = 0, speed = 0;
        for (int i = 0; i < 150; ++i) {
            g->step(DT, {});
            g->take_events();
            const Where w = where(*g);
            moved = std::max(moved, w.to(at)), speed = std::max(speed, fabsf(w.speed));
        }
        ++places, rested += moved < 3 && speed < 3;
        worst = std::max(worst, moved), fastest = std::max(fastest, speed);
    }
    printf("    debug 68 at %d places: %d at rest where set down (the most moved %.1f m, at up to %.1f m/s)\n", places, rested, double(worst),
           double(fastest));
    check(places > 20 && rested == places, "debug 68 sets the truck down at rest at every place, past a closed pass too (its pass opened)");
}

// The set-downs by a wreck (debug 27), a falls (40) and a fallen trunk (43) in a new driver's first land, from the
// middle of its open region (64), over all the dev command reaches (args to 255 m): never past the closed pass.
void set_downs_short_of_passes()
{
    constexpr float BAR = 360 - 2.5f;  // (the first pass's bar: BAND - 2.5)
    auto g = games::make_ridgeback();
    g->reset(1, false);
    welcomed(*g);
    int done = 0, past = 0;
    auto set_down = [&](int op, int arg) {
        if (g->debug(op, arg)) {
            ++done, past += where(*g).z > BAR;
        }
    };
    for (int arg = 0; arg <= 255; arg += 5) {
        g->debug(64, 0);
        set_down(27, arg);
        g->debug(64, 0);
        set_down(40, arg);
    }
    for (int dice = 0; dice < 10; ++dice) {
        g->debug(64, 0);
        if (!g->debug(42, dice)) {
            continue;
        }
        for (int arg = 0; arg <= 255; arg += 15) {
            g->debug(64, 0);
            set_down(43, arg);
        }
    }
    printf("    debug 27, 40 and 43, args to 255 m: %d set downs, %d past the closed pass\n", done, past);
    check(done > 50 && past == 0, "the set-downs by a wreck, a falls and a fallen trunk never put the truck past a closed pass");
}

// A truck saved where it stands on a slope loads as it stood: on a steady 60% grade (31 deg), facing up it and down it,
// in each region past the first (debug 21, the passes open), and on a 40 deg hillside of the first land where a drive
// parked one (its spot put in a new game's save), each resumed as the app resumes a save. It was set down level and
// thrown as it settled: up to 64 deg over on the grades and a metre or more off; on its roof from the hillside. Then,
// the passes open, over a hollow and on the snow region's frozen river: set on the slope at its middle, over the
// hollow a wheel started in the ground (1.2 m off, on two wheels), and on the river it was set on the bed under the
// ice (on its roof).
void parked_on_slopes()
{
    static uint8_t blob[2048];
    Input shut;
    shut.choice = -2;
    auto hands_off = [&](games::Game & g, float s) {
        for (int i = 0; i < int(s * 30); ++i) {
            g.step(DT, {});
            g.take_events();
            if (const games::Menu *m = g.menu(); m && m->open) {
                g.step(DT, shut);
            }
        }
    };
    auto resumed = [&](int n) {  // (a game that ran the title's demo, the driver's level, then the save)
        auto h = games::make_ridgeback();
        h->reset(7, true);
        hands_off(*h, 2);
        games::ridgeback_level(*h, 1);
        h->resume(3, blob, n);
        h->take_events();
        return h;
    };
    auto off = [](const Where & a, const Where & b) {
        return sqrtf((a.x - b.x) * (a.x - b.x) + (a.z - b.z) * (a.z - b.z));
    };
    constexpr int GRADES[2] = {60, -60};  // (facing up it, and down it)
    int parks = 0, as_stood = 0;
    float most_off = 0, most_tipped = 0;
    for (int region = 1; region < 4; ++region) {
        for (const int grade : GRADES) {
            auto g = games::make_ridgeback();
            g->reset(1, false);
            welcomed(*g);
            g->debug(64, region);
            if (!g->debug(21, grade)) {
                continue;
            }
            hands_off(*g, 2);
            const Where at = where(*g);
            auto h = resumed(g->save(blob, sizeof(blob)));
            const Where loaded = where(*h);
            hands_off(*h, 3);
            const Where later = where(*h);
            const float o = std::max(off(loaded, at), off(later, at)), tip = std::max(fabsf(loaded.up - at.up), fabsf(later.up - at.up));
            ++parks, as_stood += o < 0.5f && tip < 0.05f;
            most_off = std::max(most_off, o), most_tipped = std::max(most_tipped, acosf(std::min(loaded.up, later.up)) * 57.3f);
        }
    }
    auto g = games::make_ridgeback();
    g->reset(1, false);
    welcomed(*g);
    const int n = g->save(blob, sizeof(blob));
    constexpr int AT_SPOT_X = 522, AT_SPOT_Z = 526, AT_SPOT_YAW = 530;  // (SAVE_VERSION 15's)
    poke<float>(blob, AT_SPOT_X, -108.15f), poke<float>(blob, AT_SPOT_Z, 10.0f), poke<float>(blob, AT_SPOT_YAW, -2.754f);
    auto h = resumed(n);
    const Where spot{-108.15f, 0, 10.0f}, loaded = where(*h);
    hands_off(*h, 3);
    const Where later = where(*h);
    constexpr float KEPT[2][3] = {{168.008f, 92.836f, -1.2619f}, {0.369f, 1294.9f, 0.2496f}};  // (over a hollow; on the ice)
    float kept_off[2] = {0, 0}, kept_up[2] = {1, 1};
    int kept_down[2] = {4, 4};
    for (int k = 0; k < 2; ++k) {
        auto o = games::make_ridgeback();
        o->reset(17, false);
        welcomed(*o);
        o->debug(60, 1);  // (the passes open)
        const int m = o->save(blob, sizeof(blob));
        poke<float>(blob, AT_SPOT_X, KEPT[k][0]), poke<float>(blob, AT_SPOT_Z, KEPT[k][1]), poke<float>(blob, AT_SPOT_YAW, KEPT[k][2]);
        auto r = resumed(m);
        for (int t = 0; t < 2; ++t) {  // (as loaded, then 3 s on)
            const Where w = where(*r);
            kept_off[k] = std::max(kept_off[k], off(w, Where{KEPT[k][0], 0, KEPT[k][1]}));
            kept_up[k] = std::min(kept_up[k], w.up), kept_down[k] = std::min(kept_down[k], 4 - w.off);
            if (t == 0) {
                hands_off(*r, 3);
            }
        }
    }
    printf("    %d parks on a 60%% grade: %d loaded as they stood (the most %.1f m off, %.0f deg over); the hillside: up %.2f as loaded, %.2f 3 s on, %.1f m off\n", parks,
           as_stood, double(most_off), double(most_tipped), double(loaded.up), double(later.up), double(off(later, spot)));
    printf("    over a hollow: %d wheels down, %.2f m off; on the frozen river: %d wheels down, up %.2f, %.2f m off (the worst of as loaded and 3 s on)\n", kept_down[0],
           double(kept_off[0]), kept_down[1], double(kept_up[1]), double(kept_off[1]));
    check(parks == 6 && as_stood == parks, "a truck saved on a steady 60% grade, facing up it or down it, loads as it stood: as tilted, within 0.5 m");
    check(std::min(loaded.up, later.up) > 0.7f && loaded.up < 0.82f && off(later, spot) < 1, "a truck saved on a 40 deg hillside loads on its wheels, where it stood");
    check(kept_down[0] == 4 && kept_off[0] < 0.3f, "a truck saved over a hollow loads on its four wheels, where it stood");
    check(kept_down[1] == 4 && kept_up[1] > 0.95f && kept_off[1] < 0.3f, "a truck saved on a frozen river loads on the ice, on its four wheels, where it stood");
}

// The help that costs nothing (a broke driver waiting, on the tow card) leaves the truck on its wheels: from five
// spots of the first land near steep stretches of trail, where it was set down level and thrown, on its roof from one
// or another of them; now on the nearest spot by the trail where it stands, as at a flag.
void passer_by_on_wheels()
{
    constexpr int AT_SPOT_X = 522, AT_SPOT_Z = 526, AT_SPOT_YAW = 530;  // (SAVE_VERSION 15's)
    constexpr float SPOTS[5][2] = {{-240, 40}, {40, 320}, {-140, 320}, {320, 340}, {-380, 340}};
    int helped = 0, stood = 0;
    float least = 1, most = 0;
    for (const auto &xz : SPOTS) {
        Scene s;
        poke<float>(s.blob, AT_SPOT_X, xz[0]), poke<float>(s.blob, AT_SPOT_Z, xz[1]), poke<float>(s.blob, AT_SPOT_YAW, 0);
        poke<int32_t>(s.blob, AT_MARKS, 0);
        s.load();
        s.g->debug(7, 17);  // the tow card (M_TOW)
        Input wait;
        wait.choice = 3;
        s.step(wait);
        helped += strstr(s.hud().toast, " comes by ") != nullptr;
        const Where at = where(*s.g);
        for (int i = 0; i < 90; ++i) {
            s.step();
        }
        const Where later = where(*s.g);
        const float on = sqrtf((later.x - at.x) * (later.x - at.x) + (later.z - at.z) * (later.z - at.z));
        stood += std::min(at.up, later.up) > 0.7071f && on < 1;
        least = std::min(least, later.up), most = std::max(most, on);
    }
    printf("    helped from %d spots: %d on its wheels and still 3 s on (the least up %.2f, the most %.1f m on)\n", helped, stood, double(least), double(most));
    check(helped == 5 && stood == 5, "a passer-by's help leaves the truck on its wheels, where it is set down");
}

// An animal behind a pine is neither seen (no pay) nor photographed by a tap, though nothing of the land or the truck
// stands between; one beside the pine in plain view is both. (A pine on the first land's level pinewood ground with
// nothing else near: the truck set down a few metres before it by the save's spot, facing it, and a deer straight ahead
// past it, the frame the same with the deer as without; then the same with the truck turned 34 degrees, the deer clear
// of the pine.)
void behind_a_pine()
{
    using namespace games::rb;
    using games::V3;
    constexpr int AT_SPOT_X = 522, AT_SPOT_Z = 526, AT_SPOT_YAW = 530;  // (SAVE_VERSION 15's)
    std::unique_ptr<World> w(new World);
    w->build(FIRST_LAND, 0);
    auto clear = [&](V3 from, V3 to, const Tree * pine) {  // (no water at its ends, the ground within a metre of level,
        // no other tree's crown, rock or place near it)
        const float y = w->ground(from.x, from.z), len = games::length(to - from);
        for (float t = 0; t <= len; t += 1) {
            const V3 p = from + (to - from) * (t / len);
            float level;
            if (((t < 1 || t > len - 2) && w->water(p.x, p.z, &level)) || fabsf(w->ground(p.x, p.z) - y) > 1) {
                return false;
            }
            for (int j = int(floorf((p.z - 3) / CELL)); j <= int(floorf((p.z + 3) / CELL)); ++j) {
                for (int i = int(floorf((p.x - 3) / CELL)); i <= int(floorf((p.x + 3) / CELL)); ++i) {
                    const CellInfo &c = w->cell(i, j);
                    const float dx = c.rk.c.x - p.x, dz = c.rk.c.z - p.z, r = c.rk.r + (t > len - 5 ? 1.5f : 0.6f);  // (more about the deer)
                    if (c.rock && dx * dx + dz * dz < r * r) {
                        return false;
                    }
                }
            }
            for (int bj = int(floorf((p.z - 6) / (CELL * 3))); bj <= int(floorf((p.z + 6) / (CELL * 3))); ++bj) {
                for (int bi = int(floorf((p.x - 6) / (CELL * 3))); bi <= int(floorf((p.x + 6) / (CELL * 3))); ++bi) {
                    const Tree *o = w->tree(bi, bj);
                    if (!o || o == pine) {
                        continue;
                    }
                    const float dx = o->base.x - p.x, dz = o->base.z - p.z, r = 0.3f * o->h + 0.6f;  // (its crown's reach)
                    if (dx * dx + dz * dz < r * r) {
                        return false;
                    }
                }
            }
            for (int k = 0; k < w->site_count(); ++k) {
                const float dx = w->site(k).p.x - p.x, dz = w->site(k).p.z - p.z;
                if (dx * dx + dz * dz < 30 * 30) {
                    return false;
                }
            }
        }
        return true;
    };
    Scene s;
    Input tap, shut;
    tap.action = true, shut.choice = -2;
    static uint16_t a[games::W * games::H], b[games::W * games::H];
    struct Met {
        int px;  // (the frame's pixels the deer changes)
        bool seen, photo;
    };
    auto seen = [&] {  // (the album's row for deer: "-" not seen)
        s.g->debug(7, M_ALBUM);
        const bool r = strncmp(s.g->menu()->note[DEER / 2], "- ", 2) != 0;
        s.step(shut), s.step(shut);
        return r;
    };
    auto photos = [&] {  // (this land's kinds photographed, as the records card says)
        s.g->debug(7, M_RECORDS);
        const int n = atoi(s.g->menu()->sub[1]);
        s.step(shut), s.step(shut);
        return n;
    };
    auto meet = [&](V3 at, float yaw, int metres) {  // (the truck at rest there by noon, a deer straight ahead)
        Met m{0, false, false};
        for (int with = 0; with < 2; ++with) {  // (the frame without it, then with it: each after the same steps)
            poke<float>(s.blob, AT_SPOT_X, at.x), poke<float>(s.blob, AT_SPOT_Z, at.z), poke<float>(s.blob, AT_SPOT_YAW, yaw);
            s.load();
            s.g->debug(3, 50);
            for (int t = 0; t < 60; ++t) {
                s.step();
            }
            s.g->debug(65, 1);  // (none about)
            if (with) {
                s.g->debug(66, DEER + 16 * metres);
            }
            s.g->render(with ? b : a);
        }
        for (int y = COMPASS_Y + 14; y < games::H - 80; ++y) {  // (ahead, under the compass's needle and over the truck,
            // whose look changes with a deer there: the needle with what a tap would photograph, the driver turned to it)
            for (int x = games::W / 2 - 40; x <= games::W / 2 + 40; ++x) {
                m.px += a[y * games::W + x] != b[y * games::W + x];
            }
        }
        for (int t = 0; t < 30; ++t) {
            s.step();
        }
        m.seen = seen();
        const int had = photos();
        s.step(tap);
        for (int t = 0; t < 30; ++t) {
            s.step();
        }
        m.photo = photos() > had;
        return m;
    };
    Met hidden{-1, true, true}, plain{-1, false, false};
    int tried = 0, metres = 0;  // (till one is hidden whole and the other drawn: a dozen spots at most)
    for (int bj = int(40 / (CELL * 3)); bj < int((BAND - 40) / (CELL * 3)) && plain.px < 20 && tried < 12; ++bj) {
        for (int bi = int(-(HALF_W - 80) / (CELL * 3)); bi < int((HALF_W - 80) / (CELL * 3)) && plain.px < 20 && tried < 12; ++bi) {
            const Tree *t = w->tree(bi, bj);
            for (int k = 0; k < 16 && t && t->kind == 0 && t->h >= 6 && plain.px < 20 && tried < 12; ++k) {  // (8 ways, each turned either way)
                const float yaw = float(k / 2) * games::TAU / 8, turned = yaw + (k & 1 ? -0.6f : 0.6f);
                const V3 fwd{sinf(yaw), 0, cosf(yaw)}, side{sinf(turned), 0, cosf(turned)}, at = t->base - fwd * 6;
                if (w->terrain(at.x, at.z).n.y < 0.95f || !clear(at - fwd * 6, at + fwd * 25, t) || !clear(at - side * 6, at + side * 25, t)) {
                    continue;
                }
                ++tried;
                for (int m = 18; m <= 24 && plain.px < 20; m += 3) {
                    hidden = meet(at, yaw, m), metres = m;
                    if (hidden.px == 0) {
                        plain = meet(at, turned, m);
                    }
                }
            }
        }
    }
    printf("    a deer %d m ahead, behind a pine 6 m ahead (spots tried: %d): drawn %d px, seen %d, photographed %d; beside it in plain view: drawn %d px, seen %d, "
           "photographed %d\n",
           metres, tried, hidden.px, hidden.seen, hidden.photo, plain.px, plain.seen, plain.photo);
    check(hidden.px == 0 && !hidden.seen && !hidden.photo && plain.px >= 20 && plain.seen && plain.photo,
          "an animal behind a pine is neither seen nor photographed; one beside it in plain view is both");
}

// A camp's set-down leaves the truck on its wheels where the camp's spot is too steep to set it down level: kept at
// such a camp of the family's later lands (Icefall Camp on the 143rd, Cinder Flats Camp on the 186th; a first-land
// save made over into that land, no spot kept, the passes open) and loaded. It was thrown over there, on its roof as
// it loaded (travel, a tow and a truck change set it down there the same way).
void camps_on_wheels()
{
    using namespace games::rb;
    constexpr int AT_SEED = 8, AT_CAMP = 37, AT_SPOT_ON = 521, AT_LANDS = SAVE_GEN + 2;  // (SAVE_VERSION 15's)
    constexpr int CAMPS[2][2] = {{143, 30}, {186, 21}};                                  // (the land, its camp)
    int loaded = 0, stood = 0;
    float least = 1;
    for (const auto &lc : CAMPS) {
        Scene s;
        poke<uint32_t>(s.blob, AT_SEED, family_land(lc[0]));
        s.blob[AT_LANDS] = uint8_t(lc[0]), s.blob[AT_CAMP] = uint8_t(lc[1]), s.blob[AT_OPENED] = NREGIONS, s.blob[AT_SPOT_ON] = 0;
        const int at = record_at(s.blob, s.n, TAG_LAND);
        if (at >= 0) {
            s.blob[at] |= 1;  // (its places mixed, as the family's lands are)
        }
        loaded += s.load();
        const Where as_loaded = where(*s.g);
        for (int i = 0; i < 90; ++i) {
            s.step();
        }
        const Where later = where(*s.g);
        stood += as_loaded.off == 0 && later.off == 0 && std::min(as_loaded.up, later.up) > 0.7071f;
        least = std::min({least, as_loaded.up, later.up});
    }
    printf("    kept at 2 steep camps of later lands: %d loaded, %d on four wheels as loaded and 3 s on (the least up %.2f)\n", loaded, stood, double(least));
    check(loaded == 2 && stood == 2, "a camp's set-down leaves the truck on its wheels where its spot is too steep to set it down level");
}

// An animal just before a rock, where the scenery draws the rock over it, is neither seen nor photographed; in plain
// view it is both. (A rock is keyed 0.8 of its size nearer than its middle, so one just behind an animal is drawn after
// it, though the line to the animal's middle stops short of it. The first land's rock at (-290.4, 45.5), 2 m across: a
// hare at its foot, 0.7 of the rock's size before its middle and half of it to the side, the truck set down 8 m before
// the hare by the save's spot, facing it, the frame ahead the same with the hare as without; then the truck turned 34
// degrees away from the rock, the hare in plain view.)
void before_a_rock()
{
    using namespace games::rb;
    using games::V3;
    constexpr int AT_SPOT_X = 522, AT_SPOT_Z = 526, AT_SPOT_YAW = 530;  // (SAVE_VERSION 15's)
    std::unique_ptr<World> w(new World);
    w->build(FIRST_LAND, 0);
    const CellInfo &cell = w->cell(int(floorf(-290.4f / CELL)), int(floorf(45.5f / CELL)));
    Scene s;
    Input tap, shut;
    tap.action = true, shut.choice = -2;
    static uint16_t a[games::W * games::H], b[games::W * games::H];
    struct Met {
        int px;  // (the frame's pixels the hare changes)
        bool seen, photo;
    };
    auto meet = [&](V3 at, float yaw) {  // (the truck at rest there by noon, a hare 8 m straight ahead)
        Met m{0, false, false};
        for (int with = 0; with < 2; ++with) {  // (the frame without it, then with it: each after the same steps)
            poke<float>(s.blob, AT_SPOT_X, at.x), poke<float>(s.blob, AT_SPOT_Z, at.z), poke<float>(s.blob, AT_SPOT_YAW, yaw);
            s.load();
            s.g->debug(3, 50);
            for (int t = 0; t < 60; ++t) {
                s.step();
            }
            s.g->debug(65, 1);  // (none about)
            if (with) {
                s.g->debug(66, HARE + 16 * 8);
            }
            s.g->render(with ? b : a);
        }
        for (int y = COMPASS_Y + 14; y < games::H - 80; ++y) {  // (ahead, as behind_a_pine counts it)
            for (int x = games::W / 2 - 40; x <= games::W / 2 + 40; ++x) {
                m.px += a[y * games::W + x] != b[y * games::W + x];
            }
        }
        for (int t = 0; t < 30; ++t) {
            s.step();
        }
        s.g->debug(7, M_ALBUM);  // (the album's row for hares: "-" not seen)
        m.seen = strncmp(s.g->menu()->note[HARE / 2], "- ", 2) != 0;
        s.step(shut), s.step(shut);
        s.g->debug(7, M_RECORDS);  // (this land's kinds photographed, as the records card says)
        const int had = atoi(s.g->menu()->sub[1]);
        s.step(shut), s.step(shut);
        s.step(tap);
        for (int t = 0; t < 30; ++t) {
            s.step();
        }
        s.g->debug(7, M_RECORDS);
        m.photo = atoi(s.g->menu()->sub[1]) > had;
        s.step(shut), s.step(shut);
        return m;
    };
    const Rock &rk = cell.rk;
    const float yaw = games::TAU / 8, turned = yaw - 0.6f;
    const V3 fwd{sinf(yaw), 0, cosf(yaw)}, side{-cosf(yaw), 0, sinf(yaw)};
    const V3 at = rk.c - fwd * (0.7f * rk.r) + side * (0.5f * rk.r) - fwd * 8;
    const Met hidden = cell.rock ? meet(at, yaw) : Met{-1, true, true}, plain = meet(at, turned);
    printf("    a hare 8 m ahead, just before a rock %.2f m across: drawn %d px, seen %d, photographed %d; in plain view: drawn %d px, seen %d, photographed %d\n",
           double(2 * rk.r), hidden.px, hidden.seen, hidden.photo, plain.px, plain.seen, plain.photo);
    check(hidden.px == 0 && !hidden.seen && !hidden.photo && plain.px >= 4 && plain.seen && plain.photo,
          "an animal just before a rock the scenery draws over it is neither seen nor photographed; one in plain view is both");
}

// A truck saved on a river's dry bank loads where it stood, and one left there on its roof with a jack aboard is
// righted as it loads. World::water answers for 26 m either side of the river's line, its dry banks too, and the load
// took all of it for the river: such a save came back at its camp, hundreds of metres off, and on its roof it was towed
// and charged. (The first land's Pine Ridge and Birch Hollow, the pass between them open: in each, the first three dry
// banks every 23 m along the river, 7 to 22 m off its line, 0.5 m or more over the water and gentle; each resumed as the
// app resumes a save, on its wheels, then on its roof with two jacks.) In the river itself, as before: a truck saved in
// a ford comes back at its camp, on its roof it is towed, and in water deeper than any snorkel wades it is towed.
void river_banks()
{
    using namespace games::rb;
    constexpr int AT_SPOT_X = 522, AT_SPOT_Z = 526, AT_SPOT_YAW = 530;  // (SAVE_VERSION 15's)
    std::unique_ptr<World> w(new World);
    w->build(FIRST_LAND, 0);
    auto over = [&](float x, float z) {  // (the ground over the river's water there, under it below 0; off its band, 99)
        float level;
        return w->water(x, z, &level) ? w->ground(x, z) - level : 99.f;
    };
    struct Spot {
        float x, z;
    };
    Spot dry[6], ford{0, 0}, deep{0, 0};
    int n_dry = 0;
    bool fords = false, deeps = false;
    float low = 99, high = 0;  // (the dry banks' ground over the water)
    constexpr float OFF[8] = {-22, -16, -11, -7, 7, 11, 16, 22};  // (metres off the river's line)
    for (int reg = 0; reg < 2; ++reg) {
        for (float x = -HALF_W + 80; x < HALF_W - 80 && n_dry < 3 * (reg + 1); x += 23) {
            for (const float off : OFF) {
                const float z = w->river_z(reg, x) + off, o = over(x, z);
                if (region_at(z) == reg && o >= 0.5f && o < 99 && w->terrain(x, z).n.y >= 0.94f) {
                    dry[n_dry++] = {x, z};
                    low = std::min(low, o), high = std::max(high, o);
                    break;  // (one a stretch)
                }
            }
        }
    }
    for (float x = -HALF_W + 80; x < HALF_W - 80 && !(fords && deeps); x += 23) {  // (Pine Ridge's river: a ford, and over 1.2 m deep)
        for (float off = -6; off <= 6; off += 1) {
            const float z = w->river_z(0, x) + off, o = over(x, z);
            if (!fords && region_at(z) == 0 && o < -0.1f && o > -0.45f) {
                ford = {x, z}, fords = true;
            } else if (!deeps && region_at(z) == 0 && o < -1.25f) {
                deep = {x, z}, deeps = true;
            }
        }
    }
    Scene s;
    uint8_t blob[2048];
    memcpy(blob, s.blob, sizeof(blob));
    struct Back {
        char said[96] = "";
        float off = 0, up = 1;  // (the most it was off the spot and the least up: as loaded, and 3 s on)
        int marks = 0, owed = 0, jacks = 0;  // (the Marks the load took, what it put on the slate; the jacks left)
    };
    auto resumed = [&](Spot at, bool rolled) {
        memcpy(s.blob, blob, sizeof(blob));
        poke<float>(s.blob, AT_SPOT_X, at.x), poke<float>(s.blob, AT_SPOT_Z, at.z), poke<float>(s.blob, AT_SPOT_YAW, 0.7f);
        s.blob[AT_OPENED] = 2, s.blob[AT_ROLLED] = uint8_t(rolled), s.blob[AT_JACKS] = 2;
        Back b;
        s.load();
        snprintf(b.said, sizeof(b.said), "%s", s.hud().toast);
        for (int t = 0; t < 2; ++t) {
            const Where wh = where(*s.g);
            b.off = std::max(b.off, sqrtf((wh.x - at.x) * (wh.x - at.x) + (wh.z - at.z) * (wh.z - at.z))), b.up = std::min(b.up, wh.up);
            for (int i = 0; t == 0 && i < 90; ++i) {
                s.step();
            }
        }
        uint8_t after[2048];
        s.save(after);
        b.marks = peek<int32_t>(blob, AT_MARKS) - peek<int32_t>(after, AT_MARKS), b.owed = peek<int32_t>(after, AT_OWED) - peek<int32_t>(blob, AT_OWED);
        b.jacks = after[AT_JACKS];
        return b;
    };
    auto starts = [](const char *said, const char *with) {
        return !strncmp(said, with, strlen(with));
    };
    int left = 0, righted = 0;
    float most_off = 0, most_moved = 0, least_up = 1;
    char first[240] = "";
    for (int k = 0; k < n_dry; ++k) {
        const Back up = resumed(dry[k], false), roof = resumed(dry[k], true);
        const bool stood = starts(up.said, "Back where you left off in ") && up.off < 0.5f && up.up > 0.9f;
        const bool jacked = strstr(roof.said, ": righted with a jack (1 left)") && roof.marks == 0 && roof.owed == 0 && roof.jacks == 1 && roof.up > 0.9f &&
                            roof.off < 16;
        left += stood, righted += jacked;
        most_off = std::max(most_off, up.off), most_moved = std::max(most_moved, roof.off), least_up = std::min({least_up, up.up, roof.up});
        if (!(stood && jacked) && !first[0]) {
            snprintf(first, sizeof(first), " (%.1f, %.1f): \"%s\", on its roof \"%s\"", double(dry[k].x), double(dry[k].z), up.said, roof.said);
        }
    }
    const Back in_ford = resumed(ford, false), ford_roof = resumed(ford, true), in_deep = resumed(deep, false);
    printf("    %d dry banks of the river, %.1f to %.1f m over the water: %d loaded where they stood (the most %.2f m off), %d on their roof righted with a jack "
           "(the most %.1f m off; the least up %.2f)%s%s\n",
           n_dry, double(low), double(high), left, double(most_off), righted, double(most_moved), double(least_up), first[0] ? "; the first not" : "", first);
    printf("    in a ford (%.2f m deep): \"%s\", on its roof \"%s\"; in %.2f m of water: \"%s\"\n", double(-over(ford.x, ford.z)), in_ford.said, ford_roof.said,
           double(-over(deep.x, deep.z)), in_deep.said);
    check(n_dry == 6 && left == n_dry, "a truck saved on a river's dry bank loads where it stood, on its wheels, not at its camp");
    check(n_dry == 6 && righted == n_dry, "one saved on its roof on a river's dry bank, a jack aboard, is righted there as it loads, not towed");
    check(fords && deeps && starts(in_ford.said, "Back at ") && starts(ford_roof.said, "Left on its roof. Towed to ") && starts(in_deep.said, "Left in deep water. Towed to "),
          "one saved in the river as before: in a ford back at its camp, towed from it on its roof, and towed from deep water");
}

// A dear part waiting for its second tap (1000 Marks or more) keeps its row's words whole. The row's note said "Tap
// again: buy", which left too little of the row for "Suspension: Remote reservoir" (on every truck), "Suspension: Long
// travel" and the Jackal's "Engine: 2.5, bigger turbo": 11 of the 70 such rows were cut to an ellipsis for the five
// seconds it waits. Each truck, each part's tier whose next costs 1000 Marks or more, Marks enough: the garage's row
// tapped once, its card measured as the app draws it, then tapped again: the part is fitted.
void dear_parts_whole()
{
#ifdef APP_FONT
    using namespace games::rb;
    constexpr int AT_VEHICLE = 512, AT_VEHICLES = 513;  // (the truck driven, the trucks owned)
    Scene s;
    uint8_t blob[2048];
    memcpy(blob, s.blob, sizeof(blob));
    int asked = 0, cut = 0, fitted = 0;
    char first[160] = "";
    for (int v = 0; v < NTRUCKS; ++v) {
        for (int p = 0; p < NPARTS; ++p) {
            for (int t = 0; t < 3; ++t) {
                if (PARTS[p].price[t + 1] < 1000) {
                    continue;
                }
                memcpy(s.blob, blob, sizeof(blob));
                uint8_t tiers[NPARTS] = {};
                tiers[p] = uint8_t(t);
                memcpy(s.blob + AT_TIERS, tiers, NPARTS);
                s.blob[AT_VEHICLE] = uint8_t(v), s.blob[AT_VEHICLES] = 31;
                poke<int32_t>(s.blob, AT_MARKS, 9999);
                s.load();
                s.g->debug(7, p < 5 ? M_GARAGE : M_GARAGE2);
                Input tap;
                tap.choice = p % 5;
                s.step(tap);  // (once: it waits for the second)
                const games::Menu *m = s.g->menu();
                const char *c = m && m->open ? card_cut(*m) : "no card";
                ++asked, cut += c != nullptr;
                if (c && !first[0]) {
                    snprintf(first, sizeof(first), ", the first \"%s\" beside \"%s\"", c, m && m->open ? m->note[p % 5] : "");
                }
                s.step(tap);  // (again: fitted)
                uint8_t after[2048];
                s.save(after);
                fitted += after[AT_TIERS + p] == t + 1;
            }
        }
    }
    printf("    %d dear parts' rows waiting for their second tap: %d cut%s; %d fitted on the second tap\n", asked, cut, first, fitted);
    check(asked == 70 && cut == 0 && fitted == asked, "a dear part's row waiting for its second tap keeps its words whole, and the second tap fits it");
#else
    printf("    (the app's font is not beside the engine: the words not measured)\n");
#endif
}

int main()
{
    printf("Ridgeback:\n");
    pilot();
    played();
    scanned();
    lands();
    records();
    storm_pay();
    job_slots();
    tow_on_load();
    tow_change();
    self_reliant();
    standing();
    trail_pay();
    pennant();
    newer_save();
    ending();
    board_times();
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
    held();
    puffs();
    mapped();
    words();
    landings();
    low_sounds();
    ranked();
    thunder();
    star_and_radio();
    hisses();
    winch();
    engine();
    run_mood();
    wild_sounds();
    trucks();
    driving();
    summit_names();
    trails_by_name();
    trail_records_by_name();
    board_stamps();
    board_times_by_shape();
    flag_set_downs();
    land_history();
    land_weather_and_places();
    one_sun();
    salvage();
    family_end();
    older_build();
    damaged_numbers();
    crank_waits();
    new_land_messages();
    other_build();
    board_kept();
    hud_speed();
    tow_parts_said();
    counted_one();
    grip_dots();
    far_outlines();
    flag_set_downs_in_storms();
    falls_by_their_rivers();
    falls_heard();
    storm_front();
    gale_trunk();
    named_looks();
    rare_animals();
    calls_over_falls();
    album_kept();
    expedition_complete();
    land_numbers_alike();
    postcards_taken();
    trunk_stays_behind();
    album_later_kinds();
    passport_rows();
    land_card_back();
    outlines_go_first();
    settings_note();
    vibe_button();
    photo_lines();
    unsaved_lines();
    log_ring();
    falls_trail_ends();
    wreck_hauled_card();
    animals_as_drawn();
    needle_over_subject();
    standing_said();
    test_mode();
    marks_past_nought();
    no_time_steps();
    two_lines();
    knock_reports();
    slate_kept();
    summits_in_the_land();
    trail_ends_past_passes();
    set_downs_short_of_passes();
    parked_on_slopes();
    passer_by_on_wheels();
    behind_a_pine();
    camps_on_wheels();
    before_a_rock();
    river_banks();
    dear_parts_whole();
    printf(failures ? "%d checks failed\n" : "all checks passed\n", failures);
    return failures ? 1 : 0;
}
