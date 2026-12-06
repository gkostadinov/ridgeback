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

// The new expedition card's rows end an expedition only on a second tap within 5 s: the first says so and has it
// saved as it stands (the app sets that save aside as the last expedition when ridgeback_ended() says, once); a tap
// after 5 s, or after the card was closed, is a first tap again.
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
    over.choice = 1, closed.choice = -2;  // start over from scratch; the card's way out
    auto tap = [&](const Input & in) {
        g->step(DT, in);
        return g->take_events();
    };
    g->debug(7, 8);  // the new expedition card (M_CONFIRM)
    const uint32_t ev = tap(over);
    const games::Menu *m = g->menu();
    const bool asked = m && m->open && !strcmp(m->note[1], "Tap again: it ends") && (ev & games::EV_SAVE) && land() == first && !games::ridgeback_ended(*g);
    for (int i = 0; i < 6 * 30; ++i) {  // (6 s, the card up: the tap waited for goes)
        tap(none);
    }
    const bool lapsed = !m->note[1][0];
    tap(over);
    tap(closed);
    g->debug(7, 8);
    tap(over);
    const bool kept = land() == first && !games::ridgeback_ended(*g);  // (a tap after 5 s, then one after the card closed: first taps)
    const uint32_t ev2 = tap(over);
    const bool ended = land() != first && (ev2 & games::EV_SAVE) && games::ridgeback_ended(*g) && !games::ridgeback_ended(*g);
    printf("    asked %d, lapsed %d, kept %d, ended %d\n", asked, lapsed, kept, ended);
    check(asked && lapsed && kept && ended, "start over and a new land end the expedition only on a second tap within 5 s");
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
        for (int t = 0; g->debug(8, t * 100000 + 600 + t); ++t) {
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

int main()
{
    printf("Ridgeback:\n");
    pilot();
    played();
    scanned();
    lands();
    records();
    newer_save();
    ending();
    board_times();
    printf(failures ? "%d checks failed\n" : "all checks passed\n", failures);
    return failures ? 1 : 0;
}
