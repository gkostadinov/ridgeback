// SPDX-License-Identifier: Apache-2.0
// Ridgeback's truck as it looks this frame, the pilot, the minimap, compass and map (the class: ridgeback_game.h).
#include "ridgeback_game.h"

#include <algorithm>

namespace games {
namespace rb {

// ---- the truck's look this frame ---------------------------------------------------------------

void Ridgeback::fill_look()
{
    TruckLook &l = look_;
    l.dirt = wear_.dirt, l.dust = wear_.dust, l.snow = wear_.snow, l.wet = wear_.wet, l.tide = wear_.tide;
    l.dirt_col = wear_.dirt_col, l.dust_col = wear_.dust_col;
    l.dusk = dusk();
    l.braking = truck_.ctl.brake > 0.2f && fabsf(truck_.speed()) > 0.5f;
    l.reversing = truck_.ctl.throttle < -0.05f;
    l.cargo = job_.kind == J_DELIVER ? job_.crates : demo_ ? 2 : 0;
    l.ant_x = wear_.ant_x, l.ant_z = wear_.ant_z;
    l.pennant = PENNANT_RGB[pennant_ % NPENNANTS];
    l.time = time_;
    l.wear = demo_ ? 0 : 1 - condition_;
    l.n_spots = wear_.n_spots;
    for (int i = 0; i < wear_.n_spots; ++i) {
        l.spots[i] = wear_.spots[i];
    }
    l.cut_y = -1e9f, l.cut_snow = false;
    float level;
    bool wading = false;
    for (const VehicleWheel &w : truck_.wheel) {
        wading = wading || w.water;
    }
    if (wading && world_.water(truck_.p.x, truck_.p.z, &level)) {
        l.cut_y = level;
    } else {  // in deep snow the tyres sink: cut at the snow's top
        float lo = 1e9f;
        int n = 0;
        for (const VehicleWheel &w : truck_.wheel) {
            if (w.contact && w.surface % NMATS == SOFT && w.surface / NMATS == SNOW) {
                lo = std::min(lo, w.cp.y);
                ++n;
            }
        }
        if (n >= 2) {
            l.cut_y = lo + 0.2f;
            l.cut_snow = true;
        }
    }
}

// ---- the pilot (the title screen, tests) ------------------------------------------------------

// At a trail's end: another trail from about here, not into a closed region.
void Ridgeback::junction()
{
    const V3 *pts = world_.trail_points();
    const V3 here = pts[pilot_i_];
    int cand[12], cdir[12], n = 0;
    for (int j = 0; j < world_.trail_count() && n < 12; ++j) {
        if (line_of_[j] == line_of_[pilot_i_] || flat_dist(pts[j], here) > 6) {
            continue;
        }
        const bool start = j == 0 || world_.trail_next(j - 1) != j, end = world_.trail_next(j) < 0;
        if (!start && !end) {
            continue;
        }
        const int dir = start ? 1 : -1;
        int k = j;  // its far end
        while (trail_step(k, dir) >= 0) {
            k = trail_step(k, dir);
        }
        if (region_at(pts[k].z + (pts[k].z > pts[j].z ? 3.f : -3.f)) >= world_.open_regions) {
            continue;
        }
        cand[n] = j, cdir[n] = dir, ++n;
    }
    if (n == 0) {
        pilot_dir_ = -pilot_dir_;  // a dead end: back the way it came
        return;
    }
    const int pick = int(rng_.below(n));
    pilot_i_ = cand[pick], pilot_dir_ = cdir[pick];
}

Input Ridgeback::autopilot(float dt)
{
    Input in;
    const V3 *pts = world_.trail_points();
    if (pilot_i_ < 0) {
        float best = 1e18f;
        for (int i = 0; i < world_.trail_count(); ++i) {
            const float d = flat_dist(pts[i], truck_.p);
            if (d < best) {
                best = d, pilot_i_ = i;
            }
        }
        pilot_dir_ = trail_step(pilot_i_, 1) >= 0 ? 1 : -1;
    }
    for (int guard = 0; guard < 8 && flat_dist(pts[pilot_i_], truck_.p) < 7; ++guard) {
        const int n = trail_step(pilot_i_, pilot_dir_);
        if (n < 0) {
            junction();
            break;
        }
        pilot_i_ = n;
    }
    const V3 to = pts[pilot_i_] - truck_.p;
    const float want = atan2f(to.x, to.z), have = atan2f(truck_.bz.x, truck_.bz.z);
    const float err = angle_diff(have, want);
    const float v = truck_.speed();
    if (pilot_back_ > 0) {  // backing off something it is stuck on
        pilot_back_ -= dt;
        in.x = err > 0 ? -1.f : 1.f;
        in.y = -0.8f;
        return in;
    }
    in.x = clampf(err * 2.2f, -1, 1);
    const CellInfo &c = world_.cell(int(floorf(truck_.p.x / CELL)), int(floorf(truck_.p.z / CELL)));
    const float target = fabsf(err) > 0.8f ? 3.f : c.mat[0] == STONE || c.rock ? 3.5f : c.wet ? 3.f : 7.f;
    in.y = clampf((target - v) * 0.6f, -1, 1);
    low_ = target < 4 || pilot_stuck_ > 1;
    lock_ = tiers_[P_LOCKERS] > 0 && pilot_stuck_ > 1;
    air_down_ = low_;  // (crawling or stuck: aired down, so it floats on the mud)
    pilot_stuck_ = fabsf(v) < 0.5f && in.y > 0.3f ? pilot_stuck_ + dt : std::max(0.f, pilot_stuck_ - dt);
    if (pilot_stuck_ > 3) {
        pilot_stuck_ = 0;
        pilot_back_ = 1.6f;
    }
    // no headway for 25 s (a bowl it can't climb out of): on along the trail, as if it had found the way
    pilot_watch_ += dt;
    if (flat_dist(truck_.p, pilot_from_) > 15) {
        pilot_from_ = truck_.p, pilot_watch_ = 0;
    } else if (pilot_watch_ > 25) {
        for (int k = 0; k < 4; ++k) {
            const int n = trail_step(pilot_i_, pilot_dir_);
            if (n >= 0) {
                pilot_i_ = n;
            }
        }
        const V3 p = pts[pilot_i_], q = pts[std::max(0, trail_step(pilot_i_, pilot_dir_))];
        truck_.place({p.x, world_.ground(p.x, p.z) + 1.2f, p.z}, atan2f(q.x - p.x, q.z - p.z));
        pilot_from_ = truck_.p, pilot_watch_ = 0, pilot_stuck_ = 0;
    }
    if (truck_.by.y < 0.3f) {  // rolled: right it (as a player's tap does)
        flipped_for_ += dt;
        if (flipped_for_ > 1.5f) {
            const float yaw = atan2f(truck_.bz.x, truck_.bz.z);
            truck_.place({truck_.p.x, world_.ground(truck_.p.x, truck_.p.z) + 1.4f, truck_.p.z}, yaw);
            flipped_for_ = 0;
        }
    }
    return in;
}

// ---- the minimap, compass and map --------------------------------------------------------------

// A site's mark: a camp a square, a place a dot (rumoured: dim).
void Ridgeback::mark(uint16_t *fb, float x, float y, int s, bool big) const
{
    const Site &site = world_.site(s);
    const bool known = found_ >> s & 1;
    const bool base = is_base(s);
    if (!known && !explored(site.p.x, site.p.z) && !base) {
        return;
    }
    const uint16_t col = base ? rgb(255, 214, 120) : known ? rgb(140, 230, 255) : rgb(120, 130, 140);
    const int r = big ? 2 : 1;
    for (int dy = -r; dy <= r; ++dy) {
        for (int dx = -r; dx <= r; ++dx) {
            if (base || dx * dx + dy * dy <= r * r + 1) {
                px(fb, int(x) + dx, int(y) + dy, col);
            }
        }
    }
}

void Ridgeback::draw_minimap(uint16_t *fb) const
{
    constexpr int R = MINI_R, CX = MINI_CX, CY = MINI_CY;  // a disc above the buttons, bottom left
    constexpr float SCALE = 4;                        // metres a pixel
    const float yaw = atan2f(cam_.fwd.x, cam_.fwd.z), cy = cosf(yaw), sy = sinf(yaw);
    auto to_px = [&](float wx, float wz, float * sx, float * sz) { // the view's way is up
        const float dx = (wx - truck_.p.x) / SCALE, dz = (wz - truck_.p.z) / SCALE;
        *sx = float(CX) + dx * cy - dz * sy;
        *sz = float(CY) - (dx * sy + dz * cy);
    };
    for (int y = -R; y <= R; ++y) {  // the disc: dark, lighter where explored
        for (int x = -R; x <= R; ++x) {
            const int d2 = x * x + y * y;
            if (d2 > R * R) {
                continue;
            }
            const float dx = float(x) * SCALE, dz = float(-y) * SCALE;
            const float wx = truck_.p.x + dx * cy + dz * sy, wz = truck_.p.z - dx * sy + dz * cy;
            const bool seen = explored(wx, wz);
            tint_px(fb, CX + x, CY + y, seen ? rgb(40, 52, 44) : rgb(8, 10, 14), d2 > (R - 1) * (R - 1) ? 30 : 22);
        }
    }
    draw_breaks(fb, [&](float x, float z, float * sx, float * sy) {
        to_px(x, z, sx, sy);
        return sq(*sx - CX) + sq(*sy - CY) < (R - 1) * (R - 1);
    }, true);
    const V3 *pts = world_.trail_points();
    const uint16_t tc = rgb(210, 180, 120);
    for (int i = 0; i < world_.trail_count(); ++i) {
        const int j = world_.trail_next(i);
        if (j < 0 || flat_dist(pts[i], truck_.p) > R * SCALE + 12 || !explored(pts[i].x, pts[i].z)) {
            continue;
        }
        float ax, az, bx, bz;
        to_px(pts[i].x, pts[i].z, &ax, &az);
        to_px(pts[j].x, pts[j].z, &bx, &bz);
        if (sq(ax - CX) + sq(az - CY) < R * R && sq(bx - CX) + sq(bz - CY) < R * R) {
            line(fb, ax, az, bx, bz, tc);
        }
    }
    for (int s = 0; s < world_.site_count(); ++s) {
        float sx, sz;
        to_px(world_.site(s).p.x, world_.site(s).p.z, &sx, &sz);
        if (sq(sx - CX) + sq(sz - CY) < (R - 2) * (R - 2)) {
            mark(fb, sx, sz, s, false);
        }
    }
    {
        // the meteorite radar: the nearest one, at the rim when far
        int best = -1;
        float bd = 1e9f;
        for (int i = 0; i < MAX_METEORS; ++i) {
            const float d = meteors_[i].on ? flat_dist(meteors_[i].p, truck_.p) : 1e9f;
            if (d < bd) {
                bd = d, best = i;
            }
        }
        if (best >= 0) {
            float sx, sz;
            to_px(meteors_[best].p.x, meteors_[best].p.z, &sx, &sz);
            const float dx = sx - CX, dz = sz - CY, d = sqrtf(dx * dx + dz * dz);
            const float k = d > R - 3 ? (R - 3) / d : 1;
            const uint16_t c = (int(time_ * 4) & 1) ? rgb(180, 160, 255) : rgb(120, 100, 230);
            for (int e = -1; e <= 1; ++e) {
                for (int q = -1; q <= 1; ++q) {
                    px(fb, int(CX + dx * k) + e, int(CY + dz * k) + q, c);
                }
            }
        }
    }
    V3 t;
    if (target(&t)) {  // the target, or an arrow at the rim towards it
        float sx, sz;
        to_px(t.x, t.z, &sx, &sz);
        const float dx = sx - CX, dz = sz - CY, d = sqrtf(dx * dx + dz * dz);
        const float k = d > R - 4 ? (R - 4) / d : 1;
        const float ox = CX + dx * k, oz = CY + dz * k;
        const uint16_t c = (int(time_ * 3) & 1) ? rgb(255, 150, 60) : rgb(255, 220, 140);
        for (int e = -2; e <= 2; ++e) {
            px(fb, int(ox) + e, int(oz), c);
            px(fb, int(ox), int(oz) + e, c);
        }
    }
    // grip: a dot a wheel on a dark tab, said by its shape and its blink as well as its colour: filled holding (green),
    // hollow near the limit (amber), blinking slipping (red), a speck in the air (grey)
    constexpr int GX = CX + R + 6, GY = CY - R + 4;
    for (int y = GY - 1; y < GY + 13; ++y) {
        for (int x = GX - 1; x < GX + 11; ++x) {
            tint_px(fb, x, y, rgb(8, 10, 14), 26);
        }
    }
    const bool blink = fmodf(time_, 0.4f) < 0.25f;  // (as the tilt gauge's red)
    for (int k = 0; k < 4; ++k) {
        const VehicleWheel &w = truck_.wheel[k];
        const int how = !w.contact ? 0 : w.slip < 0.75f ? 1 : w.slip < 1.f ? 2 : 3;
        const uint16_t c = how == 0 ? rgb(90, 90, 90) : how == 1 ? rgb(90, 210, 90) : how == 2 ? rgb(240, 190, 60) : rgb(240, 70, 50);
        const int gx = GX + (k & 1) * 6, gy = GY + (k >> 1) * 8;
        for (int e = 0; e < 4; ++e) {
            for (int q = 0; q < 4; ++q) {
                const bool rim = e == 0 || e == 3 || q == 0 || q == 3;
                if (how == 1 || (how == 2 && rim) || (how == 3 && blink) || (how == 0 && !rim)) {
                    px(fb, gx + e, gy + q, c);
                }
            }
        }
    }
    // the truck: a white arrow pointing up (the camera's way), turned by its own heading
    const float th = atan2f(truck_.bz.x, truck_.bz.z) - yaw;
    const float c2 = cosf(th), s2 = sinf(th);
    P2 tri[3] = {{0, -4.5f}, {3, 3.5f}, {-3, 3.5f}};
    for (P2 &p : tri) {
        const float x = p.x * c2 - p.y * s2, y = p.x * s2 + p.y * c2;
        p = {float(CX) + x, float(CY) + y};
    }
    fill_poly(fb, tri, 3, rgb(255, 255, 255));
}

// Where the compass points: the trail's next flag, else the job.
bool Ridgeback::target(V3 *t) const
{
    if (ch_ >= 0) {
        *t = world_.challenge(ch_).flag[ch_next_];
        return true;
    }
    if (tow_ >= 0 && tow_free_) {  // (towing a wreck: the nearest camp)
        const int c = world_.nearest_camp(tow_p_);
        if (c >= 0) {
            *t = world_.site(c).p;
            return true;
        }
    }
    if (pin_on_) {
        *t = pin_;
        return true;
    }
    if (job_.kind != J_NONE) {
        *t = job_spot();
        return true;
    }
    return false;
}

// With nothing to follow, what the compass suggests (dimmed): below a fifth of a tank the nearest camp (from the first
// fuel warning, which names it), else the trail of the day's sign (not yet run today).
bool Ridgeback::guide(V3 *t) const
{
    if (fuel_ < 0.2f * tank()) {
        const int b = nearest_base(truck_.p);
        if (b < 0 || flat_dist(world_.site(b).p, truck_.p) < 18) {
            return false;  // (there already)
        }
        *t = world_.site(b).p;
        return true;
    }
    const int d = daily_done_ != daily_key() ? daily_trail() : -1;
    if (d < 0 || flat_dist(world_.challenge(d).flag[0], truck_.p) < 8) {
        return false;
    }
    *t = world_.challenge(d).flag[0];
    return true;
}

// Easy's compass, each frame: the way to what it points at along the trails (so never across a cliff or a river),
// found WAY_STEPS trail points a frame and afresh every 2.5 s, and the point on it 25 m on, for the arrow (way_aim_).
// Straight at it near it, on a trail's flags, or with no way there.
void Ridgeback::way_step(float dt)
{
    V3 t{};
    const bool on = level_ == 0 && !demo_ && ch_ < 0 && (target(&t) || guide(&t)) && flat_dist(t, truck_.p) > 30;
    if (!on || way_land_ != world_.seed() || way_rough_ != world_.rough() || flat_dist(t, way_for_) > 20) {
        way_n_ = way_n_open_ = 0, way_wait_ = 0;  // (another target, another land: its way at once; meanwhile straight)
        way_land_ = world_.seed(), way_rough_ = world_.rough(), way_for_ = t;
        if (!on) {
            return;
        }
    }
    if ((way_wait_ -= dt) <= 0 && way_n_open_ == 0) {
        way_wait_ = 2.5f;
        way_begin(t);
    }
    for (int k = 0; k < WAY_STEPS && way_n_open_ > 0; ++k) {
        way_expand();
    }
    if (way_n_ == 0) {
        return;
    }
    // the truck's place on the way (on along it, never back), and the point 25 m on along the way from there (so a
    // way that doubles back past the truck still takes it round, and off the way the arrow leads back onto it ahead)
    const V3 *pts = world_.trail_points();
    auto off = [&](int k) {
        return flat_dist(pts[way_[k]], truck_.p);
    };
    while (way_at_ + 1 < way_n_ && off(way_at_ + 1) <= off(way_at_)) {
        ++way_at_;
    }
    int k = way_at_;
    for (float along = 0; k + 1 < way_n_ && along < 25; ++k) {
        along += flat_dist(pts[way_[k]], pts[way_[k + 1]]);
    }
    way_aim_ = way_whole_ && k == way_n_ - 1 && off(k) < 25 ? t : pts[way_[k]];  // (its end near: the target itself)
}

void Ridgeback::way_begin(V3 t)
{
    way_for_ = t, way_n_open_ = 0;
    const int from = trail_point_near(truck_.p), to = trail_point_near(t);
    if (from < 0 || to < 0) {
        way_n_ = 0;
        return;
    }
    if (++way_gen_ == 0) {  // (the marks come round again: all of them old)
        memset(way_seen_, 0, sizeof(way_seen_));
        way_gen_ = 1;
    }
    way_dst_ = to;
    way_push(from, 0, -1);
}

void Ridgeback::way_push(int i, float g, int from)
{
    if (way_seen_[i] == way_gen_ && g >= way_g_[i]) {
        return;
    }
    way_seen_[i] = way_gen_, way_g_[i] = g, way_from_[i] = int16_t(from);
    if (way_n_open_ < WAY_OPEN) {
        const V3 a = world_.trail_points()[i], b = world_.trail_points()[way_dst_];
        way_open_[way_n_open_++] = {g + sqrtf(sq(a.x - b.x) + sq(a.z - b.z)), g, int16_t(i)};
        std::push_heap(way_open_, way_open_ + way_n_open_, way_later);
    }
}

// The search's next point: the open one whose way, on as the crow flies, is shortest.
void Ridgeback::way_expand()
{
    std::pop_heap(way_open_, way_open_ + way_n_open_, way_later);
    const WayItem it = way_open_[--way_n_open_];
    const int i = it.i;
    if (it.g > way_g_[i]) {
        return;  // (reached since by a shorter way)
    }
    if (i == way_dst_) {
        way_found();
        way_n_open_ = 0;
        return;
    }
    const V3 *pts = world_.trail_points();
    auto go = [&](int q) {
        way_push(q, it.g + sqrtf(sq(pts[q].x - pts[i].x) + sq(pts[q].z - pts[i].z)), i);
    };
    if (world_.trail_next(i) >= 0) {
        go(world_.trail_next(i));
    }
    if (i > 0 && world_.trail_next(i - 1) == i) {
        go(i - 1);
    }
    const int16_t *to = nullptr;
    for (int k = 0, n = world_.trail_joints(i, &to); k < n; ++k) {
        go(to[k]);
    }
    if (way_n_open_ == 0) {
        way_n_ = 0;  // (no way there: straight at it)
    }
}

// Found: the way from the truck's end, its first WAY_KEEP points (the last of the walk back from the target).
void Ridgeback::way_found()
{
    int16_t ring[WAY_KEEP];
    int n = 0;
    for (int i = way_dst_; i >= 0 && n <= MAX_TRAIL; i = way_from_[i]) {
        ring[n % WAY_KEEP] = int16_t(i), ++n;
    }
    const int keep = std::min(n, int(WAY_KEEP));
    for (int k = 0; k < keep; ++k) {
        way_[k] = ring[(n - 1 - k) % WAY_KEEP];
    }
    way_n_ = keep, way_at_ = 0, way_whole_ = n <= WAY_KEEP;
}

// The trail point nearest p: of the pieces in its 32 m cell, else of them all.
int Ridgeback::trail_point_near(V3 p) const
{
    const V3 *pts = world_.trail_points();
    int seg = -1;
    world_.trail_distance(p.x, p.z, nullptr, nullptr, &seg);
    if (seg >= 0) {
        const int j = world_.trail_next(seg);
        return j >= 0 && flat_dist(pts[j], p) < flat_dist(pts[seg], p) ? j : seg;
    }
    int best = -1;
    float bd = 1e18f;
    for (int i = 0; i < world_.trail_count(); ++i) {
        const float d = sq(pts[i].x - p.x) + sq(pts[i].z - p.z);
        if (d < bd) {
            bd = d, best = i;
        }
    }
    return best;
}

// The tilt gauge, beside the minimap when the truck leans: the truck from behind (roll) and from the
// side (pitch), amber past 30 degrees, red (blinking) past 38: a rollover warned before it comes.
void Ridgeback::draw_tilt(uint16_t *fb) const
{
    const float roll = -atan2f(truck_.bx.y, truck_.by.y), pitch = -atan2f(truck_.bz.y, truck_.by.y);
    // (the weight shifting off one side's wheels counts as a lean as near rolling, on Hud::tip's scale)
    const float shift = side_load_ > TIP_LOAD ? 24 + 14 * (side_load_ - TIP_LOAD) / 0.2f : 0;
    const float worst = std::max(std::max(fabsf(roll), fabsf(pitch)) * (180 / PI), shift);
    if (worst < 18 || truck_.by.y < 0.25f) {
        return;
    }
    const uint16_t col = worst > 38 ? (fmodf(time_, 0.4f) < 0.25f ? rgb(255, 70, 50) : rgb(120, 30, 20)) : worst > 30 ? rgb(255, 180, 60) : rgb(225, 225, 215);
    const uint16_t dark = rgb(22, 18, 14);
    auto shape = [&](float cx, float cy, float a, const float (*q)[4], int n) {
        const float sn = sinf(a), cs = cosf(a);
        P2 bg[8];
        for (int i = 0; i < 8; ++i) {
            bg[i] = {cx + 11.5f * cosf(float(i) * TAU / 8 + 0.39f), cy + 11.5f * sinf(float(i) * TAU / 8 + 0.39f)};
        }
        fill_poly(fb, bg, 8, dark);
        for (int k = 0; k < n; ++k) {  // each a box: x0, y0, x1, y1, turned with the truck
            const float x0 = q[k][0], y0 = q[k][1], x1 = q[k][2], y1 = q[k][3];
            const float xs[4] = {x0, x1, x1, x0}, ys[4] = {y0, y0, y1, y1};
            P2 pts[4];
            for (int i = 0; i < 4; ++i) {
                pts[i] = {cx + xs[i] * cs - ys[i] * sn, cy + xs[i] * sn + ys[i] * cs};
            }
            fill_poly(fb, pts, 4, col);
        }
    };
    static const float REAR[4][4] = {{-7, -2, 7, 3}, {-4.5f, -7, 4.5f, -2}, {-8.5f, 1, -5.5f, 6}, {5.5f, 1, 8.5f, 6}};
    static const float SIDE[4][4] = {{-9, -2, 9, 3}, {-1, -7, 5, -2}, {-7.5f, 2, -3.5f, 6}, {3.5f, 2, 7.5f, 6}};
    constexpr float GX = MINI_CX + MINI_R + 15;
    shape(GX, MINI_CY - 12, roll, REAR, 4);
    shape(GX, MINI_CY + 13, pitch, SIDE, 4);
}

// The speed, for a driver who wants it shown (Input::show_speed): "37 km/h" over the minimap, light on a dark edge.
void Ridgeback::draw_speed(uint16_t *fb) const
{
    // the digits, 5x7, and "km/h", 17x5: a row a number, its left pixel the highest bit
    static const uint8_t DIGIT[10][7] = {
        {0b01110, 0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b01110},
        {0b00100, 0b01100, 0b00100, 0b00100, 0b00100, 0b00100, 0b01110},
        {0b01110, 0b10001, 0b00001, 0b00010, 0b00100, 0b01000, 0b11111},
        {0b01110, 0b10001, 0b00001, 0b00110, 0b00001, 0b10001, 0b01110},
        {0b00010, 0b00110, 0b01010, 0b10010, 0b11111, 0b00010, 0b00010},
        {0b11111, 0b10000, 0b11110, 0b00001, 0b00001, 0b10001, 0b01110},
        {0b00110, 0b01000, 0b10000, 0b11110, 0b10001, 0b10001, 0b01110},
        {0b11111, 0b00001, 0b00010, 0b00100, 0b01000, 0b01000, 0b01000},
        {0b01110, 0b10001, 0b10001, 0b01110, 0b10001, 0b10001, 0b01110},
        {0b01110, 0b10001, 0b10001, 0b01111, 0b00001, 0b00010, 0b01100},
    };
    static const uint32_t UNITS[5] = {0b10000000000010100, 0b10100000000010100, 0b11001111000100111, 0b10101010101000101, 0b10101010101000101};
    char s[12];
    const int n = snprintf(s, sizeof(s), "%d", std::clamp(kmh_, 0, 999));
    const int w = n * 6 + 21;  // the digits, a space, "km/h", and a free column each side (for the edge)
    uint64_t lit[9] = {};      // the pixels lit, a row a word (bit w - 1: the left column), a free row above and below
    for (int i = 0; i < n; ++i) {
        for (int r = 0; r < 7; ++r) {
            lit[r + 1] |= uint64_t(DIGIT[s[i] - '0'][r]) << (w - 6 - i * 6);
        }
    }
    for (int r = 0; r < 5; ++r) {
        lit[r + 3] |= uint64_t(UNITS[r]) << 1;
    }
    const int x0 = MINI_CX - w / 2, y0 = MINI_CY - MINI_R - 11;  // (clear of the disc's top)
    const uint16_t ink = rgb(240, 236, 222), dark = rgb(22, 18, 14);
    for (int r = 0; r < 9; ++r) {
        const uint64_t rows = (r > 0 ? lit[r - 1] : 0) | lit[r] | (r < 8 ? lit[r + 1] : 0), rim = rows | rows << 1 | rows >> 1;
        for (int x = 0; x < w; ++x) {
            const uint64_t bit = uint64_t(1) << (w - 1 - x);
            if (rim & bit) {
                px(fb, x0 + x, y0 + r, lit[r] & bit ? ink : dark);
            }
        }
    }
}

// Where the view looks from to show a part just fitted: at the front for the engine, winch, lights, armour and
// snorkel, low at the side for the tyres, suspension and lockers, from above behind for the rack and tank; of the
// two sides, the one whose camera spot stands clear (no rise of the land, no building, no tree trunk in the way).
void Ridgeback::reveal_view(int part)
{
    float yaw = 2.5f, pitch = -0.15f;
    if (part == P_TYRES || part == P_SUSPENSION) {
        yaw = 1.6f, pitch = 0.05f;
    } else if (part == P_LOCKERS) {
        yaw = 0.45f, pitch = -0.12f;  // (low behind: the tailgate's badge)
    } else if (part == P_RACK || part == P_TANK) {
        yaw = 0.7f, pitch = part == P_TANK ? -0.6f : -0.4f;  // (the tank: from higher, down into the bed)
    }
    V3 f{truck_.bz.x, 0, truck_.bz.z};
    f = length(f) > 0.1f ? norm(f) : V3{0, 0, 1};
    float best = -1e9f;
    for (int sgn = -1; sgn <= 1; sgn += 2) {
        const float a = yaw * float(sgn), cy = cosf(a), sy = sinf(a);
        const V3 dir{f.x * cy + f.z * sy, 0, f.z * cy - f.x * sy};
        float score = 0;
        for (int k = 2; k <= 7; ++k) {  // (along the way out to the camera: the land below it, buildings near it)
            const V3 q = truck_.p - dir * float(k);
            score -= std::max(0.f, world_.ground(q.x, q.z) - (truck_.p.y + 0.5f)) * 3;
        }
        const V3 cam = truck_.p - dir * 6.5f;
        for (int k = 0; k < world_.site_count(); ++k) {
            score -= flat_dist(world_.site(k).p, cam) < 9 ? 5.f : 0.f;
        }
        Tree t;
        const int bi = int(floorf(cam.x / (CELL * 3))), bj = int(floorf(cam.z / (CELL * 3)));
        for (int j = bj - 1; j <= bj + 1; ++j) {
            for (int i = bi - 1; i <= bi + 1; ++i) {
                score -= world_.tree_in(i, j, &t) && flat_dist(t.base, cam) < 2.5f ? 3.f : 0.f;
            }
        }
        if (score > best) {
            best = score, reveal_yaw_ = a;
        }
    }
    reveal_pitch_ = pitch;
}

// The animal just told of, picked out: a viewfinder's four corners round it, closing in a little as they come,
// gone after a few seconds (or once it is photographed, out of sight or gone).
void Ridgeback::draw_spot(uint16_t *fb) const
{
    if (spot_ < 0 || spot_t_ <= 0 || !animals_[spot_].on) {
        return;
    }
    const Animal &a = animals_[spot_];
    P2 c;
    float d = 0;
    if (!cam_.screen(a.p + V3{0, 0.5f, 0}, &c, &d) || d < 1 || c.x < 0 || c.x >= W || c.y < 0 || c.y >= H) {
        return;
    }
    const float in = clampf((5 - spot_t_) * 3, 0, 1), r = clampf(1.6f * cam_.focal / d, 6, 30) * (1.6f - 0.6f * in), arm = std::max(3.f, r * 0.45f);
    const uint16_t col = (int(spot_t_ * 4) & 1) ? rgb(255, 236, 170) : rgb(255, 255, 255);
    for (int sx = -1; sx <= 1; sx += 2) {
        for (int sy = -1; sy <= 1; sy += 2) {
            const float x = c.x + float(sx) * r, y = c.y + float(sy) * r * 0.8f;
            line(fb, x, y, x - float(sx) * arm, y, col);
            line(fb, x, y, x, y - float(sy) * arm, col);
        }
    }
}

void Ridgeback::draw_compass(uint16_t *fb) const
{
    V3 t;
    const bool sure = target(&t);
    if (!sure && !guide(&t)) {
        return;
    }
    if (way_n_ > 0 && way_land_ == world_.seed() && flat_dist(t, way_for_) < 20) {
        t = way_aim_;  // (Easy: the way there along the trails)
    }
    const float want = atan2f(t.x - truck_.p.x, t.z - truck_.p.z), have = atan2f(cam_.fwd.x, cam_.fwd.z);
    const float a = angle_diff(have, want);
    constexpr float CX = W / 2, CY = COMPASS_Y;  // under the status line and the messages
    const float s = sinf(a), c = cosf(a);
    P2 tri[3] = {{0, -8}, {5.5f, 5}, {-5.5f, 5}};
    P2 back[3];
    for (int i = 0; i < 3; ++i) {
        const float x = tri[i].x * c - tri[i].y * s, y = tri[i].x * s + tri[i].y * c;
        tri[i] = {CX + x, CY + y};
        back[i] = {CX + x * 1.35f, CY + y * 1.35f};
    }
    const uint16_t col = sure ? rgb(255, 170, 70) : rgb(160, 120, 75);  // (a suggestion: dimmer)
    // (see-through, without its dark edge, over what the player is asked to centre there: an animal its viewfinder
    // picks out, one a tap would photograph, a place a tap would take the postcard of)
    if ((spot_ >= 0 && spot_t_ > 0 && animals_[spot_].on) || photo_subject() || (!demo_ && fabsf(truck_.speed()) <= 4 && card_in_view(70) >= 0)) {
        tint_poly(fb, tri, 3, col, 16);
        return;
    }
    fill_poly(fb, back, 3, rgb(30, 20, 10));
    fill_poly(fb, tri, 3, col);
}

// The map's woods, a region's (none on the desert's sand): its trees' canopy, darker
constexpr uint32_t MAP_WOODS[NREGIONS] = {0x24482A, 0xB0602A, 0, 0x2E4E3C};

// The map opens (the world waits while it is up): the land's 20 m cells, their ground or water, what covers them
// (woods, rock, a bog), shaded by their relief; bright where the truck has been, dim where not yet (as it is drawn).
void Ridgeback::open_map()
{
    // (made the first time the map opens on a land, each cell's relief from its neighbours' heights a row at a
    // time: about 0.3 s on the board, every time it opened before)
    if (relief_seed_ != world_.seed() || relief_rough_ != world_.rough()) {
        relief_seed_ = world_.seed(), relief_rough_ = world_.rough();
        const float rough = world_.rough();
        float rows[3][EXX + 2];  // the ground at the middles of a row of cells and of the rows on either side
        auto heights = [&](float * out, int cz) {
            for (int cx = -1; cx <= EXX; ++cx) {
                out[cx + 1] = world_.ground((float(cx) + 0.5f) * EXC - HALF_W, (float(cz) + 0.5f) * EXC);
            }
        };
        float *south = rows[0], *row = rows[1], *north = rows[2];
        heights(south, -1), heights(row, 0);
        for (int cz = 0; cz < EXZ; ++cz) {
            heights(north, cz + 1);
            const int reg = region_at((float(cz) + 0.5f) * EXC);
            const Palette &pal = palette(reg);
            for (int cx = 0; cx < EXX; ++cx) {
                const float x = (float(cx) + 0.5f) * EXC - HALF_W, z = (float(cz) + 0.5f) * EXC;
                const float *h = row + cx + 1, ew = h[-1] - h[1], ns = north[cx + 1] - south[cx + 1];
                const float shade = clampf(1 + (ew + ns) * 0.03f, 0.6f, 1.4f);
                float level;
                const bool wet = world_.water(x, z, &level) && level > h[0] + 0.15f;
                C3 tone = c3(wet ? pal.water : pal.ground[1]);
                if (!wet) {  // woods, rock (a rock field, a crag), a bog (mud, soft sand, deep snow) on the flat
                    const float steep = smoothstep(0.5f, 0.8f, sqrtf(ew * ew + ns * ns) / (2 * EXC));
                    const float rock = std::max(steep, smoothstep(0.66f - 0.07f * rough, 0.74f - 0.07f * rough, world_.rockiness(x, z)));
                    const float bog = (1 - steep) * smoothstep(0.68f - 0.05f * rough, 0.76f - 0.05f * rough, world_.softness(x, z));
                    if (reg != DESERT) {
                        tone = mixc(tone, c3(MAP_WOODS[reg]), 0.7f * smoothstep(0.55f, 0.68f, world_.woods(x, z)));
                    }
                    tone = mixc(mixc(tone, c3(pal.stone[0]), 0.5f * rock), c3(pal.soft[0]), 0.55f * bog);
                }
                relief_[cz * EXX + cx] = to565(tone * (0.62f * (wet ? 1.f : shade)));
            }
            float *was = south;
            south = row, row = north, north = was;
        }
    }
    map_open_ = true;
    map_zoom_ = 2, map_cx_ = truck_.p.x, map_cz_ = truck_.p.z;  // (opened zoomed in on the truck)
    map_neutral_ = false;  // (the tilt as the map opens is its rest: only a lean from it zooms or moves it)
    map_clamp();
    if (map_hints_ < 2) {
        ++map_hints_;
        toast("Tap a place to pin it: the compass leads there. Zoom: the buttons%s, drag to move", pad_ ? " or the stick" : tilt_ ? " or a lean" : "");
    }
}

// Zoom and pan while the map is up: forward (tilt, pedal, stick) zooms in, back zooms out; a drag pans it
// (the land follows the finger), and steering pans it across.
void Ridgeback::map_move(float dt, const Input &in)
{
    if (!map_neutral_) {
        map_neutral_ = true, map_x0_ = in.x, map_y0_ = in.y;
    }
    auto lean = [](float v, float zone) {
        const float a = fabsf(v);
        return a < zone ? 0.f : std::min(1.f, (a - zone) / (1 - zone)) * (v < 0 ? -1.f : 1.f);
    };
    // a tilted board leans from where it was as the map opened, past a wide rest (so a hand's sway does nothing);
    // pedals and a stick come straight
    const float zone = in.absolute ? 0.3f : 0.12f;
    const float zy = lean(in.y - (in.absolute ? map_y0_ : 0.f), zone), zx = lean(in.x - (in.absolute ? map_x0_ : 0.f), zone);
    map_zoom_ = clampf(map_zoom_ * expf(zy * dt * 1.4f), 1.f, 5.f);
    if (in.module && (in.module_left || in.module_right)) {  // the module's pedals: the right (drive) zooms in, the left (brake) out
        map_zoom_ = clampf(map_zoom_ * expf((in.module_right ? 1.f : -1.f) * dt * 1.6f), 1.f, 5.f);
    }
    if (in.look && in.pad) {  // a controller's stick: it moves the map while held (and stays where it is let go)
        map_dragging_ = false;
        map_cx_ += in.look_x * dt * 150 * map_scale(), map_cz_ += in.look_y * dt * 150 * map_scale();
    } else if (in.look) {  // a finger: the map follows it
        if (!map_dragging_) {
            map_dragging_ = true, map_drag_x_ = map_cx_, map_drag_z_ = map_cz_;
        }
        // (look_x, look_y: the drag since it began, -1..1 across half the screen, y up)
        map_cx_ = map_drag_x_ - in.look_x * float(W) * 0.5f * map_scale(), map_cz_ = map_drag_z_ - in.look_y * float(H) * 0.5f * map_scale();
    } else {
        map_dragging_ = false;
        if (in.absolute || in.pad) {  // (with two thumbs a finger drags, it never steers the map)
            map_cx_ += zx * dt * 120 * map_scale();
        }
    }
    map_clamp();
}

// A tap on the map: the place, trail or job under it, named (true), or nothing there (false).
bool Ridgeback::map_tap(int tx, int ty)
{
    auto at = [&](V3 p, float * d) {
        float sx, sy;
        map_to_px(p.x, p.z, &sx, &sy);
        sx -= float(tx), sy -= float(ty);
        *d = sx * sx + sy * sy;
        return *d < 14 * 14;  // (a finger's width)
    };
    static const char *const KIND[NKINDS] = {"camp", "cairn", "fire lookout", "cabin", "wreck", "arch", "falls", "old giant", "hot spring", "overlook"};
    int best = -1;
    float bd = 1e9f, d;
    for (int s = 0; s < world_.site_count(); ++s) {
        const Site &site = world_.site(s);
        const bool shown = (found_ >> s & 1) || explored(site.p.x, site.p.z) || is_base(s);
        if (shown && at(site.p, &d) && d < bd) {
            bd = d, best = s;
        }
    }
    for (int c = 0; c < world_.challenge_count(); ++c) {
        if ((ch_found_ >> c & 1) && at(world_.challenge(c).flag[0], &d) && d < bd) {
            bd = d, best = 1000 + c;
        }
    }
    for (int i = 0; i < world_.landform_count(); ++i) {
        if (world_.landform(i).region < world_.open_regions && at(world_.summit(i), &d) && d < bd) {
            bd = d, best = 2000 + i;
        }
    }
    if (best < 0) {
        return false;
    }
    // tapped: pinned (the compass and the beam point at it), or unpinned if it already was
    const V3 where = best >= 2000 ? world_.summit(best - 2000) : best >= 1000 ? world_.challenge(best - 1000).flag[0] : world_.site(best).p;
    if (pin_on_ && flat_dist(pin_, where) < 2) {
        pin_on_ = false;
        toast("Pin taken off");
        return true;
    }
    pin_on_ = true, pin_ = where;
    if (best >= 2000) {
        toast("Pinned %s, a summit%s: %d m", world_.summit_name(best - 2000), summits_ >> (best - 2000) & 1 ? " (reached)" : "", int(flat_dist(where, truck_.p)));
        return true;
    }
    if (best >= 1000) {
        const Challenge &c = world_.challenge(best - 1000);
        toast("Pinned %s (%s), %d m away%s", trail_name(best - 1000), level_name(c.level),
              int(flat_dist(c.flag[0], truck_.p)), ch_done_ >> (best - 1000) & 1 ? ", done" : "");
    } else {
        const Site &site = world_.site(best);
        const int dist = int(flat_dist(site.p, truck_.p));
        if (found_ >> best & 1 || site.kind == CAMP) {
            toast("Pinned %s, a %s%s: %d m", site_name(site.name), site.kind == CABIN && (restored_ >> best & 1) ? "cabin, open" : KIND[site.kind],
                  site.kind == CABIN && !(restored_ >> best & 1) ? " (needs supplies)" : "", dist);
        } else {
            toast("Pinned a place not yet visited: %d m", dist);
        }
    }
    return true;
}

// The map's marks for the app to draw sharp over it: the pin and the job first, then camps, places found or
// seen, summits, trailheads; names for the camps, the pin and the job, and for the rest zoomed in.
void Ridgeback::map_marks(Hud *out) const
{
    float tx, ty;  // the truck: the app draws its arrow last, over everything
    map_to_px(truck_.p.x, truck_.p.z, &tx, &ty);
    // (off the edge of what is shown: held at its border, a pointer the way it is)
    out->map_truck_x = int16_t(clampf(tx * 2, 14, 466)), out->map_truck_y = int16_t(clampf(ty * 2, 44, 398));
    out->map_truck_yaw = atan2f(truck_.bz.x, truck_.bz.z);
    // (in order of what matters most; a badge that would sit on one already placed, or on the truck, is left out,
    // and a name that would run into another name is left off)
    auto add = [&](V3 p, uint8_t icon, uint8_t tone, const char *name) {
        float sx, sy;
        map_to_px(p.x, p.z, &sx, &sy);
        int x = int(sx * 2), y = int(sy * 2);
        const int top = toast_left_ > 0 ? 132 : 44;  // (clear of its buttons, the pause, and a message showing)
        if (tone == 2 || tone == 3) {  // (the job and the pin: off what is shown, held at its edge, the way to them)
            x = std::clamp(x, 24, 456), y = std::clamp(y, top + 4, 392);
            if (x > 400 && y < 76) {  // (not under the pause: just below it)
                y = 76;
            }
        }
        if (out->map_marks >= MAP_MARKS || x < 8 || x > 472 || y < top || y > 400 || (x > 400 && y < 76)) {
            return;
        }
        for (int i = 0; i < out->map_marks; ++i) {
            MapMark &o = out->map_mark[i];
            if (abs(o.x - x) < 22 && abs(o.y - y) < 22) {
                return;
            }
            if (o.name[0]) {  // (its badge on an earlier one's tag: a camp's, the pin's or the job's name stays and this goes; else the tag)
                const int ow = int(strlen(o.name)) * 7 + 16, olx = o.x + 20 + ow > 476 ? o.x - 20 - ow : o.x + 18;
                if (abs(o.y - y) < 26 && x + 16 > olx && x - 16 < olx + ow) {
                    if (o.tone == 5 || o.tone == 3 || o.tone == 2) {
                        return;
                    }
                    o.name[0] = 0;
                }
            }
        }
        MapMark &m = out->map_mark[out->map_marks++];
        m.x = int16_t(x), m.y = int16_t(y), m.icon = icon, m.tone = tone;
        snprintf(m.name, sizeof(m.name), "%s", name ? name : "");
        if (m.name[0]) {  // (its tag: to the right, or the left near the edge; dropped if it meets another's)
            const int w = int(strlen(m.name)) * 7 + 16, lx = x + 20 + w > 476 ? x - 20 - w : x + 18;
            for (int i = 0; i + 1 < out->map_marks; ++i) {
                const MapMark &o = out->map_mark[i];
                const int ow = o.name[0] ? int(strlen(o.name)) * 7 + 16 : 0, olx = o.x + 20 + ow > 476 ? o.x - 20 - ow : o.x + 18;
                const bool tags = ow && abs(o.y - y) < 20 && lx < olx + ow && olx < lx + w, badge = abs(o.y - y) < 24 && lx < o.x + 16 && o.x - 16 < lx + w;
                if (tags || badge) {
                    m.name[0] = 0;
                    break;
                }
            }
        }
    };
    const bool near = map_zoom_ >= 2.5f;
    if (pin_on_) {
        add(pin_, ICON_PIN, 3, "Pin");
    }
    if (job_.kind != J_NONE) {
        char jn[24];
        snprintf(jn, sizeof(jn), "Job · %d m", int(flat_dist(job_spot(), truck_.p)));
        add(job_spot(), job_.kind == J_RECOVER ? ICON_HOOK : job_.kind == J_SCOUT ? ICON_PIN : ICON_CRATE, 2, jn);
    }
    const int today = daily_done_ != daily_key() ? daily_trail() : -1;  // (the trail of the day, not yet run: marked as a job is)
    if (today >= 0) {
        add(world_.challenge(today).flag[0], ICON_FLAG, 2, ch_found_ >> today & 1 ? "Trail of the day" : "Find: trail of the day");
    }
    for (int pass = 0; pass < 2; ++pass) {  // (camps first: they matter most when the marks run out)
        for (int s = 0; s < world_.site_count(); ++s) {
            const Site &site = world_.site(s);
            const bool camp = base_of(s), known = found_ >> s & 1, base = is_base(s);
            if ((pass == 0) != camp || (!known && !explored(site.p.x, site.p.z) && !base) || (site.kind == WRECK && (salvaged_ >> s & 1))) {
                continue;
            }
            static const uint8_t KIND_ICON[NKINDS] = {ICON_TENT, ICON_PIN, ICON_LAMP, ICON_HOUSE, ICON_TRUCK, ICON_ARCH, ICON_WATER, ICON_TREE, ICON_WATER, ICON_CAMERA};
            // (a camp: brass; a cabin opened again, a base too: moss; others by whether found)
            const uint8_t tone = site.kind == CAMP ? 5 : base ? 6 : known ? 0 : 4;
            add(site.p, known || camp || base ? KIND_ICON[site.kind % NKINDS] : ICON_PIN, tone, camp || (near && known) ? site_name(site.name) : "");
        }
    }
    for (int i = 0; i < world_.landform_count(); ++i) {
        if (world_.landform(i).region < world_.open_regions) {
            add(world_.summit(i), ICON_PEAK, summits_ >> i & 1 ? 1 : 0, near ? world_.summit_name(i) : "");
        }
    }
    for (int c = 0; c < world_.challenge_count(); ++c) {
        if ((ch_found_ >> c & 1) && c != today) {
            add(world_.challenge(c).flag[0], ICON_FLAG, ch_done_ >> c & 1 ? 1 : 7, near ? trail_name(c) : "");
        }
    }
}

// The breaks seen (on the map, the minimap): a ravine a dark gash, a wall a pale line, each where it is deep or
// high (a notch, its ends, where a trail crosses: a gap in it), every 4 m.
template <class ToPx>
void Ridgeback::draw_breaks(uint16_t *fb, ToPx to_px, bool mini) const
{
    for (int bi = 0; bi < world_.break_count(); ++bi) {
        const Break &b = world_.brk(bi);
        if (b.region >= world_.open_regions || (mini && (truck_.p.x < b.x0 - 300 || truck_.p.x > b.x1 + 300 || truck_.p.z < b.z0 - 300 || truck_.p.z > b.z1 + 300))) {
            continue;
        }
        const uint16_t edge = b.kind ? rgb(70, 64, 58) : rgb(150, 120, 90), core = b.kind ? rgb(196, 186, 172) : rgb(26, 18, 14);
        float px0 = 0, py0 = 0;
        bool have = false;
        int k = 0;
        for (int q = 0; q < 192 && float(q) * 4 <= b.len; ++q) {
            const float s = float(q) * 4;
            while (k + 2 < b.n && b.s[k + 1] < s) {
                ++k;
            }
            const float u = (s - b.s[k]) / std::max(1.f, b.s[k + 1] - b.s[k]);
            const float x = b.p[k].x + (b.p[k + 1].x - b.p[k].x) * u, z = b.p[k].z + (b.p[k + 1].z - b.p[k].z) * u;
            float sx, sy;
            const bool show = (b.shown[q >> 5] >> (q & 31) & 1) && (!mini || sq(x - truck_.p.x) + sq(z - truck_.p.z) < 150 * 150) && explored(x, z) &&
                              to_px(x, z, &sx, &sy);
            if (show && have) {
                line(fb, px0, py0 + 1, sx, sy + 1, edge);
                line(fb, px0, py0, sx, sy, core);
                if (!mini) {
                    line(fb, px0 + 1, py0, sx + 1, sy, core);
                }
            }
            have = show, px0 = sx, py0 = sy;
        }
    }
}

void Ridgeback::draw_map(uint16_t *fb) const
{
    auto to_px = [&](float x, float z, float * sx, float * sy) {
        map_to_px(x, z, sx, sy);
    };
    for (int i = 0; i < W * H; ++i) {
        fb[i] = rgb(8, 10, 14);
    }
    for (int cz = 0; cz < EXZ; ++cz) {  // the land (open_map() made it), dim where not yet seen, dimmer past a closed pass
        const int dim = region_at((float(cz) + 0.5f) * EXC) < world_.open_regions ? 10 : 5;
        for (int cx = 0; cx < EXX; ++cx) {
            float x0, y0, x1, y1;
            to_px(float(cx) * EXC - HALF_W, float(cz) * EXC, &x0, &y0);
            to_px(float(cx + 1) * EXC - HALF_W, float(cz + 1) * EXC, &x1, &y1);
            const int b = cz * EXX + cx;
            const uint16_t col = explored_[b >> 3] >> (b & 7) & 1 ? relief_[b] : scale565(relief_[b], dim);
            for (int y = int(y1); y < int(y0); ++y) {
                for (int x = int(x0); x < int(x1); ++x) {
                    px(fb, x, y, col);
                }
            }
        }
    }
    draw_breaks(fb, [&](float x, float z, float * sx, float * sy) {
        map_to_px(x, z, sx, sy);
        return true;
    }, false);
    const V3 *pts = world_.trail_points();
    for (int i = 0; i < world_.trail_count(); ++i) {
        const int j = world_.trail_next(i);
        if (j < 0 || !explored(pts[i].x, pts[i].z)) {
            continue;
        }
        float ax, ay, bx, by;
        to_px(pts[i].x, pts[i].z, &ax, &ay);
        to_px(pts[j].x, pts[j].z, &bx, &by);
        line(fb, ax, ay + 1, bx, by + 1, rgb(58, 42, 28));  // (two pixels wide, bright, on a dark edge: the way to go reads)
        line(fb, ax, ay, bx, by, rgb(255, 226, 160));
        line(fb, ax + 1, ay, bx + 1, by, rgb(255, 226, 160));
    }
    for (int k = 0; k < NREGIONS - 1; ++k) {  // the ridges, and their passes
        float ax, ay, bx, by;
        to_px(-HALF_W, BAND * float(k + 1), &ax, &ay);
        to_px(HALF_W, BAND * float(k + 1), &bx, &by);
        line(fb, ax, ay, bx, by, rgb(70, 64, 60));
        const V3 g = world_.gate(k);
        float gx, gy;
        to_px(g.x, g.z, &gx, &gy);
        const uint16_t gc = k + 1 < world_.open_regions ? rgb(120, 220, 120) : rgb(230, 80, 60);
        for (int e = -2; e <= 2; ++e) {
            px(fb, int(gx) + e, int(gy), gc);
        }
    }
    // (the places, summits, trailheads, the job and the pin: the app's sharp marks over the map, Hud::map_mark)
    float tx, ty;
    to_px(truck_.p.x, truck_.p.z, &tx, &ty);
    const float th = atan2f(truck_.bz.x, truck_.bz.z), c = cosf(th), s = sinf(th);
    P2 tri[3] = {{0, -5}, {3.5f, 4}, {-3.5f, 4}};
    for (P2 &p : tri) {
        const float x = p.x * c - p.y * s, y = p.x * s + p.y * c;
        p = {tx + x, ty + y};
    }
    fill_poly(fb, tri, 3, rgb(255, 255, 255));
}

}  // namespace rb
}  // namespace games
