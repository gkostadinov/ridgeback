// SPDX-License-Identifier: Apache-2.0
// Ridgeback's light and weather, its driving and what happens as it drives (the class: ridgeback_game.h).
#include "ridgeback_game.h"

#include "games_audio.h"

namespace games {
namespace rb {

// ---- light, weather ------------------------------------------------------------------------------

const Temper *land_temper(uint32_t seed, int lands)
{
    static constexpr Temper T[4] = {
        {"settled", 0.5f, 0.5f},  // (few storms, little rain)
        {"showery", 1.f, 2.f},    // (rain, or snow, often)
        {"stormy", 2.f, 1.f},     // (a storm most days)
        {"wild", 2.f, 2.f},       // (storms and showers often)
    };
    if (lands < 4) {
        return nullptr;
    }
    uint32_t h = (seed ^ 0x7F4A7C15u) * 0x85EBCA6Bu;
    h ^= h >> 13, h *= 0xC2B2AE35u;
    return &T[h >> 30];
}

// The weather report a camp gives: a storm blowing now and how long it has left, else when the next comes (the time of
// day it is due, today or tomorrow, and the hours to it: an hour a game minute), else fair.
void Ridgeback::forecast(char *out, int n) const
{
    const float hour = DAY / 24;
    if (storm_t_ >= 0) {
        snprintf(out, size_t(n), "A %s now: over in about %d h", storm_name(), std::max(1, int((storm_len_ - storm_t_) / hour + 0.5f)));
        return;
    }
    if (storm_wait_ > DAY) {
        snprintf(out, size_t(n), "%s", tod_ + storm_wait_ / DAY < 2 ? "Fair: no storm till tomorrow" : "Fair: no storm for a day or more");
        return;
    }
    const float at = tod_ + storm_wait_ / DAY, part = fmodf(at, 1);  // (from the start of today)
    const bool late = (at >= 0.9f && at < 1.25f) || (at < 0.25f);
    const char *when = late ? "tonight" : at < 1 ? (part < 0.5f ? "this morning" : part < 0.75f ? "this afternoon" : "this evening")
                       : part < 0.5f ? "tomorrow morning" : part < 0.75f ? "tomorrow afternoon" : part < 0.9f ? "tomorrow evening" : "tomorrow night";
    snprintf(out, size_t(n), "A %s %s (in %d h)", storm_name(), when, std::max(1, int(storm_wait_ / hour + 0.5f)));
}

void Ridgeback::storm_step(float dt)
{
    static const char *const COMING[NREGIONS] = {
        "A thunderstorm is coming in. Ride it out for a bonus, or wait at a camp",
        "A gale is rising: the gusts will shove the truck. Ride it out for a bonus",
        "A sandstorm is coming: the land will vanish. Keep to the trail lamps",
        "A blizzard is coming: a white-out. Keep to the trail lamps",
    };
    if (storm_t_ < 0) {
        if (demo_ || (storm_wait_ -= dt) > 0) {
            weather_.storm = std::max(0.f, weather_.storm - dt / 20);
            // its last two minutes: its front coming up the sky upwind, said as it shows; in a thunderstorm or a gale,
            // lightning far off in it now and then (more often as it comes), a soft rumble some seconds after
            weather_.front = demo_ ? 0.f : smoothstep(120, 0, storm_wait_);
            if (weather_.front <= 0) {
                storm_told_ = false;  // (put off by a rest or a new land: said again as it shows)
            } else if (!storm_told_) {
                storm_told_ = true;
                toast("%s", COMING[std::clamp(region_, 0, NREGIONS - 1)]);
                events_ |= EV_WARN;
            }
            if (weather_.front > 0.3f && (region_ == PINE || region_ == AUTUMN) && (flash_wait_ -= dt) <= 0) {
                const int at = int(storm_wait_ * 8);  // (its own dice: the game's stream left as it was)
                flash_wait_ = (7 + 11 * hash2(at, 5, 93)) * (1.4f - weather_.front);
                weather_.far_flash = 1;
                thunder_in_ = 3 + 4 * hash2(at, 6, 94), thunder_far_ = true;
            }
            return;
        }
        storm_t_ = 0, storm_len_ = rng_.range(240, 360), storm_run_ = 0, flash_wait_ = rng_.range(2, 6);
        if (!storm_told_) {  // (one come at once, unseen: said now)
            toast("%s", COMING[std::clamp(region_, 0, NREGIONS - 1)]);
            events_ |= EV_WARN;
        }
        storm_told_ = false;
    }
    storm_t_ += dt;
    // building a minute, raging, clearing a minute; its front gone into it as it builds
    const float s = std::min(smoothstep(0, 60, storm_t_), smoothstep(storm_len_, storm_len_ - 60, storm_t_));
    weather_.storm = s;
    weather_.front = std::min(weather_.front, storm_t_ < 60 ? 1 - s : 0.f);
    if (s > 0.6f && !menu_.open && !map_open_) {
        storm_run_ += fabsf(truck_.speed()) * dt;  // (driven while it raged)
    }
    // lightning in a thunderstorm and a gale's rain: a flash now and then, its thunder after (later, further off:
    // past ~500 m, 1.4 s, only a low rumble)
    if (s > 0.5f && (region_ == PINE || region_ == AUTUMN) && (flash_wait_ -= dt) <= 0) {
        flash_wait_ = rng_.range(5, 14);
        weather_.flash = 1;
        thunder_in_ = rng_.range(0.3f, 3.f);
        thunder_far_ = thunder_in_ > 1.4f;
    }
    if (storm_t_ >= storm_len_) {
        storm_t_ = -1, storm_wait_ = rng_.range(1.f, 3.f) * DAY / storms();
        weather_goal_ = Weather{}, weather_wait_ = rng_.range(120, 240);  // (it clears)
        if (storm_run_ >= 300) {
            const int pay = std::min(260, 60 + int(storm_run_ / 10));
            earn(pay);  // (as all pay: half to the slate while there is one)
            rep_ += 8;
            toast("Weathered the %s: +%d Marks, +8 reputation", storm_name(), pay);
            events_ |= EV_LEVEL | EV_SAVE;
        } else {
            toast("The %s has passed", storm_name());
        }
        if (region_ == AUTUMN && !demo_ && fell_trunk(uint32_t(storm_wait_))) {  // a gale leaves a tree down
            static const char *const WAY[8] = {"north", "north-east", "east", "south-east", "south", "south-west", "west", "north-west"};
            const V3 d = (fallen_.root + fallen_.top) * 0.5f - truck_.p;
            toast("The gale brought a tree down across a trail to the %s: winch it clear", WAY[int(fmodf(atan2f(d.x, d.z) / TAU * 8 + 8.5f, 8))]);
            events_ |= EV_SAVE;
        }
        return;
    }
    // what it brings: the region's weather at its full, held while it lasts
    weather_goal_ = Weather{};
    switch (region_) {
    case DESERT:
        weather_goal_.dust = 1;
        break;
    case SNOW:
        weather_goal_.snow = weather_goal_.cloud = 1;
        break;
    case AUTUMN:
        weather_goal_.cloud = 1, weather_goal_.rain = 0.5f;
        break;
    default:
        weather_goal_.rain = weather_goal_.cloud = 1;
    }
    weather_wait_ = std::max(weather_wait_, 30.f);
}

void Ridgeback::weather_step(float dt)
{
    storm_step(dt);
    weather_.flash = std::max(0.f, weather_.flash - dt * 5);
    weather_.far_flash = std::max(0.f, weather_.far_flash - dt * 4);
    if (thunder_in_ >= 0 && (thunder_in_ -= dt) < 0) {  // (a storm still coming: only its rumble, no crack, no shake)
        events_ |= storm_t_ < 0 ? uint32_t(EV_RUMBLE) : EV_THUNDER | (thunder_far_ ? uint32_t(EV_RUMBLE) : 0u);
    }
    // the ground as the weather leaves it: rain soaks it (a storm's in seconds, a shower's in minutes) and it dries
    // over minutes; a sandstorm drifts loose sand over it, a snowfall leaves it deep; both settle after
    {
        const float stm = weather_.storm;
        auto toward = [&](float & c, float up, float down) {
            c = clampf(c + dt * (up > 0 ? up : -down), 0, 1);
        };
        toward(world_.wet, weather_.rain * (0.003f + 0.04f * stm), 0.008f);  // (a shower dampens it, a storm soaks it; dry in ~2 min)
        toward(world_.drift, weather_.dust * stm * 0.03f, 0.003f);
        toward(world_.fresh, weather_.snow * (0.006f + 0.03f * stm), 0.003f);
        const float cond[3] = {world_.wet, world_.drift, world_.fresh};
        static const char *const SAID[3] = {"The rain has soaked the ground: the trails are mud now, slower and slick",
                                            "Sand has drifted over the trails: soft going till it settles",
                                            "Fresh snow lies deep: slower going till it packs down"
                                           };
        static const int WHERE[3] = {-1, DESERT, SNOW};  // (soaked: in the woods)
        for (int k = 0; k < 3; ++k) {
            const bool here = WHERE[k] < 0 ? region_ != DESERT && region_ != SNOW : region_ == WHERE[k];
            if (cond[k] > 0.6f && here && !(ground_told_ >> k & 1) && !demo_) {
                ground_told_ |= uint8_t(1 << k);
                toast("%s", SAID[k]);
            } else if (cond[k] < 0.2f) {
                ground_told_ &= uint8_t(~(1 << k));
            }
        }
    }
    // a sandstorm's and a blizzard's sheets of sand and snow, sweeping low across the ground round the truck on the
    // wind (they count against the dust's budget like any cloud)
    if (weather_.storm > 0.3f && (region_ == DESERT || region_ == SNOW) && !demo_) {
        const V3 wn = wind_now();
        const V3 up_wind = norm(V3{wn.x, 0, wn.z} + V3{1e-3f, 0, 0}) * -1.f;
        for (sheet_due_ += dt * 9 * weather_.storm; sheet_due_ >= 1; sheet_due_ -= 1) {
            const float a = fx_.rng.range(-1.3f, 1.3f), r = fx_.rng.range(6, 24);
            const V3 dir = norm(up_wind * cosf(a) + V3{-up_wind.z, 0, up_wind.x} * sinf(a));
            V3 at = cam_.pos + dir * r;
            at.y = world_.ground(at.x, at.z) + fx_.rng.range(0.3f, 1.6f);
            const bool sand = region_ == DESERT;
            fx_.emit(sand ? FX_DUST : FX_POWDER, at, wn + V3{0, fx_.rng.range(0, 0.6f), 0}, fx_.rng.range(0.8f, 1.6f), fx_.rng.range(2.5f, 4.f),
                     sand ? 0xC48A58 : 0xF0F4F8, 1, 0.5f);
        }
    }
    if ((gust_wait_ -= dt) <= 0) {
        gust_to_ = rng_.f(), gust_wait_ = rng_.range(0.6f, 2.5f);
    }
    gust_ += (gust_to_ - gust_) * std::min(1.f, dt * 2);
    truck_.push = storm_push(wind_now(), gust_);
    weather_wait_ -= dt;
    if (weather_wait_ <= 0) {
        weather_wait_ = rng_.range(120, 240);
        weather_goal_ = Weather{};
        const float r = rng_.f();
        const Temper *t = land_temper(world_.seed(), lands_);
        const float showers = t ? t->showers : 1.f;  // (a later land's: more often, or fewer)
        desert_shower_ = region_ == DESERT && r > 0.9f;  // (one turn of the mesas' weather in ten: a shower of their own)
        switch (region_) {
        case DESERT:
            weather_goal_.dust = r < 0.3f ? 1.f : 0;
            weather_goal_.rain = desert_shower_ ? 0.6f : 0.f, weather_goal_.cloud = desert_shower_ ? 1.f : 0.f;
            if (desert_shower_ && !demo_) {
                toast("A shower over the mesas: their tortoises come out after rain");
            }
            break;
        case SNOW:
            weather_goal_.cloud = r < std::min(0.9f, 0.7f * showers) ? 1.f : 0;
            weather_goal_.snow = r < std::min(0.8f, 0.42f * showers) ? 1.f : 0;
            break;
        default:
            weather_goal_.cloud = r < std::min(0.9f, 0.5f * showers) ? 1.f : 0;
            weather_goal_.rain = r < std::min(0.8f, 0.25f * showers) ? 1.f : 0;
        }
    }
    auto ease = [&](float & v, float goal) {
        v += clampf(goal - v, -dt / 20, dt / 20);
    };
    ease(weather_.rain, region_ == SNOW || (region_ == DESERT && !desert_shower_) ? 0 : weather_goal_.rain);
    dry_t_ = weather_.rain > 0.25f && region_ == DESERT ? 0.f : std::min(dry_t_ + dt, 1e6f);
    ease(weather_.snow, region_ == SNOW ? weather_goal_.snow : 0);
    ease(weather_.dust, region_ == DESERT ? weather_goal_.dust : 0);
    ease(weather_.cloud, std::max(weather_goal_.cloud, std::max(weather_.rain, weather_.snow)));
    // what fills the air
    const float st = weather_.storm;  // (a storm fills the air thicker)
    if (weather_.rain > 0.1f) {
        mote_ = MOTE_RAIN, motes_ = int(380 * weather_.rain + 160 * st);
    } else if (weather_.snow > 0.1f || region_ == SNOW) {
        mote_ = MOTE_SNOW, motes_ = int(40 + 300 * weather_.snow + 140 * st);
    } else if (weather_.dust > 0.1f || region_ == DESERT) {
        mote_ = MOTE_DUST, motes_ = int(20 + 140 * weather_.dust + 220 * st);
    } else if (region_ == AUTUMN) {
        mote_ = MOTE_LEAF, motes_ = 50;
    } else {
        mote_ = MOTE_DUST, motes_ = 16;
    }
    // (wet tyres a little; the ground's own state does the rest: World::grip)
    world_.grip_k = grip_base_ * (1 - 0.05f * weather_.rain) * (boards_t_ > 0 ? 1.9f : 1.f);  // (traction boards: grip on anything)
}

// A gale's trunk down across a woodland trail near the truck (in its region, 50-260 m off: never seen coming down): a
// piece of trail in the woods (three trees or more within 16 m), straight 10 m either way, the root plate 4.2 m off its
// middle one side, the crown 5.6 m off the other (both off any trail), on ground even along it (within 0.35 m of
// straight, under 18 degrees end to end), clear of trees, rocks, markers, places, crossings, breaks, ledges and water.
// The pieces tried in an order the salt deals, the first fit one taken (each as likely; a few tried, not all: a one-off
// search, kept short). None while the last one is on the winch.
bool Ridgeback::fell_trunk(uint32_t salt)
{
    if (fallen_.hooked) {
        return false;  // (it stays where the chain holds it)
    }
    constexpr float ROOT = 4.2f, CROWN = 5.6f, LEN = ROOT + CROWN;
    const V3 *pts = world_.trail_points();
    const int dice = int(salt & 0xFFFF);
    auto off_line = [](V3 p, V3 a, V3 b) {  // (how far p is from the line a-b, flat)
        const float dx = b.x - a.x, dz = b.z - a.z, t = clampf(((p.x - a.x) * dx + (p.z - a.z) * dz) / (dx * dx + dz * dz + 1e-4f), 0, 1);
        return sqrtf(sq(p.x - a.x - dx * t) + sq(p.z - a.z - dz * t));
    };
    constexpr int N = 16;
    int ids[N], n = 0;
    float keys[N], last = -1;
    for (int tries = 0; tries < 48; ++tries) {
        if (tries % N == 0) {  // (the next sixteen pieces in the salt's order, in one look along the trails)
            n = 0;
            for (int c = 0; c < world_.trail_count(); ++c) {
                const int j = world_.trail_next(c);
                if (j < 0 || flat_dist(pts[c], pts[j]) < 4) {
                    continue;
                }
                const float h = hash2(c, dice, 72), d = flat_dist((pts[c] + pts[j]) * 0.5f, truck_.p);
                if (h > last && (n < N || h < keys[n - 1]) && d >= 50 && d <= 260 && region_at((pts[c].z + pts[j].z) * 0.5f) == region_) {
                    int k = std::min(n, N - 1);
                    for (; k > 0 && keys[k - 1] > h; --k) {
                        keys[k] = keys[k - 1], ids[k] = ids[k - 1];
                    }
                    keys[k] = h, ids[k] = c, n = std::min(n + 1, N);
                }
            }
            if (n == 0) {
                return false;
            }
            last = keys[n - 1];
        }
        if (tries % N >= n) {
            return false;
        }
        const int i = ids[tries % N], j = world_.trail_next(i);
        const V3 m = (pts[i] + pts[j]) * 0.5f;
        const V3 way = norm(V3{pts[j].x - pts[i].x, 0, pts[j].z - pts[i].z}), side{way.z, 0, -way.x};
        const float sgn = hash2(i, dice, 71) < 0.5f ? 1.f : -1.f;
        V3 root = m + side * (ROOT * sgn), top = m - side * (CROWN * sgn);
        bool ok = world_.trail_distance(root.x, root.z) > 3 && world_.trail_distance(top.x, top.z) > 3;
        for (float s : {
                    -10.f, 10.f
                }) {  // (the trail straight through it, 10 m either way: square across it)
            const V3 p = m + way * s;
            ok = ok && world_.trail_distance(p.x, p.z) < 1.5f;
        }
        for (int s = 0; ok && s < world_.site_count(); ++s) {
            ok = flat_dist(world_.site(s).p, m) > 30;
        }
        for (int c = 0; ok && c < world_.crossing_count(); ++c) {
            ok = flat_dist(world_.crossing(c).p, m) > world_.crossing(c).span + 14;
        }
        for (int l = 0; ok && l < world_.ledge_count(); ++l) {
            const Ledge &e = world_.ledge(l);
            ok = m.x < e.x0 - 8 || m.x > e.x1 + 8 || m.z < e.z0 - 8 || m.z > e.z1 + 8;
        }
        for (int k = 0; ok && k < world_.post_count(); ++k) {
            ok = off_line(world_.post(k), root, top) > 2;
        }
        float level;
        for (const V3 &p : {
                    root, m, top
                }) {
            ok = ok && !world_.water(p.x, p.z, &level) && world_.in_break(p.x, p.z, 4) < 0 && world_.stream_at(p.x, p.z) < 0;
        }
        float g[7];
        for (int k = 0; ok && k < 7; ++k) {  // (the ground along it: even enough to lie on)
            const V3 p = root + (top - root) * (float(k) / 6);
            g[k] = world_.ground(p.x, p.z);
            ok = k < 6 || fabsf(g[6] - g[0]) < LEN * 0.32f;
        }
        for (int k = 1; ok && k < 6; ++k) {
            ok = fabsf(g[k] - mixf(g[0], g[6], float(k) / 6)) < 0.35f;
        }
        int trees = 0, kind = 0;
        float nearest = 1e9f;
        const int b0 = int(floorf((m.x - 16) / (CELL * 3))), b1 = int(floorf((m.x + 16) / (CELL * 3)));
        const int c0 = int(floorf((m.z - 16) / (CELL * 3))), c1 = int(floorf((m.z + 16) / (CELL * 3)));
        for (int bj = c0; ok && bj <= c1; ++bj) {
            for (int bi = b0; ok && bi <= b1; ++bi) {
                Tree t;
                if (world_.tree_in(bi, bj, &t) && t.kind != 2 && t.kind != 3) {  // (no cactus, no bush)
                    const float td = flat_dist(t.base, m);
                    trees += td < 16;
                    ok = off_line(t.base, root, top) > 1.3f && flat_dist(t.base, root) > 2;
                    if (td < nearest) {
                        nearest = td, kind = t.kind == 1 ? 1 : 0;
                    }
                }
            }
        }
        ok = ok && trees >= 3;
        for (int k = 0; ok && k <= 10; ++k) {  // (no boulder in its way)
            const V3 p = root + (top - root) * (float(k) / 10);
            const int ci = int(floorf(p.x / CELL)), cj = int(floorf(p.z / CELL));
            for (int cj2 = cj - 1; ok && cj2 <= cj + 1; ++cj2) {
                for (int ci2 = ci - 1; ok && ci2 <= ci + 1; ++ci2) {
                    Rock r;
                    ok = !world_.rock_in(ci2, cj2, &r) || off_line(r.c, root, top) > r.r + 0.4f;
                }
            }
        }
        if (ok) {
            root.y = g[0], top.y = g[6];
            fallen_ = Fallen{};
            fallen_.root = root, fallen_.top = top, fallen_.day = days_, fallen_.kind = uint8_t(kind), fallen_.on = true;
            return true;
        }
    }
    return false;
}

// A fallen trunk: on the winch, swung round on its root while the cable strains, to lie along the trail on the pull's
// side (a quarter turn in about six seconds; held while the truck is in its way, said); off the trail, paid. Gone the
// morning after it came down (cleared away), once the truck is 60 m off it.
void Ridgeback::fallen_step(float dt)
{
    Fallen &f = fallen_;
    if (!f.on) {
        return;
    }
    if (!f.hooked) {
        if ((days_ > f.day + 1 || (days_ > f.day && tod_ > 0.25f)) && flat_dist((f.root + f.top) * 0.5f, truck_.p) > 60) {
            f = Fallen{};
        }
        return;
    }
    if (!truck_.winch_on) {
        f.hooked = false;
        return;
    }
    const V3 hook = truck_.at(truck_.winch_mount);
    if (truck_.tension > 0.3f * truck_.winch_force || (truck_.reeling && flat_dist(truck_.anchor, hook) < 3)) {
        const V3 u{f.top.x - f.root.x, 0, f.top.z - f.root.z};
        const float left = fallen_turn(hook - truck_.anchor), a = clampf(left, -dt * (PI / 2) / 6, dt * (PI / 2) / 6);
        const V3 to = f.root + V3{u.x * cosf(a) - u.z * sinf(a), 0, u.x * sinf(a) + u.z * cosf(a)};
        if (fallen_hits(to, 1.6f)) {
            if (!f.blocked) {
                toast("The trunk swings round into the truck: let the winch go, back off a few metres");
            }
            f.blocked = true;
        } else {
            f.top = {to.x, world_.ground(to.x, to.z), to.z};
            f.swung = fabsf(left - a) < 0.01f ? 1.f : clampf(1 - fabsf(left - a) / (PI / 2), 0, 0.99f);
            truck_.anchor = fallen_hook();
            if (fx_.rng.f() < dt * 6) {  // (leaves and earth thrown up as its crown drags round)
                fx_.emit(FX_GRIT, f.top + V3{0, 0.3f, 0}, V3{fx_.rng.range(-1, 1), fx_.rng.range(1, 2.5f), fx_.rng.range(-1, 1)}, 0.04f, 0.8f,
                         world_.surface_look(uint8_t(GROUND + NMATS * region_at(f.top.z))).soil);
            }
        }
    }
    if (f.swung >= 1) {
        const int pay = int(40 * REGION_PAY[region_at(f.root.z)]);
        earn(pay);
        rep_ += 2;
        f.hooked = false;
        truck_.winch_on = truck_.reeling = false;
        toast("The trail is clear: +%d Marks from the rangers, +2 reputation", pay);
        events_ |= EV_POWER | EV_CLUNK | EV_SAVE;
    }
}

float Ridgeback::fallen_turn(V3 pull) const  // (to lie along the trail, the pull's way along it)
{
    const Fallen &f = fallen_;
    V3 way{0, 0, 1};
    world_.trail_distance(f.root.x, f.root.z, &way);
    const V3 u{f.top.x - f.root.x, 0, f.top.z - f.root.z}, goal = way * (dot(way, pull) < 0 ? -1.f : 1.f);
    return atan2f(u.x * goal.z - u.z * goal.x, u.x * goal.x + u.z * goal.z);
}

bool Ridgeback::fallen_hits(V3 top, float room) const  // (of the truck's two ends, as collide() has them)
{
    const V3 r = fallen_.root, ab{top.x - r.x, 0, top.z - r.z};
    for (float z : {
                1.1f, -1.1f
            }) {
        const V3 c = truck_.at({0, 0.5f, z});
        const float t = clampf(((c.x - r.x) * ab.x + (c.z - r.z) * ab.z) / (ab.x * ab.x + ab.z * ab.z + 1e-4f), 0, 1);
        if (sq(c.x - r.x - ab.x * t) + sq(c.z - r.z - ab.z * t) < sq(room)) {
            return true;
        }
    }
    return false;
}

void Ridgeback::set_light(View *v) const
{
    const Blend B = blend_at(truck_.p.z);
    const Palette &a = palette(B.a), &b = palette(B.b);
    auto mixp = [&](uint32_t pa, uint32_t pb) {
        return B.k <= 0 ? pa : mixhex(pa, pb, B.k);
    };
    const float e = sun_elevation(), night = dusk(), golden = smoothstep(0.45f, 0.08f, e) * (1 - night);
    const float storm = weather_.storm, flash = weather_.flash > 0.6f ? 1.f : weather_.flash * 0.8f;  // (a strike, a flicker after)
    const float overcast = std::min(0.95f, weather_.cloud * 0.65f + weather_.rain * 0.2f + storm * 0.3f);
    // one sun over the whole land, by the clock: up in the east at six, in the south at noon, down in the west at six
    // (the compass's east is +x, its north +z); by night the moon goes on round from where the sun went down
    const float az = PI / 2 + (tod_ - 0.25f) * TAU;
    const float el = std::max(0.12f, fabsf(e) * 0.95f);  // the moon lights the night from about where the sun was
    Light &l = v->light;
    l.sun = norm(V3{sinf(az) * cosf(el), sinf(el), cosf(az) * cosf(el)});
    const uint32_t day_sun = mixp(a.sun_col, b.sun_col), day_amb = mixp(a.amb_col, b.amb_col);
    l.sun_col = mixc(mixc(c3(day_sun), c3(0xFF9A58), golden * 0.8f), c3(0x8090C0), night);
    l.amb_col = mixc(c3(day_amb), c3(0x5A6A9A), night * 0.85f);
    const float moon = night * vista_cam_;  // (a view by night: the moon's light, enough to see the land below)
    l.sun_k = mixf(a.sun_k, b.sun_k, B.k) * (1 - overcast) * (1 - 0.7f * night + 0.45f * moon);
    l.amb_k = mixf(a.amb_k, b.amb_k, B.k) * (1 + overcast * 0.25f) * (1 - 0.45f * night + 0.35f * moon) * (1 - 0.25f * storm) + 1.2f * flash;
    l.amb_col = mixc(l.amb_col, C3{215, 222, 255}, flash);
    // (the sun gone behind a storm front coming up the sky: the land in its shadow)
    const V3 upwind = wind_in(0.5f, 0, 0) * -1.f, front_dir = norm(V3{upwind.x, 0, upwind.z});
    if (weather_.front > 0) {
        const float c = (l.sun.x * front_dir.x + l.sun.z * front_dir.z) / (sqrtf(l.sun.x * l.sun.x + l.sun.z * l.sun.z) + 1e-4f);
        const float top = 0.03f + 0.24f * weather_.front;  // (as high as the sky draws it)
        l.sun_k *= 1 - 0.75f * weather_.front * smoothstep(0.55f, 0.9f, c) * smoothstep(top + 0.05f, top - 0.05f, l.sun.y);
    }
    uint32_t haze = mixp(a.haze, b.haze);
    haze = mixhex(haze, 0xF0A070, golden * 0.45f);
    haze = mixhex(haze, 0xA8B0BA, overcast * 0.6f);
    haze = mixhex(haze, 0xD89A60, weather_.dust * 0.7f);
    // a storm's own air: a sandstorm's rust, a blizzard's white, a gale's grey-brown, a thunderstorm's slate
    static const uint32_t STORM_HAZE[NREGIONS] = {0x5E6874, 0x8E8A7C, 0xB4723E, 0xDDE2EA};
    haze = mixhex(haze, STORM_HAZE[std::clamp(region_, 0, NREGIONS - 1)], storm * 0.75f);
    haze = mixhex(haze, 0xD8DCF0, flash * 0.5f);
    haze = mixhex(haze, 0x1C2440, night * (1 - 0.35f * vista_cam_));
    l.haze = haze;
    const float lights = 0.55f + 0.12f * float(tiers_[P_LIGHTS]);
    // the near land is drawn to 38 m: without the far land the haze closes in before it; with it, the
    // haze thins out to the far land's edge (weather and night still pull it in)
    const float dark = night * (1 - 0.8f * vista_cam_);  // (the headlamps' reach, but not in a moonlit view)
    // (a storm closes the land in: a sandstorm and a blizzard to a few tens of metres)
    const float closing = storm * (region_ == DESERT || region_ == SNOW ? 0.55f : 0.3f);
    const float clear = (1 - 0.3f * weather_.rain - 0.45f * weather_.dust - 0.3f * weather_.snow) * mixf(1, lights, dark) * (1 - closing);
    l.fog0 = mixf(a.fog0, b.fog0, B.k) * 0.8f * (1 - 0.4f * weather_.rain - 0.5f * weather_.dust - 0.35f * weather_.snow) * mixf(1, lights, dark) * (1 - closing);
    l.fog1 = std::min(Scenery::DRAW - 2, mixf(a.fog1, b.fog1, B.k) * 0.82f) * clear;
    const float ff = clock_us ? fog_far_ : far_;
    if (ff > Scenery::DRAW + 8) {  // the haze thins out to the outer ring's edge (the land past the far land)
        const float vista = smoothstep(Scenery::DRAW + 8, FAR_MAX, ff);
        l.fog0 = mixf(l.fog0, l.fog0 * 1.4f, vista);
        l.fog1 = std::max(l.fog1, std::min(Scenery::OUTER_MAX, ff + Scenery::OUTER_EXTRA) * clear);
    }
    SkyStyle &s = v->sky;
    s.zenith = mixc(mixc(c3(mixp(a.zenith, b.zenith)), c3(0x8C96A2), overcast * 0.7f), c3(0x0A1024), night);
    s.haze = c3(haze);
    s.far_hills = mixc(c3(mixp(a.far_hills, b.far_hills)), c3(0x283252), night * 0.85f);
    s.near_hills = mixc(c3(mixp(a.near_hills, b.near_hills)), c3(0x1E2640), night * 0.85f);
    // golden hour: the sky round a low sun warms, the clouds catch it; the night: stars and the moon
    const float dusk_k = smoothstep(0.36f, 0.03f, e) * smoothstep(-0.13f, -0.01f, e) * (1 - 0.8f * overcast);
    s.dusk_k = dusk_k;
    // (redder as it sets, and dimmer: the last of it a low ember under the stars)
    s.dusk_glow = mixc(C3{255, 150, 78}, C3{250, 96, 70}, smoothstep(0.12f, -0.06f, e)) * (1 - 0.7f * smoothstep(0.02f, -0.11f, e));
    s.cloud = mixc(mixc(mixc(c3(mixp(a.cloud, b.cloud)), c3(0xB8BEC6), overcast * 0.5f), C3{255, 168, 122}, dusk_k * 0.6f), c3(0x3A4462), night);
    s.cloud = mixc(mixc(s.cloud, C3{70, 76, 86}, storm * 0.6f), C3{225, 230, 255}, flash * 0.7f);  // (a storm's heavy cloud, lit by a strike)
    s.zenith = mixc(mixc(s.zenith, C3{60, 66, 76}, storm * 0.5f), C3{190, 200, 235}, flash * 0.6f);
    if (region_ == DESERT || region_ == SNOW) {  // (a sandstorm and a blizzard: the sky and the hills lost in it)
        const float lost = storm * 0.85f;
        s.zenith = mixc(s.zenith, s.haze, lost), s.cloud = mixc(s.cloud, s.haze, lost);
        s.far_hills = mixc(s.far_hills, s.haze, lost), s.near_hills = mixc(s.near_hills, s.haze, lost * 0.9f);
    }
    // a storm coming: its front on the skyline upwind (a thunderstorm's slate, a gale's grey-brown, a sandstorm's wall
    // of rust, a blizzard's grey-white), lit now and then by lightning in it
    static const uint32_t FRONT[NREGIONS] = {0x3A4250, 0x524E48, 0x9A6038, 0xB4BCC8};
    // (each step of its flash makes the sky's colour tables again: while frames run long, only on and off)
    s.front_k = weather_.front, s.front_flash = render_avg_ > FAR_SLOW_MS + 2 ? float(weather_.far_flash > 0.5f) : weather_.far_flash;
    s.front = mixc(c3(FRONT[std::clamp(region_, 0, NREGIONS - 1)]), c3(0x141A2A), night * 0.85f);
    s.front_dir = front_dir;
    s.stars = smoothstep(0.55f, 0.95f, night) * (1 - overcast);
    s.moon = smoothstep(0.35f, 0.8f, night) * (1 - 0.7f * overcast);
    s.moon_dir = l.sun;  // (the moonlight comes from it)
    // the far landmarks on the skyline: between the near and far hills' tones, darker, the land's own hue in it
    s.landmarks = true;
    s.landmark = mixc(mixc(s.far_hills, s.near_hills, 0.6f) * 0.9f, c3(mixp(a.ground[0], b.ground[0])) * (1 - 0.8f * night), 0.15f);
    // the truck's lamps after dusk: a cone ahead (further with the light bar), lighting what is in it
    const float lamps = smoothstep(0.25f, 0.55f, std::max(night, 0.75f * storm));  // (on in a storm's gloom too)
    if (lamps > 0 && !demo_) {
        l.lamp_k = lamps * (0.85f + 0.1f * float(tiers_[P_LIGHTS]));
        l.lamp_p = truck_.at({0, 0.95f, 2.25f});
        l.lamp_d = norm(truck_.bz - truck_.by * 0.14f);
        l.lamp_reach = 24 + 7 * float(tiers_[P_LIGHTS]);
        // and the other lights after dusk, four at most: the truck's tail lamps (on the brake, brighter), the nearest
        // two camps' and lit cabins' lanterns (a flicker in them), a meteorite's cold glow
        const bool braking = truck_.ctl.brake > 0.2f && fabsf(truck_.speed()) > 0.3f;
        l.add_glow(truck_.at({0, 0.75f, -2.35f}), C3{255, 46, 34}, braking ? 5.5f : 3.5f, lamps * (braking ? 0.5f : 0.18f));
        int near[2] = {-1, -1};
        float nd[2] = {80 * 80, 80 * 80};
        for (int k = 0; k < world_.site_count(); ++k) {
            const Site &site = world_.site(k);
            if (site.kind != CAMP && !(site.kind == CABIN && (restored_ >> k & 1))) {
                continue;
            }
            const float d2 = sq(site.p.x - truck_.p.x) + sq(site.p.z - truck_.p.z);
            if (d2 < nd[0]) {
                nd[1] = nd[0], near[1] = near[0], nd[0] = d2, near[0] = k;
            } else if (d2 < nd[1]) {
                nd[1] = d2, near[1] = k;
            }
        }
        for (const int k : near) {
            if (k >= 0) {
                const float flick = 0.93f + 0.07f * sinf(time_ * 7.3f + float(k)) * sinf(time_ * 3.1f + float(k));
                l.add_glow(world_.site(k).p + V3{0, 3.f, 0}, C3{255, 178, 96}, world_.site(k).kind == CAMP ? 18.f : 12.f, lamps * 0.7f * flick);
            }
        }
        for (const Meteorite &m : meteors_) {
            if (m.on && flat_dist(m.p, truck_.p) < 50) {
                l.add_glow(m.p + V3{0, 0.6f, 0}, C3{140, 205, 255}, 7 + 2 * m.size, lamps * 0.9f);
                break;
            }
        }
        int post = -1;  // the nearest trail lamp: a warm pool on the ground round it (if a light is still free)
        float pd = 28 * 28;
        for (int k = 0; k < world_.post_count(); ++k) {
            const float d2 = sq(world_.post(k).x - truck_.p.x) + sq(world_.post(k).z - truck_.p.z);
            if (d2 < pd) {
                pd = d2, post = k;
            }
        }
        if (post >= 0) {
            const V3 pp = world_.post(post);
            const int reg = region_at(pp.z);
            l.add_glow(pp + V3{0, post_lamp_height(reg), 0}, reg == SNOW ? C3{255, 70, 54} : C3{255, 196, 110}, 6.5f,
                       lamps * 0.5f * smoothstep(28.f, 12.f, sqrtf(pd)));  // (fading in as it comes near: no pop)
        }
    }
    if (crest_ > 0.01f && vista_cam_ < 0.5f) {  // (over a crest: the haze a little thinner)
        l.fog1 *= 1 + 0.2f * crest_;
        l.fog0 = mixf(l.fog0, std::max(l.fog0, 0.4f * l.fog1), 0.6f * crest_);
    }
    if (vista_cam_ > 0.01f) {  // the view: the haze thinner, the far ridges deeper (layers, not one pale band)
        l.fog1 *= 1 + 0.3f * vista_cam_;
        l.fog0 = mixf(l.fog0, std::max(l.fog0, 0.5f * l.fog1), vista_cam_);  // (clear to the middle distance: haze on the horizon only)
        s.near_hills = mixc(s.near_hills, s.near_hills * 0.62f, 0.8f * vista_cam_);
        s.far_hills = mixc(s.far_hills, s.far_hills * 0.8f, 0.7f * vista_cam_);
    }
    if (storm > 0) {  // a storm closes the land in, whatever the far land's reach, a crest or a view: a sandstorm and a blizzard to ~30 m
        static const float REACH[NREGIONS] = {45, 55, 30, 30};
        const float reach = REACH[std::clamp(region_, 0, NREGIONS - 1)];
        l.fog1 = mixf(l.fog1, std::min(l.fog1, reach), storm);
        l.fog0 = std::min(l.fog0, l.fog1 * 0.2f);
    }
    const float snow = (B.a == SNOW ? 1 - B.k : 0) + (B.b == SNOW ? B.k : 0);
    const float desert = (B.a == DESERT ? 1 - B.k : 0) + (B.b == DESERT ? B.k : 0);
    s.snow_caps = snow;
    s.face_glow = desert * golden;
    s.birds = (B.a == PINE || B.a == AUTUMN) && night < 0.5f && weather_.rain < 0.3f ? 1.f : 0;
    s.cloud_scale = 1 + snow * 0.6f + overcast;
}

// ---- driving -----------------------------------------------------------------------------------

void Ridgeback::drive(float dt, const Input &in)
{
    VehicleControls &c = truck_.ctl;
    const float v = truck_.speed();
    const bool stalled = fuel_ <= 0 || condition_ <= 0;
    c.steer = clampf(in.x, -1, 1) * (1 - 0.35f * clampf(fabsf(v) / 18, 0, 1));
    float thr = 0, brk = 0;
    float y = clampf(in.y, -1, 1);
    pedals_used_ = in.module && (pedals_used_ || in.module_left || in.module_right);  // (the module gone: the tilt drives again)
    if (pedals_used_ && in.absolute) {
        y = 0;  // the module's pedals drive: the tilt only steers
    }
    if (in.module && (in.module_left || in.module_right || fabsf(pedal_) > 0.05f)) {  // the module's buttons are the pedals (right drives, left brakes, then backs up), eased in; tilt or a thumb otherwise
        const float want = in.module_right && !in.module_left ? 1.f : in.module_left && !in.module_right ? -1.f : 0.f;
        pedal_ += clampf(want - pedal_, -dt * 4, dt * 4);
        if (want == 0 && fabsf(pedal_) < 0.05f) {
            pedal_ = 0;
        }
        y = in.module_left && in.module_right ? 0 : pedal_;
        if (in.module_left && in.module_right) {
            brk = 1;  // both: stand on the brake
        }
    }
    // (the other way to how it was driven: the brake first, then that way; but a truck sliding back down a climb
    // it was driving up keeps its drive, so it claws on up rather than stopping dead)
    if (y > 0.05f) {
        if (v < -0.6f && (drive_dir_ < 0 || v < -2.5f)) {  // (rolling back fast: the brake, whichever way it was driven)
            brk = y;
        } else {
            thr = y, drive_dir_ = 1;
        }
    } else if (y < -0.05f) {
        if (v > 0.6f && (drive_dir_ > 0 || v > 2.5f)) {
            brk = -y;
        } else {
            thr = y, drive_dir_ = -1;  // reverse
        }
    }
    // (the winch reeling the truck itself in: the hold gives way to it, unless the anchor is up a slope too steep for
    // the winch to hold the truck on; then it holds, and the pedal helps. An old wreck on the cable is reeled in to
    // the truck, which holds while it drags it free)
    bool reeled = false;
    if (truck_.winch_on && truck_.reeling && !pulling() && !(tow_ >= 0 && !tow_free_)) {
        const V3 to = norm(truck_.anchor - truck_.at(truck_.winch_mount));
        reeled = truck_.winch_force > 1.2f * truck_.spec.mass * 9.81f * std::max(0.f, to.y);
    }
    // off the pedal: held on a slope (stopped: the full brake, past 35 degrees), and the full brake too while it rolls
    // back against the way it was driven (a climb lost: held, not let run away down the hill); else the engine holds
    // it back, hard in low range (a crawl down a slope). Reeled in by the winch, it rolls free at about the cable's
    // pace and is braked from 1.2 m/s, under the hold's 1.5 (left free, it ran away down a slope to the anchor)
    auto let_go = [&]() {
        const bool back = v * float(drive_dir_) < -0.3f;
        return reeled ? clampf((fabsf(v) - 1.2f) * 4, 0, 1)
               : fabsf(v) < 1.5f || back ? 1.f
               : low_ ? clampf((fabsf(v) - 1.2f) * 0.8f, 0, 1) : clampf((fabsf(v) - 5.f) * 0.2f, 0, 0.5f);
    };
    if (fabsf(y) <= 0.05f) {
        brk = std::max(brk, let_go());
    }
    if (pulling() && fabsf(thr) < 0.1f) {
        brk = 1;  // something on the winch to drag out: dig in while it pulls
    }
    if (truck_.winch_on && !truck_.reeling && !pulling()) {  // holding: slack taken up; cable let out while the pedal pulls away from the anchor
        const float l = length(truck_.anchor - truck_.at(truck_.winch_mount));
        if (thr * dot(truck_.anchor - truck_.p, truck_.bz) < 0 && fabsf(thr) > 0.1f) {
            truck_.cable = std::min(winch_reach() + 4, std::max(truck_.cable, l - 0.05f) + 1.5f * fabsf(thr) * dt);
        } else {
            truck_.cable = std::max(1.f, std::min(truck_.cable, l));
        }
    }
    if (stalled) {
        if (thr != 0) {
            brk = std::max(brk, let_go());  // a dead engine: the pedal that would drive it does nothing, so it holds as if let go
        }
        thr = 0;
    }
    // the cargo's weight (70 kg a crate); a battered truck: less power below 60%, half the top speed below 30%
    const bool towing = tow_ >= 0 && tow_free_;
    truck_.spec.mass = base_mass_ + (job_.kind == J_DELIVER ? 70.f * float(job_.crates) : 0.f) + (towing ? 650.f : 0.f);  // (a wreck on the strap: heavy)
    // the tyres' pressure: down quickly, up slowly (a compressor), both slower on the move; the soft tyre's grip and
    // drag come in at half way
    tyre_air_ = clampf(tyre_air_ + (air_down_ ? 1.f / 3 : -1.f / 7) * (fabsf(v) > 3 ? 0.5f : 1.f) * dt, 0, 1);
    aired_ = tyre_air_ > 0.5f;
    truck_.spec.top_speed = top_base_ * (condition_ < 0.3f ? 0.5f : 1) * (aired_ ? 0.9f : 1) * (towing ? 0.6f : 1);
    truck_.spec.power = power_base_ * (0.6f + 0.4f * std::min(1.f, condition_ / 0.6f));
    // (rearing up: the leading wheels going light, or the nose coming up fast: the throttle eased as a driver would,
    // not flipped over; a steady steep climb with its wheels down keeps all of it)
    const float way = thr > 0 ? 1.f : -1.f, rear = truck_.bz.y * way;  // (how far the nose is up, going forward; the tail, going back)
    if (rear > 0.3f) {
        const float share = truck_.spec.mass * 9.81f / 4;
        float light = 1;
        for (int k = 0; k < 2; ++k) {  // (the leading pair, both: one wheel up is the axle flexing over a rock, not rearing)
            const VehicleWheel &wh = truck_.wheel[way > 0 ? k : k + 2];
            light = std::min(light, wh.contact ? clampf(1 - wh.load / (0.3f * share), 0, 1) : 1.f);
        }
        const float rising = clampf((cross(truck_.w, truck_.bz).y * way - 0.15f) / 0.5f, 0, 1);  // (the nose coming up, rad/s)
        thr *= 1 - 0.75f * std::max(light, rising) * smoothstep(0.3f, 0.45f, rear);
    }
    c.throttle = thr;
    c.brake = brk;
    c.low_range = low_, c.diff_lock = lock_, c.aired = aired_;
    const int n = std::clamp(int(dt / STEP + 0.5f), 1, 8);
    float shake = 0;  // (the body's acceleration off its running mean: a jolt, not a steady pull)
    float side = 0;   // (the weight's shift across, over the frame's steps)
    for (int k = 0; k < n; ++k) {
        truck_.step(dt / float(n), world_);
        const float l = truck_.wheel[0].load + truck_.wheel[2].load, r = truck_.wheel[1].load + truck_.wheel[3].load;
        side += l + r > 0 ? (l - r) / (l + r) : 0.f;
        if (truck_.winch_on && truck_.reeling && truck_.cable <= 2.4f && !pulling()) {
            truck_.reeling = false;
        }
        shake = std::max(shake, length(truck_.accel - accel_mean_));
        accel_mean_ = accel_mean_ + (truck_.accel - accel_mean_) * 0.1f;
    }
    jolt_ = std::max(jolt_ * expf(-dt * 9), clampf((shake - JOLT_FROM) / JOLT_SPAN, 0, 1));
    side_load_ += (fabsf(side) / float(n) - side_load_) * (1 - expf(-dt / 0.2f));  // (eased: a bump that lifts a side for a moment is no roll)
    collide();
    // fuel: more in low range, more on soft tyres (they drag), more with the lockers in (and more again when they bind)
    fuel_ = std::max(0.f, fuel_ - dt * (0.004f + 0.05f * fabsf(c.throttle) * (low_ ? 1.15f : 1) * (aired_ ? 1.25f : 1) *
                                        (lock_ ? 1.15f + 0.35f * truck_.bind : 1) * (tow_ >= 0 && tow_free_ ? 1.4f : 1) * sqrtf(truck_.spec.power / 26000)));
    drivetrain(dt, v);
    engine_heat(dt);
    distance_ += fabsf(v) * dt;
    night_m_ += dusk() > 0.6f ? fabsf(v) * dt : 0.f;
}

// The air where the truck is, in degrees: by the region, warmer by day, cooler in rain, snow or a storm.
float Ridgeback::air_temp() const
{
    static constexpr float BASE[NREGIONS] = {12, 9, 30, -6};  // the pines, the autumn woods, the desert, the snow
    return BASE[region_] + 9 * sun_elevation() - 5 * weather_.rain - 4 * weather_.snow - 3 * weather_.storm;
}

// The engine's heat, and what it breathes out (VehicleFx::breath). It warms as it runs, faster under load (a minute or
// two from cold); its radiator holds it at its working heat while air goes through, but labouring slowly in hot air
// (stuck spinning in a dune at noon, a crawl in low range with something on the strap) it climbs past and boils over,
// till it is eased off or moving again. Stopped (out of fuel, broken down) it cools to the air; wading cools it.
void Ridgeback::engine_heat(float dt)
{
    const float air = air_temp();
    const bool running = fuel_ > 0 && condition_ > 0;
    const float pedal = fabsf(truck_.ctl.throttle), flow = clampf(fabsf(truck_.speed()) / 12, 0, 1);
    const float hot = clampf((air - 22) / 16, 0, 1);  // (past 22 degrees the radiator starts to struggle; at 38 it barely copes)
    const float load = pedal * (low_ ? 1.25f : 1.f) * (tow_ >= 0 && tow_free_ ? 1.3f : 1.f);
    const float rest = clampf((air + 15) / 120, 0, 0.45f);  // (a stopped engine in this air)
    float goal = running ? 1 + 0.28f * hot * load * (1 - flow) : rest;
    if (wear_.tide > 0.15f) {
        goal = std::min(goal, 0.95f);  // (wading: the water round it)
    }
    if (engine_heat_ < goal) {
        engine_heat_ = std::min(goal, engine_heat_ + dt * (engine_heat_ < 1 ? 0.012f * (0.6f + load) : 0.012f));
    } else {
        engine_heat_ = std::max(goal, engine_heat_ - dt * (wear_.tide > 0.15f ? 0.15f : engine_heat_ > 1 ? 0.03f * (0.4f + flow) : 0.004f));
    }
    if (engine_heat_ > 1.12f && !boil_told_ && !demo_ && !bot_) {
        boil_told_ = true;
        toast("The engine's boiling over: ease off, or get moving to cool it");
    } else if (engine_heat_ < 1.02f) {
        boil_told_ = false;
    }
    VehicleFx::Breath &b = wear_.breath;
    b.running = running;
    b.diesel = TRUCKS[vehicle_].body == OX;
    b.turbo = tiers_[P_ENGINE] >= 3 || TRUCKS[vehicle_].body == JACKAL;
    b.heat = engine_heat_;
    b.cold = smoothstep(9, -3, air);
}

// What the lockers and soft tyres cost beyond fuel. Locked axles bound up in a turn on ground that grips wind up and
// let go with a clunk, and wear the drivetrain; soft tyres driven fast on hard ground heat and wear. Each said once.
void Ridgeback::drivetrain(float dt, float v)
{
    wear_tip_t_ = std::max(0.f, wear_tip_t_ - dt);
    const float bind = lock_ ? truck_.bind : 0;
    bind_t_ = bind > 0.5f ? bind_t_ + dt : std::max(0.f, bind_t_ - dt * 2);
    if (bind > 0.35f) {
        wear(dt * 0.0035f * bind);
        if (bind_t_ > 2.6f) {  // (wound up hard a while: it lets go with a clunk; the Lock switch says "Bind!" meanwhile)
            bind_t_ = 0;
            events_ |= EV_CLUNK;
        }
        if (!bind_tip_ && !demo_ && !bot_ && wear_tip_t_ <= 0) {
            bind_tip_ = true, wear_tip_t_ = 20;
            toast("Lockers bind turning on hard ground: they push wide and wear. Off on the trail");
        }
    }
    Contact g = world_.touch(truck_.p.x, truck_.p.z);
    const int m = g.surface % NMATS;
    const bool hard = m == TRAIL || m == STONE || m == GROUND;
    // (soft tyres heat past ~6.5 m/s on hard ground, past 4 over stone; the faster, the more they wear)
    const float over = clampf((fabsf(v) - (m == STONE || g.rock ? 4.f : 6.5f)) / 2.5f, 0, 1);
    heat_t_ = aired_ && hard && over > 0 ? heat_t_ + dt : std::max(0.f, heat_t_ - dt * 0.5f);
    if (heat_t_ > 3) {
        wear(dt * 0.0011f * (0.3f + 0.7f * over));
        if (!heat_tip_ && !demo_ && !bot_ && wear_tip_t_ <= 0) {
            heat_tip_ = true, wear_tip_t_ = 20;
            toast("Soft tyres heat up fast on hard ground: pump them up on the trail");
            events_ |= EV_WARN;
        }
    }
}

// Trees, buildings and closed passes are solid: the body (two circles) is pushed out of them.
void Ridgeback::collide()
{
    const float r = 1.0f;
    const V3 centres[2] = {truck_.at({0, 0.5f, 1.1f}), truck_.at({0, 0.5f, -1.1f})};
    auto push = [&](V3 o, float ro) {
        for (const V3 &c : centres) {
            const float dx = c.x - o.x, dz = c.z - o.z, d = sqrtf(dx * dx + dz * dz), pen = r + ro - d;
            if (pen <= 0 || d < 1e-4f || c.y > o.y + 12) {
                continue;
            }
            const V3 n{dx / d, 0, dz / d};
            truck_.p = truck_.p + n * pen;
            const float vn = dot(truck_.v, n);
            if (vn < 0) {
                truck_.v = truck_.v - n * (vn * 1.25f);
                truck_.w = truck_.w * 0.6f;
                truck_.impact = std::max(truck_.impact, -vn);
            }
        }
    };
    const int bi = int(floorf(truck_.p.x / (CELL * 3))), bj = int(floorf(truck_.p.z / (CELL * 3)));
    for (int j = bj - 1; j <= bj + 1; ++j) {
        for (int i = bi - 1; i <= bi + 1; ++i) {
            const Tree *t = world_.tree(i, j);
            if (t && t->kind != 3) {
                push(t->base, t->kind == 2 ? 0.22f : 0.3f);
            }
        }
    }
    for (int s = 0; s < world_.site_count(); ++s) {
        const Site &site = world_.site(s);
        if (flat_dist(site.p, truck_.p) > 14) {
            continue;
        }
        const float yaw = world_.place_yaw(s);
        const V3 x{cosf(yaw), 0, -sinf(yaw)}, z{sinf(yaw), 0, cosf(yaw)};
        auto at = [&](float lx, float lz) {
            return site.p + x * lx + z * lz;
        };
        switch (site.kind) {
        case CAMP:
            push(at(0, 0), 2.6f);
            push(at(3.15f, 1.6f), 0.35f);
            break;
        case CABIN:
            push(at(0, 0), 2.4f);
            break;
        case TOWER:
            for (int k = 0; k < 4; ++k) {
                push(at((k & 1) ? 1.3f : -1.3f, (k & 2) ? 1.3f : -1.3f), 0.15f);
            }
            break;
        case WRECK:
            if (!(salvaged_ >> s & 1) && s != tow_) {  // (hauled away, or on the winch: not here)
                push(at(0, 1.0f), 1.0f);
                push(at(0, -1.0f), 1.0f);
            }
            break;
        case ARCH:
            push(at(-3.2f, 0), 1.4f);
            push(at(3.2f, 0), 1.4f);
            break;
        case FALLS:  // (the notch and the rock behind it, its shoulders)
            push(at(0, -3.2f), 3.0f);
            push(at(-3.7f, -2.6f), 2.1f);
            push(at(3.7f, -2.6f), 2.1f);
            break;
        case GIANT:
            push(at(0, 0), 1.4f);
            break;
        default:
            break;
        }
    }
    if (fallen_.on) {  // a gale's fallen trunk: along it, its root plate at its root
        const V3 a = fallen_.root, ab{fallen_.top.x - a.x, 0, fallen_.top.z - a.z};
        for (const V3 &c : centres) {
            const float t = clampf(((c.x - a.x) * ab.x + (c.z - a.z) * ab.z) / (ab.x * ab.x + ab.z * ab.z + 1e-4f), 0, 1);
            push({a.x + ab.x * t, a.y, a.z + ab.z * t}, t < 0.1f ? 0.9f : 0.32f);
        }
    }
    if (job_.kind == J_RECOVER || stranded_leave_ > 0) {  // the stuck truck is solid
        const V3 f{sinf(stranded_yaw_), 0, cosf(stranded_yaw_)};
        push(stranded_ + f * 1.2f, 1.0f);
        push(stranded_ - f * 1.2f, 1.0f);
    }
    // a closed pass: the bar across it (the ridge either side is too steep to climb)
    const float zmax = BAND * float(world_.open_regions) - 2.5f;
    if (world_.open_regions < NREGIONS && truck_.p.z > zmax) {
        truck_.p.z = zmax;
        if (truck_.v.z > 0) {
            truck_.v.z *= -0.3f;
        }
        if (gate_wait_ <= 0 && !demo_) {
            const int r = world_.open_regions;
            if (fabsf(truck_.p.x - world_.gate(r - 1).x) >= 30) {
                toast("The ridge is closed off here: the pass is at the gate");
            } else if (rep_ < REP_GATE[r]) {
                toast("The pass to %s opens at %d reputation", region_name(r), REP_GATE[r]);
            } else {
                toast("Pass to %s: open a cabin or run a trail here first", region_name(r));
            }
            gate_wait_ = 6;
        }
    }
}

// The camera behind the truck, or round it where a drag has turned it: the
// view stays where it was put (to watch the wheels on a tight trail), and a
// new drag turns it on from there; let go near behind, it settles behind.
void Ridgeback::chase(float dt, const Input &in)
{
    last_x_ = in.x, last_y_ = in.y, last_look_ = in.look;
    if (in.look) {
        if (!looking_) {
            looking_ = true, look_base_yaw_ = look_yaw_goal_, look_base_pitch_ = look_pitch_goal_;
        }
        const float a = look_base_yaw_ + in.look_x * PI;
        look_yaw_goal_ = atan2f(sinf(a), cosf(a)), look_pitch_goal_ = clampf(look_base_pitch_ - in.look_y, -1, 1);
    } else if (looking_) {
        looking_ = false;
        if (fabsf(look_yaw_goal_) < 0.5f && fabsf(look_pitch_goal_) < 0.3f) {
            look_yaw_goal_ = look_pitch_goal_ = 0;
        }
    }
    look_yaw_ += angle_diff(look_yaw_, look_yaw_goal_) * std::min(1.f, dt * 6);
    look_pitch_ += (look_pitch_goal_ - look_pitch_) * std::min(1.f, dt * 6);
    V3 f{truck_.bz.x, 0, truck_.bz.z};
    f = length(f) > 0.1f ? norm(f) : V3{0, 0, 1};
    if (truck_.speed() < -1.5f && fabsf(look_yaw_) < 0.1f) {  // reversing: the camera swings to look the way it goes (a little)
        f = norm(f + norm(V3{truck_.v.x, 0, truck_.v.z}) * 0.3f);
    }
    const float cy = cosf(look_yaw_), sy = sinf(look_yaw_);
    const V3 dir{f.x * cy + f.z * sy, 0, f.z * cy - f.x * sy};  // the way the camera looks, turned round the truck
    // crawling (slow in low range): closer and higher, to see where the wheels go
    crawl_ += ((low_ && fabsf(truck_.speed()) < 3.5f ? 1.f : 0.f) - crawl_) * std::min(1.f, dt * 2);
    // the view: stopped up high (or just on a summit), the camera draws back and up and looks out to the
    // horizon; any pedal, steer, drag or tap brings it back (and none comes while winching)
    const bool still = fabsf(truck_.speed()) < 0.8f && fabsf(in.y) < 0.1f && fabsf(in.x) < 0.15f && truck_.by.y > 0.7f && !truck_.winch_on;
    rest_t_ = still && !in.look ? rest_t_ + dt : 0.f;
    view_off_ = (view_off_ || (in.look && vista_cam_ > 0.2f)) && still;  // (a drag ends it: the look is the player's again)
    if ((high_wait_ -= dt) <= 0) {  // how far it stands above the land round it, and above the lowest of it (now and then)
        high_wait_ = 0.5f;
        float around = 0, lowest = 1e9f;
        for (int k = 0; k < 8; ++k) {
            const float a = float(k) * TAU / 8, h = world_.coarse_h(truck_.p.x + sinf(a) * 75, truck_.p.z + cosf(a) * 75);
            around += h, lowest = std::min(lowest, std::min(h, world_.coarse_h(truck_.p.x + sinf(a) * 130, truck_.p.z + cosf(a) * 130)));
        }
        high_ = truck_.p.y - around / 8, drop_ = truck_.p.y - lowest;
        // a crest: driving on, high up, and the land falls away ahead (a valley opening): the camera draws back
        const V3 fwd = norm(V3{truck_.bz.x, 0, truck_.bz.z} + V3{1e-4f, 0, 0});
        // (over a rise: above the land within 50 m, and it falls 6 m or more 35-60 m ahead; the trails' own rises
        // count, not only the big hills)
        const float ahead = std::min(world_.coarse_h(truck_.p.x + fwd.x * 35, truck_.p.z + fwd.z * 35),
                                     world_.coarse_h(truck_.p.x + fwd.x * 60, truck_.p.z + fwd.z * 60));
        float near_ring = 0;
        for (int k = 0; k < 4; ++k) {
            const float a = float(k) * TAU / 4 + 0.4f;
            near_ring += world_.coarse_h(truck_.p.x + sinf(a) * 50, truck_.p.z + cosf(a) * 50) * 0.25f;
        }
        // (or the view opening: from the eye along the way, how much of the land 100-240 m out is in sight, now
        // against a second ago; topping a rise, it jumps from little to most: the land beyond comes into view)
        const float eye = truck_.p.y + 2.2f;
        float occ = -1e9f, low_seen = 1e9f;  // (and how deep it goes, of what is in sight out there)
        int seen = 0;
        for (int k = 1; k <= 24; ++k) {
            const float dd = float(k) * 10, h = world_.coarse_h(truck_.p.x + fwd.x * dd, truck_.p.z + fwd.z * dd), a = (h - eye) / dd;
            if (a >= occ) {
                occ = a;
                if (dd >= 100) {
                    ++seen, low_seen = std::min(low_seen, h);
                }
            }
        }
        if (flat_dist(truck_.p, seen_at_) > 30) {  // (set down somewhere new: a camp, a tow, a load; what it saw is gone)
            seen_ago_[0] = seen_ago_[1] = uint8_t(seen);
        }
        seen_at_ = truck_.p;
        const int was = seen_ago_[0];
        seen_ago_[0] = seen_ago_[1], seen_ago_[1] = uint8_t(seen);
        const float reveal = seen > 0 ? truck_.p.y - low_seen : 0.f;  // (how far below, what came into view)
        const bool opened = was <= 3 && seen >= 9 && truck_.p.y - near_ring > 1 && reveal > 6;
        // (not on a hill's side: the land just ahead, within 30 degrees of the way, still rises over the truck; at a
        // summit or a mesa's rim a crest may always come, the wait after a lesser one notwithstanding)
        bool climbing = false;
        for (int k = -1; k <= 1 && !climbing; ++k) {
            const float a = atan2f(fwd.x, fwd.z) + float(k) * 0.5f;
            for (int r = 1; r <= 2 && !climbing; ++r) {
                climbing = world_.coarse_h(truck_.p.x + sinf(a) * 30 * float(r), truck_.p.z + cosf(a) * 30 * float(r)) > truck_.p.y + 2.5f;
            }
        }
        int top = -1;
        for (int i = 0; i < world_.landform_count(); ++i) {
            const V3 s = world_.summit(i);
            const float sd = flat_dist(s, truck_.p);
            top = top < 0 && sd < 30 && truck_.p.y > s.y - 1.5f ? i : top;  // (on it, not passing round it)
            // (winding up round it: its top still over the truck, whichever way the track turns, is still a climb)
            climbing = climbing || (sd < 60 && s.y > truck_.p.y + 2.5f);
        }
        // (on reaching a summit's top: its moment, a mesa's flat one too; once, until the truck has been 80 m off it)
        if (last_top_ >= 0 && flat_dist(world_.summit(last_top_), truck_.p) > 80) {
            last_top_ = -1;
            crest_wait_ = std::min(crest_wait_, 5.f);  // (off it: the land beyond may open again soon)
        }
        const bool arrived = top >= 0 && top != last_top_;
        if (top >= 0) {
            last_top_ = top;
        }
        if (arrived) {
            crest_wait_ = 0;
        }
        if (((truck_.speed() > 2 && !climbing && ((truck_.p.y - near_ring > 2.5f && truck_.p.y - ahead > 6) || opened)) ||
                (arrived && truck_.speed() > 1)) && crest_wait_ <= 0 && vista_cam_ < 0.1f) {
            crest_t_ = 4.f, crest_wait_ = last_top_ >= 0 ? 90.f : 30.f;  // (round a summit just topped: its rims are no news)
            if (arrived || truck_.p.y - ahead > 10 || reveal > 11) {
                moment_t_ = std::max(moment_t_, 7.f);  // (the music's moment: a summit, or a real valley opening, not every dip)
            } else if (truck_.p.y - ahead > 8 || reveal > 9) {
                swell_t_ = std::max(swell_t_, 3.5f);  // (a lesser opening on the way: a short swell, the motif)
            }
        }
    }
    crest_t_ = std::max(0.f, crest_t_ - dt), crest_wait_ = std::max(0.f, crest_wait_ - dt);
    crest_ += ((crest_t_ > 1 ? 1.f : 0.f) - crest_) * std::min(1.f, dt * (crest_t_ > 1 ? 1.6f : 0.9f));
    int on_summit = -1, on_site = -1;  // at a summit's top or an overlook
    for (int i = 0; i < world_.landform_count() && on_summit < 0; ++i) {
        on_summit = flat_dist(world_.summit(i), truck_.p) < 22 ? i : -1;
    }
    for (int s = 0; s < world_.site_count() && on_summit < 0 && on_site < 0; ++s) {
        // (a fire lookout's tower always gives a view: the camera goes up to its cab; an overlook, where it stands over something)
        const Site &st = world_.site(s);
        on_site = ((st.kind == TOWER) || (st.kind == OVERLOOK && drop_ > 9)) && flat_dist(st.p, truck_.p) < 20 ? s : -1;
    }
    const bool lookout = on_summit >= 0 || on_site >= 0;
    const bool view = still && !view_off_ && !in.look && ((summit_view_ > 0 && on_summit >= 0) || (lookout && rest_t_ > 1.2f) || (rest_t_ > 3 && high_ > 12));
    summit_view_ = std::max(0.f, summit_view_ - dt);
    if (vista_cam_ < 0.05f && view) {  // the view begins: the way the land falls most (kept: it pans slowly about it)
        float lowest = 1e9f, floor = 1e9f;
        for (int k = 0; k < 16; ++k) {
            const float a = float(k) * TAU / 16, sa = sinf(a), ca = cosf(a);
            const float h0 = world_.coarse_h(truck_.p.x + sa * 75, truck_.p.z + ca * 75), h1 = world_.coarse_h(truck_.p.x + sa * 130, truck_.p.z + ca * 130);
            floor = std::min(floor, std::min(h0, h1));
            if (h0 + h1 < lowest) {
                lowest = h0 + h1, view_yaw_ = a;
            }
        }
        view_pan_ = 0;
        // the edge that way: where the ground first falls 3 m below the truck. A hilltop's is close (the
        // truck stays in the frame); a mesa's is far across its top, so the camera floats out to 10 m short
        // of it, to see over
        view_rim_ = 0;
        for (float d = 6; d < 70 && on_summit >= 0 && world_.landform(on_summit).kind == 1; d += 4) {  // (a mesa's broad top only)
            if (world_.ground(truck_.p.x + sinf(view_yaw_) * d, truck_.p.z + cosf(view_yaw_) * d) < truck_.p.y - 3) {
                view_rim_ = d >= 18 ? std::min(d - 10, 24.f) : 0;
                break;
            }
        }
        const int below = int(truck_.p.y - floor + 0.5f);  // (how far the land falls away: the lowest ground round it)
        if (on_summit >= 0) {
            int climbed = 0;
            for (int i = 0; i < world_.landform_count(); ++i) {
                climbed += int(summits_ >> i & 1);
            }
            snprintf(view_title_, sizeof(view_title_), "%s", world_.summit_name(on_summit));
            char sub[96];  // (formatted wide, then fitted)
            snprintf(sub, sizeof(sub), "%d m above the land  ·  summit %d of %d", std::clamp(below, 0, 999), std::min(climbed, 99), std::min(world_.landform_count(), 99));
            snprintf(view_sub_, sizeof(view_sub_), "%.47s", sub);
        } else if (on_site >= 0) {
            snprintf(view_title_, sizeof(view_title_), "%s", site_name(world_.site(on_site).name));
            const bool tower = world_.site(on_site).kind == TOWER;
            const int up = below + (tower ? 9 : 0);  // (from a tower: its cab's height too)
            if (up >= 6 && tower) {  // (a fire lookout's cab; a mast, a windpump, a bell tower or a tank: its top)
                snprintf(view_sub_, sizeof(view_sub_), "From the %s  ·  %d m up", scenery_.look(on_site) ? "top" : "cab", std::min(up, 999));
            } else if (up >= 6) {
                snprintf(view_sub_, sizeof(view_sub_), "Overlook  ·  %d m above the valley", std::min(up, 999));
            } else {
                snprintf(view_sub_, sizeof(view_sub_), "%s", site_kind_name(world_.site(on_site).kind));
            }
        } else {
            view_title_[0] = view_sub_[0] = 0;
        }
        view_tower_ = on_site >= 0 && world_.site(on_site).kind == TOWER ? 1.f : 0.f;
        if (on_summit >= 0 || on_site >= 0) {
            insight_wait_ = 2.5f;  // (said once the view has settled)
        }
    }
    if (insight_wait_ > 0 && (insight_wait_ -= dt) <= 0) {
        if (vista_cam_ > 0.5f) {
            in_sight_toast(view_yaw_);
        }
    }
    if (vista_cam_ < 0.05f && !view) {  // (no view: nothing marked, nothing to say)
        n_marks_ = 0, insight_wait_ = 0;
    }
    view_pan_ += dt * vista_cam_;
    vista_cam_ += ((view ? 1.f : 0.f) - vista_cam_) * std::min(1.f, dt * (view ? 0.7f : 3.f));
    // the view: the camera swings round the truck to stand behind and well above it from the drop, a little
    // off to the side (the truck small in the frame's lower left), and looks out over the fall 13 degrees
    // down, panning slowly
    const float v = smoothstep(0, 1, vista_cam_);
    const float chase_yaw = atan2f(dir.x, dir.z), out_yaw = view_yaw_ + 0.3f * sinf(view_pan_ * 0.11f);
    const float yaw = chase_yaw + angle_diff(chase_yaw, out_yaw) * v;
    const V3 vd{sinf(yaw), 0, cosf(yaw)}, side{vd.z, 0, -vd.x};
    const float c = smoothstep(0, 1, crest_) * (1 - v);  // (a crest: back and up, looking out; not in a view)
    tow_cam_ += ((tow_ >= 0 && tow_free_ ? 1.f : 0.f) - tow_cam_) * std::min(1.f, dt * 1.2f);  // (towing: back and up, the haul in view)
    // (speed pulls it back and a little up, and widens the view; eased, so a bump doesn't shake it)
    cam_speed_k_ += (smoothstep(5, 17, fabsf(truck_.speed())) * (1 - v) - cam_speed_k_) * std::min(1.f, dt * 1.2f);
    cam_.focal = 150 - 14 * cam_speed_k_;
    const float back = 6.4f - 1.4f * std::max(0.f, look_pitch_) - 1.3f * crawl_ + 3.f * v + 3.5f * c + 8.f * tow_cam_ + 1.1f * cam_speed_k_,
          up = 2.7f + 2.6f * look_pitch_ + 0.9f * crawl_ + (5.f + 7.f * view_tower_) * v + 2.4f * c + 4.5f * tow_cam_ + 0.3f * cam_speed_k_;  // (from a tower: up at its cab)
    V3 want = truck_.p + vd * (view_rim_ * v) - vd * back + side * (6.f * v) + V3{0, std::max(0.9f, up), 0};
    {
        // (a building between the truck and the camera, or round it: the camera comes in to stand before it, higher)
        const float t = building_cut(truck_.p, want);
        if (t < 1) {
            want = truck_.p + (want - truck_.p) * std::max(0.3f, t - 0.06f) + V3{0, (1 - t) * 2.6f, 0};
        }
    }
    want.y = std::max(want.y, world_.ground(want.x, want.z) + 1.5f);
    if (!eye_set_) {
        eye_ = want, eye_set_ = true;
    }
    eye_ = eye_ + (want - eye_) * std::min(1.f, dt * (in.look ? 9.f : 5.f));
    eye_.y = std::max(eye_.y, world_.ground(eye_.x, eye_.z) + 1.2f);
    cam_kick_ = std::max(0.f, cam_kick_ - dt * (cam_kick_ * 6 + 0.05f));
    const V3 near = truck_.p + vd * (2.4f + 0.8f * crawl_ - 1.6f * std::max(0.f, look_pitch_)) + V3{0, 0.8f - 0.4f * crawl_, 0};
    const float aim = yaw - 0.22f * v;  // (a little toward the truck: it sits in the frame's left third)
    const V3 far = eye_ + V3{sinf(aim), 0, cosf(aim)} * 80 + V3{0, -80 * 0.23f, 0};  // (the view: out over the fall, 13 degrees down)
    const V3 eye_now{eye_.x, std::max(eye_.y - cam_kick_, world_.ground(eye_.x, eye_.z) + 1.1f), eye_.z};  // (a landing: a dip, springing back)
    cam_.look_at(eye_now, near + (far - near) * std::max(v, 0.35f * c));
}

// Where along a to b (0..1, flat) the line first meets a building's footprint (a camp's, a cabin's, a wreck, an
// arch's pillars, falls, a giant tree), a margin round each; 1 when it meets none.
float Ridgeback::building_cut(V3 a, V3 b) const
{
    float first = 1;
    auto circle = [&](V3 c, float r) {
        const float dx = b.x - a.x, dz = b.z - a.z, fx = a.x - c.x, fz = a.z - c.z;
        const float A = dx * dx + dz * dz, B = 2 * (fx * dx + fz * dz), C = fx * fx + fz * fz - r * r;
        if (A < 1e-6f || C < 0) {  // (the truck itself inside it: no help moving the camera)
            return;
        }
        const float disc = B * B - 4 * A * C;
        if (disc < 0) {
            return;
        }
        const float t = (-B - sqrtf(disc)) / (2 * A);
        if (t >= 0 && t < first) {
            first = t;
        }
    };
    for (int s = 0; s < world_.site_count(); ++s) {
        const Site &site = world_.site(s);
        if (flat_dist(site.p, a) > 30) {
            continue;
        }
        const float yaw = world_.place_yaw(s);
        const V3 x{cosf(yaw), 0, -sinf(yaw)}, z{sinf(yaw), 0, cosf(yaw)};
        auto at = [&](float lx, float lz) {
            return site.p + x * lx + z * lz;
        };
        switch (site.kind) {
        case CAMP:
            circle(at(0, 0), 3.6f);
            break;
        case CABIN:
            circle(at(0, 0), 3.3f);
            break;
        case WRECK:
            if (!(salvaged_ >> s & 1) && s != tow_) {
                circle(at(0, 0), 2.4f);
            }
            break;
        case ARCH:
            circle(at(-3.2f, 0), 2.0f), circle(at(3.2f, 0), 2.0f);
            break;
        case FALLS:
            circle(at(0, -3.2f), 3.6f), circle(at(-3.7f, -2.6f), 2.7f), circle(at(3.7f, -2.6f), 2.7f);
            break;
        case GIANT:
            circle(at(0, 0), 2.2f);
            break;
        default:
            break;
        }
    }
    return first;
}

// A climb crate's pennant plainly in sight: 30-100 m off and ahead, in clear weather and short of the haze, nothing in
// the way (the ground and the trees' crowns on the line to its flag); none of them climbed to yet (once one is, no
// need to say).
bool Ridgeback::pennant_seen()
{
    if (weather_.rain > 0.3f || weather_.dust > 0.3f || weather_.snow > 0.3f) {
        return false;
    }
    for (int i = 0; i < World::CRATES; ++i) {
        if (world_.crate_climb(i) && (crates_ >> i & 1)) {
            return false;
        }
    }
    View v;  // (the haze as drawn: a pennant past half of it is the haze's colour, not red)
    set_light(&v);
    for (int i = 0; i < World::CRATES; ++i) {
        const V3 top = world_.crate(i) + V3{0, 2.9f, 0};
        const float d = flat_dist(top, cam_.pos);
        if (!world_.crate_climb(i) || top.z >= BAND * float(world_.open_regions) || d < 30 || d > 100 || v.light.fog(d) > 0.45f ||
                dot(norm(top - cam_.pos), cam_.fwd) < 0.85f) {
            continue;
        }
        if (line_clear(cam_.pos, top)) {
            return true;
        }
    }
    return false;
}

// Nothing between the eye and a point: no ground over the line, no tree's crown across it (a crown about 0.3 of the
// tree's height wide each way, from a fifth of its height up).
bool Ridgeback::line_clear(V3 eye, V3 at)
{
    const float len = flat_dist(eye, at);
    const int n = std::max(2, int(len / 4));
    for (int k = 1; k < n; ++k) {
        const V3 q = eye + (at - eye) * (float(k) / float(n));
        if (world_.ground(q.x, q.z) > q.y - 0.3f) {
            return false;
        }
    }
    const float B = CELL * 3;  // (a tree to a 6 m block)
    const float ux = (at.x - eye.x) / std::max(len, 0.01f), uz = (at.z - eye.z) / std::max(len, 0.01f);
    int last_i = -(1 << 30), last_j = -(1 << 30);
    for (float s = 2; s < len - 1; s += 3) {
        const int bi = int(floorf((eye.x + ux * s) / B)), bj = int(floorf((eye.z + uz * s) / B));
        if (bi == last_i && bj == last_j) {
            continue;
        }
        last_i = bi, last_j = bj;
        for (int j = bj - 1; j <= bj + 1; ++j) {
            for (int i = bi - 1; i <= bi + 1; ++i) {
                Tree t;
                if (!world_.tree_in(i, j, &t)) {
                    continue;
                }
                const float along = clampf((t.base.x - eye.x) * ux + (t.base.z - eye.z) * uz, 0, len);
                const float off = sqrtf(sq(eye.x + ux * along - t.base.x) + sq(eye.z + uz * along - t.base.z));
                const float r = t.kind == 2 ? 0.15f * t.h : t.kind == 3 ? 0.6f : 0.3f * t.h, y = eye.y + (at.y - eye.y) * along / std::max(len, 0.01f);
                if (off < r && y > t.base.y + 0.2f * t.h && y < t.base.y + t.h) {
                    return false;
                }
            }
        }
    }
    return true;
}

// ---- what happens as it drives -----------------------------------------------------------------

void Ridgeback::progress(float dt)
{
    knock_wait_ = std::max(0.f, knock_wait_ - dt);
    cargo_wait_ = std::max(0.f, cargo_wait_ - dt);
    rattle_wait_ = std::max(0.f, rattle_wait_ - dt);
    if (!locker_hint_ && !demo_ && tiers_[P_LOCKERS] == 0 && marks_ >= LOCKER_PRICE && fabsf(truck_.speed()) < 3) {
        const int camp = nearest_base(truck_.p);  // (at a camp, with the Marks: what makes the climbs)
        if (camp >= 0 && world_.site(camp).kind == CAMP && flat_dist(world_.site(camp).p, truck_.p) < 30) {  // (a camp's garage: not a cabin's)
            toast("%d Marks: lockers at the garage, and steep climbs go", LOCKER_PRICE);
            locker_hint_ = true;
        }
    }
    break_wait_ -= dt;
    if (!demo_ && !bot_ && break_wait_ <= 0 && fabsf(truck_.speed()) > 1.5f) {  // a ravine or a wall ahead, off the trail: what it is, the first time
        break_wait_ = 0.5f;
        const V3 fwd = norm(V3{truck_.bz.x, 0, truck_.bz.z}), ahead = truck_.p + fwd * (truck_.speed() > 0 ? 12.f : -12.f);
        const int b = world_.in_break(ahead.x, ahead.z, 2);
        if (b >= 0 && world_.trail_distance(truck_.p.x, truck_.p.z) > 8) {
            const Break &k = world_.brk(b);
            const uint8_t bit = uint8_t(1 << (k.region * 2 + k.kind));
            if (!(break_told_ & bit)) {
                break_told_ |= bit;
                const char *name = break_name(k.kind, k.region);
                toast("%c%s ahead: %s, or find a notch", toupper(name[0]), name + 1, k.kind ? "trails cut through it" : "cross where a trail does");
            }
        }
    }
    pennant_wait_ -= dt;
    if (!pennant_hint_ && !demo_ && !bot_ && pennant_wait_ <= 0) {
        pennant_wait_ = 0.25f;
        pennant_seen_t_ = pennant_seen() ? pennant_seen_t_ + 0.25f : 0;
        if (pennant_seen_t_ >= 1) {
            pennant_hint_ = true;
            toast("A red pennant up there: a crate on a climb. Find a way up");
        }
    }
    moment_t_ = std::max(0.f, moment_t_ - dt);
    swell_t_ = std::max(0.f, swell_t_ - dt);
    gate_wait_ = std::max(0.f, gate_wait_ - dt);
    deep_wait_ = std::max(0.f, deep_wait_ - dt);
    save_wait_ = std::max(0.f, save_wait_ - dt);
    // wheels struck hard: a rock or a hole taken fast slams a wheel's travel shut, and the truck takes it
    // (on rock, more); a gentle crawl over the same rock does nothing
    for (int k = 0; k < 4; ++k) {
        VehicleWheel &wh = truck_.wheel[k];
        // (the fastest its travel closed in any physics step since the last frame: the same at any frame rate)
        const float closing = wh.hit * STRIKE_K;
        wh.hit = 0, strike_wait_[k] = std::max(0.f, strike_wait_[k] - dt), rattle_t_[k] = std::max(0.f, rattle_t_[k] - dt);
        const float strike = STRIKE + 0.7f * float(tiers_[P_SUSPENSION]);  // (long travel soaks up more of a hit)
        if (wh.contact && closing > strike * 0.6f && closing <= strike && rattle_t_[k] <= 0 && !demo_ && length(truck_.v) > 2.f) {
            // (a hard jolt that did no harm yet: a thud, and the warning, before one does harm)
            events_ |= EV_THUD;
            thud_ = std::max(thud_, 0.3f + 0.3f * (closing - strike * 0.6f) / (strike * 0.4f));
            rattle_t_[k] = 0.3f;
            knock_cargo(0.003f);  // (a load rattled about: a little worse each time)
            if (wh.rock && rattle_tip_ < 3 && rattle_wait_ <= 0 && level_ > 0) {  // (the words only for rock: any jolt thuds; Easy never breaks)
                toast("Gently: the rocks are rattling the truck. Slower, or it breaks");
                ++rattle_tip_, rattle_wait_ = 60;
            }
        }
        if (wh.contact && closing > strike && strike_wait_[k] <= 0 && !demo_ && length(truck_.v) > 2.f) {  // (moving: not set down)
            const float dmg = std::min(0.06f, (closing - strike) * 0.012f * (wh.rock ? (aired_ ? 2.1f : 1.6f) : 1.f) * armour());  // (a soft tyre's rim nearer the rock)
            wear(dmg);
            strike_wait_[k] = 0.3f;
            events_ |= EV_HIT;  // (every knock that costs: heard and felt)
            knock_cargo(0.012f + dmg);
            if (dmg > 0.03f && wear_.n_spots < VehicleFx::MAX_SPOTS) {  // a scrape low on that side
                wear_.spots[wear_.n_spots++] = {uint8_t(k & 1), fx_.rng.range(-1.6f, 1.4f), fx_.rng.range(0.2f, 0.35f), 0.05f + dmg * 0.6f, fx_.rng.range(0, TAU), 0x4A4642};
            }
            if (dmg > 0.025f && hit_tip_ < 2 && knock_wait_ <= 0 && level_ > 0) {
                toast(condition_ < 0.5f ? "That hurt: the truck is at %d%%. Slower over rock, or a repair kit" : "Hit hard: %d%%", int(condition_ * 100 + 0.5f));
                ++hit_tip_, knock_wait_ = 20;
            }
        }
    }
    // knocks and rolls
    if (truck_.impact > 3.2f && !in_hit_ && length(truck_.v) > 2.2f) {  // a knock (the body against the ground, moving): charged once, as it lands
        in_hit_ = true;
        const float dmg = std::min(0.15f, (truck_.impact - 3.2f) * 0.032f * armour());
        wear(dmg);
        events_ |= EV_HIT;
        if (dmg > 0.03f && wear_.n_spots < VehicleFx::MAX_SPOTS) {  // a scrape on the paint
            const int side = fx_.rng.below(3);
            wear_.spots[wear_.n_spots++] = {uint8_t(side), side < 2 ? fx_.rng.range(-1.6f, 1.4f) : fx_.rng.range(-0.6f, 0.6f), fx_.rng.range(0.25f, 0.5f),
                                            0.06f + dmg * 0.4f, fx_.rng.range(0, TAU), 0x5A5650
                                           };
        }
        knock_cargo(0.03f + dmg * 0.5f);
    } else if (truck_.impact < 2.f) {
        in_hit_ = false;
    }
    // stuck: the pedal down, the wheels spinning, going nowhere
    float spinning = 0;
    for (const VehicleWheel &wh : truck_.wheel) {
        spinning += wh.contact && fabsf(truck_.ctl.throttle) > 0.3f ? clampf(wh.slip - 1, 0, 1) : 0;
    }
    // (or the pedal down and going nowhere at all: bellied in mud, the light wheel of an open axle idling)
    // (off the pedal it fades: a second's pause keeps it, for the boards; longer and it is over)
    const bool pressing = fabsf(truck_.ctl.throttle) > 0.3f;
    off_pedal_t_ = pressing ? 0.f : off_pedal_t_ + dt;
    stuck_t_ = pressing && (fabsf(truck_.speed()) < 0.3f || (fabsf(truck_.speed()) < 0.7f && spinning > 0.8f)) ? stuck_t_ + dt
               : off_pedal_t_ > 1.2f || fabsf(truck_.speed()) > 1.5f ? 0.f : std::max(0.f, stuck_t_ - dt * 0.5f);
    if (level_ == 0 && !demo_ && !bot_) {  // Easy: low range goes in by itself when stuck, and out once rolling freely
        if (!low_ && stuck_t_ > 1.2f) {
            toast(air_down_ ? "Low range, by itself: slow and strong" : "Low range and the tyres down, by themselves: slow, strong, gripping");
            low_ = auto_low_ = true, auto_low_t_ = 0, auto_air_ = auto_air_ || !air_down_, air_down_ = true;
        } else if (low_ && auto_low_) {
            auto_low_t_ = fabsf(truck_.speed()) > 0.85f * truck_.spec.top_speed * truck_.spec.low_speed ? auto_low_t_ + dt : 0.f;
            if (auto_low_t_ > 3) {  // (the tyres pumped up only if it let them down: the driver's own are left down)
                toast(auto_air_ ? "High range again, and pumping the tyres up" : "High range again");
                low_ = auto_low_ = false, air_down_ = air_down_ && !auto_air_, auto_air_ = false;
            }
        }
    }
    if (stuck_t_ > 2.5f && stuck_t_ - dt <= 2.5f) {  // stuck: what would help, the likeliest first
        float free = 0;
        for (const VehicleWheel &wh : truck_.wheel) {
            free = std::max(free, wh.contact ? wh.free_spin : 0.f);
        }
        const bool soft_under = truck_.wheel[0].surface == truck_.wheel[1].surface && world_.sink_at(truck_.p.x, truck_.p.z, truck_.wheel[0].surface) > 0.05f;
        if (spin_tip_t_ <= 0 && coach_tips_ < 3 && (!low_ || (soft_under && !aired_))) {  // (a new driver: the truck's own tricks first)
            toast(!low_ ? "Stuck: tap Low for low range (slow, strong), and Air to let the tyres down in mud or sand"
                  : "In the mud: tap Air to let the tyres down, they float and grip");
            spin_tip_t_ = 60, ++coach_tips_;
        } else if (free > 0.5f && !lock_ && tiers_[P_LOCKERS] > 0 && spin_tip_t_ <= 0) {
            toast("A wheel spins on its own: tap Lock to drive both sides");
            spin_tip_t_ = 60;
        } else if (free > 0.5f && !lock_ && spin_tip_t_ <= 0 && spin_tips_ < 3) {
            toast("A wheel spins on its own (open axles): winch up, or fit lockers at a camp's garage");
            spin_tip_t_ = 60, ++spin_tips_;
        } else if (boards_ > 0 && boards_t_ <= 0 && spin_tip_t_ <= 0) {
            toast("Stuck? %s to lay traction boards (%d left)", act(true), boards_);
            spin_tip_t_ = 60;
        }
    }
    if (stuck_t_ > 12 && stuck_t_ - dt <= 12 && !truck_.winch_on) {  // still stuck after all that: the bigger tools
        toast(boards_ > 0 && boards_t_ <= 0 ? "Still stuck: aim at a tree or a rock and tap Winch (or drive a stake), or lay boards"
              : "Still stuck: aim at a tree or a rock and tap Winch, or drive a stake to winch to");
    }
    spin_tip_t_ = std::max(0.f, spin_tip_t_ - dt);
    boards_t_ = std::max(0.f, boards_t_ - dt);
    if (boards_t_ > 0) {  // (on the boards: out of the ruts)
        for (VehicleWheel &wh : truck_.wheel) {
            wh.sink *= 1 - std::min(1.f, dt * 2.5f);
        }
    }
    const bool aired = truck_.airborne();
    if ((!aired && air_t_ > 0.35f) || (truck_.impact > 1.6f && !in_hit_ && !in_thud_)) {  // a landing: a thud
        events_ |= EV_THUD;
        // (how hard: a hop light, a second in the air or a blow of 3.2 m/s full)
        thud_ = std::max(thud_, std::max(0.35f + 0.65f * clampf((air_t_ - 0.35f) / 0.65f, 0, 1), clampf(truck_.impact / 3.2f, 0.35f, 1)));
        in_thud_ = true;
        cam_kick_ = std::max(cam_kick_, clampf(air_t_ * 0.45f + truck_.impact * 0.06f, 0.08f, 0.45f));  // (the camera dips with it)
    } else if (truck_.impact < 1.f) {
        in_thud_ = false;
    }
    air_t_ = aired ? air_t_ + dt : 0.f;
    if (condition_ < 0.3f && fx_.rng.f() < dt * 5) {  // limping: smoke from under the bonnet
        fx_.emit(FX_SMOKE, truck_.at({fx_.rng.range(-0.3f, 0.3f), 0.62f, 1.4f}), truck_.v * 0.6f + V3{0, 0.8f, 0}, 0.12f, 1.4f, 0x58585A, 0.7f, 0.5f);
    }
    const bool upside = truck_.by.y < 0.25f;
    if (truck_.by.y > 0.6f) {
        rolled_ = false;  // back on its wheels (by itself or righted): the next roll counts again
    }
    if (upside && !rolled_) {
        rolled_ = true;
        wear(0.06f * armour());
        events_ |= EV_HIT;
        knock_cargo(0.35f);  // (over on its roof: the load went everywhere)
    }
    flipped_for_ = upside && fabsf(truck_.speed()) < 1.5f ? flipped_for_ + dt : 0;
    if (flipped_for_ > 1.2f && flipped_for_ - dt <= 1.2f) {
        if (jacks_ > 0) {
            toast("Rolled! %s to right the truck", act(true));
        } else if (truck_.by.y < -0.5f) {  // (on its roof a winch only drags it; on its side a pull can stand it up)
            toast("No jack left: %s for a tow", act(false));  // (the tap opens the tow card)
        } else {
            toast("No jack left: %s for a tow, or winch to a tree", act(false));
        }
    }
    // into water at a pace: a splash
    bool wading = false;
    for (const VehicleWheel &wh : truck_.wheel) {
        wading = wading || (wh.contact && wh.water);
    }
    if (wading && !was_wading_ && fabsf(truck_.speed()) > 2.5f) {
        events_ |= EV_SPLASH;
    }
    was_wading_ = wading;
    // too deep for the snorkel
    float level;
    if (world_.water(truck_.p.x, truck_.p.z, &level)) {
        const float depth = level - world_.ground(truck_.p.x, truck_.p.z);
        if (depth > wade()) {
            wear(dt * 0.05f);
            if (deep_wait_ <= 0) {
                toast("Too deep! Water in the engine");
                deep_wait_ = 5;
                events_ |= EV_WARN;
            }
        }
    }
    // fuel
    // (once at a fifth, once at a tenth, once empty, and empty again only when the pedal is tried a while later;
    // never over a view)
    const int stage = fuel_ <= 0 ? 3 : fuel_ < tank() * 0.1f ? 2 : fuel_ < tank() * 0.2f ? 1 : 0;
    if (fuel_ > tank() * 0.25f) {
        fuel_stage_ = 0;
    }
    // (the pedal the player presses: a dead engine never takes it up, so ctl.throttle stays 0)
    const bool again = stage == 3 && fuel_stage_ == 3 && low_fuel_warned_ <= 0 && (fabsf(last_y_) > 0.3f || fabsf(pedal_) > 0.3f);
    if ((stage > fuel_stage_ || again) && vista_cam_ < 0.3f) {
        const int base = nearest_base(truck_.p);  // (named: with nothing else to follow, the compass points there)
        if (stage == 3 || base < 0) {
            toast(stage == 3 ? "Out of fuel: %s for a jerry can or a tow" : stage == 2 ? "Fuel very low: a camp or a jerry can soon" : "Fuel low", act(false));
        } else {
            toast(stage == 2 ? "Fuel very low: %s is %d m away, or a jerry can" : "Fuel low: the nearest fuel is at %s, %d m", site_name(world_.site(base).name),
                  int(flat_dist(world_.site(base).p, truck_.p)));
        }
        fuel_stage_ = stage, low_fuel_warned_ = 60;
        events_ |= EV_WARN;
    }
    low_fuel_warned_ = std::max(0.f, low_fuel_warned_ - dt);
    // regions
    region_ = region_at(truck_.p.z);
    if (region_ != last_region_) {
        toast("%s", region_name(region_));
        last_region_ = region_;
        swell_t_ = std::max(swell_t_, 5.f);  // (the music swells: the new region's motif, in its key)
    }
    {
        const int open = open_regions();
        if (open > world_.open_regions && !demo_) {  // (reputation from salvage, a trail, a place: a pass opens; said)
            toast("The pass to %s is open!", region_name(open - 1));
            events_ |= EV_FANFARE;
        }
        world_.open_regions = open;
    }
    // the map fills in round the truck
    explore_wait_ -= dt;
    if (explore_wait_ <= 0) {
        explore_wait_ = 0.5f;
        for (int dz = -2; dz <= 2; ++dz) {
            for (int dx = -2; dx <= 2; ++dx) {
                const float x = truck_.p.x + float(dx) * EXC, z = truck_.p.z + float(dz) * EXC;
                if (dx * dx + dz * dz <= 5) {
                    mark_explored(x, z);
                }
            }
        }
    }
    // places found, camps reached
    for (int s = 0; s < world_.site_count(); ++s) {
        const Site &site = world_.site(s);
        const float d = flat_dist(site.p, truck_.p);
        const bool here = d < (site.kind == CAMP ? 16.f : 14.f);
        if (!here || site.region >= world_.open_regions) {
            continue;
        }
        if (!(found_ >> s & 1)) {
            found_ |= uint64_t(1) << s;
            if (site.kind == CAMP) {
                toast("Reached %s: the map shows what is near", site_name(site.name));
                reveal(site.p, 130);
            } else {
                const int pay = int(150 * REGION_PAY[site.region]);  // (finding pays: as much as a short job)
                earn(pay);
                rep_ += 5;
                events_ |= EV_PICKUP | EV_DISCOVER;
                if (site.kind == TOWER || site.kind == OVERLOOK) {
                    reveal(site.p, 200);  // from up there you see far
                }
                region_complete(site.region);  // (said first: a card coming up keeps it for after)
                if (!bot_ && !menu_.open && fabsf(truck_.speed()) < 3) {  // a card: what it is, a line of its story (driving on: a toast)
                    found_site_ = s, found_pay_ = pay;
                    open_menu(M_FOUND);
                } else {
                    toast("Found %s: +%d Marks", site_name(site.name), pay);
                }
            }
            events_ |= EV_SAVE;
        }
        if (is_base(s)) {
            jacks_ = 2;  // a base's workshop: the jacks, stakes and boards back in the truck
            anchors_ = std::max(anchors_, 2), boards_ = 2;
        }
        if (is_base(s) && camp_ != s) {
            camp_ = s;
            events_ |= EV_SAVE;
        }
    }
    // the job
    if (done_card_ && !menu_.open && !map_open_) {  // (a job's done card that waited for another card)
        done_card_ = false;
        open_menu(M_DONE);
    }
    if (job_.kind != J_RECOVER) {
        stranded_hooked_ = false;  // (the job given up)
    }
    if (stranded_leave_ > 0) {  // the truck pulled free drives off
        stranded_leave_ -= dt;
        stranded_ = stranded_ + V3{sinf(stranded_yaw_), 0, cosf(stranded_yaw_)} * (3.f * dt);
        stranded_.y = world_.ground(stranded_.x, stranded_.z);
    }
    if (job_.kind == J_RECOVER) {
        job_.time += dt;
        recover(dt);
    } else if (job_.kind != J_NONE) {
        job_.time += dt;
        const Site &to = world_.site(job_.to);
        if (flat_dist(to.p, truck_.p) < (to.kind == CAMP ? 16.f : 14.f) && fabsf(truck_.speed()) < 4) {
            finish_job();
        }
    }
    challenges(dt);
    meteorites(dt);
    wildlife(dt);
    expedition_end(dt);
    postcards(dt);
    check_feats(dt);
    daily_tell(dt);
    radio_call(dt);
    if (!demo_ && !bot_ && jobs_done_ < 3 && lifetime_ < 600 && hint_ < 4) {  // a new driver's tips, a minute or so apart
        static const float AT[4] = {25, 70, 125, 190};
        static const char *const TIP[4] = {
            "Tip: the blue flags on hilltops are summits. Open the map and tap one to pin it",
            "Tip: the grey dots on the map are places not yet found. Each pays, and goes in the logbook",
            "Tip: jobs from a camp's board open old cabins and, with your reputation, the passes",
            "Tip: stuck? Low range, lockers and letting air out first; then the winch, or boards",
        };
        if (time_ > AT[hint_]) {
            toast("%s", TIP[hint_++]);
        }
    }
    if (pin_on_ && flat_dist(pin_, truck_.p) < 15) {
        pin_on_ = false;
        toast("Here: the pin is off the map");
    }
    for (int i = 0; i < world_.landform_count(); ++i) {  // a summit reached: the view, the map below, a reward
        const V3 top = world_.summit(i);
        if (!(summits_ >> i & 1) && world_.landform(i).region < world_.open_regions && flat_dist(top, truck_.p) < 14 && truck_.p.y > top.y - 4) {
            summits_ = uint16_t(summits_ | 1 << i);
            const int pay = int(260 * REGION_PAY[world_.landform(i).region]);
            earn(pay);
            rep_ += 20;
            reveal(top, 320);
            toast("%s: the summit! +%d Marks, the land below mapped", world_.summit_name(i), pay);
            summit_view_ = 8;
            events_ |= EV_LEVEL | EV_FANFARE | EV_SAVE;
        }
    }
    for (int i = 0; i < World::CRATES; ++i) {  // a crate found: a colour inside (the first four), else Marks
        if (!(crates_ >> i & 1) && world_.crate(i).z < BAND * float(world_.open_regions) &&
                flat_dist(world_.crate(i), truck_.p) < (world_.crate_climb(i) ? 5.5f : 3.6f)) {  // (up a climb: the lip may stop the truck short)
            crates_ = uint16_t(crates_ | 1 << i);
            if (world_.crate_climb(i)) {  // a climber's cache: up a real climb, the next tier of a climbing part (to the second),
                static const int CLIMBING[3] = {P_TYRES, P_SUSPENSION, P_LOCKERS};  // else twice the Marks; a lesser climb's, half again
                int part = -1;
                for (const int p : CLIMBING) {
                    if (world_.crate_hard(i) && tiers_[p] < 2 && (part < 0 || PARTS[p].price[tiers_[p] + 1] < PARTS[part].price[tiers_[part] + 1])) {
                        part = p;
                    }
                }
                if (part >= 0) {
                    ++tiers_[part];
                    apply_parts();
                    toast("A climber's cache! %s fitted", part_what(part, tiers_[part]));
                } else {
                    const int pay = int((world_.crate_hard(i) ? 600 : 450) * REGION_PAY[region_at(world_.crate(i).z)]);
                    earn(pay);
                    toast("A climber's cache! Inside: %d Marks", pay);
                }
                events_ |= EV_PICKUP | EV_FANFARE | EV_SAVE;
                continue;
            }
            int got = 0;
            for (int k = SHOP_LIVERIES; k < NLIVERIES; ++k) {
                got += int(owned_ >> k & 1);
            }
            int cheapest = -1;  // the part whose next tier costs least (a crate of spares fits it)
            for (int p = 0; p < NPARTS; ++p) {
                if (tiers_[p] + 1 < PARTS[p].tiers && (cheapest < 0 || PARTS[p].price[tiers_[p] + 1] < PARTS[cheapest].price[tiers_[cheapest] + 1])) {
                    cheapest = p;
                }
            }
            if (got < NLIVERIES - SHOP_LIVERIES) {
                const int lv = SHOP_LIVERIES + got;
                owned_ |= 1 << lv;
                toast("A crate! Inside: %s paint (in the paint shop)", livery(lv).name);
            } else if (popcount(crates_) % 3 == 0 && cheapest >= 0) {
                ++tiers_[cheapest];
                apply_parts();
                toast("A crate of spares: %s fitted", part_what(cheapest, tiers_[cheapest]));
            } else {
                const int pay = int(300 * REGION_PAY[region_at(world_.crate(i).z)]);
                earn(pay);
                toast("A crate! Inside: %d Marks of spares", pay);
            }
            events_ |= EV_PICKUP | EV_SAVE;
        }
    }
    if (truck_.winch_on && !truck_.reeling && truck_.tension < 200 && truck_.cable < 3 && !pulling()) {
        truck_.winch_on = false;
        toast("Reeled in: the winch lets go");
    }
    if (save_wait_ <= 0 && !demo_) {  // now and then, so a crash loses little
        save_wait_ = 90;
        events_ |= EV_SAVE;
    }
    score_ = marks_;
}

// A recovery: find the stuck truck, hook the winch on and hold still while it drags it out of the mud.
void Ridgeback::recover(float dt)
{
    const float d = flat_dist(stranded_, truck_.p);
    if (!stranded_seen_ && d < 28) {
        stranded_seen_ = true;
        toast("There it is: hook the winch on and pull it free");
    }
    if (!stranded_hooked_) {
        return;
    }
    if (!truck_.winch_on) {
        stranded_hooked_ = false;
        return;
    }
    // It holds on by how deep it sits and how steep the ground is: it only comes while the cable beats that
    // (a weak winch on a deep one, or your truck sliding toward it: find a better spot, or a stronger winch).
    const V3 hook = truck_.at(truck_.winch_mount);
    const float soft = clampf(world_.softness(stranded_.x, stranded_.z), 0, 1), steep = 1 - world_.terrain(stranded_.x, stranded_.z).n.y;
    const float resist = 2200 + 2600 * soft + 6000 * steep;
    const float l = flat_dist(stranded_, hook);
    if (truck_.tension > resist && l > 2.8f) {  // coming, slowly, throwing mud (up to your bumper)
        const V3 to{hook.x - stranded_.x, 0, hook.z - stranded_.z};
        const float sp = std::min(truck_.winch_speed, 0.8f * (truck_.tension - resist) / resist);  // a strong winch drags it as fast as it reels
        stranded_ = stranded_ + to * (sp * dt / l);
        stranded_.y = world_.ground(stranded_.x, stranded_.z);
        truck_.anchor = stranded_ + V3{0, 0.9f, 0};
        if (fx_.rng.f() < dt * 10) {
            fx_.emit(FX_GRIT, stranded_ + V3{fx_.rng.range(-1, 1), 0.3f, fx_.rng.range(-1.5f, 1.5f)},
                     V3{fx_.rng.range(-1, 1), fx_.rng.range(1, 3), fx_.rng.range(-1, 1)}, 0.05f, 0.9f, 0x3E2C1E);
        }
    } else if (truck_.reeling && truck_.tension >= 0.95f * truck_.winch_force && stranded_warn_ <= 0) {
        const bool sliding = fabsf(truck_.speed()) > 0.3f;
        toast("%s", truck_.winch_force < resist ? "It won't budge: a stronger winch, or pull it off the slope another way"
              : sliding                         ? "Hold your truck still: it's sliding"
              : "Slow going: it's deep in. A stronger winch would be quicker");
        stranded_warn_ = sliding ? 6 : 20;
    }
    stranded_warn_ -= dt;
    const bool firm = soft < 0.55f && world_.terrain(stranded_.x, stranded_.z).n.y > 0.88f;
    const float moved = flat_dist(stranded_, stranded_start_);
    stranded_firm_ = firm && moved > 4.f ? stranded_firm_ + dt : 0.f;
    stranded_pull_ = clampf(moved / 8.f, 0, 1);
    if (l <= 2.8f && moved < 1.f) {  // at your bumper but hardly moved (your truck slid to it): no room left
        truck_.winch_on = truck_.reeling = false;
        stranded_hooked_ = false;
        toast("Your truck slid up to it: back off, brace, and hook again");
        return;
    }
    if (stranded_firm_ > 1.2f || moved > 18 || (l <= 2.8f && moved >= 1.f)) {  // on firm ground, or at your bumper: free
        truck_.winch_on = truck_.reeling = false;
        stranded_hooked_ = false;
        stranded_leave_ = 5;
        finish_job();
    }
}

// Meteorites: at night a star falls now and then and lands within a couple
// of hundred metres, glowing; winched out (a taut cable for a few seconds,
// longer for bigger ones; the biggest need a stronger winch) they pay.
void Ridgeback::meteorites(float dt)
{
    if (streak_ >= 0) {
        streak_ += dt / 1.3f;
        if (streak_ > 1) {
            streak_ = -1;
        }
    }
    if (dusk() > 0.55f && (meteor_wait_ -= dt) <= 0) {
        meteor_wait_ = rng_.range(50, 100);
        int slot = -1;
        for (int i = 0; i < MAX_METEORS; ++i) {
            if (!meteors_[i].on) {
                slot = i;
            }
        }
        for (int tries = 0; tries < 10 && slot >= 0; ++tries) {
            const float a = rng_.range(0, TAU), d = rng_.range(90, 220);
            const V3 p{truck_.p.x + sinf(a) * d, 0, truck_.p.z + cosf(a) * d};
            float level;
            if (fabsf(p.x) > HALF_W - 70 || p.z < 30 || p.z > BAND * float(world_.open_regions) - 30 || world_.water(p.x, p.z, &level) ||
                    world_.terrain(p.x, p.z).n.y < 0.85f || world_.in_break(p.x, p.z, 4) >= 0) {  // (not down a ravine)
                continue;
            }
            Meteorite &m = meteors_[slot];
            m = {{p.x, world_.ground(p.x, p.z), p.z}, float(1 + int(rng_.f() * rng_.f() * 3)), 0, true};
            streak_ = 0;
            const V3 dir = norm(V3{p.x - truck_.p.x, 0, p.z - truck_.p.z});
            streak_from_ = norm(dir * 0.5f + V3{rng_.range(-0.4f, 0.4f), 0.75f, 0});
            streak_to_ = norm(dir + V3{0, 0.06f, 0});
            static const char *const WAY[8] = {"north", "north-east", "east", "south-east", "south", "south-west", "west", "north-west"};
            toast("A falling star came down to the %s!", WAY[int(fmodf(atan2f(dir.x, dir.z) / TAU * 8 + 8.5f, 8))]);
            events_ |= EV_POWER | EV_STAR;
            break;
        }
    }
    salvage(dt);
    fallen_step(dt);
    if (hooked_ >= 0) {
        Meteorite &m = meteors_[hooked_];
        if (!truck_.winch_on || !m.on) {
            hooked_ = -1;
        } else if (tiers_[P_WINCH] + (TRUCKS[vehicle_].winch >= 1.5f ? 1 : 0) + 1 < int(ceilf(m.size))) {  // (each winch its size, as labelled; the Ox's one up)
            toast("Too heavy for this winch: fit a stronger one");
            truck_.winch_on = truck_.reeling = false;
            hooked_ = -1;
        } else {
            // it comes out (and slides toward the hook) while the cable strains
            const V3 hook = truck_.at(truck_.winch_mount);
            // (at the bumper the cable is at its shortest and goes slack, but the winch still has it: it keeps coming)
            if (truck_.tension > 0.3f * truck_.winch_force || (truck_.reeling && flat_dist(m.p, hook) < 2.4f)) {
                m.pull += dt / (3.f + 1.5f * m.size);
                const V3 to{hook.x - m.p.x, 0, hook.z - m.p.z};
                const float l = length(to);
                if (l > 1.8f) {
                    m.p = m.p + to * (0.3f * dt / l);
                    m.p.y = world_.ground(m.p.x, m.p.z);
                }
                truck_.anchor = m.p + V3{0, 0.3f, 0};
                if (fx_.rng.f() < dt * 8) {  // earth thrown up as it ploughs out
                    fx_.emit(FX_GRIT, m.p + V3{0, 0.2f, 0}, V3{fx_.rng.range(-1, 1), fx_.rng.range(1, 3), fx_.rng.range(-1, 1)}, 0.04f, 0.8f,
                             world_.surface_look(uint8_t(GROUND + NMATS * region_at(m.p.z))).soil);
                }
            }
            if (m.pull >= 1) {
                static const int PAY[3] = {60, 140, 260};
                const int pay = int(float(PAY[std::clamp(int(m.size) - 1, 0, 2)]) * REGION_PAY[region_at(m.p.z)]);
                earn(pay);
                ++meteors_got_;
                for (int k = 0; k < 18; ++k) {  // it bursts out of the ground in violet sparks and dust
                    fx_.emit(FX_GRIT, m.p + V3{0, 0.3f, 0}, V3{fx_.rng.range(-3, 3), fx_.rng.range(2, 6), fx_.rng.range(-3, 3)}, 0.04f, 1.2f, 0xB0A0FF);
                }
                for (int k = 0; k < 5; ++k) {
                    fx_.emit(FX_DUST, m.p + V3{0, 0.2f, 0}, V3{fx_.rng.range(-1, 1), 1, fx_.rng.range(-1, 1)}, 0.4f, 2.f,
                             world_.surface_look(uint8_t(GROUND + NMATS * region_at(m.p.z))).soil, 1, 0.5f);
                }
                m.on = false;
                truck_.winch_on = truck_.reeling = false;
                hooked_ = -1;
                toast("Meteorite out! +%d Marks", pay);
                events_ |= EV_SHIMMER;
                events_ |= EV_LEVEL | EV_SAVE;
            }
        }
    }
}

namespace {
// Whether the line o + v t (t 0..1) comes in through a face of a ring of n round b, as the scenery's prisms and a
// pine's tiers are drawn: its corners r0 out at y0 over b, r1 at y1 (nought: up to a point), the first turn radians
// round (0, 1 or 2); its middle leaning by l0 at y0, l1 at y1. Its ends have no faces, and a face shows from outside
// only: a line in through an end, or from within, sees through. Each face and end taken px t in (px: a pixel's part at
// t = 1).
bool through_ring(V3 o, V3 v, V3 b, float y0, float y1, float r0, float r1, int n, int turn, V3 l0, V3 l1, float px)
{
    static float way[6][6][2];  // (each face's way out across the ground: rings of 5 turned 0, 1 or 2 radians, then of 6)
    static bool made = false;
    if (!made) {
        for (int i = 0; i < 6; ++i) {
            for (int m = 0; m < 6; ++m) {
                const float a = float(i % 3) + (float(m) + 0.5f) * TAU / float(5 + i / 3);
                way[i][m][0] = cosf(a), way[i][m][1] = sinf(a);
            }
        }
        made = true;
    }
    // (upright in its own frame, its foot at nought: the lean taken off as the line climbs)
    const float k = 1 / (y1 - y0), lx = (l1.x - l0.x) * k, lz = (l1.z - l0.z) * k, y = o.y - b.y - y0;
    const float ox = o.x - b.x - l0.x - lx * y, oz = o.z - b.z - l0.z - lz * y, vx = v.x - lx * v.y, vz = v.z - lz * v.y;
    const float in = n == 5 ? 0.809017f : 0.866025f, s = in * (r1 - r0) * k, len = sqrtf(1 + s * s);  // (a face's middle, of r; its slope)
    float lo = 0, hi = 1;
    bool face = false;  // (in through a face)
    auto keep = [&](float a, float d, bool f) {  // (where a + d t is at most nought)
        if (fabsf(d) < 1e-9f) {
            hi = a > 0 ? -1.f : hi;
        } else if (d > 0) {
            hi = std::min(hi, -a / d);
        } else if (-a / d > lo) {
            lo = -a / d, face = f;
        }
    };
    keep(-y, px - v.y, false), keep(y + y0 - y1, v.y + px, false);
    for (int m = 0; m < n; ++m) {
        const float cx = way[(n - 5) * 3 + turn][m][0], cz = way[(n - 5) * 3 + turn][m][1];
        keep(cx * ox + cz * oz - s * y - in * r0, cx * vx + cz * vz - s * v.y + px * len, true);
    }
    return face && lo <= hi;
}

// Whether the line o + v t (t 0..1) comes in through a face of a closed shape round c (its corners pt, its faces f),
// each face taken px t in. (Taken as all its faces' insides together: a shape not quite convex, a little less.)
bool through_shape(V3 o, V3 v, V3 c, const V3 *pt, const uint8_t (*f)[3], int nf, float px)
{
    float lo = 0, hi = 1;
    for (int i = 0; i < nf; ++i) {
        const V3 a = pt[f[i][0]];
        V3 nn = norm(cross(pt[f[i][1]] - a, pt[f[i][2]] - a));
        nn = dot(nn, a - c) < 0 ? nn * -1 : nn;
        const float num = dot(nn, a - o), d = dot(nn, v) + px;  // (where d t is at most num)
        if (fabsf(d) < 1e-9f) {
            hi = num < 0 ? -1.f : hi;
        } else if (d > 0) {
            hi = std::min(hi, num / d);
        } else {
            lo = std::max(lo, num / d);
        }
        if (lo > hi) {
            return false;
        }
    }
    return lo > 0;  // (from within: its faces turned away)
}

// Whether the line o + v t (t 0..1) comes in through a ball as the scenery draws it (Scenery::ball, draw_rock): far
// (coarse), an octahedron, its corners 0.9 to 1.1 out; near, an icosahedron, a crown's 0.84 to 1.14 out, a rock's
// 0.86 to 1.10 and turned.
bool through_ball(V3 o, V3 v, V3 c, float rx, float ry, uint32_t seed, bool coarse, bool rock, float px)
{
    // (first whether the line passes within its widest)
    const float r = 1.15f * std::max(rx, ry), t = std::clamp(dot(c - o, v) / std::max(dot(v, v), 1e-9f), 0.f, 1.f);
    if (dot(o + v * t - c, o + v * t - c) > r * r) {
        return false;
    }
    static constexpr V3 OCT[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    static constexpr uint8_t OF[8][3] = {{0, 2, 4}, {4, 2, 1}, {1, 2, 5}, {5, 2, 0}, {0, 4, 3}, {4, 1, 3}, {1, 5, 3}, {5, 0, 3}};
    static constexpr float A = 0.525731f, B = 0.850651f;  // (an icosahedron's corners, of its radius)
    static constexpr V3 ICO[12] = {{-A, B, 0}, {A, B, 0}, {-A, -B, 0}, {A, -B, 0}, {0, -A, B}, {0, A, B}, {0, -A, -B}, {0, A, -B}, {B, 0, -A}, {B, 0, A}, {-B, 0, -A}, {-B, 0, A}};
    static constexpr uint8_t IF[20][3] = {{0, 11, 5}, {0, 5, 1}, {0, 1, 7},  {0, 7, 10}, {0, 10, 11}, {1, 5, 9}, {5, 11, 4}, {11, 10, 2}, {10, 7, 6}, {7, 1, 8},
        {3, 9, 4},  {3, 4, 2}, {3, 2, 6},  {3, 6, 8},  {3, 8, 9},   {4, 9, 5}, {2, 4, 11}, {6, 2, 10}, {8, 6, 7},  {9, 8, 1}
    };
    V3 pt[12];
    if (coarse) {
        for (int k = 0; k < 6; ++k) {
            const float j = 0.9f + 0.2f * hash2(int(seed), k, 16);
            pt[k] = c + V3{OCT[k].x * rx * j, OCT[k].y * ry * j, OCT[k].z * rx * j};
        }
        return through_shape(o, v, c, pt, OF, 8, px);
    }
    const float turn = rock ? hash2(int(seed), 3, 5) * TAU : 0, ct = cosf(turn), st = sinf(turn);
    for (int k = 0; k < 12; ++k) {
        const V3 u = ICO[k];
        const float j = rock ? 0.86f + 0.24f * hash2(int(seed), k, 6) : 0.84f + 0.3f * hash2(int(seed), k, 16);
        pt[k] = c + V3{(u.x * ct - u.z * st) * rx * j, u.y * ry * j, (u.x * st + u.z * ct) * rx * j};
    }
    return through_shape(o, v, c, pt, IF, 20, px);
}

// Whether a tree or a rock the scenery draws solid stands between the camera and p (an animal's body's middle, akey
// its key in the scenery's order), or just behind p: of the 6 m blocks' trees and the cells' rocks along the line (on
// 2.5 m past p), each drawn after the animal and whole (none fading at the reach's edge: reach the scenery's, or
// less), as Scenery::draw_tree and draw_rock make it at its depth: a pine's trunk (to 28 m) and tiers (three to 8 m,
// two to 15, then one), a birch's trunk and crowns, a cactus's column and arms (to 15 m), a bush, a rock (a 16 m
// block's first 14); no tree the scenery leaves out for the truck behind it. Each is taken 0.6 of a pixel in (a trunk
// 0.75): a line by an edge sees past it.
bool screened(const World &w, const Camera &cam, V3 p, float akey, float reach, V3 wind, float time, V3 truck)
{
    // (on past p: drawn after the animal, what stands just behind its middle covers it there as well, as a rock keyed
    // 0.8 of its size nearer than its middle, or a tree keyed by the middle of its height, can)
    p = cam.pos + (p - cam.pos) * (1 + 2.5f / std::max(length(p - cam.pos), 1e-3f));
    const V3 o = cam.pos, v = p - o;
    const float vv = v.x * v.x + v.z * v.z, end = cam.to_cam(p).z, px = 0.6f * end / cam.focal, thin = 0.75f * end / cam.focal;
    if (vv < 1) {
        return false;
    }
    auto flat = [&](V3 q) {  // (from the camera, across the ground)
        return sqrtf(sq(q.x - o.x) + sq(q.z - o.z));
    };
    // the trees whose reach the line passes within
    const V3 tc = cam.to_cam(truck);
    const P2 tp = cam.project(V3{tc.x, tc.y, std::max(tc.z, 0.5f)});
    const float tr = 1.9f * cam.focal / std::max(tc.z, 0.5f);
    const float sway = 0.05f * sqrtf(wind.x * wind.x + wind.z * wind.z);  // (the most a metre of a tree's height leans)
    static constexpr float WIDE[5] = {0.3f, 0.32f, 0, 0.81f, 0.3f}, PLUS[5] = {0, 0.64f, 0.7f, 0, 0};  // (its reach: of its height, and more)
    const float pad = 2.9f + 8 * sway;  // (the farthest any reaches: a tall birch)
    const int i0 = int(floorf((std::min(o.x, p.x) - pad) / (CELL * 3))), i1 = int(floorf((std::max(o.x, p.x) + pad) / (CELL * 3)));
    const int j0 = int(floorf((std::min(o.z, p.z) - pad) / (CELL * 3))), j1 = int(floorf((std::max(o.z, p.z) + pad) / (CELL * 3)));
    for (int bj = j0; bj <= j1; ++bj) {
        for (int bi = i0; bi <= i1; ++bi) {
            const Tree *t = w.tree(bi, bj);
            if (!t || t->kind > 4) {
                continue;
            }
            const V3 b = t->base;
            const float h = t->h, near = std::clamp(((b.x - o.x) * v.x + (b.z - o.z) * v.z) / vv, 0.f, 1.f), r = (WIDE[t->kind] + sway) * h + PLUS[t->kind];
            const float d = cam.to_cam(b + V3{0, h / 2, 0}).z;  // (its key, and the depth its shape goes by)
            if (sq(o.x + v.x * near - b.x) + sq(o.z + v.z * near - b.z) > r * r || d < 0 || d >= akey || flat(b) > reach - 3.9f || d > reach + h - 7.9f) {
                continue;
            }
            const V3 bc = cam.to_cam(b);
            if (tc.z > 0.5f && bc.z > 0.3f && bc.z < tc.z - 1.2f) {
                const P2 bp = cam.project(bc);
                if (fabsf(bp.x - tp.x) < 0.3f * h * cam.focal / bc.z + tr && bp.y > tp.y - tr) {
                    continue;
                }
            }
            const float g = 0.05f * h * (0.6f + 0.4f * gust(time, b.x, b.z));
            auto lean = [&](float f) {  // (how far the wind leans it at f of its height)
                return V3{wind.x, 0, wind.z} * (g * f * f);
            };
            const int lod = d < 8 ? 0 : d < 15 ? 1 : 2;  // (the shape drawn whole there: about each change, two cross)
            bool hit = false;
            if (t->kind == 2) {  // a cactus's column, and near, the upright halves of its arms
                hit = through_ring(o, v, b, 0, h, 0.2f, 0.17f, 6, 0, {}, lean(1), thin);
                for (int arm = 0; arm < 2 && lod < 2 && !hit; ++arm) {
                    if (hash2(int(t->seed), arm, 7) >= 0.25f) {
                        const V3 out = b + V3{arm ? 0.55f : -0.55f, h * (0.35f + 0.2f * hash2(int(t->seed), arm, 8)), 0};
                        hit = through_ring(o, v, out, 0, 0.35f * h, 0.13f, 0.11f, 6, 0, {}, lean(0.9f), thin);
                    }
                }
            } else if (t->kind == 3) {  // a bush
                const V3 c = b + V3{0, h * 0.4f, 0}, sw = lean(0.6f);
                const float rx = h * 0.7f, ry = h * 0.5f;
                V3 pt[10];
                for (int k = 0; k < 8; ++k) {
                    const float a = float(k) * TAU / 8 + hash2(int(t->seed), 1, 3), j = 0.85f + 0.3f * hash2(int(t->seed), k, 4);
                    pt[k] = c + V3{rx * j * cosf(a), ry * 0.15f * (hash2(int(t->seed), k, 5) - 0.5f), rx * j * sinf(a)} + sw * 0.6f;
                }
                pt[8] = c + V3{0, ry, 0} + sw, pt[9] = c - V3{0, ry * 0.7f, 0};
                static constexpr uint8_t BF[16][3] = {{0, 1, 8}, {1, 2, 8}, {2, 3, 8}, {3, 4, 8}, {4, 5, 8}, {5, 6, 8}, {6, 7, 8}, {7, 0, 8},
                    {1, 0, 9}, {2, 1, 9}, {3, 2, 9}, {4, 3, 9}, {5, 4, 9}, {6, 5, 9}, {7, 6, 9}, {0, 7, 9}
                };
                hit = through_shape(o, v, c, pt, BF, 16, px);
            } else if (t->kind == 1) {  // a birch: its trunk, its crowns (one, bigger, far off)
                const float tr0 = 0.09f * std::max(1.f, h / 6.5f);
                hit = through_ring(o, v, b, 0, 0.75f * h, tr0, 0.66f * tr0, 5, 0, {}, lean(0.75f), thin);
                for (int k = lod == 2 ? 1 : 0; k < (lod == 2 ? 2 : 3) && !hit; ++k) {
                    const float fr = 0.55f + 0.17f * float(k), sc = lod == 2 ? 1.25f : 1;
                    const V3 c = b + V3{(hash2(int(t->seed), k, 11) - 0.5f) * 0.9f, h * fr, (hash2(int(t->seed), k, 12) - 0.5f) * 0.9f} + lean(fr);
                    hit = through_ball(o, v, c, h * (0.25f - 0.035f * float(k)) * sc, h * 0.19f * sc, t->seed + uint32_t(k), lod > 0, false, px);
                }
            } else {  // a pine: its trunk, its tiers
                const float tr0 = 0.13f * std::max(1.f, h / 6.f);
                const bool med = lod > 0;
                hit = d <= 28 && through_ring(o, v, b, 0, 0.32f * h, tr0, 0.8f * tr0, 5, 0, {}, {}, thin);
                for (int k = 0; k < (lod == 2 ? 1 : med ? 2 : 3) && !hit; ++k) {
                    const float y0 = h * (0.18f + (med ? 0.34f : 0.24f) * float(k)), y1 = lod == 2 ? h : y0 + h * (med ? 0.56f : 0.46f);
                    hit = through_ring(o, v, b, y0, y1, h * (0.3f - (med ? 0.1f : 0.07f) * float(k)), 0, med ? 5 : 6, k, lean(y0 / h), lean(y1 / h), px);
                }
            }
            if (hit) {
                return true;
            }
        }
    }
    // the rocks: the cells along the line as far as a rock is drawn whole (and those beside it within a rock's reach,
    // 2 m out from its cell)
    const float rr = std::min(reach, 30.f), far = std::min(1.f, (rr - 7.9f + 2) / sqrtf(vv));
    const int r0 = int(floorf((std::min(o.z, o.z + v.z * far) - 2) / CELL)), r1 = int(floorf((std::max(o.z, o.z + v.z * far) + 2) / CELL));
    for (int j = r0; j <= r1; ++j) {
        float ta = 0, tb = far;  // (where the line is within a rock's reach of the row)
        if (fabsf(v.z) > 1e-6f) {
            const float za = (float(j) * CELL - 2 - o.z) / v.z, zb = (float(j + 1) * CELL + 2 - o.z) / v.z;
            ta = std::max(ta, std::min(za, zb)), tb = std::min(tb, std::max(za, zb));
        }
        const float xa = o.x + v.x * ta, xb = o.x + v.x * tb;
        for (int i = int(floorf((std::min(xa, xb) - 2) / CELL)), i1 = int(floorf((std::max(xa, xb) + 2) / CELL)); i <= i1 && ta <= tb; ++i) {
            const CellInfo &cl = w.cell(i, j);
            if (!cl.rock) {
                continue;
            }
            const Rock &rk = cl.rk;
            const float d = cam.to_cam(rk.c).z, key = d - 0.8f * rk.r, edge = rk.r > 0.6f ? rr + rk.r : std::min(24.f, rr + rk.r);
            if (d < 0 || key >= akey || d > edge - 7.9f || flat(rk.c) > rr - 7.9f || !through_ball(o, v, rk.c, rk.r, rk.ry, rk.seed, key > 10, true, px)) {
                continue;
            }
            int before = 0;  // (the rocks drawn first in its 16 m block)
            const int bi = int(floorf(float(i) / 8)), bj = int(floorf(float(j) / 8));
            for (int k = 0; k < 64 && before < 14 && (bi * 8 + (k & 7) != i || bj * 8 + (k >> 3) != j); ++k) {
                before += w.cell(bi * 8 + (k & 7), bj * 8 + (k >> 3)).rock;
            }
            if (before < 14) {
                return true;
            }
        }
    }
    return false;
}
}  // namespace

// An animal in front of the camera (dot past `ahead`), drawn and made out there (as deep as the last frame had it),
// nothing of the land between, nor the truck's own body, nor a tree or a rock.
bool Ridgeback::in_sight(const Animal &a, float ahead) const
{
    const V3 eye = a.p + V3{0, ANIMAL_HIP[a.kind % NSPECIES], 0};  // (its body's middle)
    if (dot(norm(eye - cam_.pos), cam_.fwd) < ahead || cam_.to_cam(eye).z > animal_reach_) {
        return false;
    }
    for (int k = 1; k < 6; ++k) {
        const V3 q = cam_.pos + (eye - cam_.pos) * (float(k) / 6);
        if (world_.ground(q.x, q.z) > q.y - 0.15f) {
            return false;
        }
    }
    // (the truck's body: the line to it through one of its model's parts, each 2 cm bigger, in its own frame; close
    // ahead, a small one hides behind the bonnet and the cab. The box round them all first: most lines pass clear of
    // it. 2 cm is half a pixel there: drawn, a part takes the pixel of a line that near it, and a slit under a pixel
    // between two, as between a roof and the light bar or the rack over it, shows nothing)
    const V3 o = truck_.local(cam_.pos), e = truck_.local(eye) - o;
    auto through = [&](const V3 & lo, const V3 & hi) {
        constexpr float G = 0.02f;
        float t0 = 0, t1 = 1;
        auto slab = [&](float s, float d, float l, float h) {  // (where along the line it is between l and h)
            if (fabsf(d) < 1e-6f) {
                t1 = s < l || s > h ? -1.f : t1;
                return;
            }
            const float ta = (l - s) / d, tb = (h - s) / d;
            t0 = std::max(t0, std::min(ta, tb)), t1 = std::min(t1, std::max(ta, tb));
        };
        slab(o.x, e.x, lo.x - G, hi.x + G), slab(o.y, e.y, lo.y - G, hi.y + G), slab(o.z, e.z, lo.z - G, hi.z + G);
        return t0 <= t1;
    };
    if (through(body_lo_, body_hi_)) {
        for (const MPart &p : model_.model.parts) {
            if (p.special < 0 && through(p.lo, p.hi)) {
                return false;
            }
        }
    }
    // (nor a tree or a rock the scenery draws after it: keyed as it keys an animal; its reach the haze's end and 4 m,
    // at least the animals' and 4)
    return !screened(world_, cam_, eye, scenery_.animal_key(cam_, world_, a), std::min(Scenery::DRAW, animal_reach_ + 4), wind_now(), time_, truck_.p);
}

// A kind seen (or photographed) for the first time in this land: the logbook, a reward; and the album, kept from land
// to land (one new to it said so).
void Ridgeback::log_species(const Animal &a, bool photo)
{
    const bool first_seen = !(species_ >> a.kind & 1);  // (a photo of one never seen: both rewards)
    const bool new_photo = photo && !(album_photos_ >> a.kind & 1);
    species_ = uint16_t(species_ | 1 << a.kind);
    album_seen_ = uint16_t(album_seen_ | 1 << a.kind);
    if (photo) {
        photos_ = uint16_t(photos_ | 1 << a.kind);
        album_photos_ = uint16_t(album_photos_ | 1 << a.kind);
        spot_t_ = 0;
    }
    const int pay = int(((photo ? 120 : 90) + (photo && first_seen ? 90 : 0)) * REGION_PAY[region_at(a.p.z)]);
    earn(pay);
    rep_ += 3;
    const int seen = popcount(album_seen_), here = popcount(photos_);
    if (photo) {  // (how many this land has: its gold needs them all, whatever the album kept from others)
        toast(new_photo ? "A photo of %s, new in the album! +%d Marks (%d of %d here)" : "A photo of %s! +%d Marks (%d of %d here)", species_name(a.kind), pay,
              here, int(NSPECIES));
    } else {
        toast("You saw %s! +%d Marks (%d of %d kinds; centre one and tap for its photo)", species_name(a.kind), pay, seen, int(NSPECIES));
    }
    events_ |= EV_PICKUP | EV_DISCOVER | EV_SAVE;
}

// What the action's photo would take: an animal in the middle of the view, within 40 m, its kind not yet photographed
// in this land (the tap is otherwise the usual tap).
const Animal *Ridgeback::photo_subject() const
{
    const Animal *best = nullptr;
    float bd = 40;
    for (const Animal &a : animals_) {
        const float d = flat_dist(a.p, truck_.p);
        if (a.on && !(photos_ >> a.kind & 1) && d < bd && in_sight(a, 0.95f)) {
            bd = d, best = &a;
        }
    }
    return best;
}

// The action's photo (a new kind goes in the logbook).
bool Ridgeback::photo()
{
    const Animal *best = photo_subject();
    if (!best) {
        return false;
    }
    log_species(*best, true);
    return true;
}

// Wildlife: up to four animals out of sight about the truck, a region's kinds (deer and foxes in the
// pines, boar among the birches, jackrabbits and coyotes on the mesas, goats and hares in the snow; at
// night only the foxes, coyotes and hares), and now and then a rarer one at its time: an elk at dawn in
// the pines, a lynx on the snow by night, a tortoise on the mesas after rain. They graze and wander;
// close to the truck they bolt away (a tortoise draws into its shell). The first of each kind seen in a
// land goes in the logbook.
void Ridgeback::wildlife(float dt)
{
    const int reg = region_at(truck_.p.z);
    const bool night = dusk() > 0.6f;
    int n = 0;
    hint_wait_ = std::max(0.f, hint_wait_ - dt);
    spot_t_ = std::max(0.f, spot_t_ - dt);
    heard_wait_ = std::max(0.f, heard_wait_ - dt);
    for (Animal &a : animals_) {
        if (!a.on) {
            continue;
        }
        const V3 away{a.p.x - truck_.p.x, 0, a.p.z - truck_.p.z};
        const float d = length(away);
        if (d > 125 || region_at(a.p.z) != reg) {
            a.on = false;
            continue;
        }
        ++n;
        static const float SCARE[NSPECIES] = {16, 10, 13, 7, 12, 15, 6, 20, 12, 5};  // (the small ones sit tight longer)
        const float scare = SCARE[a.kind] * (fabsf(truck_.speed()) > 5 ? 1.6f : 1.f);
        const bool bolting = d < scare && a.flee <= 0;
        if (d < scare) {
            a.flee = 4;
        }
        // heard: one bolting, a snort and its hooves (a small one's quick feet, a tortoise's hiss into its shell); now
        // and then a call out to 100 m (a deer's bark, a boar's grunts, a goat's bleat, an elk's bugle, a tortoise's
        // shell knocking on stone; a fox's yelps, a coyote's yips and a lynx's yowl mostly by night), as loud as it is
        // near (the nearest of a step's)
        static const uint8_t CALL_OF[NSPECIES] = {CALL_DEER, CALL_FOX, CALL_BOAR, CALL_COUNT, CALL_COYOTE, CALL_GOAT, CALL_COUNT, CALL_ELK, CALL_LYNX, CALL_SHELL};
        static const float CALL_EVERY[NSPECIES] = {40, 35, 14, 0, 30, 25, 0, 45, 40, 18};  // (about, s: a boar grunts as it roots; 0 never)
        static const uint8_t BOLT[NSPECIES] = {CALL_HOOVES, CALL_PATTER, CALL_HOOVES, CALL_PATTER, CALL_PATTER, CALL_HOOVES, CALL_PATTER,
                                               CALL_HOOVES, CALL_PATTER, CALL_HISS
                                              };
        uint8_t heard = CALL_COUNT;
        if (bolting) {
            heard = BOLT[a.kind];
        } else if (CALL_EVERY[a.kind] > 0 && (a.call -= dt) <= 0) {
            a.call = CALL_EVERY[a.kind] * rng_.range(0.6f, 1.4f);
            const bool by_night = a.kind == FOX || a.kind == COYOTE || a.kind == LYNX;
            heard = d < 100 && heard_wait_ <= 0 && (night == by_night || rng_.f() < 0.25f) ? CALL_OF[a.kind] : uint8_t(CALL_COUNT);
            heard_wait_ = heard < CALL_COUNT ? rng_.range(12, 30) : heard_wait_;
        }
        const float near = clampf(18 / std::max(d, 18.f), 0.1f, 1);
        if (heard < CALL_COUNT && near > heard_level_) {
            heard_ = heard, heard_level_ = near;
            events_ |= EV_CALL;
        }
        static const float RUN[NSPECIES] = {8.5f, 6.5f, 5.5f, 9.f, 7.5f, 5.5f, 8.f, 9.5f, 8.f, 0.f};  // (a tortoise stays put, drawn in)
        float want_speed, want_yaw = a.yaw;
        if (a.flee > 0) {
            a.flee -= dt;
            want_speed = RUN[a.kind];
            if (a.kind != TORTOISE) {  // (one drawn in stays as it was, not turning either)
                want_yaw = atan2f(away.x, away.z) + ((a.kind == JACKRABBIT || a.kind == HARE) ? 0.6f * sinf(a.phase * 0.4f) : 0);  // (the hares zigzag)
            }
        } else {
            if ((a.turn_wait -= dt) <= 0) {  // graze, then amble a few steps
                a.turn_wait = rng_.range(2, 6);
                a.yaw += rng_.range(-1.2f, 1.2f);
                a.speed = (rng_.f() < 0.45f ? 0 : rng_.range(0.5f, 1.2f)) * (a.kind == TORTOISE ? 0.2f : 1.f);  // (a tortoise's plod)
            }
            want_speed = a.speed;
        }
        a.yaw += angle_diff(a.yaw, want_yaw) * std::min(1.f, dt * 5);
        a.speed += (want_speed - a.speed) * std::min(1.f, dt * 3);
        const V3 step{sinf(a.yaw) * a.speed * dt, 0, cosf(a.yaw) * a.speed * dt};
        float level;
        const V3 next = a.p + step;
        if (world_.water(next.x, next.z, &level) && level > world_.ground(next.x, next.z) + 0.2f) {
            a.yaw += 1.5f;  // not into the water
        } else {
            a.p = next;
            a.p.y = world_.ground(a.p.x, a.p.z);
        }
        a.phase += dt * (2 + a.speed * 2.2f);
        // seen: near enough the truck to make out (by its size), in front of the camera, nothing of the land between
        static const float SEE[NSPECIES] = {26, 18, 20, 14, 18, 20, 13, 32, 16, 11};
        // (one looked for and out of sight is out of sight for a hint too, which wants it nearer the view's middle)
        const bool looked = !(species_ >> a.kind & 1) && !demo_ && d < SEE[a.kind];
        if (looked && in_sight(a, 0.75f)) {
            log_species(a, false);
        } else if (!looked && !(photos_ >> a.kind & 1) && !demo_ && !a.hinted && d < 38 && hints_[a.kind] < 2 && hint_wait_ <= 0 && vista_cam_ < 0.2f &&
                   in_sight(a, 0.88f)) {  // one not in the album ahead: say so (twice a kind at most, a minute apart; not in a view)
            a.hinted = true;
            ++hints_[a.kind], hint_wait_ = 60;
            spot_ = int(&a - animals_), spot_t_ = 5;  // (a viewfinder's corners round it for a while: where it is)
            char who[24];
            snprintf(who, sizeof(who), "%s", species_name(a.kind));
            who[0] = char(toupper(who[0]));
            toast("%s ahead! Centre it and %s for a photo", who, act(false));
        }
    }
    if ((animal_wait_ -= dt) > 0 || n >= (night ? 2 : 4) || world_.open_regions <= reg) {
        return;
    }
    animal_wait_ = rng_.range(3, 8);
    static const uint8_t KINDS[NREGIONS][3] = {{DEER, DEER, FOX}, {DEER, BOAR, FOX}, {JACKRABBIT, COYOTE, JACKRABBIT}, {GOAT, HARE, GOAT}};
    uint8_t kind = KINDS[reg][rng_.below(3)];
    if (night) {
        kind = reg == DESERT ? COYOTE : reg == SNOW ? HARE : FOX;
    }
    {
        // a rarer one, a third of those met at its time: the sun low of a morning in the pines, night on the snow, the
        // mesas by day after rain (within five minutes of it)
        const float sun = sun_elevation();
        const int rare = reg == PINE && tod_ < 0.5f && sun > -0.35f && sun < 0.5f ? ELK : reg == SNOW && night ? LYNX
                         : reg == DESERT && !night && dry_t_ < 300 ? TORTOISE : -1;
        if (rare >= 0 && rng_.below(3) == 0) {
            kind = uint8_t(rare);
        }
    }
    const float ang = atan2f(cam_.fwd.x, cam_.fwd.z) + rng_.range(-1.1f, 1.1f), d = rng_.range(42, 70);  // ahead, out where it will be met
    const V3 at{truck_.p.x + sinf(ang) * d, 0, truck_.p.z + cosf(ang) * d};
    float level;
    if (fabsf(at.x) > HALF_W - 60 || region_at(at.z) != reg || world_.water(at.x, at.z, &level) || world_.terrain(at.x, at.z).n.y < 0.85f ||
            world_.trail_distance(at.x, at.z) < 4) {
        return;
    }
    const int herd = (kind == DEER || kind == GOAT || kind == BOAR || kind == ELK) ? 1 + rng_.below(3) : 1;
    for (int h = 0; h < herd; ++h) {
        for (Animal &a : animals_) {
            if (!a.on) {
                a = Animal{};
                a.on = true, a.kind = kind;
                a.p = at + V3{rng_.range(-4, 4), 0, rng_.range(-4, 4)};
                a.p.y = world_.ground(a.p.x, a.p.z);
                a.yaw = rng_.range(0, TAU), a.turn_wait = rng_.range(0.5f, 3), a.call = rng_.range(1, 8);  // (heard soon: often before seen)
                break;
            }
        }
    }
}

// ---- the land's end ------------------------------------------------------------------------------

int Ridgeback::frost_top() const
{
    int any = -1;
    for (int i = 0; i < world_.landform_count(); ++i) {
        const World::Landform &f = world_.landform(i);
        if (f.region == NREGIONS - 1) {
            if (f.marked) {
                return i;
            }
            any = any < 0 ? i : any;
        }
    }
    return any;
}

bool Ridgeback::land_crossed() const  // (a land with no summit on Frost Pass: its pass open is the end)
{
    const int top = frost_top();
    return world_.open_regions >= NREGIONS && (top < 0 || (summits_ >> top & 1));
}

// The land's days, km, tows and trails since it began, as its stamp keeps them: the km in tenths as every card prints a
// distance (%.1f of the km as a float: the float times ten is exact in a double, rounded half to even as printf does;
// cut down to the tenth, the passport said 44.4 km where the records and the logbook said 44.5)
Ridgeback::Stamp Ridgeback::land_so_far() const
{
    Stamp s;
    s.seed = world_.seed(), s.lands = uint8_t(std::min(lands_, 255));
    s.days = uint16_t(std::min<uint32_t>(days_ - std::min(end_days0_, days_), 65535));
    s.km10 = uint16_t(std::clamp(int(lrint(double(std::max(0.f, distance_ - end_m0_) / 1000) * 10)), 0, 65535));
    s.tows = uint8_t(std::clamp(tows_ - end_tows0_, 0, 255)), s.trails = uint8_t(popcount(ch_done_));
    return s;
}

// The land crossed: Frost Pass open and its summit reached. Its stamp goes in the passport there and then, its card
// comes up once the view from the top is over and the truck stopped (nothing else up); the stamp turns gold once
// everything in the land is found. Its counts from where the land began (a land made new: from here).
void Ridgeback::expedition_end(float dt)
{
    if (end_land_ != world_.seed()) {  // (a land begun: its postcards none yet)
        end_land_ = world_.seed(), end_days0_ = days_, end_m0_ = distance_, end_tows0_ = tows_, end_state_ = 0;
        cards_ = card_told_ = 0;
    }
    if (demo_ || bot_) {
        return;
    }
    if ((end_wait_ -= dt) > 0) {
        return;
    }
    end_wait_ = 0.5f;
    if (!(end_state_ & END_STAMPED) && land_crossed()) {
        const Stamp s = land_so_far();
        for (int i = std::min(stamps_n_, STAMPS - 1); i > 0; --i) {
            stamps_[i] = stamps_[i - 1];
        }
        stamps_[0] = s, stamps_n_ = std::min(stamps_n_ + 1, STAMPS), stamped_ = std::min(stamped_ + 1, 65535);
        end_state_ |= END_STAMPED;
        events_ |= EV_SAVE;
    }
    if ((end_state_ & END_STAMPED) && !(end_state_ & END_GOLD) && progress() >= 1000) {
        end_state_ |= END_GOLD, golds_ = std::min(golds_ + 1, stamped_);
        for (int i = 0; i < stamps_n_; ++i) {
            if (stamps_[i].seed == world_.seed() && stamps_[i].lands == std::min(lands_, 255)) {
                stamps_[i].gold = 1;
                break;
            }
        }
        if (end_state_ & END_SHOWN) {  // (found last, after the card: said; else the card says it)
            toast("Everything in the land found: its stamp in your passport is gold");
            events_ |= EV_FANFARE;
        }
        events_ |= EV_SAVE;
    }
    if ((end_state_ & END_STAMPED) && !(end_state_ & END_SHOWN) && !menu_.open && !map_open_ && summit_view_ <= 0 && ch_ < 0 &&
            fabsf(truck_.speed()) < 3) {
        end_state_ |= END_SHOWN, end_back_ = M_NONE;  // (closed: back to the drive)
        open_menu(M_END);
        events_ |= EV_FANFARE | EV_LEVEL | EV_SAVE;
    }
}

// A stamp's land, as the passport names it: the first, one started afresh, or its number (from the fourth new one, its
// weather; one of the driver's own, said).
void Ridgeback::land_label(char *out, int n, const Stamp &s) const
{
    const Temper *t = land_temper(s.seed, s.lands);
    if (s.lands == 0) {
        snprintf(out, size_t(n), "%s", s.seed == FIRST_LAND ? "The first land" : "A land from scratch");
    } else {
        snprintf(out, size_t(n), "Land %d%s%s%s", s.lands + 1, t ? ", " : "", t ? t->name : "", s.seed != family_land(s.lands) ? ", yours" : "");
    }
}

// ---- postcards -----------------------------------------------------------------------------------

// A place's moment, by its kind (and where it is): dusk at an arch, a cabin and an overlook; dawn at a giant tree and a
// cairn (on the snow: fresh snow on it); night at a fire lookout and a hot spring; the weather at a wreck and the falls
// (the woods' rain or a storm, the mesas' dust, the snow's snowfall).
Ridgeback::Moment Ridgeback::moment(int s) const
{
    const Site &site = world_.site(s);
    switch (site.kind) {
    case CAIRN:
        return site.region == SNOW ? MO_FRESH : MO_DAWN;
    case GIANT:
        return MO_DAWN;
    case TOWER:
    case SPRING:
        return MO_NIGHT;
    case WRECK:
    case FALLS:
        return MO_WEATHER;
    default:  // (an arch, a cabin, an overlook)
        return MO_DUSK;
    }
}

bool Ridgeback::moment_now(int s) const
{
    const float sun = sun_elevation();
    const int region = world_.site(s).region;
    switch (moment(s)) {
    case MO_DAWN:
        return tod_ < 0.5f && sun > -0.25f && sun < 0.4f;
    case MO_DUSK:
        return tod_ > 0.5f && sun > -0.25f && sun < 0.4f;
    case MO_NIGHT:
        return dusk() > 0.85f;
    case MO_WEATHER:
        return storm_t_ >= 0 || (region == SNOW ? weather_.snow > 0.3f : region == DESERT ? weather_.dust > 0.4f || weather_.rain > 0.3f : weather_.rain > 0.3f);
    default:
        return world_.fresh > 0.3f;
    }
}

const char *Ridgeback::moment_name(int s) const
{
    const int region = world_.site(s).region;
    switch (moment(s)) {
    case MO_DAWN:
        return "at dawn";
    case MO_DUSK:
        return "at dusk";
    case MO_NIGHT:
        return "by night";
    case MO_WEATHER:
        return region == SNOW ? "in falling snow" : region == DESERT ? "in the blowing dust" : "in the rain";
    default:
        return "in fresh snow";
    }
}

void Ridgeback::moment_said(int s, char *out, int n) const
{
    if (moment(s) == MO_WEATHER && storm_t_ >= 0) {  // (a storm over it: "Leafdrop Falls in the gale")
        snprintf(out, size_t(n), "in the %s", storm_name());
    } else {
        snprintf(out, size_t(n), "%s", moment_name(s));
    }
}

bool Ridgeback::card_here(int s, V3 at) const
{
    const Site &site = world_.site(s);
    if (site.kind != FALLS) {
        return true;
    }
    // (its face a metre behind its middle, turned down its stream as World::place_yaw has it: its white water seen from
    // before it, as Scenery::draw_site draws it; from behind, only the rock of its lip)
    const float yaw = world_.place_yaw(s);
    return (at.x - site.p.x) * sinf(yaw) + (at.z - site.p.z) * cosf(yaw) > -1;
}

int Ridgeback::card_in_view(float far) const
{
    const V3 fwd = norm(V3{cam_.fwd.x, 0, cam_.fwd.z} + V3{1e-4f, 0, 0});
    int best = -1;
    float bd = far;
    for (int s = 0; s < world_.site_count(); ++s) {
        const Site &site = world_.site(s);
        const V3 to{site.p.x - cam_.pos.x, 0, site.p.z - cam_.pos.z};
        const float d = flat_dist(site.p, truck_.p);
        if (!card_in_set(s) || s == tow_ || !(found_ >> s & 1) || (cards_ >> s & 1) || d >= bd || dot(norm(to + V3{1e-4f, 0, 0}), fwd) < 0.9f ||
                !moment_now(s) || !card_here(s, cam_.pos)) {  // (a wreck on the winch or the strap: not where it lay)
            continue;
        }
        bd = d, best = s;
    }
    return best;
}

// The action's postcard: a place found, in the middle of the view within 70 m, at its moment, stopped (once a land).
bool Ridgeback::postcard()
{
    const int s = demo_ || fabsf(truck_.speed()) > 4 ? -1 : card_in_view(70);
    if (s < 0) {
        return false;
    }
    const Site &site = world_.site(s);
    cards_ |= uint64_t(1) << s;
    postcards_ = std::min(postcards_ + 1, 65535);
    int all = 0;
    for (int i = 0; i < world_.site_count(); ++i) {
        all += card_in_set(i);
    }
    const int pay = int(80 * REGION_PAY[site.region]);
    earn(pay);
    rep_ += 2;
    char said[32];
    moment_said(s, said, sizeof(said));
    toast("A postcard: %s %s! +%d Marks (%d of %d here)", site_name(site.name), said, pay, popcount(uint32_t(cards_)) + popcount(uint32_t(cards_ >> 32)), all);
    events_ |= EV_PICKUP | EV_SAVE;
    return true;
}

// Stopped by a place found at its moment, its postcard not taken: said, once a visit (till the truck is 120 m off it),
// one place a second.
void Ridgeback::postcards(float dt)
{
    if (demo_ || bot_ || (card_wait_ -= dt) > 0) {
        return;
    }
    card_wait_ = 1;
    bool still = !menu_.open && fabsf(truck_.speed()) <= 2 && ch_ < 0;
    for (int s = 0; s < world_.site_count(); ++s) {
        const Site &site = world_.site(s);
        const uint64_t bit = uint64_t(1) << s;
        const float d = flat_dist(site.p, truck_.p);
        if (d > 120) {
            card_told_ &= ~bit;
        } else if (still && d < 70 && card_in_set(s) && s != tow_ && !(card_told_ & bit) && (found_ & bit) && !(cards_ & bit) && moment_now(s)) {
            card_told_ |= bit, still = false;
            char said[32];
            moment_said(s, said, sizeof(said));
            toast("%s %s: %s and %s for a postcard", site_name(site.name), said, card_how(s, card_here(s, cam_.pos)), act(false));
        }
    }
}

// Challenge trails: a trailhead found stays on the map; driving through it
// starts the trail; each flag in turn; the last one pays (well the first time).
void Ridgeback::challenges(float dt)
{
    ch_lost_wait_ = std::max(0.f, ch_lost_wait_ - dt);
    const float sp = fabsf(truck_.speed());
    for (int t = 0; t < world_.challenge_count(); ++t) {
        const Challenge &c = world_.challenge(t);
        if (c.region >= world_.open_regions) {
            continue;
        }
        const float d = flat_dist(c.flag[0], truck_.p);
        if (!(ch_found_ >> t & 1) && d < 30) {
            ch_found_ = uint16_t(ch_found_ | 1 << t);
            toast(t == daily_trail() && daily_done_ != daily_key() ? "Found the trail of the day: %s (%s). Stop at its sign to start"
                  : "Trail found: %s (%s). Stop at its sign to start", trail_name(t), level_name(c.level));
            events_ |= EV_PICKUP | EV_SAVE;
        }
        if (sign_hint_ == t && d > 15) {
            sign_hint_ = -1;
        }
        if (ch_ < 0 && d < 7 && sp < 1.5f && !menu_.open && sign_hint_ != t) {  // stopped at its sign: say how to start
            sign_hint_ = t;
            if (t == daily_trail() && daily_done_ != daily_key()) {
                toast("%s, the trail of the day (+%d Marks), %d m: %s to start", trail_name(t), daily_pay(t), int(trail_length(c)), act(false));
            } else {
                toast("%s, %d m: %s to start%s", trail_name(t), int(trail_length(c)), act(false), ch_done_ >> t & 1 ? " again" : "");
            }
            events_ |= EV_POWER;
        }
    }
    if (ch_ < 0) {
        return;
    }
    run_sample(dt);
    const Challenge &c = world_.challenge(ch_);
    const float d = flat_dist(c.flag[ch_next_], truck_.p);
    // (the last flag, at a place: a wider ring; a crawl's in its rock: a narrow one, the rock driven, not gone round)
    const bool last = ch_next_ + 1 >= c.n;
    const float ring = c.level >= 4 ? (last ? 4.5f : 3.f) : last ? 7.5f : 5.5f;
    if (d < ring) {
        if (++ch_next_ >= c.n) {
            const bool first = !(ch_done_ >> ch_ & 1), clean = ch_clean_ && !(clean_paid_ >> ch_ & 1);  // (its clean bonus: once, on the first clean finish)
            const float base = 120 * float(c.level) * REGION_PAY[c.region];
            const int pay = first ? int(base * (clean ? 1.5f : 1.f)) : 25 + (clean ? int(base * 0.5f) : 0), rep = first ? 12 * c.level : 1;
            const bool today = ch_ == daily_trail() && daily_done_ != daily_key();
            const int extra = today ? daily_pay(ch_) : 0;  // (before this run's rep: what its sign said)
            earn(pay);
            rep_ += rep;
            ch_done_ = uint16_t(ch_done_ | 1 << ch_);
            clean_paid_ = uint16_t(clean_paid_ | (clean ? 1 << ch_ : 0));
            feats_due_ |= ch_clean_ ? 1u << F_CLEAN : 0u;
            toast("%s done%s +%d Marks, +%d rep", trail_name(ch_), clean ? ", clean!" : "!", pay, rep);
            run_end();
            if (today) {
                earn(extra);
                daily_done_ = daily_key(), daily_told_ = daily_done_, ++dailies_;
                toast("The trail of the day: +%d Marks more. Another %s", extra, day_in_ ? "tomorrow" : "with the next day");
            }
            unlock_trucks();
            events_ |= EV_LEVEL | EV_FANFARE | EV_SAVE;
            ch_ = -1;  // (a pass it opened: said as the next frame finds it open)
            return;
        }
        // (the flag's count is on the status line: a chime, no message; racing a ghost, rising ahead of it, falling behind)
        events_ |= EV_PICKUP | ghost_flag(c.flag[ch_next_ - 1], ring);
    } else if (d > 70 && ch_lost_wait_ <= 0) {
        toast("Off the trail: flag %d is %d m away", ch_next_, int(d));
        ch_lost_wait_ = 10;
    }
}

}  // namespace rb
}  // namespace games
