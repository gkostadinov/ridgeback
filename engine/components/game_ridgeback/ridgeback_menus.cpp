// SPDX-License-Identifier: Apache-2.0
// Ridgeback's taps and menus (the class: ridgeback_game.h).
#include "ridgeback_game.h"

namespace games {
namespace rb {

// ---- the player's taps -------------------------------------------------------------------------

// Where the truck can stand near p: a spot within reach (facing yaw0 or across it; or toward *to, keep_off from it)
// whose ground under all of the truck, rocks included, is level enough and dry (above the river: water() answers for
// its dry banks too), the nearest and most level, about as high as at p (never up a bank, a free climb, nor down a
// cliff), clear of trunks, no steeper than the tyres hold it braked on that ground (on ice, snow or mud a slope it
// would stand on on rock slides it away: any such only when nothing else is in reach, s.holds false; in a storm, with
// its strongest gust shoving it as well), short of a closed pass, and not by a spot it slid from (n_slid of them).
// s.level false: none.
Ridgeback::SetDown Ridgeback::set_down_spot(V3 p, float yaw0, float reach, bool across, const V3 *to, float keep_off, const V3 *slid, int n_slid)
{
    SetDown s{p, yaw0, world_.ground(p.x, p.z), false, false};
    float best = 1e9f;
    const float g0 = s.top, zmax = world_.open_regions < NREGIONS ? BAND * float(world_.open_regions) - 5 : 1e9f;  // (short of a closed pass's bar)
    // (a storm's strongest gust, as the slope it adds: blowing from either end of the wind's slow swings, as it may
    // in the minutes the truck stands there)
    V3 shove[4];
    const int n_shove = weather_.storm > 0 ? 4 : 0;
    for (int k = 0; k < n_shove; ++k) {
        shove[k] = storm_push(wind_in(1, (k & 1) ? 1.f : -1.f, (k & 2) ? 1.f : -1.f), 1) * (1 / (9.81f * truck_.spec.mass));
    }
    auto trunk = [&](float x, float z) {
        const int bi = int(floorf(x / (CELL * 3))), bj = int(floorf(z / (CELL * 3)));
        for (int j = bj - 1; j <= bj + 1; ++j)
            for (int i = bi - 1; i <= bi + 1; ++i) {
                const Tree *t = world_.tree(i, j);
                if (t && t->kind != 3 && sq(t->base.x - x) + sq(t->base.z - z) < 3.2f * 3.2f) {
                    return true;
                }
            }
        return false;
    };
    for (int a = -1; a < 16; ++a) {
        for (float r = (a < 0 ? 0.f : 1.5f); r <= (a < 0 ? 0.f : reach); r += 1.5f) {
            const float x = p.x + (a < 0 ? 0 : sinf(float(a) * TAU / 16) * r), z = p.z + (a < 0 ? 0 : cosf(float(a) * TAU / 16) * r);
            bool off = r >= best || (to && sq(to->x - x) + sq(to->z - z) < keep_off * keep_off) || z > zmax;
            for (int k = 0; k < n_slid && !off; ++k) {
                off = sq(slid[k].x - x) + sq(slid[k].z - z) < 4.5f * 4.5f;
            }
            if (off) {
                continue;
            }
            float lv = -1e9f;
            world_.water(x, z, &lv);
            const float near = r + (trunk(x, z) ? 12.f : 0.f);
            for (int turn = 0; turn < (across ? 2 : 1); ++turn) {
                const float y = to ? atan2f(to->x - x, to->z - z) : yaw0 + float(turn) * PI / 2, cy = cosf(y), sy = sinf(y);
                float lo = 1e9f, hi = -1e9f, wh[4], wg[4], grip = 1;
                for (int k = 0; k < 8; ++k) {  // its four wheels and the four corners of its body
                    const float fx = (k & 1) ? 1.f : -1.f, fz = k < 4 ? ((k & 2) ? 1.45f : -1.45f) : ((k & 2) ? 2.3f : -2.3f);
                    const float px = x + fx * cy + fz * sy, pz = z + fz * cy - fx * sy;
                    const Contact c = world_.touch(px, pz);
                    lo = std::min(lo, c.h), hi = std::max(hi, c.h);
                    if (k < 4) {
                        wh[k] = c.h, wg[k] = c.rock ? world_.ground(px, pz) : c.h, grip = std::min(grip, world_.grip(c.surface, aired_));
                    }
                }
                // (the slope under its wheels, on the rocks and on the ground beside them, as a wheel up on a rock soon
                // drops off it: braked, it holds on one well inside the tyres' grip)
                float steep = 0;
                for (int q = 0; q < 2; ++q) {
                    const float *h = q ? wg : wh;
                    const float along = (h[2] + h[3] - h[0] - h[1]) / (2 * 2.9f), side = (h[1] + h[3] - h[0] - h[2]) / (2 * 2.f);
                    const float dx = -(along * sy + side * cy), dz = side * sy - along * cy;  // (downhill, on the map)
                    steep = std::max(steep, sqrtf(dx * dx + dz * dz));
                    for (int k = 0; k < n_shove; ++k) {
                        steep = std::max(steep, sqrtf(sq(dx + shove[k].x) + sq(dz + shove[k].z)));
                    }
                }
                const float slip = std::max(0.f, steep - 0.6f * grip);
                const float cost = near + (hi - lo > 0.85f ? 6.f : 0.f) + 10 * std::max(0.f, hi - g0 - 1) + 1.5f * std::max(0.f, g0 - hi - 2) + (slip > 0 ? 100 + 60 * slip : 0.f);
                if (hi - lo < 1.3f && lv < lo - 0.05f && cost < best) {
                    best = cost, s = {{x, 0, z}, y, hi, true, slip <= 0};
                }
            }
        }
    }
    return s;
}

// The truck set down at s, above the highest ground under it (never into a bank or a rock: the body would be thrown
// out of it), and settled there braked, stepped as drive() steps it (out of the trees and buildings it was set down
// in, too); whether it then stands still on its wheels (a second more, still for the last half of it: else it is
// sliding or rolling away), in a storm against its strongest gust; *slide: how far it went in that half second.
bool Ridgeback::set_down(const SetDown &s, float *slide)
{
    truck_.place({s.at.x, s.top + 1.1f, s.at.z}, s.yaw);
    truck_.ctl.steer = truck_.ctl.throttle = 0, truck_.ctl.brake = 1;
    const V3 push = truck_.push;
    truck_.push = storm_push(wind_in(1, sinf(time_ * 0.31f), sinf(time_ * 0.17f)), 1);
    V3 half{0, 0, 0};
    for (int k = 0; k < 90 + 120; ++k) {
        truck_.step(STEP, world_);
        if (k % 4 == 3) {
            collide();
        }
        if (k == 89) {
            truck_.v = truck_.w = V3{0, 0, 0};
        } else if (k == 90 + 59) {
            half = truck_.p;
        }
    }
    const bool still = flat_dist(truck_.p, half) < 0.04f && truck_.by.y > 0.6f;
    if (slide) {
        *slide = truck_.by.y > 0.6f ? flat_dist(truck_.p, half) : 1e9f;
    }
    truck_.v = truck_.w = V3{0, 0, 0};
    truck_.push = push;
    return still;
}

// The truck set down near p (as set_down_spot), on the best spot where it then stands still: four tried at most,
// each under two seconds of the physics (about 0.5 ms on a desktop), and further out (twice the reach) when there is
// nowhere it would hold within reach; none of the four still (a storm's gusts on a steep slope), the one it slid
// least on. Nowhere near level enough even there: at p, set down high and let it settle.
void Ridgeback::set_down_near(V3 p, float yaw0, float reach, bool across, const V3 *to, float keep_off)
{
    V3 slid[3];
    SetDown least{};
    float r = reach, least_slide = 1e9f;
    for (int n = 0;;) {
        SetDown s = set_down_spot(p, yaw0, r, across, to, keep_off, slid, n);
        if (!s.holds && r == reach) {
            r = 2 * reach;
            continue;
        }
        if (!s.level) {
            s.top = world_.ground(p.x, p.z) + 0.6f;
        }
        float slide;
        if (set_down(s, &slide) || !s.level) {
            return;
        }
        if (slide < least_slide) {
            least = s, least_slide = slide;
        }
        if (n == 3) {
            if (least_slide < slide) {
                set_down(least);
            }
            return;
        }
        slid[n++] = s.at;
    }
}

// A roll righted with a jack: on the nearest level, dry spot within 16 m where it stands (32 m when nothing nearer
// holds it), facing as it lay or across (see action()).
void Ridgeback::right_with_jack()
{
    --jacks_;
    flips_ = std::min(flips_ + 1, 9999);
    set_down_near(truck_.p, atan2f(truck_.bz.x, truck_.bz.z), 16, true);
    wear(0.05f * armour());
    rolled_ = false;
    ch_clean_ = false;
}

// Back to the last flag passed, to try the stretch again: on the nearest level, dry spot within 24 m of it where it
// stands (48 m when nothing nearer holds it; short of the next flag's ring), facing on along the trail to the next.
// (Dropped on the flag itself, it rolled or slid away from a steep one.)
void Ridgeback::back_to_flag()
{
    const Challenge &ch = world_.challenge(ch_);
    const V3 a = ch.flag[ch_next_ - 1], b = ch.flag[ch_next_];
    set_down_near(a, atan2f(b.x - a.x, b.z - a.z), 24, false, &b, ch.level >= 4 ? 6.f : 9.f);
    truck_.winch_on = false;
    eye_set_ = false;
    ch_clean_ = false;
    last_top_ = -1, crest_wait_ = crest_t_ = crest_ = 0;  // (set down again: no crest held off)
}

void Ridgeback::action()
{
    if (map_open_) {
        map_open_ = false;
        return;
    }
    if (truck_.by.y < 0.4f && fabsf(truck_.speed()) >= 2) {
        toast("Wait till it stops sliding, then right it");
        return;
    }
    if (truck_.by.y < 0.4f) {  // right it near where it lies (on ground it can stand on): a jack, if one is left
        if (jacks_ <= 0) {
            open_menu(M_TOW);  // (no jack: the tow card; Back from it is the field card, with the winch and its stakes)
            return;
        }
        right_with_jack();
        toast("Back on its wheels: %d jack%s left", jacks_, jacks_ == 1 ? "" : "s");
        return;
    }
    const int base = nearest_base(truck_.p);
    const float base_d = base >= 0 ? flat_dist(world_.site(base).p, truck_.p) : 1e9f;
    if (photo()) {  // an animal in the middle of the view: its photo
        return;
    }
    if (postcard()) {  // a place found, at its moment, in the middle of the view: its postcard
        return;
    }
    if (stuck_t_ > 1.5f && boards_ > 0 && boards_t_ <= 0) {  // stuck: the traction boards under the wheels
        --boards_;
        boards_t_ = 8;
        stuck_t_ = 0;
        ch_clean_ = false;
        for (int k = 0; k < 4; ++k) {
            fx_.emit(FX_GRIT, truck_.wheel[k].cp + V3{0, 0.2f, 0}, V3{fx_.rng.range(-1, 1), fx_.rng.range(1, 2), fx_.rng.range(-1, 1)}, 0.05f, 0.7f, 0xE08A30);
        }
        toast("Boards down: ease out on them (%d left)", boards_);
        events_ |= EV_CLUNK;
        return;
    }
    if (ch_ < 0 && fabsf(truck_.speed()) < 2) {  // at a trail's sign (nearer it than a camp): start it
        for (int t = 0; t < world_.challenge_count(); ++t) {
            const Challenge &ch = world_.challenge(t);
            const float sd = flat_dist(ch.flag[0], truck_.p);
            if (ch.region < world_.open_regions && sd < 8 && sd < base_d) {
                ch_found_ = uint16_t(ch_found_ | 1 << t);
                ch_ = t, ch_next_ = 1, ch_clean_ = true;
                // (what a clean run pays: half again the first time; once run, its bonus if no run was clean; then nothing)
                if (clean_paid_ >> t & 1) {
                    toast("%s: %d flags", trail_name(t), ch.n - 1);
                } else if (ch_done_ >> t & 1) {
                    toast("%s: %d flags. No righting, no going back: a clean run still pays its bonus", trail_name(t), ch.n - 1);
                } else {
                    toast("%s: %d flags. No righting, no going back: a clean run pays half again", trail_name(t), ch.n - 1);
                }
                run_begin();
                events_ |= EV_POWER;
                return;
            }
        }
    }
    const int c = nearest_base(truck_.p);
    if (c >= 0 && flat_dist(world_.site(c).p, truck_.p) < 18 && fabsf(truck_.speed()) < 3) {
        camp_ = c;
        open_menu(M_CAMP);
    } else {
        open_menu(M_FIELD);
    }
}

void Ridgeback::button(int b)
{
    if (map_open_) {  // the map's own: zoom, back to the truck, close
        if (b == 0 || b == 1) {
            map_zoom_ = clampf(map_zoom_ * (b == 0 ? 1.6f : 1 / 1.6f), 1.f, 5.f);
        } else if (b == 2) {
            map_cx_ = truck_.p.x, map_cz_ = truck_.p.z;
        } else {
            map_open_ = false;
        }
        map_clamp();
        return;
    }
    switch (b) {
    case 0:
        low_ = !low_, auto_low_ = false;  // (the driver's own choice: kept)
        toast(low_ ? "Low range: slow and strong" : "High range");
        break;
    case 1:
        if (tiers_[P_LOCKERS] == 0) {
            toast("Fit lockers in a camp's garage");
        } else {
            lock_ = !lock_;
            toast(lock_ ? "Lockers on: every wheel pulls" : "Lockers off");
        }
        break;
    case 2:
        air_down_ = !air_down_, auto_air_ = false;  // (the driver's own: low range going out by itself leaves them be)
        toast(air_down_ ? "Letting the tyres down: grip on mud, sand and snow" : "Pumping the tyres up (the compressor takes a while)");
        break;
    case 3:
        winch();
        break;
    default:
        break;
    }
}

// The winch's anchor: the tree or big rock within reach nearest the middle
// of the view (look round to pick another), not under the truck.
bool Ridgeback::find_anchor(V3 *out, int *what, float *trunk) const
{
    const V3 hook = truck_.p;
    const float reach = winch_reach();
    float best = 1e9f;
    int best_what = 0;
    float best_trunk = 0;
    auto consider = [&](V3 p, float closest = 3, int kind = 0, float r = 0) {
        const V3 d = p - hook;
        const float l = length(d);
        if (l < closest || l > reach) {
            return;
        }
        const V3 to = norm(p - cam_.pos);
        const float off = 1 - dot(to, cam_.fwd);  // 0 at the middle of the view
        if (off > 0.45f) {
            return;
        }
        const float score = off * 40 + l * 0.05f;
        if (score < best) {
            best = score, *out = p, best_what = kind, best_trunk = r;
        }
    };
    if (job_.kind == J_RECOVER) {  // the stuck truck in view wins
        const float before = best;
        consider(stranded_ + V3{0, 0.9f, 0}, 6.5f);  // room to drag it
        if (best < before) {
            best -= 10;
        }
    }
    for (int s = 0; s < world_.site_count(); ++s) {  // an old wreck in view wins too (to salvage)
        if (world_.site(s).kind == WRECK && !(salvaged_ >> s & 1) && tow_ < 0) {
            const float before = best;
            consider(world_.site(s).p + V3{0, 0.6f, 0}, 4);
            if (best < before) {
                best -= 10;
            }
        }
    }
    if (fallen_.on && fallen_.swung < 1) {  // a gale's fallen trunk in view wins too (to swing off the trail)
        const float before = best;
        consider(fallen_hook());
        if (best < before) {
            best -= 10;
        }
    }
    for (const Meteorite &m : meteors_) {  // a meteorite in view wins (one too heavy says so when hooked)
        if (m.on) {
            const float before = best;
            consider(m.p + V3{0, 0.3f, 0});
            if (best < before) {
                best -= 10;
            }
        }
    }
    const int R = int(reach / (CELL * 3)) + 1;
    const int bi = int(floorf(truck_.p.x / (CELL * 3))), bj = int(floorf(truck_.p.z / (CELL * 3)));
    for (int j = bj - R; j <= bj + R; ++j) {
        for (int i = bi - R; i <= bi + R; ++i) {
            const Tree *t = const_cast<World &>(world_).tree(i, j);
            if (t && t->kind != 3) {  // (a trunk's radius as drawn, 0.8 m up)
                const float r = t->kind == 2 ? 0.2f : t->kind == 1 ? 0.09f * std::max(1.f, t->h / 6.5f) * 0.95f : 0.13f * std::max(1.f, t->h / 6.f) * 0.95f;
                consider(t->base + V3{0, 0.8f, 0}, 3, t->kind + 1, r);
            }
        }
    }
    const int RC = int(reach / CELL) + 1;
    const int ci = int(floorf(truck_.p.x / CELL)), cj = int(floorf(truck_.p.z / CELL));
    for (int j = cj - RC; j <= cj + RC; j += 1) {
        for (int i = ci - RC; i <= ci + RC; i += 1) {
            const CellInfo &c = const_cast<World &>(world_).cell(i, j);
            if (c.rock && c.rk.r > 0.6f) {
                consider(c.rk.c + V3{0, c.rk.ry * 0.8f, 0}, 3, -1);
            }
        }
    }
    if (what) {
        *what = best_what;
    }
    if (trunk) {
        *trunk = best_trunk;
    }
    return best < 1e8f;
}

// The cable on: the front winch, or the rear hook for an anchor behind; reeling in.
void Ridgeback::hook_to(V3 anchor)
{
    anchor_what_ = 0, anchor_trunk_ = 0;  // (a tree's strap: set by the caller that hooked one)
    truck_.winch_mount = dot(anchor - truck_.p, truck_.bz) < -0.5f ? V3{0, 0.25f, -2.2f} : V3{0, 0.2f, 2.15f};
    truck_.anchor = anchor;
    truck_.cable = length(anchor - truck_.at(truck_.winch_mount));
    truck_.winch_on = truck_.reeling = true;
    events_ |= EV_CLUNK;
}

// Tap: hook and reel in; tap: hold (it takes up slack, and lets cable out as
// you drive away from the anchor: a belay down a slope); tap: unhook.
void Ridgeback::winch()
{
    if (truck_.winch_on && truck_.reeling && !pulling()) {
        truck_.reeling = false;
        events_ |= EV_CLUNK;
        toast("Holding: drive away to let cable out");
        return;
    }
    if (truck_.winch_on) {
        truck_.winch_on = truck_.reeling = false;
        hooked_ = -1, stranded_hooked_ = false, fallen_.hooked = false;
        tow_ = tow_free_ ? tow_ : -1;
        events_ |= EV_CLUNK;
        toast("Winch released");
        return;
    }
    V3 anchor{0, 0, 0};
    const float reach = winch_reach();
    if (job_.kind == J_RECOVER && length(stranded_ - truck_.p) < 6.5f && dot(norm(stranded_ - cam_.pos), cam_.fwd) > 0.55f) {
        toast("Too close to drag it: back off to 7 m or more, then hook it");
        return;
    }
    if (fallen_.on && fallen_.swung < 1 && length(fallen_hook() - truck_.p) <= reach && dot(norm(fallen_hook() - cam_.pos), cam_.fwd) > 0.55f) {
        const V3 u = fallen_.top - fallen_.root;  // (a fallen trunk in view: its swing round well clear of the truck)
        const float left = fallen_turn(truck_.p - fallen_hook());
        bool hits = false;
        for (int k = 1; k <= 12 && !hits; ++k) {
            const float a = left * float(k) / 12;
            hits = fallen_hits(fallen_.root + V3{u.x * cosf(a) - u.z * sinf(a), 0, u.x * sinf(a) + u.z * cosf(a)}, 2.3f);
        }
        if (hits) {
            toast("Too close to swing it round: back off to 15 m or so, then hook it");
            return;
        }
    }
    int what = 0;
    float trunk = 0;
    if (!find_anchor(&anchor, &what, &trunk)) {
        toast("Nothing to winch to within %d m: look round, or drive a stake in", int(reach));
        return;
    }
    hook_to(anchor);
    anchor_what_ = what, anchor_trunk_ = trunk;
    hooks_ = std::min(hooks_ + 1, 9999);
    hooked_ = -1;
    stranded_hooked_ = job_.kind == J_RECOVER && length(anchor - (stranded_ + V3{0, 0.9f, 0})) < 0.5f;
    if (stranded_hooked_) {
        toast("Hooked it: hold still while the winch drags it out");
        return;
    }
    for (int i = 0; i < MAX_METEORS; ++i) {
        if (meteors_[i].on && length(meteors_[i].p + V3{0, 0.3f, 0} - anchor) < 0.5f) {
            hooked_ = i;
        }
    }
    for (int s = 0; s < world_.site_count(); ++s) {
        if (world_.site(s).kind == WRECK && !(salvaged_ >> s & 1) && length(world_.site(s).p + V3{0, 0.6f, 0} - anchor) < 0.5f) {
            tow_ = s, tow_free_ = false, tow_pull_ = 0, tow_p_ = tow_from_ = world_.site(s).p, tow_yaw_ = site_yaw(s);
            toast("Hooked the old wreck: reel it in to drag it free");
            return;
        }
    }
    fallen_.hooked = fallen_.on && fallen_.swung < 1 && length(fallen_hook() - anchor) < 0.5f;
    if (fallen_.hooked) {
        fallen_.blocked = false;
        toast("A chain round the fallen trunk: reel it in to swing it off the trail");
        return;
    }
    static const char *const TREE[5] = {"pine", "birch", "cactus", "bush", "pine"};
    if (hooked_ >= 0) {
        toast("Hooked the meteorite: hold still while it winches out");
    } else if (what > 0) {
        toast("A strap round the %s, the cable on it: drive gently with it", TREE[(what - 1) % 5]);
    } else if (what < 0) {
        toast("A chain round the boulder, the cable on it: drive gently with it");
    } else {
        toast("Winching: drive gently with it");
    }
}

// ---- menus -------------------------------------------------------------------------------------

void Ridgeback::row(int i, bool enabled, const char *note, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(menu_.row[i], sizeof(menu_.row[i]), fmt, ap);
    va_end(ap);
    snprintf(menu_.note[i], sizeof(menu_.note[i]), "%s", note);
    menu_.enabled[i] = enabled;
    menu_.rows = std::max(menu_.rows, i + 1);
}

void Ridgeback::open_menu(MenuKind k)
{
    if (!menu_.open && k != M_NONE && toast_left_ > 1.f && toast_full_ - toast_left_ < 1.2f && toast_[0] && n_queued_ < 4) {
        // a message still showing as a card comes up: it waits for the card to go, and is shown again (the card is read first)
        for (int i = n_queued_; i > 0; --i) {
            snprintf(queued_[i], sizeof(queued_[0]), "%s", queued_[i - 1]);
        }
        snprintf(queued_[0], sizeof(queued_[0]), "%s", toast_);
        ++n_queued_, toast_left_ = 0;
    }
    menu_kind_ = k;
    const uint32_t seq = menu_.seq + 1;
    menu_ = Menu{};
    menu_.seq = seq;
    menu_.open = k != M_NONE;
    if (!menu_.open) {
        return;
    }
    char note[24];
    switch (k) {
    case M_CAMP: {
        const Site &c = world_.site(camp_);
        snprintf(menu_.title, sizeof(menu_.title), "%s", site_name(c.name));
        char rp[16];
        rep_text(rp, sizeof(rp));
        if (owed_ > 0) {
            snprintf(menu_.body, sizeof(menu_.body), "%s  ·  %d Mark%s (owing %d)  ·  %s rep\nFuel %d of %d L  ·  Truck %d%%", region_name(c.region), marks_,
                     plural(marks_), owed_, rp, int(fuel_), int(tank()), int(condition_ * 100 + 0.5f));
        } else {
            snprintf(menu_.body, sizeof(menu_.body), "%s  ·  %d Mark%s  ·  %s rep\nFuel %d of %d L  ·  Truck %d%%", region_name(c.region), marks_, plural(marks_),
                     rp, int(fuel_), int(tank()), int(condition_ * 100 + 0.5f));
        }
        make_offers(camp_);
        anchors_ = std::max(anchors_, 2), jacks_ = 2, boards_ = 2;  // the camp's workshop: stakes, jacks and boards back in the truck, free
        menu_.title_icon = ICON_TENT;
        row(0, true, job_.kind ? "in hand" : "3 jobs", "Job board");
        deco(0, ICON_JOB, "Deliveries, scouting, recoveries");
        {
            // fuel, cans and repairs in one stop
            const int cost = service_cost();
            const bool help = (marks_ < 15 && fuel_ < 10) || (marks_ < 40 && condition_ < 0.25f);  // broke: the camp helps out
            if (cost == 0) {
                snprintf(note, sizeof(note), "all good");
            } else if (help && marks_ < cost) {
                snprintf(note, sizeof(note), "on the camp");
            } else {
                snprintf(note, sizeof(note), "%d Mark%s", cost, plural(cost));
            }
            row(1, cost > 0 && (marks_ > 0 || help), note, "%s", fuel_cost() == 0 && repair_cost() == 0 && cost > 0 ? "Buy a spare repair kit" : "Refuel and repair");
            char sub[48];  // (what it comes to: the litres it takes, mending by the truck's worth, the kits)
            if (cost > 0) {
                snprintf(sub, sizeof(sub), "Fuel %d  ·  mending %d  ·  kits %d", fuel_cost(), repair_cost(), kits_due() * kit_price());
            } else {
                snprintf(sub, sizeof(sub), "A full tank, cans and the truck mended");
            }
            deco(1, ICON_WRENCH, sub);
        }
        row(2, c.kind == CAMP, c.kind == CAMP ? "parts, paint" : "at camps", "Garage");
        deco(2, ICON_COG, "Parts, paint and other trucks");
        {
            int n = 0;
            for (int s = 0; s < world_.site_count(); ++s) {
                n += int(s != camp_ && is_base(s) && (found_ >> s & 1) && world_.site(s).region < world_.open_regions);
            }
            snprintf(note, sizeof(note), "%d to go to", n);
            row(3, n > 0, note, "Travel to a camp or cabin");
            deco(3, ICON_SIGN, "Paid up front, by the distance");
        }
        {
            const bool night = dusk() > 0.3f || tod_ > 0.62f;
            row(4, true, night ? "till dawn" : "till dusk", "%s", night ? "Rest until morning" : "Rest until evening");
            char report[48];  // (the weather report: rest out a storm, or set off ahead of one)
            forecast(report, sizeof(report));
            deco(4, ICON_MOON, report);
        }
        int have = 0, all = 0;
        for (int s = 0; s < world_.site_count(); ++s) {
            if (world_.site(s).kind != CAMP) {
                ++all, have += int(found_ >> s & 1);
            }
        }
        snprintf(note, sizeof(note), "%d of %d", have, all);
        row(5, true, note, "Logbook");
        deco(5, ICON_BOOK, "Places, trails, summits and the album");
        snprintf(menu_.close, sizeof(menu_.close), "Drive on");
        events_ |= EV_SAVE;  // a camp is a good place to keep things
        break;
    }
    case M_JOBS: {
        snprintf(menu_.title, sizeof(menu_.title), "Job board");
        menu_.title_icon = ICON_JOB;
        if (job_.kind != J_NONE) {
            char d[48], n[24];
            describe(job_, d, sizeof(d), n, sizeof(n));
            snprintf(menu_.body, sizeof(menu_.body), "In hand: %s. Finish it first, or abandon it.", d);
        } else {
            snprintf(menu_.body, sizeof(menu_.body), "Pay grows with the distance and the region. The rack carries %d crate%s.", crates_max(),
                     crates_max() > 1 ? "s" : "");
            if (fragile_pay() > FRAGILE_PAY) {  // (well known: fragile loads trusted to you more, and for more; said once it pays)
                snprintf(menu_.body, sizeof(menu_.body), "Pay grows with the distance and the region. The rack carries %d crate%s. Known as you are, fragile loads pay +%d%%, not the usual +%d%%.",
                         crates_max(), crates_max() > 1 ? "s" : "", fragile_pay(), FRAGILE_PAY);
            }
        }
        for (int i = 0; i < 3; ++i) {
            const Job &j = offers_[i];
            if (j.kind == J_NONE) {
                row(i, false, "", "No work here");
                deco(i, ICON_JOB);
                continue;
            }
            // the place on the row with the pay, the job and the way there under it (a row holds a place's name and the
            // pay, not the job as well: "Stuck truck: Trapper Pete's Cabin" was cut)
            const Site &to = world_.site(j.to);
            const int d = int(flat_dist(to.p, truck_.p));
            char pay[16], what[48];
            snprintf(pay, sizeof(pay), "+%d", j.pay);
            if (j.kind == J_DELIVER && to.kind == CABIN && !(restored_ >> j.to & 1)) {
                snprintf(what, sizeof(what), "Supplies %d/%d, %d m: drive gently", supplies_[j.to] + 1, CABIN_LOADS, d);
            } else if (j.kind == J_DELIVER) {
                snprintf(what, sizeof(what), "%d %scrate%s, %d m: drive gently", j.crates, j.fragile ? "fragile " : "", j.crates > 1 ? "s" : "", d);
            } else if (j.kind == J_SCOUT) {
                snprintf(what, sizeof(what), "Find it, %d m: paid when you get there", d);
            } else {
                snprintf(what, sizeof(what), "A truck stuck there, %d m: winch it free", d);
            }
            row(i, job_.kind == J_NONE, pay, "%s", site_name(to.name));
            {
                static const uint8_t JOB_ICON[5] = {ICON_JOB, ICON_CRATE, ICON_PIN, ICON_FLAG, ICON_HOOK};
                deco(i, JOB_ICON[j.kind % 5], what);
            }
        }
        if (job_.kind != J_NONE) {
            row(4, true, "-2 rep", "Abandon the job in hand");
            deco(4, ICON_CLOSE, "The pay is lost, and a little trust");
        }
        snprintf(menu_.close, sizeof(menu_.close), "Back");
        break;
    }
    case M_GARAGE:
    case M_GARAGE2: {
        snprintf(menu_.title, sizeof(menu_.title), "Garage  ·  %d Mark%s", marks_, plural(marks_));
        snprintf(menu_.body, sizeof(menu_.body), "Tap a part to fit its next tier (from 1000 Marks, tap twice to be sure). The pips: what is fitted now.");
        menu_.title_icon = ICON_COG;
        const int first = k == M_GARAGE ? 0 : 5;
        for (int i = 0; i < 5; ++i) {
            const int p = first + i, t = tiers_[p];
            if (t >= 3) {
                row(i, false, "best", "%s: %s", PARTS[p].name, part_what(p, t));
            } else {
                snprintf(note, sizeof(note), "%d", PARTS[p].price[t + 1]);
                row(i, marks_ >= PARTS[p].price[t + 1], note, "%s: %s", PARTS[p].name, part_what(p, t + 1));
            }
            deco(i, PART_ICON[p], PART_FOR[p], t, 3);
        }
        row(5, true, "", "%s", k == M_GARAGE ? "More parts" : "The first parts");
        deco(5, k == M_GARAGE ? ICON_NEXT : ICON_BACK, k == M_GARAGE ? "Snorkel, tank, lights, armour, rack" : "Engine, tyres, suspension, lockers, winch");
        snprintf(menu_.close, sizeof(menu_.close), "Back");
        break;
    }
    case M_PAINT:
    case M_PAINT2: {
        snprintf(menu_.title, sizeof(menu_.title), "Paint shop · %d Mark%s", marks_, plural(marks_));  // (single spaces round the dot: Marks in five figures fit)
        snprintf(menu_.body, sizeof(menu_.body), "A new colour costs %d Marks; one you own is free to wear. Some only come in crates.", LIVERY_PRICE);
        const int first = k == M_PAINT ? 0 : 5;
        for (int r = 0; r < 5 && first + r < NLIVERIES; ++r) {
            const int i = first + r;
            const bool own = owned_ >> i & 1, shop = i < SHOP_LIVERIES;
            if (i == livery_ || own) {
                snprintf(note, sizeof(note), "%s", i == livery_ ? "wearing" : "owned");
            } else if (shop) {
                snprintf(note, sizeof(note), "%d", LIVERY_PRICE);
            } else {
                snprintf(note, sizeof(note), "in a crate");
            }
            row(r, i != livery_ && (own || (shop && marks_ >= LIVERY_PRICE)), note, "%s", livery(i).name);
            deco(r, ICON_PAINT, i == livery_ ? "On the truck now" : own ? "Yours: free to wear" : shop ? "From the shop" : "Found only in crates");
            menu_.swatch[r] = 0xFF000000u | livery(i).mid;
        }
        menu_.title_icon = ICON_PAINT;
        row(5, true, "", "%s", "More colours");
        deco(5, ICON_NEXT, k == M_PAINT ? "" : "Your own, from the camera; the pennant");
        snprintf(menu_.close, sizeof(menu_.close), "Back");
        break;
    }
    case M_CALL: {  // a call on the radio: a driver stuck near by
        static const char *const WAY[8] = {"north", "north-east", "east", "south-east", "south", "south-west", "west", "north-west"};
        static const char *const SOFT[NREGIONS] = {"mud", "mud", "sand", "snow"};
        const Site &near = world_.site(call_.to);
        snprintf(menu_.title, sizeof(menu_.title), "A call on the radio");
        menu_.title_icon = ICON_HOOK;
        if (call_more_ > 0) {  // (well known: asked for by name, and paid more)
            snprintf(menu_.body, sizeof(menu_.body), "A driver stuck in the %s near %s, %d m %s of you, asks for you by name: a tow's cost and %d%% more.",
                     SOFT[std::clamp<int>(near.region, 0, NREGIONS - 1)], site_name(near.name), call_dist_, WAY[call_way_ & 7], call_more_);
        } else {
            snprintf(menu_.body, sizeof(menu_.body), "A driver stuck in the %s near %s, %d m %s of you: pull them free, and they pay what a tow would cost.",
                     SOFT[std::clamp<int>(near.region, 0, NREGIONS - 1)], site_name(near.name), call_dist_, WAY[call_way_ & 7]);
        }
        snprintf(note, sizeof(note), "+%d", call_.pay);
        row(0, true, note, "Go and help");
        deco(0, ICON_HOOK, "The compass leads there; winch them out");
        snprintf(menu_.close, sizeof(menu_.close), "Not now");
        break;
    }
    case M_PAINT3: {  // a colour of your own: held up to the camera module, the truck painted it
        snprintf(menu_.title, sizeof(menu_.title), "Paint shop · %d Mark%s", marks_, plural(marks_));
        snprintf(menu_.body, sizeof(menu_.body), "%s",
                 camera_ ? "Hold anything up to the camera, a shirt, a toy, a leaf: the truck is painted its colour."
                 : "With the camera module in the left slot, the truck can be painted any colour you hold up to it.");
        snprintf(note, sizeof(note), "%s", camera_ ? "" : "no camera");
        if (camera_) {
            snprintf(note, sizeof(note), "%d", SCAN_PRICE);
        }
        row(0, camera_ && marks_ >= SCAN_PRICE, note, "%s", "Scan a colour");
        deco(0, ICON_CAMERA, camera_ ? "The camera's view: a colour in its ring" : "Fit the camera module to scan");
        if (custom_[vehicle_]) {
            const bool on = livery_ == CUSTOM_LIVERY;
            row(1, !on, on ? "wearing" : "yours", "%s", "Your colour");
            deco(1, ICON_PAINT, on ? "On the truck now" : "Scanned for this truck: free to wear");
            menu_.swatch[1] = 0xFF000000u | (custom_[vehicle_] & 0xFFFFFF);
        }
        {
            // the aerial's pennant: the ones bought, in turn; a new one for a driver well known
            const bool known = rep_ >= REP_GATE[NREGIONS - 1];
            int fresh = -1, mine = 0;
            for (int i = NPENNANTS - 1; i >= 0; --i) {
                fresh = pennants_ >> i & 1 ? fresh : i;
                mine += pennants_ >> i & 1;
            }
            row(2, mine > 1, "flying", "Pennant: %s", PENNANT_NAMES[pennant_ % NPENNANTS]);
            deco(2, ICON_FLAG, mine > 1 ? "On the aerial: tap for the next of yours" : "On the aerial, as the truck came");
            menu_.swatch[2] = 0xFF000000u | PENNANT_RGB[pennant_ % NPENNANTS];
            if (fresh >= 0) {
                snprintf(note, sizeof(note), known ? "%d" : "%d rep", known ? PENNANT_PRICE : REP_GATE[NREGIONS - 1]);
                row(3, known && marks_ >= PENNANT_PRICE, note, "New pennant: %s", PENNANT_NAMES[fresh]);
                deco(3, ICON_FLAG, known ? "Yours to fly on every truck" : "For a driver well known: 750 reputation");
                menu_.swatch[3] = 0xFF000000u | PENNANT_RGB[fresh];
            }
        }
        menu_.title_icon = ICON_PAINT;
        row(5, true, "", "%s", "The first colours");
        deco(5, ICON_BACK);
        snprintf(menu_.close, sizeof(menu_.close), "Back");
        break;
    }
    case M_LOG: {
        snprintf(menu_.title, sizeof(menu_.title), "Logbook");
        int trails = 0;
        for (int c = 0; c < world_.challenge_count(); ++c) {
            trails += int(ch_done_ >> c & 1);
        }
        snprintf(menu_.body, sizeof(menu_.body), "%d of %d trails  ·  %d of %d summits  ·  %d of %d crates  ·  %d meteorite%s  ·  %d job%s  ·  %.1f km  ·  %d rep",
                 trails, world_.challenge_count(), popcount(summits_), world_.landform_count(), popcount(crates_), World::CRATES, meteors_got_,
                 plural(meteors_got_), jobs_done_, plural(jobs_done_), double(distance_ / 1000), rep_);
        for (int r = 0; r < NREGIONS; ++r) {
            int have = 0, all = 0;
            for (int s = 0; s < world_.site_count(); ++s) {
                if (world_.site(s).region == r && world_.site(s).kind != CAMP) {
                    ++all, have += int(found_ >> s & 1);
                }
            }
            if (r < open_regions()) {
                snprintf(note, sizeof(note), "%d of %d", have, all);
            } else if (rep_ < REP_GATE[r]) {
                snprintf(note, sizeof(note), "%d rep", REP_GATE[r]);
            } else {
                snprintf(note, sizeof(note), "a deed in %s", r > 0 ? region_name(r - 1) : "");
            }
            row(r, r < world_.open_regions, note, "%s", region_name(r));
            deco(r, ICON_PEAK, r < world_.open_regions ? "Its places and trails" : "Past a pass not yet open");
        }
        menu_.title_icon = ICON_BOOK;
        snprintf(note, sizeof(note), "%d%% done", progress() / 10);
        row(4, true, note, "Achievements and album");
        deco(4, ICON_BOOK, "What you have done, and the animals");
        row(5, true, "", "Start a new expedition");
        deco(5, ICON_FLAG, "The family's next land, yours, or start over");  // (the new expedition card's three rows)
        snprintf(menu_.close, sizeof(menu_.close), "Back");
        break;
    }
    case M_RECORDS: {  // how far along: the achievements, the album, the numbers
        snprintf(menu_.title, sizeof(menu_.title), "Records \xC2\xB7 %d%% done", progress() / 10);
        menu_.title_icon = ICON_BOOK;
        snprintf(menu_.body, sizeof(menu_.body), "%.1f km driven, %.1f by night  \xC2\xB7  %d job%s  \xC2\xB7  %d Mark%s earned  \xC2\xB7  %d winched  \xC2\xB7  %d tow%s  \xC2\xB7  %d trail%s of the day",
                 double(distance_ / 1000), double(night_m_ / 1000), jobs_done_, plural(jobs_done_), lifetime_, plural(lifetime_), hooks_, tows_, plural(tows_),
                 dailies_, plural(dailies_));
        snprintf(note, sizeof(note), "%d of %d", popcount(feats_), int(NFEATS));
        row(0, true, note, "Achievements");
        deco(0, ICON_FLAG, "Kept with you from land to land");
        snprintf(note, sizeof(note), "%d of %d", popcount(album_photos_), int(NSPECIES));
        row(1, true, note, "Album: the animals");
        char sub[48];  // (the land's own: what its % and gold count)
        snprintf(sub, sizeof(sub), "%d of %d photographed in this land", popcount(photos_), int(NSPECIES));
        deco(1, ICON_CAMERA, sub);
        snprintf(note, sizeof(note), "%d", stamped_);
        row(2, true, note, "Passport: the lands crossed");
        deco(2, ICON_FLAG, golds_ ? "A stamp for each, gold: all found" : "A stamp for each land crossed");
        snprintf(menu_.close, sizeof(menu_.close), "Back");
        break;
    }
    case M_FEATS: {  // five a page: each earned, or what it takes
        const int pages = (NFEATS + 4) / 5, page = feat_page_ % pages;
        snprintf(menu_.title, sizeof(menu_.title), "Achievements \xC2\xB7 %d/%d", popcount(feats_), int(NFEATS));
        menu_.title_icon = ICON_FLAG;
        snprintf(menu_.body, sizeof(menu_.body), "Each earned stays yours, on any truck and in every new land.");
        for (int r = 0; r < 5 && page * 5 + r < NFEATS; ++r) {
            const int f = page * 5 + r;
            const bool got = feats_ >> f & 1;
            row(r, got, "", "%s", FEATS[f].name);  // (not yet: its picture dimmed)
            deco(r, FEATS[f].icon, FEATS[f].what);
            menu_.plain[r] = true;
            menu_.pips[r] = uint8_t((got ? 1 : 0) | 1 << 4);  // (one pip: filled once earned)
        }
        snprintf(note, sizeof(note), "%d of %d", page + 1, pages);
        row(5, true, note, "%s", page + 1 < pages ? "Next page" : "First page");
        deco(5, page + 1 < pages ? ICON_NEXT : ICON_BACK);
        snprintf(menu_.close, sizeof(menu_.close), "Back");
        break;
    }
    case M_ALBUM: {  // the animals by name, two a row: photographed here, in another land, seen, or not yet (kept from land to land)
        snprintf(menu_.title, sizeof(menu_.title), "Album");
        menu_.title_icon = ICON_CAMERA;
        snprintf(menu_.body, sizeof(menu_.body),
                 "%d of %d seen, %d photographed, %d here: this land's gold needs all. Centre one in the view and tap for its photo. Tap a row: where they live",
                 popcount(album_seen_), int(NSPECIES), popcount(album_photos_), popcount(photos_));
        for (int r = 0; r < (NSPECIES + 1) / 2; ++r) {
            const int a = 2 * r, b = 2 * r + 1;
            auto state = [&](int k) {
                return photos_ >> k & 1 ? "here" : album_photos_ >> k & 1 ? "photo" : album_seen_ >> k & 1 ? "seen" : "-";
            };
            auto name = [&](int k) {
                return album_seen_ >> k & 1 ? SPECIES_SHORT[k] : "???";
            };
            if (b < NSPECIES) {
                snprintf(note, sizeof(note), "%s · %s", state(a), state(b));
                row(r, true, note, "%s  ·  %s", name(a), name(b));
                deco(r, ICON_PAW);
            } else {
                row(r, true, state(a), "%s", name(a));
                deco(r, ICON_PAW);
            }
        }
        snprintf(note, sizeof(note), "%d", postcards_);
        row(5, true, note, "Postcards");
        deco(5, ICON_CAMERA, "Each place found, at its moment");
        snprintf(menu_.close, sizeof(menu_.close), "Back");
        break;
    }
    case M_DONE: {  // a job finished: what was done, what it paid, and more work if this is a camp
        const Site &to = world_.site(done_.to);
        static const char *const TITLE[6] = {"Job done", "Delivered!", "Scouted!", "Job done", "Pulled free!", "Salvaged!"};
        static const uint8_t ICON[6] = {ICON_JOB, ICON_CRATE, ICON_PIN, ICON_JOB, ICON_HOOK, ICON_TRUCK};
        snprintf(menu_.title, sizeof(menu_.title), "%s", TITLE[done_.kind % 6]);
        menu_.title_icon = ICON[done_.kind % 6];
        char what[96];
        if (done_.kind == 5) {
            snprintf(what, sizeof(what), "%s, hauled in to %s", site_name(world_.site(done_.from).name), site_name(to.name));
        } else if (done_.kind == J_DELIVER) {
            const int whole = int(done_.value * 100 + 0.5f);
            snprintf(what, sizeof(what), "%d crate%s to %s%s", done_.crates, done_.crates > 1 ? "s" : "", site_name(to.name),
                     whole >= 98 ? ", all in one piece" : whole >= 85 ? ", a little knocked about" : whole >= 60 ? ", badly knocked about" : ", barely holding together");
        } else if (done_.kind == J_RECOVER) {
            snprintf(what, sizeof(what), "The truck stuck near %s is free", site_name(to.name));
        } else {
            snprintf(what, sizeof(what), "You found %s", site_name(to.name));
        }
        if (done_.kind == 5) {
            snprintf(menu_.body, sizeof(menu_.body), "%s.\n+%d rep  ·  Marks now %d", what, done_rep_, marks_);
        } else {
            snprintf(menu_.body, sizeof(menu_.body), "%s.\nJobs done: %d  ·  Marks now %d", what, jobs_done_, marks_);
        }
        snprintf(note, sizeof(note), "+%d", done_pay_);
        row(0, false, note, "Paid in Marks");  // (a receipt: drawn plain, a tap does nothing)
        menu_.plain[0] = true;
        char paid[48];
        if (done_.kind == J_DELIVER && done_.value < 0.98f) {
            snprintf(paid, sizeof(paid), "Full pay %d: %d off for the knocked load", done_.pay, done_.pay - done_pay_);
        } else {
            snprintf(paid, sizeof(paid), "%s", done_.kind == J_DELIVER ? "The full pay: not a crate knocked" : "The full pay");
        }
        deco(0, ICON_COIN, paid);
        snprintf(note, sizeof(note), "+%d", done_rep_);
        if (done_.kind == 5 && done_prize_[0]) {  // (a salvage: what was found in it)
            row(1, true, "", "Found in it");
            deco(1, strstr(done_prize_, "paint") ? ICON_PAINT : ICON_COG, done_prize_);
        } else {
            row(1, false, note, "Reputation");
            deco(1, ICON_FLAG, "It opens the passes to new regions");
        }
        menu_.plain[1] = true;
        const bool here = is_base(done_.to) && camp_ == done_.to;  // (a camp, or a cabin just opened again)
        row(2, here, here ? "3 jobs" : "", "%s", here ? "The job board here" : "More work: at any camp");
        deco(2, here ? ICON_JOB : ICON_TENT, here ? "Take the next job from here" : "Each camp's board has three");
        if (done_news_[0] && done_.kind != 5) {  // what it opened: its own line, standing out
            row(3, false, "", "%s", done_news_);
            deco(3, done_news_icon_, done_news_sub_);
            menu_.plain[3] = true, menu_.swatch[3] = 0;
        }
        snprintf(menu_.close, sizeof(menu_.close), "Drive on");
        break;
    }
    case M_FOUND: {
        const Site &site = world_.site(found_site_);
        int have = 0, all = 0;
        for (int s = 0; s < world_.site_count(); ++s) {
            if (world_.site(s).kind != CAMP) {
                ++all, have += int(found_ >> s & 1);
            }
        }
        snprintf(menu_.title, sizeof(menu_.title), "%s", site_name(site.name));
        menu_.title_icon = ICON_PIN;
        if (site.kind == CABIN && !(restored_ >> found_site_ & 1)) {
            snprintf(menu_.body, sizeof(menu_.body), "%s\n+%d Marks  ·  %d loads of supplies would open it again", site_lore(site.name), found_pay_,
                     CABIN_LOADS);
        } else {
            snprintf(menu_.body, sizeof(menu_.body), "%s\n+%d Marks  ·  %d of %d in the logbook", site_lore(site.name), found_pay_, have, all);
        }
        row(0, false, "", "Its postcard: %s", moment_name(found_site_));  // (the place again at its moment, for the album)
        char sub[48];
        const bool due = moment_now(found_site_);  // (its moment now: the way from here)
        snprintf(sub, sizeof(sub), due ? "Now: %s and %s" : "Come back then, %s, %s", card_how(found_site_, !due || card_here(found_site_, cam_.pos)), act(false));
        deco(0, ICON_CAMERA, sub);
        menu_.plain[0] = true;
        snprintf(menu_.close, sizeof(menu_.close), "Drive on");
        break;
    }
    case M_LOGR: {  // a region's page: its places (or ??? for those not found) and its trails
        const int r = log_region_;
        snprintf(menu_.title, sizeof(menu_.title), "%s", region_name(r));
        menu_.title_icon = ICON_PEAK;
        int places[8], n = 0, trails = 0, trails_all = 0;
        for (int s = 0; s < world_.site_count() && n < 8; ++s) {
            if (world_.site(s).region == r && world_.site(s).kind != CAMP) {
                places[n++] = s;
            }
        }
        for (int c = 0; c < world_.challenge_count(); ++c) {
            if (world_.challenge(c).region == r) {
                ++trails_all, trails += int(ch_done_ >> c & 1);
            }
        }
        snprintf(menu_.body, sizeof(menu_.body), "%d of %d trails done. Places not yet found show as ???", trails, trails_all);
        for (int k = 0; k + 1 < n && k / 2 < 4; k += 2) {  // (two a row, a line each: side by side, two names were cut)
            const bool a = found_ >> places[k] & 1, b = found_ >> places[k + 1] & 1;
            snprintf(note, sizeof(note), "%d of 2", int(a) + int(b));
            row(k / 2, false, note, "%s", a ? site_name(world_.site(places[k]).name) : "???");
            deco(k / 2, ICON_PIN, b ? site_name(world_.site(places[k + 1]).name) : "???");
            menu_.plain[k / 2] = true;  // (it tells, at full strength: not a button)
        }
        snprintf(menu_.close, sizeof(menu_.close), "Back");
        break;
    }
    case M_FIELD: {
        snprintf(menu_.title, sizeof(menu_.title), "%s", region_name(region_));
        char rp[16];  // (reputation: what opens the passes, with the next one's mark)
        rep_text(rp, sizeof(rp));
        if (job_.kind != J_NONE) {
            char d[48], n[24];
            describe(job_, d, sizeof(d), n, sizeof(n));
            snprintf(menu_.body, sizeof(menu_.body), "%s (%s)\nFuel %d L  ·  Truck %d%%  ·  Reputation %s", d, n, int(fuel_), int(condition_ * 100 + 0.5f), rp);
        } else {
            snprintf(menu_.body, sizeof(menu_.body), "No job in hand: camps have work.\nFuel %d L  ·  Truck %d%%  ·  Reputation %s", int(fuel_),
                     int(condition_ * 100 + 0.5f), rp);
        }
        menu_.title_icon = ICON_PEAK;
        row(0, true, "", "Map");
        deco(0, ICON_PIN, "Places found, trails, the pin");
        snprintf(note, sizeof(note), "%d left", cans_);
        row(1, cans_ > 0 && fuel_ < tank() - 2, note, "Pour a jerry can (+10 L)");
        deco(1, ICON_CAN, "Camps fill them again");
        {
            const TowQuote q = tow_quote(truck_.p, truck_.by.y < 0.4f, deepest_sink());
            snprintf(note, sizeof(note), "%d Marks", q.cost);
            row(2, q.camp >= 0, note, "Call for help");
            char sub[48];
            snprintf(sub, sizeof(sub), "A tow truck, or wait for someone passing");
            deco(2, ICON_TRUCK, sub);
        }
        snprintf(note, sizeof(note), "%d left", anchors_);
        row(3, anchors_ > 0 && !truck_.winch_on, note, "Drive a stake in and winch");
        deco(3, ICON_STAKE, "No tree or rock in reach: a stake ahead");
        if (tow_ >= 0 && tow_free_) {  // (towing a wreck: leaving it here is this row's)
            row(4, true, "", "Leave the wreck");
            deco(4, ICON_CLOSE, "It goes back where it lay");
            row(5, false, "", "Towing: to a camp to salvage it");
            deco(5, ICON_TRUCK, "The compass shows the way");
        } else if (ch_ >= 0) {
            row(4, true, "", "Leave the trail");
            deco(4, ICON_CLOSE, "It can be run again later");
            row(5, ch_next_ > 1, "", "Back to the last flag");
            deco(5, ICON_FLAG, "Try the stretch again");
        } else {
            row(4, job_.kind != J_NONE, job_.kind ? "-2 rep" : "", "Abandon the job");
            deco(4, ICON_CLOSE, job_.kind ? "The pay is lost, and a little trust" : "");
            snprintf(note, sizeof(note), "%d left", kits_);
            row(5, kits_ > 0 && condition_ < 0.97f, note, "Patch it up: a repair kit (+25%%)");
            deco(5, ICON_WRENCH, "Camps hand out new kits");
        }
        snprintf(menu_.close, sizeof(menu_.close), "Drive on");
        break;
    }
    case M_HUB:
        snprintf(menu_.title, sizeof(menu_.title), "Garage  ·  %d Mark%s", marks_, plural(marks_));
        snprintf(menu_.body, sizeof(menu_.body), "Parts are fitted to the truck you drive. Trucks open up as you finish challenge trails.");
        menu_.title_icon = ICON_COG;
        row(0, true, "", "Fit parts");
        deco(0, ICON_ENGINE, "Engine, tyres, suspension, lockers, winch");
        row(1, true, "", "More parts");
        deco(1, ICON_WATER, "Snorkel, tank, lights, armour, rack");
        row(2, true, "", "Paint shop");
        deco(2, ICON_PAINT, "Colours to buy, and ones from crates");
        row(3, true, TRUCKS[vehicle_].name, "Change truck");
        deco(3, ICON_TRUCK, "Each its own grip, power and weight");
        snprintf(menu_.close, sizeof(menu_.close), "Back");
        break;
    case M_TRUCKS: {
        snprintf(menu_.title, sizeof(menu_.title), "Trucks \xC2\xB7 %d Mark%s", marks_, plural(marks_));
        menu_.title_icon = ICON_TRUCK;
        if (truck_peek_ >= 0 && truck_peek_ < NTRUCKS && truck_peek_ != vehicle_) {  // (a row tapped once: that truck, before it is bought or driven)
            const TruckInfo &T = TRUCKS[truck_peek_];
            int len = snprintf(menu_.body, sizeof(menu_.body), "The %s: %s.", T.name, T.what);
            const int own = TRUCK_PART[truck_peek_];
            if (!(vehicles_ >> truck_peek_ & 1) && own >= 0 && len > 0) {  // (not yours yet: its own part, which it comes with)
                char with[48];
                const int n = snprintf(with, sizeof(with), " Comes with %s: %s.", PARTS[own].name, PARTS[own].what[2]);
                with[12] = char(tolower(with[12]));  // (the part's name mid-sentence: "Comes with tyres")
                if (n > 0 && len + n < int(sizeof(menu_.body))) {
                    memcpy(menu_.body + len, with, size_t(n) + 1);
                    len += n;
                }
            }
            if (!(vehicles_ >> truck_peek_ & 1) && marks_ < T.price && len > 0) {  // (not yet: what opens it, when it fits)
                char opens[48];
                const int n = snprintf(opens, sizeof(opens), " Opens at %d trails or %d Marks.", T.trails, T.price);
                if (n > 0 && len + n < int(sizeof(menu_.body))) {
                    memcpy(menu_.body + len, opens, size_t(n) + 1);
                }
            }
        } else {
            snprintf(menu_.body, sizeof(menu_.body), "Driving the %s. %s.", TRUCKS[vehicle_].name, TRUCKS[vehicle_].what);
        }
        for (int t = 0; t < NTRUCKS; ++t) {
            const bool have = vehicles_ >> t & 1;
            if (t == vehicle_) {
                snprintf(note, sizeof(note), "driving");
            } else if (have) {
                snprintf(note, sizeof(note), "ready");
            } else {
                char what[64];  // (wide: the note takes 19 of it)
                snprintf(what, sizeof(what), "%d/%d trails or %d.%dk", std::min(popcount(ch_done_), TRUCKS[t].trails), TRUCKS[t].trails, TRUCKS[t].price / 1000,
                         TRUCKS[t].price % 1000 / 100);  // (how far to it: trails run of those it takes, or its price)
                snprintf(note, sizeof(note), "%.19s", what);
            }
            if (t == truck_peek_ && t != vehicle_ && ((have && job_.kind != J_DELIVER) || (!have && marks_ >= TRUCKS[t].price))) {
                snprintf(note, sizeof(note), "%s", have ? "Tap again: drive" : "Tap again: buy");
            }
            row(t, t != vehicle_, note, "%s%s", TRUCKS[t].name, have || marks_ < TRUCKS[t].price ? "" : ": buy it");  // (any other: a tap tells of it)
            if (t == vehicle_) {
                // (the one driven: what is on the card above; its row says how parts go between trucks)
                deco(t, ICON_TRUCK, "Keeps its parts; new ones get the first tier");
                continue;
            }
            // any other: how it compares to the one driven, its three biggest differences that fit (a fourth can run
            // past the row's line in the app's font; each a log of the ratio, weighed by how much it tells: its speed,
            // pull, grip, weight, crates, how high its weight sits, how hard knocks hit it, its winch, its low gears,
            // its float in sand, its turn)
            static const char *const MORE[11] = {"quicker", "more pull", "more grip", "heavier", "", "steadier", "tougher", "stronger winch", "lower gears", "floats on sand", "turns tighter"};
            static const char *const LESS[11] = {"slower", "less pull", "less grip", "lighter", "", "tips sooner", "less tough", "weaker winch", "taller gears", "sinks in sand", "turns wider"};
            const TruckInfo &A = TRUCKS[t], &D = TRUCKS[vehicle_];
            const int dc = A.crates - D.crates;
            const float d[11] = {2 * logf(A.top / D.top), logf(A.drive / D.drive), 1.5f * logf(A.grip / D.grip), logf(A.mass / D.mass), 0.3f * float(dc),
                                 3 * (D.com - A.com), logf(D.tough / A.tough), 0.7f * logf(A.winch / D.winch), 0.7f * logf(A.low / D.low),
                                 logf(TRUCK_SAND[vehicle_] / TRUCK_SAND[t]), 0.5f * logf(A.steer / D.steer)
                                };
            char cmp[48];
            int len = snprintf(cmp, sizeof(cmp), "vs %s:", D.name), told = 0, used = 0;
            while (told < 3) {
                int k = -1;
                for (int i = 0; i < 11; ++i) {
                    if (!(used >> i & 1) && fabsf(d[i]) >= 0.06f && (k < 0 || fabsf(d[i]) > fabsf(d[k]))) {
                        k = i;
                    }
                }
                if (k < 0) {
                    break;
                }
                used |= 1 << k;
                char w[24];
                const int n = k == 4 ? snprintf(w, sizeof(w), "%s%+d crate%s", told ? ", " : " ", dc, dc * dc == 1 ? "" : "s")
                              : snprintf(w, sizeof(w), "%s%s", told ? ", " : " ", d[k] > 0 ? MORE[k] : LESS[k]);
                if (n > 0 && len > 0 && len + n < int(sizeof(cmp))) {  // (one that doesn't fit: a shorter one after it may)
                    memcpy(cmp + len, w, size_t(n) + 1);
                    len += n, ++told;
                }
            }
            deco(t, ICON_TRUCK, told ? cmp : TRUCK_ROW[t]);  // (else its line)
        }
        snprintf(menu_.close, sizeof(menu_.close), "Back");
        break;
    }
    case M_TRAVEL: {
        snprintf(menu_.title, sizeof(menu_.title), "Travel");
        menu_.title_icon = ICON_SIGN;
        const bool cargo = job_.kind != J_NONE;  // (no shortcut to a job's end: it pays for the drive)
        snprintf(menu_.body, sizeof(menu_.body), "%s", cargo ? "Not with a job under way: drive it there." : "To a camp or cabin you have found. A couple of hours pass on the way.");
        n_travel_ = 0;
        for (int s = 0; s < world_.site_count() && n_travel_ < MENU_ROWS; ++s) {
            if (s != camp_ && is_base(s) && (found_ >> s & 1) && world_.site(s).region < world_.open_regions) {
                const int fare = int(20 + 0.1f * flat_dist(world_.site(s).p, world_.site(camp_).p));
                snprintf(note, sizeof(note), "%d Marks", fare);
                row(n_travel_, !cargo && marks_ >= fare, note, "%s", site_name(world_.site(s).name));
                deco(n_travel_, world_.site(s).kind == CAMP ? ICON_TENT : ICON_PIN, region_name(world_.site(s).region));
                travel_[n_travel_++] = s;
            }
        }
        snprintf(menu_.close, sizeof(menu_.close), "Back");
        break;
    }
    case M_TOW: {
        const TowQuote q = tow_quote(truck_.p, truck_.by.y < 0.4f, deepest_sink());
        const int room = std::max(0, slate_max() - owed_), short_by = q.cost - marks_;
        snprintf(menu_.title, sizeof(menu_.title), "Call for help");
        menu_.title_icon = ICON_TRUCK;
        char why[56] = "", owe[24] = "";
        if (q.why[0]) {
            snprintf(why, sizeof(why), " (%s)", q.why);
        }
        if (owed_ > 0) {
            snprintf(owe, sizeof(owe), ", owing %d", owed_);
        }
        snprintf(menu_.body, sizeof(menu_.body), "A tow from %s, %.1f km out%s: %d Marks. You have %d%s.", site_name(world_.site(std::max(q.camp, 0)).name),
                 double(q.way / 1000), why, q.cost, marks_, owe);
        snprintf(note, sizeof(note), "%d Marks", q.cost);
        row(0, q.camp >= 0 && short_by <= 0, note, "Pay the tow truck");
        deco(0, ICON_COIN, "To the camp, with a little fuel");
        snprintf(note, sizeof(note), "%d owed", std::max(0, short_by));
        row(1, q.camp >= 0 && short_by > 0 && short_by <= room, short_by > 0 ? note : "", "Pay what you have");  // (the note: the rest owed)
        deco(1, ICON_JOB, short_by > room ? "More than the camps will put on the slate" : "Half of all you earn pays it off");
        const int p = short_by > 0 ? part_for(short_by) : -1;
        if (p >= 0) {
            char what[24], back[24];  // (the part by what it is: "the 9 kN, 18 m" said nothing, and longer ones were cut)
            traded(p, what, back);
            snprintf(note, sizeof(note), "worth %d", part_trade(p));
            row(2, q.camp >= 0 && marks_ + part_trade(p) + room >= q.cost, note, "Trade in the %s", what);
            char sub[48];
            if (part_trade(p) > q.cost) {  // (worth more than the tow: the difference back, off the slate first)
                snprintf(sub, sizeof(sub), "Back to %s, %d change", back, std::clamp(part_trade(p) - q.cost, 1, 9999));
            } else {
                snprintf(sub, sizeof(sub), "Back to %s", back);
            }
            deco(2, PART_ICON[p], sub);
        } else {
            row(2, false, "", "Trade in a part");
            deco(2, ICON_WRENCH, short_by > 0 ? "Nothing fitted worth taking" : "Only when the Marks don't cover it");
        }
        // (help for nothing only when the Marks don't cover the tow: else the tow truck, or the winch and the stakes)
        if (q.off < NEAR_TRAIL) {
            const bool free_wait = short_by > 0 || level_ == 0;  // (Easy: always on offer)
            row(3, free_wait, free_wait ? "free" : "", "Wait for someone passing");
            deco(3, ICON_MOON, free_wait ? "Hours go by; pulled back onto the trail" : "When the Marks don't cover a tow");
        } else {
            snprintf(note, sizeof(note), "-%d rep", SEARCH_REP);
            row(3, short_by > 0, short_by > 0 ? note : "", "Radio for a search party");
            deco(3, ICON_MOON, short_by > 0 ? "Most of a day; they bring you to the trail" : "When the Marks don't cover a tow");
        }
        snprintf(menu_.close, sizeof(menu_.close), "Back");
        break;
    }
    case M_CONFIRM: {
        snprintf(menu_.title, sizeof(menu_.title), "A new expedition?");
        snprintf(menu_.body, sizeof(menu_.body), "A new land to cross: new places, trails, crates and cabins, the passes closed again.");
        menu_.title_icon = ICON_FLAG;
        // (the land each row makes, the family's next or one of your own: from the fourth new land on its weather
        // named, as rough as it gets; before, rougher)
        // (past the family's last land, the next is the driver's own whichever row makes it)
        const Temper *fam = land_temper(next_land(false), lands_ + 1), *own = land_temper(next_land(true), lands_ + 1);
        char sub[48];
        row(0, true, "", "A new land, same trucks");
        if (fam && lands_ + 1 < 200) {
            snprintf(sub, sizeof(sub), "%c%s weather; the family's, times shared", toupper(fam->name[0]), fam->name + 1);
        } else if (fam) {
            snprintf(sub, sizeof(sub), "%c%s weather; your own from here on", toupper(fam->name[0]), fam->name + 1);
        }
        deco(0, fam ? ICON_WATER : ICON_PEAK, fam ? sub : "Rougher; the family's next, their times shared");
        row(1, true, "", "A land of your own");
        if (own) {
            snprintf(sub, sizeof(sub), "Same trucks, %s weather; no one else's", own->name);
        }
        deco(1, ICON_PIN, own ? sub : "Same trucks, rougher; no one else drives it");
        row(2, true, "", "Start over from scratch");
        deco(2, ICON_CLOSE, "The trucks and Marks go too");
        snprintf(menu_.close, sizeof(menu_.close), "Not now");  // (short: the band's button holds ~10 letters)
        break;
    }
    case M_END: {  // the land crossed: its days, km, tows and trails (their best times a tap on), its stamp, the next land
        const bool gold = end_state_ & END_GOLD;
        Stamp st = land_so_far();  // (as its stamp has them, the passport's: not the land's since, driven on)
        for (int i = 0; i < stamps_n_; ++i) {
            if (stamps_[i].seed == world_.seed() && stamps_[i].lands == std::min(lands_, 255)) {
                st = stamps_[i];
                break;
            }
        }
        const int days = st.days, tows = st.tows, trails = st.trails;
        snprintf(menu_.title, sizeof(menu_.title), "Expedition complete");
        menu_.title_icon = ICON_FLAG;
        snprintf(menu_.body, sizeof(menu_.body), "The land crossed, from %s to the top of %s. Its stamp is in your passport, with your records in the logbook.",
                 region_name(0), region_name(NREGIONS - 1));
        snprintf(note, sizeof(note), "%.1f km", double(st.km10) / 10);
        row(0, false, note, "%d day%s on the road", days, days == 1 ? "" : "s");
        deco(0, ICON_TRUCK, "From the first camp to the top");
        snprintf(note, sizeof(note), "%d", tows);
        row(1, false, note, "Tows called");
        deco(1, ICON_HOOK, tows ? "Help came when it was needed" : "None: across on your own");
        // (the stamp's count; the row itself the only way to the best times on every trail run by now, any since the
        // top too)
        const int run = popcount(ch_done_);
        char sub[48];
        snprintf(sub, sizeof(sub), "%d more since the top; your best times: tap", std::clamp(run - trails, 0, 99));
        snprintf(note, sizeof(note), "%d of %d", trails, world_.challenge_count());
        row(2, run > 0, note, "Trails run");
        deco(2, ICON_FLAG, run > trails ? sub : run > 0 ? "Your best times on them: tap" : "None run in this land");
        snprintf(note, sizeof(note), "%d%% done", progress() / 10);
        row(3, false, gold ? "all found" : note, "%s", gold ? "A gold stamp" : "Stamped");
        deco(3, ICON_BOOK, gold ? "Everything in the land found" : "Everything found: it turns gold");
        menu_.swatch[3] = gold ? 0xFFE0B040u : 0xFFB8C0C8u;
        for (int r = 0; r < 4; ++r) {
            menu_.plain[r] = r != 2;
        }
        const Temper *fam = land_temper(next_land(false), lands_ + 1);
        snprintf(sub, sizeof(sub), "%s%s%s", fam ? fam->name : "Rougher", fam ? " weather; " : "; ", lands_ + 1 < 200 ? "the family's next" : "your own");
        sub[0] = char(toupper(sub[0]));
        row(4, true, "", "On to the next land");
        deco(4, ICON_PEAK, sub);
        snprintf(menu_.close, sizeof(menu_.close), "Stay here");
        break;
    }
    case M_TIMES: {  // the land's best times: each trail run, yours, and the family's best where another's leads (five a page)
        int run[MAX_CHALLENGES], n = 0;
        for (int c = 0; c < world_.challenge_count(); ++c) {
            if (ch_done_ >> c & 1) {
                run[n++] = c;
            }
        }
        const int pages = std::max(1, (n + 4) / 5), page = times_page_ % pages;
        snprintf(menu_.title, sizeof(menu_.title), "Best times \xC2\xB7 %d trail%s", n, n == 1 ? "" : "s");
        menu_.title_icon = ICON_FLAG;
        snprintf(menu_.body, sizeof(menu_.body), "Your best on each trail run in this land, and the family's best where another driver's leads.");
        for (int r = 0; r < 5 && page * 5 + r < n; ++r) {
            const int c = run[page * 5 + r], ti = times_find(world_.seed(), c, trail_stamp(c));
            int mine = 0, lead = 0, leader = -1;
            for (int d = 0; ti >= 0 && d < BOARD_DRIVERS; ++d) {
                const int t = times_[ti].best[d];
                mine = d == driver_ ? t : mine;
                if (t && (!lead || t < lead)) {
                    lead = t, leader = d;
                }
            }
            if (mine) {
                snprintf(note, sizeof(note), "%d:%02d.%d", mine / 600, mine / 10 % 60, mine % 10);
            } else {
                snprintf(note, sizeof(note), "-");
            }
            row(r, false, note, "%s", trail_name(c));
            char sub[48];
            if (leader >= 0 && leader != driver_) {
                snprintf(sub, sizeof(sub), "%s leads: %d:%02d.%d", driver_names_[leader], lead / 600, lead / 10 % 60, lead % 10);
            } else {
                snprintf(sub, sizeof(sub), "%s", mine ? "The family's best" : region_name(world_.challenge(c).region));
            }
            deco(r, ICON_FLAG, sub);
            menu_.plain[r] = true;
        }
        if (pages > 1) {
            snprintf(note, sizeof(note), "%d of %d", page + 1, pages);
            row(5, true, note, "%s", page + 1 < pages ? "Next page" : "First page");
            deco(5, page + 1 < pages ? ICON_NEXT : ICON_BACK);
        }
        snprintf(menu_.close, sizeof(menu_.close), "Back");
        break;
    }
    case M_PASSPORT: {  // a stamp for each land crossed to the top of Frost Pass, the latest first (gold: everything found)
        snprintf(menu_.title, sizeof(menu_.title), "Passport \xC2\xB7 %d land%s", stamped_, stamped_ == 1 ? "" : "s");
        menu_.title_icon = ICON_FLAG;
        if (stamped_ > 0) {
            snprintf(menu_.body, sizeof(menu_.body), "A stamp for each land crossed to the top of %s; gold for one with everything in it found (%d gold).",
                     region_name(NREGIONS - 1), golds_);
        } else {
            snprintf(menu_.body, sizeof(menu_.body), "No stamp yet: open the passes and reach the top of %s to cross the land.", region_name(NREGIONS - 1));
        }
        for (int i = 0; i < stamps_n_; ++i) {
            const Stamp &st = stamps_[i];
            const bool here = st.seed == world_.seed() && st.lands == std::min(lands_, 255);  // (this land's: its card again)
            char name[40], sub[48];
            land_label(name, sizeof(name), st);
            row(i, here, st.gold ? "gold" : "stamped", "%s", name);
            snprintf(sub, sizeof(sub), "%d day%s, %.1f km, %d tow%s, %d trail%s", st.days, st.days == 1 ? "" : "s", double(st.km10) / 10, st.tows,
                     st.tows == 1 ? "" : "s", st.trails, st.trails == 1 ? "" : "s");
            deco(i, ICON_FLAG, sub);
            menu_.swatch[i] = st.gold ? 0xFFE0B040u : 0xFFB8C0C8u;
            menu_.plain[i] = !here;
        }
        if (stamped_ > stamps_n_) {
            row(5, false, "", "And %d land%s before", stamped_ - stamps_n_, stamped_ - stamps_n_ == 1 ? "" : "s");
            deco(5, ICON_BOOK, "Their stamps counted, not kept");
            menu_.plain[5] = true;
        }
        snprintf(menu_.close, sizeof(menu_.close), "Back");
        break;
    }
    case M_POSTCARDS: {  // this land's places found, five a page: each one's moment, its postcard taken or not
        int found[MAX_SITES], n = 0, all = 0, taken = 0;
        for (int i = 0; i < world_.site_count(); ++i) {
            if (world_.site(i).kind != CAMP) {  // (a wreck hauled away untaken: found, but out of the set)
                all += card_in_set(i), taken += int(cards_ >> i & 1);
                if (found_ >> i & 1) {
                    found[n++] = i;
                }
            }
        }
        const int pages = std::max(1, (n + 4) / 5), page = cards_page_ % pages;
        snprintf(menu_.title, sizeof(menu_.title), "Postcards \xC2\xB7 %d of %d", taken, all);
        menu_.title_icon = ICON_CAMERA;
        snprintf(menu_.body, sizeof(menu_.body), "A place found, again at its moment: dusk at an arch, rain over the falls. Stop facing it then and %s. %d in all lands.",
                 act(false), postcards_);
        for (int r = 0; r < 5 && page * 5 + r < n; ++r) {
            const int i = found[page * 5 + r];
            char sub[48];
            snprintf(sub, sizeof(sub), "%s", card_in_set(i) ? moment_name(i) : "hauled away: no postcard now");
            sub[0] = char(toupper(sub[0]));
            row(r, false, cards_ >> i & 1 ? "taken" : "", "%s", site_name(world_.site(i).name));
            deco(r, ICON_CAMERA, sub);
            menu_.plain[r] = true;
        }
        if (n == 0) {
            row(0, false, "", "No place found yet");
            deco(0, ICON_PIN, "Each one found has a postcard");
            menu_.plain[0] = true;
        }
        if (pages > 1) {
            snprintf(note, sizeof(note), "%d of %d", page + 1, pages);
            row(5, true, note, "%s", page + 1 < pages ? "Next page" : "First page");
            deco(5, page + 1 < pages ? ICON_NEXT : ICON_BACK);
        }
        snprintf(menu_.close, sizeof(menu_.close), "Back");
        break;
    }
    default:
        break;
    }
    // a dear purchase (or an expedition's end) waiting: the row says so, in a short note that keeps its long row words
    // whole ("Suspension: Remote reservoir" was cut beside "Tap again: buy"); the toast says what the tap does
    if (confirm_menu_ == k && confirm_row_ >= 0 && confirm_row_ < MENU_ROWS && wall_ - confirm_at_ < 5) {
        snprintf(menu_.note[confirm_row_], sizeof(menu_.note[0]), "%s", k == M_CONFIRM || k == M_END ? "Tap again" : "Buy?");
    }
}

void Ridgeback::choose(int c)
{
    const MenuKind k = menu_kind_;
    if (c == -2) {  // closed: back a level (a second tap waited for no longer waits)
        confirm_menu_ = -1;
        open_menu(k == M_JOBS || k == M_HUB || k == M_LOG || k == M_TRAVEL ? M_CAMP
                  : k == M_GARAGE || k == M_GARAGE2 || k == M_PAINT || k == M_PAINT2 || k == M_PAINT3 || k == M_TRUCKS ? M_HUB
                  : k == M_CONFIRM || k == M_LOGR || k == M_RECORDS   ? M_LOG
                  : k == M_ALBUM || k == M_FEATS || k == M_PASSPORT    ? M_RECORDS
                  : k == M_TIMES                                       ? M_END
                  : k == M_END                                         ? end_back_
                  : k == M_POSTCARDS                                   ? M_ALBUM
                  : k == M_TOW                                         ? M_FIELD
                  : M_NONE);
        return;
    }
    switch (k) {
    case M_DONE:
        if (c == 2 && is_base(done_.to) && camp_ == done_.to) {
            make_offers(camp_);
            open_menu(M_JOBS);
        } else if (c != 0 && c != 1) {
            open_menu(M_NONE);
        }
        return;
    case M_CAMP:
        switch (c) {
        case 0:
            open_menu(M_JOBS);
            return;
        case 1:
            service();
            break;
        case 2:
            open_menu(M_HUB);
            return;
        case 3:
            open_menu(M_TRAVEL);
            return;
        case 4: {
            const bool night = dusk() > 0.3f || tod_ > 0.62f;
            const float from = tod_;
            tod_ = night ? 0.27f : 0.73f;
            days_ += tod_ < from ? 1u : 0u;  // (through midnight: the next day)
            const float rested = fmodf(tod_ - from + 1, 1) * DAY;
            weather_wait_ = 0;  // the weather may have turned
            if (storm_t_ >= 0) {  // (sat out at the camp: the storm has blown over)
                storm_t_ = -1, storm_wait_ = rng_.range(1.f, 3.f) * DAY, weather_.storm = 0, weather_goal_ = Weather{};
                toast("You wait out the %s at the camp: it has blown over", storm_name());
                break;
            }
            if (storm_wait_ < rested) {  // (one came and went while resting, as the report said)
                storm_wait_ = rng_.range(1.f, 3.f) * DAY - (rested - storm_wait_);
                storm_wait_ = std::max(storm_wait_, 0.5f * DAY);
                toast("A %s blew through while you rested", storm_name());
                (region_ == DESERT ? world_.drift : region_ == SNOW ? world_.fresh : world_.wet) = 1;  // (what it left: said as the ground is)
                break;
            }
            storm_wait_ -= rested;
            toast("%s", night ? "You rest until morning" : "You rest until evening: the night sky falls with stars");
            break;
        }
        case 5:
            open_menu(M_LOG);
            return;
        }
        open_menu(M_CAMP);
        return;
    case M_JOBS:
        if (c == 4 && job_.kind != J_NONE) {
            job_ = Job{};
            rep_ = std::max(0, rep_ - 2);
            toast("Job abandoned");
            events_ |= EV_SAVE;
            open_menu(M_JOBS);
            return;
        }
        if (c >= 0 && c < 3 && offers_[c].kind != J_NONE && job_.kind == J_NONE) {
            take_job(offers_[c]);
            open_menu(M_NONE);
            return;
        }
        open_menu(M_JOBS);
        return;
    case M_GARAGE:
    case M_GARAGE2:
        if (c == 5) {
            open_menu(k == M_GARAGE ? M_GARAGE2 : M_GARAGE);
            return;
        }
        if (c >= 0 && c < 5) {
            const int p = (k == M_GARAGE ? 0 : 5) + c, t = tiers_[p];
            if (t < 3 && marks_ >= PARTS[p].price[t + 1] && !confirmed(k, c, PARTS[p].price[t + 1], part_what(p, t + 1))) {
                open_menu(k);
                return;
            }
            if (t < 3 && marks_ >= PARTS[p].price[t + 1]) {
                marks_ -= PARTS[p].price[t + 1];
                ++tiers_[p];
                if (p == P_TANK) {
                    cans_ = cans_max();
                }
                apply_parts();
                toast("Fitted: %s, %s", PARTS[p].name, part_what(p, tiers_[p]));
                events_ |= EV_POWER | EV_SAVE;
                reveal_t_ = 2.6f, reveal_menu_ = k;  // (see it on the truck, then back to the garage)
                reveal_view(p);
                open_menu(M_NONE);
                return;
            }
        }
        open_menu(k);
        return;
    case M_CALL:
        open_menu(M_NONE);
        if (c == 0) {
            take_job(call_);
        }
        return;
    case M_PAINT3:
        if (c == 5) {
            open_menu(M_PAINT);
        } else if (c == 0 && camera_ && marks_ >= SCAN_PRICE) {
            scan_ = true;  // (the app shows the camera's view over the card: scanned() comes back with a colour)
        } else if (c == 1 && custom_[vehicle_] && livery_ != CUSTOM_LIVERY) {
            livery_ = CUSTOM_LIVERY, paint_[vehicle_] = uint8_t(CUSTOM_LIVERY);
            apply_parts();
            toast("Painted in your colour");
            events_ |= EV_POWER | EV_SAVE;
            open_menu(M_PAINT3);
        } else if (c == 2 || c == 3) {  // the next pennant of yours; a new one bought (well known): flown at once
            int p = -1;
            for (int i = 1; i <= NPENNANTS && p < 0; ++i) {
                const int q = c == 2 ? (pennant_ + i) % NPENNANTS : i - 1;  // (2: the next of yours; 3: the first not yet)
                p = (pennants_ >> q & 1) == (c == 2) ? q : -1;
            }
            if (c == 3 && p >= 0 && rep_ >= REP_GATE[NREGIONS - 1] && marks_ >= PENNANT_PRICE) {
                marks_ -= PENNANT_PRICE;
                pennants_ = uint8_t(pennants_ | 1 << p);
            }
            if (p >= 0 && p != pennant_ && (pennants_ >> p & 1)) {
                pennant_ = uint8_t(p);
                toast("%s pennant on the aerial", PENNANT_NAMES[p]);
                events_ |= EV_POWER | EV_SAVE;
            }
            open_menu(M_PAINT3);
        }
        return;
    case M_PAINT:
    case M_PAINT2:
        if (c == 5) {
            open_menu(k == M_PAINT ? M_PAINT2 : M_PAINT3);
            return;
        }
        c += k == M_PAINT ? 0 : 5;
        if (c >= 0 && c < NLIVERIES && c != livery_) {
            if (!(owned_ >> c & 1) && c < SHOP_LIVERIES && marks_ >= LIVERY_PRICE) {
                marks_ -= LIVERY_PRICE;
                owned_ |= 1 << c;
            }
            if (owned_ >> c & 1) {
                livery_ = c, paint_[vehicle_] = uint8_t(c);
                apply_parts();
                toast("Painted %s", livery(c).name);
                events_ |= EV_POWER | EV_SAVE;
            }
        }
        open_menu(k);
        return;
    case M_LOG:
        if (c == 5) {
            open_menu(M_CONFIRM);
            return;
        }
        if (c == 4) {
            open_menu(M_RECORDS);
            return;
        }
        if (c >= 0 && c < NREGIONS && c < world_.open_regions) {
            log_region_ = c;
            open_menu(M_LOGR);
            return;
        }
        open_menu(M_LOG);
        return;
    case M_RECORDS:
        if (c == 0) {
            feat_page_ = 0;
        }
        open_menu(c == 0 ? M_FEATS : c == 1 ? M_ALBUM : c == 2 ? M_PASSPORT : M_RECORDS);
        return;
    case M_FEATS:
        feat_page_ = c == 5 ? (feat_page_ + 1) % ((NFEATS + 4) / 5) : feat_page_;
        open_menu(M_FEATS);
        return;
    case M_ALBUM:
        if (c >= 0 && c < (NSPECIES + 1) / 2) {  // where a row's animals live, and when (the one not yet photographed here first)
            const int k = 2 * c + 1 < NSPECIES && (photos_ >> (2 * c) & 1) ? 2 * c + 1 : 2 * c;
            static const int8_t HOME[NSPECIES][2] = {{PINE, AUTUMN}, {PINE, AUTUMN}, {AUTUMN, -1}, {DESERT, -1}, {DESERT, -1}, {SNOW, -1}, {SNOW, -1},
                {PINE, -1}, {SNOW, -1}, {DESERT, -1}
            };
            static const char *const WHEN[NSPECIES] = {", out by day", ", out by day and night", ", out by day", ", out by day", ", out by day and night",
                                                       ", out by day", ", out by day and night", ", out at dawn", ", out by night", ", out after rain"
                                                      };
            char where[48];
            snprintf(where, sizeof(where), "%s%s%s", region_name(HOME[k][0]), HOME[k][1] >= 0 ? " and " : "", HOME[k][1] >= 0 ? region_name(HOME[k][1]) : "");
            toast("%s lives in %s%s", album_seen_ >> k & 1 ? SPECIES_SHORT[k] : "Something not yet seen", where, WHEN[k]);
        }
        if (c == 5) {
            cards_page_ = 0;
        }
        open_menu(c == 5 ? M_POSTCARDS : M_ALBUM);
        return;
    case M_POSTCARDS:
        cards_page_ += c == 5;
        open_menu(M_POSTCARDS);
        return;
    case M_HUB:
        truck_peek_ = -1;
        open_menu(c == 0 ? M_GARAGE : c == 1 ? M_GARAGE2 : c == 2 ? M_PAINT : c == 3 ? M_TRUCKS : M_HUB);
        return;
    case M_TRUCKS:
        if (c >= 0 && c < NTRUCKS && c != vehicle_ && truck_peek_ != c) {
            truck_peek_ = c;  // the first tap: what it is like (the second buys it, or drives it)
            open_menu(M_TRUCKS);
            return;
        }
        if (c >= 0 && c < NTRUCKS && !(vehicles_ >> c & 1) && marks_ < TRUCKS[c].price) {  // (not yet: the card says what opens it)
            open_menu(M_TRUCKS);
            return;
        }
        truck_peek_ = -1;
        if (c >= 0 && c < NTRUCKS && !(vehicles_ >> c & 1) && marks_ >= TRUCKS[c].price) {  // bought: in the garage, ready
            marks_ -= TRUCKS[c].price;
            vehicles_ = uint8_t(vehicles_ | 1 << c);
            kit_out(c);
            toast("Bought the %s: it waits in the garage", TRUCKS[c].name);
            events_ |= EV_LEVEL | EV_SAVE;
            open_menu(M_TRUCKS);
            return;
        }
        if (c >= 0 && c < NTRUCKS && c != vehicle_ && (vehicles_ >> c & 1) && job_.kind != J_DELIVER) {
            memcpy(stash_[vehicle_], tiers_, NPARTS);  // the parts and the paint stay on the truck parked
            paint_[vehicle_] = uint8_t(livery_);
            vehicle_ = c;
            memcpy(tiers_, stash_[vehicle_], NPARTS);
            livery_ = paint_[c];
            owned_ |= livery_ < NLIVERIES ? 1 << livery_ : 0;
            apply_parts();
            spawn_at_camp(camp_);
            toast("Now driving the %s", TRUCKS[c].name);
            events_ |= EV_POWER | EV_SAVE;
            open_menu(M_NONE);
            return;
        }
        if (job_.kind == J_DELIVER) {
            toast("Deliver the cargo first");
        }
        open_menu(M_TRUCKS);
        return;
    case M_TRAVEL:
        if (c >= 0 && c < n_travel_ && job_.kind == J_NONE && marks_ >= int(20 + 0.1f * flat_dist(world_.site(travel_[c]).p, world_.site(camp_).p))) {
            marks_ -= int(20 + 0.1f * flat_dist(world_.site(travel_[c]).p, world_.site(camp_).p));  // paid up front: no slate for travel
            camp_ = travel_[c];
            const float from = tod_;
            tod_ = fmodf(tod_ + 0.08f, 1.f);
            days_ += tod_ < from ? 1u : 0u;  // (through midnight: the next day)
            spawn_at_camp(camp_);
            toast("Travelled to %s", site_name(world_.site(camp_).name));
            events_ |= EV_SAVE;
            open_menu(M_NONE);
            return;
        }
        open_menu(M_TRAVEL);
        return;
    case M_CONFIRM:
        if (c >= 0 && !(confirm_menu_ == k && confirm_row_ == c && wall_ - confirm_at_ < 5)) {
            // a row's first tap: a second within 5 s ends this expedition. Saved as it stands, so the app can set it
            // aside as the last one when it ends (the drivers card brings it back)
            confirm_menu_ = k, confirm_row_ = c, confirm_at_ = wall_;
            toast("Tap again: this expedition ends");
            events_ |= EV_SAVE;
            open_menu(k);
            return;
        }
        confirm_menu_ = -1;
        if (c == 0 || c == 1) {  // (the family's next land; a land of your own)
            ended_ = true;
            new_land(c == 1);
        } else if (c == 2) {  // (all from scratch)
            ended_ = true;
            new_expedition(FIRST_LAND ^ (uint32_t(jobs_done_ + 1) * 2654435761u) ^ uint32_t(lifetime_), 0, true);
            toast("A new expedition: a new land awaits");
            events_ |= EV_SAVE;
        }
        open_menu(M_NONE);
        return;
    case M_END:
        if (c == 2) {
            times_page_ = 0;
            open_menu(M_TIMES);
        } else if (c == 4 && !(confirm_menu_ == k && confirm_row_ == c && wall_ - confirm_at_ < 5)) {
            // the next land, as the new-expedition card's: a second tap within 5 s. Saved as it stands first, so the app
            // keeps this one aside as the last expedition (the drivers card brings it back)
            confirm_menu_ = k, confirm_row_ = c, confirm_at_ = wall_;
            toast("Tap again: on to the next land, this expedition ending");
            events_ |= EV_SAVE;
            open_menu(k);
        } else if (c == 4) {
            confirm_menu_ = -1;
            ended_ = true;
            new_land(false);
            open_menu(M_NONE);
        } else {
            open_menu(k);
        }
        return;
    case M_TIMES:
        times_page_ += c == 5;
        open_menu(M_TIMES);
        return;
    case M_PASSPORT:
        if (c >= 0 && c < stamps_n_ && stamps_[c].seed == world_.seed() && stamps_[c].lands == std::min(lands_, 255)) {
            end_back_ = M_PASSPORT;  // (this land's card again: closed, back to the passport)
            open_menu(M_END);
        } else {
            open_menu(M_PASSPORT);
        }
        return;
    case M_TOW: {
        const TowQuote q = tow_quote(truck_.p, truck_.by.y < 0.4f, deepest_sink());
        const int room = std::max(0, slate_max() - owed_), short_by = q.cost - marks_, before = marks_, owed_before = owed_;
        if (q.camp < 0) {
            break;
        }
        if (c == 3) {
            if (short_by > 0 || (level_ == 0 && q.off < NEAR_TRAIL)) {
                passer_by(q);
                open_menu(M_NONE);
                return;
            }
            break;
        }
        char part[64] = "";
        if (c == 0 && short_by <= 0) {
            marks_ -= q.cost;
        } else if (c == 1 && short_by > 0 && short_by <= room) {
            marks_ = 0, owed_ += short_by;
        } else if (c == 2 && short_by > 0) {
            const int p = part_for(short_by);
            if (p < 0 || marks_ + part_trade(p) + room < q.cost) {
                break;
            }
            char what[24], back[24];
            traded(p, what, back);
            snprintf(part, sizeof(part), "%s, back to %s", what, back);
            const int bill = q.cost - std::min(q.cost, part_trade(p)), paid = std::min(marks_, bill);  // (the part first: the Marks kept)
            marks_ -= paid, owed_ += bill - paid;
            give_back(part_trade(p) - q.cost);  // (worth more than the tow: the difference back)
            --tiers_[p];
            memcpy(stash_[vehicle_], tiers_, NPARTS);
            apply_parts();
        } else {
            break;
        }
        towed(q, before - marks_, owed_ - owed_before, part);
        open_menu(M_NONE);
        return;
    }
    case M_FIELD:
        switch (c) {
        case 0:
            open_menu(M_NONE);
            open_map();
            return;
        case 1:
            if (cans_ > 0) {
                --cans_;
                fuel_ = std::min(tank(), fuel_ + 10);
                toast("Poured a jerry can: %d L", int(fuel_));
            }
            break;
        case 2:
            open_menu(M_TOW);
            return;
        case 3:  // a stake where the view points, about 12 m out, and the winch to it
            if (anchors_ > 0 && !truck_.winch_on) {
                const V3 f = norm(V3{cam_.fwd.x, 0, cam_.fwd.z});
                const V3 at = truck_.p + f * 12;
                stake_ = {at.x, world_.ground(at.x, at.z) + 0.35f, at.z};
                --anchors_;
                hook_to(stake_);
                toast("Stake in: winching (%d left)", anchors_);
            }
            break;
        case 4:
            if (tow_ >= 0 && tow_free_) {
                tow_ = -1, tow_free_ = false;
                toast("Left the wreck: it is back where it lay");
                events_ |= EV_CLUNK;
            } else if (ch_ >= 0) {
                toast("Left %s", trail_name(ch_));
                ch_ = -1;
            } else if (job_.kind != J_NONE) {
                job_ = Job{};
                rep_ = std::max(0, rep_ - 2);
                toast("Job abandoned");
                events_ |= EV_SAVE;
            }
            break;
        case 5:  // back to the last flag passed, facing the next (off a trail: a repair kit)
            if (tow_ >= 0 && tow_free_) {
                break;
            }
            if (ch_ < 0 && kits_ > 0) {
                --kits_;
                condition_ = std::min(1.f, condition_ + 0.25f);
                toast("Patched up: truck %d%% (%d kit%s left)", int(condition_ * 100 + 0.5f), kits_, kits_ == 1 ? "" : "s");
                events_ |= EV_CLUNK;
            } else if (ch_ >= 0 && ch_next_ > 1) {
                back_to_flag();
                toast("Back at flag %d", ch_next_ - 1);
            }
            break;
        }
        open_menu(M_NONE);
        return;
    default:
        open_menu(M_NONE);
        return;
    }
}

// A dear thing (1000 Marks or more) is bought on a second tap of its row within a few seconds: the first says
// what it costs. True: go ahead.
bool Ridgeback::confirmed(int menu, int row, int price, const char *what)
{
    if (price < 1000 || (confirm_menu_ == menu && confirm_row_ == row && wall_ - confirm_at_ < 5)) {
        confirm_menu_ = -1;
        return true;
    }
    confirm_menu_ = menu, confirm_row_ = row, confirm_at_ = wall_;
    toast("%s for %d Marks: tap it again to buy", what, price);
    return false;
}

// A message: shown now, or after the ones before it (each for a moment).
void Ridgeback::toast(const char *fmt, ...)
{
    char text[96];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof(text), fmt, ap);
    va_end(ap);
    if ((toast_left_ <= 0 && n_queued_ == 0) || (menu_.open && toast_frame_ != steps_)) {  // (a card's answer is shown at once: it answers a tap)
        show_toast(text);
    } else if (menu_.open && n_queued_ < 4) {  // (the rest of the answer, said in the same step: next after it, before what waits)
        for (int i = n_queued_++; i > toast_rest_; --i) {
            snprintf(queued_[i], sizeof(queued_[0]), "%s", queued_[i - 1]);
        }
        snprintf(queued_[toast_rest_++], sizeof(queued_[0]), "%s", text);
    } else if (n_queued_ < 4) {
        snprintf(queued_[n_queued_++], sizeof(queued_[0]), "%s", text);
    } else {
        snprintf(queued_[3], sizeof(queued_[0]), "%s", text);  // a flood: the newest wins the last place
    }
}

// From a summit or a lookout: what can be seen from up here, out the way the view looks: the nearest two named
// (summits not yet climbed, camps), then how many places not yet found, and which ways.
void Ridgeback::in_sight_toast(float yaw)
{
    static const char *const WAY[8] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
    const char *name[2] = {};
    V3 name_p[2] = {};
    uint8_t name_k[2] = {};
    float name_d[2] = {1e9f, 1e9f};
    int name_way[2] = {}, unfound = 0;
    V3 unf[4];
    uint8_t ways = 0;  // (the unfound places' directions, a bit each)
    auto in_view = [&](V3 p, int *way) {
        const float d = flat_dist(p, truck_.p), a = atan2f(p.x - truck_.p.x, p.z - truck_.p.z);
        *way = int(fmodf(a / TAU * 8 + 8.5f, 8));
        return d > 30 && d < 480 && fabsf(angle_diff(yaw, a)) < 1.2f && p.z < BAND * float(world_.open_regions) ? d : -1.f;
    };
    auto named = [&](V3 p, const char *what, uint8_t kind) {
        int way;
        const float d = in_view(p, &way);
        if (d < 0) {
            return;
        }
        const int at = d < name_d[0] ? 0 : d < name_d[1] ? 1 : 2;
        if (at == 0) {
            name[1] = name[0], name_d[1] = name_d[0], name_way[1] = name_way[0], name_p[1] = name_p[0], name_k[1] = name_k[0];
        }
        if (at < 2) {
            name[at] = what, name_d[at] = d, name_way[at] = way, name_p[at] = p, name_k[at] = kind;
        }
    };
    for (int i = 0; i < world_.landform_count(); ++i) {
        if (!(summits_ >> i & 1)) {
            named(world_.summit(i), world_.summit_name(i), 1);
        }
    }
    for (int s = 0; s < world_.site_count(); ++s) {
        const Site &st = world_.site(s);
        int way;
        if (st.kind == CAMP) {
            named(st.p, site_name(st.name), 2);
        } else if (!(found_ >> s & 1) && in_view(st.p, &way) > 0) {
            if (unfound < 4) {
                unf[unfound] = st.p;
            }
            ++unfound, ways = uint8_t(ways | 1 << way);
        }
    }
    n_marks_ = 0;  // (marked in the frame: the named first, then places to find)
    for (int k = 0; k < 2; ++k) {
        if (name[k]) {
            marks_kind_[n_marks_] = name_k[k], marks_at_[n_marks_++] = name_p[k];
        }
    }
    for (int k = 0; k < std::min(unfound, 4) && n_marks_ < 4; ++k) {
        marks_kind_[n_marks_] = 0, marks_at_[n_marks_++] = unf[k];
    }
    char text[96] = "In sight: ";
    int items = 0;
    for (int k = 0; k < 2; ++k) {
        if (name[k]) {
            snprintf(text + strlen(text), sizeof(text) - strlen(text), "%s%s %s", items++ ? "  ·  " : "", name[k], WAY[name_way[k]]);
        }
    }
    if (unfound > 0) {
        char dirs[24] = "";
        for (int w = 0; w < 8; ++w) {
            if (ways >> w & 1) {
                snprintf(dirs + strlen(dirs), sizeof(dirs) - strlen(dirs), "%s%s", dirs[0] ? " " : "", WAY[w]);
            }
        }
        snprintf(text + strlen(text), sizeof(text) - strlen(text), "%s%d place%s to find (%s)", items++ ? "  ·  " : "", unfound, unfound == 1 ? "" : "s", dirs);
    }
    if (items > 0) {
        toast("%s", text);
    }
}

void Ridgeback::toasts(float dt)
{
    wall_ += dt;
    if (confirm_menu_ >= 0 && wall_ - confirm_at_ >= 5) {  // a second tap not come: the row's "tap again" goes
        const bool shown = menu_.open && menu_kind_ == confirm_menu_;
        confirm_menu_ = -1;
        if (shown) {
            open_menu(menu_kind_);
        }
    }
    if ((toast_left_ -= dt * (1 + 0.25f * float(n_queued_))) <= 0 && n_queued_ > 0 && !menu_.open) {  // (a card up: the queue waits)  // a queue moves a little faster: none waits long
        show_toast(queued_[0]);
        for (int i = 1; i < n_queued_; ++i) {
            snprintf(queued_[i - 1], sizeof(queued_[0]), "%s", queued_[i]);
        }
        --n_queued_;
    }
}

void Ridgeback::refresh_hud_line()
{
    if (ch_ >= 0) {
        const Challenge &c = world_.challenge(ch_);
        const int s = int(ch_time_);
        snprintf(line_, sizeof(line_), "%s · flag %d/%d · %d m · %d:%02d", trail_name(ch_), ch_next_, c.n - 1, int(flat_dist(c.flag[ch_next_], truck_.p)), s / 60,
                 s % 60);
        return;
    }
    if (tow_ >= 0) {
        const int c = world_.nearest_camp(tow_p_);
        if (tow_free_ && c >= 0) {  // (the camp only: with the wreck's name too, the way left was cut off)
            snprintf(line_, sizeof(line_), "Towing to %s · %d m", site_name(world_.site(c).name), int(flat_dist(world_.site(c).p, tow_p_)));
        } else {
            snprintf(line_, sizeof(line_), "Dragging %s free · %d%%", site_name(world_.site(tow_).name), int(tow_pull_ * 100));
        }
        return;
    }
    if (job_.kind != J_NONE) {
        const Site &to = world_.site(job_.to);
        const int d = int(flat_dist(to.p, truck_.p));
        if (job_.kind == J_RECOVER) {
            snprintf(line_, sizeof(line_), "Stuck truck: %s · %d m", site_name(to.name), int(flat_dist(stranded_, truck_.p)));
        } else {
            snprintf(line_, sizeof(line_), "%s to %s · %d m", job_.kind == J_DELIVER ? "Deliver" : "Scout", site_name(to.name), d);
        }
        return;
    }
    {
        // idle at a camp with nothing in hand: its job board (as action() has it: a trail's sign nearer starts the trail;
        // worded short as the menu's below, so the longest camp names fit)
        const int b = nearest_base(truck_.p);
        const float bd = b >= 0 ? flat_dist(world_.site(b).p, truck_.p) : 1e9f;
        bool sign = false;
        for (int t = 0; t < world_.challenge_count() && !sign; ++t) {
            const float sd = flat_dist(world_.challenge(t).flag[0], truck_.p);
            sign = world_.challenge(t).region < world_.open_regions && sd < 8 && sd < bd;
        }
        if (bd < 18 && fabsf(truck_.speed()) < 3 && !sign && !demo_) {
            snprintf(line_, sizeof(line_), "%s · %s", site_name(world_.site(b).name),
                     pad_ ? "R1 for the job board" : tilt_ ? "tap for the job board" : "tap up top: job board");
            return;
        }
    }
    int m = GROUND;
    bool water = false;
    for (const VehicleWheel &w : truck_.wheel) {
        if (w.contact) {
            m = w.surface % NMATS;
            water = water || w.water;
        }
    }
    // (the ground as the weather has left it, when it has: mud, drifted sand, fresh snow)
    static const char *const CHANGED[NMATS][NREGIONS] = {
        {"Wet ground", "Wet ground", "Drifted sand", "Fresh snow"}, {"Muddy trail", "Muddy trail", "Sanded trail", "Snowed-in trail"},
        {"Deep mud", "Deep mud", "Loose sand", "Deep powder"},      {"Rock", "Rock", "Slickrock", "Rock"},
        {"Mud bank", "Mud bank", "Sanded wash", "Snowed bank"},     {"Ice", "Ice", "Ice", "Ice"},
    };
    const bool changed = world_.condition(m, region_) > 0.45f;
    snprintf(line_, sizeof(line_), "%s · %s · %s", region_name(region_), water ? "Water" : changed ? CHANGED[m][region_] : SURFACE_NAMES[m][region_],
             pad_ ? "R1 for the menu" : tilt_ ? "tap for the menu" : "tap up top: menu");
}

}  // namespace rb
}  // namespace games
