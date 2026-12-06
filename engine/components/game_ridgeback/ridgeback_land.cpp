// SPDX-License-Identifier: Apache-2.0
// Ridgeback's land, its shape: the height of the ground anywhere (World::height_fn) and what it is made of: the
// region's hills, the big landforms, the knolls, the trails' benches, the rivers' valleys, the breaks and the ledges.
// Making a land asks it some 140,000 times (the truck's ground asks it as it drives), so what it costs a call is what a
// new land costs: on the board, about 15 microseconds a call, two seconds a land.
#include <string.h>

#include <algorithm>

#include "ridgeback.h"
#include "ridgeback_land.h"

namespace games {
namespace rb {
using land::hills;
using land::nearest_on;
using land::vnoise;

namespace {
float sq(float x)
{
    return x * x;
}

// sin(x) for the rivers' curves (|x| up to a few hundred): x less the nearest multiple of pi/2 (pi/2 in three parts,
// Cody and Waite's way, each product exact), then Cephes' polynomials for sin and cos over +-pi/4; within 1e-7 of the
// true sine (the library's: 3e-8). The board's sinf reduces every angle past pi/4 with 64-bit integer sums done in
// software, some 3000 cycles a call, and the rivers' curves are asked for at every height.
float sin_q(float x)
{
    const float t = x * 0.636619772f;
    const int q = int(t + (t >= 0 ? 0.5f : -0.5f));
    const float n = float(q);
    const float r = ((x - n * 1.5703125f) - n * 4.837512969970703125e-4f) - n * 7.549789948768648e-8f, z = r * r;
    float y;
    if (q & 1) {
        y = ((2.443315711809948e-5f * z - 1.388731625493765e-3f) * z + 4.166664568298827e-2f) * z * z - 0.5f * z + 1.0f;
    } else {
        y = ((-1.9515295891e-4f * z + 8.3321608736e-3f) * z - 1.6666654611e-1f) * z * r + r;
    }
    return (q & 2) ? -y : y;
}
}  // namespace

// ---- the noise under it all ----------------------------------------------------------------------
namespace land {
float vnoise(float x, float z, uint32_t seed)
{
    const float x0 = floorf(x), z0 = floorf(z);
    const int ix = int(x0), iz = int(z0);
    float fx = x - x0, fz = z - z0;
    fx = fx * fx * (3 - 2 * fx);
    fz = fz * fz * (3 - 2 * fz);
    const float a = hash2(ix, iz, seed), b = hash2(ix + 1, iz, seed), c = hash2(ix, iz + 1, seed), d = hash2(ix + 1, iz + 1, seed);
    return mixf(mixf(a, b, fx), mixf(c, d, fx), fz);
}

float hills_for(int b, float x, float z, bool fine, uint32_t salt)
{
    switch (b) {
    case AUTUMN:
        return 8 * vnoise(x / 40, z / 40, 21 + salt) + 3 * vnoise(x / 14, z / 14, 22 + salt) + (fine ? 0.5f * vnoise(x / 4.2f, z / 4.2f, 23 + salt) : 0);
    case DESERT:
        return 5 * vnoise(x / 48, z / 48, 31 + salt) + 1.6f * vnoise(x / 16, z / 16, 32 + salt) + (fine ? 0.35f * vnoise(x / 4.2f, z / 4.2f, 33 + salt) : 0);
    case SNOW: {
        const float ridge = 1 - fabsf(2 * vnoise(x / 30, z / 30, 43 + salt) - 1);
        return 11 * vnoise(x / 34, z / 34, 41 + salt) + 4 * ridge + 3 * vnoise(x / 11, z / 11, 42 + salt) + (fine ? 0.6f * vnoise(x / 4.2f, z / 4.2f, 44 + salt) : 0);
    }
    default:
        return 10 * vnoise(x / 36, z / 36, 11 + salt) + 3.6f * vnoise(x / 12, z / 12, 12 + salt) + (fine ? 0.6f * vnoise(x / 4.2f, z / 4.2f, 13 + salt) : 0);
    }
}

float hills(float x, float z, bool fine, uint32_t salt)
{
    const Blend B = blend_at(z);
    const float a = hills_for(B.a, x, z, fine, salt);
    return B.k <= 0 ? a : mixf(a, hills_for(B.b, x, z, fine, salt), B.k);
}
}  // namespace land

int region_at(float z)
{
    return std::clamp(int(floorf(z / BAND)), 0, NREGIONS - 1);
}

Blend blend_at(float z)
{
    constexpr float W2 = 16;  // blend over the ridge between regions
    const int r = region_at(z);
    const float local = z - float(r) * BAND;
    if (local > BAND - W2 && r < NREGIONS - 1) {
        return {r, r + 1, smoothstep(0, 1, (local - (BAND - W2)) / (2 * W2))};
    }
    if (local < W2 && r > 0) {
        return {r - 1, r, smoothstep(0, 1, 0.5f + local / (2 * W2))};
    }
    return {r, r, 0};
}

float World::river_z(int r, float x) const
{
    return float(r) * BAND + 200 + 40 * sin_q(x * 0.011f + float(r) * 1.7f + float(seed_ % 7)) + 15 * sin_q(x * 0.031f + float(r));
}

// ---- ledges and breaks ---------------------------------------------------------------------------
bool Ledge::nearest(float x, float z, float *along, float *across, float *level) const
{
    if (x < x0 || x > x1 || z < z0 || z > z1) {
        return false;
    }
    float best = 1e30f;
    for (int i = 0; i + 1 < n; ++i) {
        const V3 a = p[i], b = p[i + 1];
        const float dx = b.x - a.x, dz = b.z - a.z, l = sqrtf(dx * dx + dz * dz);
        const float t = clampf(((x - a.x) * dx + (z - a.z) * dz) / (l * l), i == 0 ? -1e9f : 0.f, i + 2 == n ? 1e9f : 1.f);
        const float qx = a.x + dx * t, qz = a.z + dz * t, d2 = sq(x - qx) + sq(z - qz);
        if (d2 < best) {
            best = d2;
            const float sg = -dz * up[i].x + dx * up[i].z > 0 ? 1.f : -1.f;
            *along = s[i] + t * l;
            *across = ((x - qx) * -dz + (z - qz) * dx) / l * sg;
            *level = a.y + (b.y - a.y) * clampf(t, 0, 1);
        }
    }
    return true;
}

// The shelf level across (at its line's level), a wall above it rising 2.8 m a metre until it meets the flank, the
// flank below it as it falls (a hollow filled at most 1.3 m a metre down), all eased back into the flank over the
// run-outs past its ends.
float World::ledge_h(float x, float z, float h) const
{
    constexpr float WALL = 2.8f, FILL = 1.3f, REACH = 16;
    for (int i = 0; i < n_ledges_; ++i) {
        const Ledge &L = ledges_[i];
        float s, d, y;
        if (!L.nearest(x, z, &s, &d, &y) || s <= -Ledge::RUN || s >= L.len + Ledge::RUN || fabsf(d) >= Ledge::HALF + REACH) {
            continue;
        }
        const float e = fabsf(d) - Ledge::HALF;
        const float cut = e <= 0 ? y : y + clampf(h - y, -e * FILL, e * WALL);
        const float k = smoothstep(-Ledge::RUN, 0, s) * (1 - smoothstep(L.len, L.len + Ledge::RUN, s));
        return h + (cut - h) * k;
    }
    return h;
}

namespace land {
// The nearest point of a break's line within reach (m; past it: 1e18): the distance squared, and how far along it.
float nearest_on(const Break &b, float x, float z, float *along, float reach)
{
    float best = 1e18f;
    *along = 0;
    for (int k = 0; k + 1 < b.n; ++k) {
        const float ax = b.p[k].x, az = b.p[k].z, bx = b.p[k + 1].x, bz = b.p[k + 1].z;
        if (x < std::min(ax, bx) - reach || x > std::max(ax, bx) + reach || z < std::min(az, bz) - reach || z > std::max(az, bz) + reach) {
            continue;  // (a piece of it too far off: a box's test, not the sums)
        }
        const float dx = bx - ax, dz = bz - az;
        const float t = clampf(((x - ax) * dx + (z - az) * dz) / (dx * dx + dz * dz + 1e-6f), 0, 1);
        const float d2 = (x - ax - dx * t) * (x - ax - dx * t) + (z - az - dz * t) * (z - az - dz * t);
        if (d2 < best) {
            best = d2, *along = b.s[k] + t * (b.s[k + 1] - b.s[k]);
        }
    }
    return best;
}
}  // namespace land

float World::break_ease(const Break &b, float along, float x, float z) const
{
    float k = smoothstep(0, 30, along) * smoothstep(b.len, b.len - 30, along);  // (its ends run out: a ravine's floor up to the land)
    for (int i = 0; i < b.n_notch; ++i) {
        k *= 1 - 0.88f * smoothstep(14, 5, fabsf(along - b.notch[i]));
    }
    return k * smoothstep(30, 46, fabsf(z - river_z(b.region, x)));  // (a river's valley keeps its banks)
}

float World::break_h(float x, float z, float td, float *floor, int *which) const
{
    if (floor) {
        *floor = 0;
    }
    if (which) {
        *which = -1;
    }
    // (a trail keeps its bed: a fill across a ravine, a cut through a wall; td < 0: its distance worked out only if in one's reach)
    float road = td >= 0 ? smoothstep(4.5f, 12.f, td) : -1;
    if (road == 0 || n_breaks_ == 0) {
        return 0;
    }
    float add = 0, most = 0;
    for (int i = 0; i < n_breaks_; ++i) {
        const Break &b = breaks_[i];
        if (x < b.x0 || x > b.x1 || z < b.z0 || z > b.z1) {
            continue;
        }
        float along;
        const float d2 = nearest_on(b, x, z, &along, b.half * 1.18f);
        if (d2 > 1e17f) {
            continue;
        }
        const float w = b.half * (0.82f + 0.36f * vnoise(along / 23, float(i) * 7.3f, 91 + salt_));  // (its width wanders)
        if (d2 >= w * w) {
            continue;
        }
        if (road < 0 && (road = smoothstep(4.5f, 12.f, trail_distance(x, z))) <= 0) {
            break;
        }
        const float k = break_ease(b, along, x, z) * road;
        if (k <= 0) {
            continue;
        }
        // a wall: a rough crest, its flanks ~2.6 m of run; a ravine: a stony floor, its walls ~58% of its half width
        const float top = b.kind ? std::max(1.2f, w - 2.6f) : 0.42f * w, prof = smoothstep(w, top, sqrtf(d2));
        if (b.kind) {
            add += k * prof * (b.depth + 0.7f * vnoise(x / 3.1f, z / 3.1f, 92 + salt_));
        } else {
            add -= k * prof * (b.depth - 0.35f * vnoise(x / 2.7f, z / 2.7f, 93 + salt_));
        }
        if (k * prof > most || (which && *which < 0)) {
            most = std::max(most, k * prof);
            if (which) {
                *which = i;
            }
        }
    }
    if (floor) {
        *floor = most;
    }
    return add;
}

// ---- the land's height ---------------------------------------------------------------------------
float World::landform_h(float x, float z) const
{
    if (lf_bands_n_ != n_landforms_) {  // (a landform added since: each band's again, a metre to spare either side)
        memset(lf_bands_, 0, sizeof(lf_bands_));
        for (int i = 0; i < n_landforms_; ++i) {
            const Landform &f = landforms_[i];
            const float reach = landform_reach(f) + 1;
            const int b0 = std::clamp(int(floorf((f.z - reach) / LF_BAND)), 0, LF_BANDS - 1), b1 = std::clamp(int(floorf((f.z + reach) / LF_BAND)), 0, LF_BANDS - 1);
            for (int b = b0; b <= b1; ++b) {
                lf_bands_[b] |= uint16_t(1u << i);
            }
        }
        lf_bands_n_ = n_landforms_;
    }
    float add = 0;
    // (only those reaching this band, in the same order: the same sum as going through them all)
    for (uint32_t m = lf_bands_[std::clamp(int(floorf(z / LF_BAND)), 0, LF_BANDS - 1)]; m; m &= m - 1) {
        const Landform &f = landforms_[__builtin_ctz(m)];
        const float dx = x - f.x, dz = z - f.z, far = landform_reach(f);
        if (dx * dx + dz * dz > far * far) {
            continue;
        }
        const float u = dx * f.ca + dz * f.sa, v = -dx * f.sa + dz * f.ca;  // along and across
        if (f.kind == 0) {  // a smooth ridge or hill
            const float q = (u / f.len) * (u / f.len) + (v / f.r) * (v / f.r);
            add += f.h * expf(-1.6f * q);
        } else if (f.kind == 1) {  // a mesa: a flat top, steep sides, and a ramp up its +u end
            const float q = sqrtf((u / f.len) * (u / f.len) + (v / f.r) * (v / f.r));
            float m = smoothstep(1.f, 0.82f, q);
            const float wide = f.r * 0.5f;
            if (u > 0 && fabsf(v) < wide + 22) {
                const float L = std::max(2.6f * f.len, 5.2f * f.h);  // long enough for ~24 degrees at its steepest
                m = std::max(m, smoothstep(L, 0.36f * L, u) * smoothstep(wide + 22, wide, fabsf(v)));
            }
            add += f.h * m + (m > 0.98f ? 0.6f * vnoise(x / 9, z / 9, 37 + salt_) : 0);
            if (f.landmark) {  // (a butte at the back of the top: its outline known from across the desert)
                const float su = u + 0.55f * f.len, d2 = su * su + v * v;
                if (d2 < 17 * 17) {
                    add += 0.5f * f.h * smoothstep(17, 8.5f, sqrtf(d2));
                }
            }
        } else {  // a peak: a broad bell, a rounded top
            const float q2 = (u * u + v * v) / (f.r * f.r);
            if (q2 < 1) {
                const float t = 1 - q2;
                add += f.h * t * t + 2.f * t * vnoise(x / 14, z / 14, 47 + salt_);
            }
        }
    }
    return add;
}

float World::trail_distance(float x, float z, V3 *way, float *off, int *seg) const
{
    const int bx = int((x + HALF_W) / BUCKET), bz = int(z / BUCKET);
    if (bx < 0 || bx >= BX || bz < 0 || bz >= BZ) {
        return 1e9f;
    }
    float best = 1e9f;
    int bi = -1;
    const int b = bz * BX + bx;
    for (int k = bucket_first_[b]; k < bucket_first_[b + 1]; ++k) {
        const int i = bucket_items_[k], j = trail_link_[i];
        if (j < 0) {
            continue;
        }
        const float ax = trail_[i].x, az = trail_[i].z, dx = trail_[j].x - ax, dz = trail_[j].z - az;
        const float t = clampf(((x - ax) * dx + (z - az) * dz) / (dx * dx + dz * dz + 1e-6f), 0, 1);
        const float d = sq(x - ax - dx * t) + sq(z - az - dz * t);
        if (d < best) {
            best = d, bi = i;
        }
    }
    if (seg) {
        *seg = bi;
    }
    if (bi >= 0 && (way || off)) {
        const V3 a = trail_[bi], d = norm(V3{trail_[trail_link_[bi]].x - a.x, 0, trail_[trail_link_[bi]].z - a.z});
        if (way) {
            *way = d;
        }
        if (off) {
            *off = (x - a.x) * d.z - (z - a.z) * d.x;  // + to the right of the way
        }
    }
    return sqrtf(best);
}

// A lookout's knoll: 8 m up (an overlook's 14 m), flat on top for 16 m round the place, a gentle climb (~13 degrees)
// out to 6 m of run a metre; eased down by a river, which keeps its banks.
float World::knoll_h(float x, float z) const
{
    const int reg = region_at(z);
    float h = 0;
    for (int k = 0; k < n_knolls_[reg]; ++k) {
        const float dx = x - knoll_x_[reg][k], dz = z - knoll_z_[reg][k], d2 = dx * dx + dz * dz, kh = knoll_h_[reg][k], r = 16 + 5.5f * kh;
        if (d2 < r * r) {
            h = std::max(h, kh * smoothstep(r, 16, sqrtf(d2)));
        }
    }
    return h > 0 ? h * smoothstep(12, 34, fabsf(z - river_z(reg, x))) : 0;
}

float World::height_fn(float x, float z) const
{
    const float big = landform_h(x, z) + knoll_h(x, z);
    const float calm = 1 - 0.8f * smoothstep(2, 12, big);  // (on a big one the small hills ease off: a climb, not a scramble)
    float h = hills(x, z, true, salt_) * calm + big;
    V3 way{0, 0, 1};
    float off = 0;
    int seg = -1;
    const float d = trail_distance(x, z, &way, &off, &seg);
    const float bench = 1 - smoothstep(2.4f, 8.5f, d);
    if (bench > 0) {  // a trail: its roughness eased, level across (its bed at its middle's height: a cut into a slope)
        // (its bed smoothed along its way, ±8 m: a short steep pitch eased into the ground either side, a long climb kept;
        // not a summit's track, graded already, whose hairpins the smoothing would reach past)
        const float cx = x - way.z * off, cz = z + way.x * off;
        const bool graded = seg >= 0 && trail_graded_[seg];
        float bed = 0;
        for (int k = graded ? 0 : -2; k <= (graded ? 0 : 2); ++k) {
            const float mx = cx + way.x * float(k) * 4, mz = cz + way.z * float(k) * 4, mbig = landform_h(mx, mz) + knoll_h(mx, mz);
            bed += (hills(mx, mz, false, salt_) * (1 - 0.8f * smoothstep(2, 12, mbig)) + mbig) * (graded ? 1.f : k == 0 ? 0.28f : (k == 1 || k == -1) ? 0.22f : 0.14f);
        }
        h = mixf(h, bed + 0.3f * vnoise(x / 4.2f, z / 4.2f, 13 + salt_), bench * 0.85f);
    }
    const Blend B = blend_at(z);
    const float desert = (B.a == DESERT ? 1 - B.k : 0) + (B.b == DESERT ? B.k : 0);
    if (desert > 0) {  // flat-topped mesas, away from trails
        h += desert * 7.5f * smoothstep(0.55f, 0.6f, vnoise(x / 52, z / 52, 35 + salt_)) * smoothstep(16, 30, d) * (1 - smoothstep(0.5f, 3, big));  // (not on a big one)
    }
    const int reg = region_at(z);
    // the river's valley: a ford where a trail crosses, deeper away from them
    const float zr = river_z(reg, x), across = (z - zr) / (7.5f + 6 * bench);  // (a trail's ford: the banks eased)
    if (fabsf(across) < 3.5f) {
        h -= (2.8f + 0.8f * smoothstep(8, 24, d)) * expf(-across * across);
    }
    if (n_breaks_ > 0) {  // ravines and rock walls across the open country
        h += break_h(x, z, d);
    }
    if (n_ledges_ > 0) {  // a shelf along a flank
        h = ledge_h(x, z, h);
    }
    if (n_streams_ > 0) {  // a falls' pool
        h = pool_h(x, z, h);
    }
    // the ridges between regions, crossed at a gate; mountains at the sides and ends
    for (int k = 0; k < NREGIONS - 1; ++k) {
        const float zb = BAND * float(k + 1), dzb = (z - zb) / 16;
        if (fabsf(dzb) < 3) {
            h += 15 * expf(-dzb * dzb) * smoothstep(7, 24, fabsf(x - gate_x_[k]));
        }
    }
    const float side = fabsf(x) - (HALF_W - 50);
    if (side > 0) {
        h += side * side * 0.04f;
    }
    if (z < 18) {
        h += sq(18 - z) * 0.06f;
    } else if (z > WORLD_Z - 18) {
        h += sq(z - (WORLD_Z - 18)) * 0.06f;
    }
    return h;
}

}  // namespace rb
}  // namespace games
