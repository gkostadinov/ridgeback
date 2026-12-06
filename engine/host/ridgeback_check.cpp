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
#include <string.h>

#include <algorithm>
#include <chrono>

#include "game_ridgeback.h"
#include "games_audio.h"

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

// A landing felt as hard as it was (Hud::thud, the motor's strength): a hop light, a long drop full (the truck dropped
// where it stands, as the developer's command 94 has it).
void landings()
{
    auto g = games::make_ridgeback();
    g->reset(1, false);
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

int main()
{
    printf("Ridgeback:\n");
    pilot();
    played();
    scanned();
    lands();
    records();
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
    printf(failures ? "%d checks failed\n" : "all checks passed\n", failures);
    return failures ? 1 : 0;
}
