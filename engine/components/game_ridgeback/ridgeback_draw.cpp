// SPDX-License-Identifier: Apache-2.0
// Drawing Ridgeback's world far to near (games_terrain.h's Scene): the sky,
// the land in cells (full detail near, 4 m cells further out), water and
// ice, ruts, tracks, mud and ripples, tufts and flowers, rocks, trees, the
// places to find and the camps, the gates between regions, a beam over where
// a job leads, effects and weather, and the truck among them.
#include <string.h>

#include <algorithm>

#include "ridgeback.h"

namespace games {
namespace rb {

namespace {
enum { K_CELL, K_BIG, K_ROCK, K_TREE, K_SITE, K_GATE, K_BEACON, K_FX, K_MOTE, K_TRUCK, K_FAN, K_FLAG, K_METEOR, K_CRATE, K_STRANDED, K_SUMMIT, K_ANIMAL, K_POST, K_TOW, K_BRIDGE, K_GHOST, K_FALLEN };
int stat_slot(int kind)  // DrawStats::us: fans count as big cells, flags, meteorites and crates as sites
{
    return kind == K_FAN ? K_BIG : kind >= K_FLAG ? K_SITE : kind;
}

constexpr uint32_t WOOD = 0x8A6A48, WOOD_DARK = 0x5E4632, ROOF_RED = 0x8A3A2A, STONE_GREY = 0x8D8A80, RUST = 0x8A4A2A, RUST_DARK = 0x5E3220,
                   ORANGE = 0xFF6A2B, CREAM = 0xF2EEE4;
float vn(float x, float z, uint32_t seed)  // value noise for the ridge lines
{
    const float x0 = floorf(x), z0 = floorf(z);
    const int ix = int(x0), iz = int(z0);
    float fx = x - x0, fz = z - z0;
    fx = fx * fx * (3 - 2 * fx);
    fz = fz * fz * (3 - 2 * fz);
    return mixf(mixf(hash2(ix, iz, seed), hash2(ix + 1, iz, seed), fx), mixf(hash2(ix, iz + 1, seed), hash2(ix + 1, iz + 1, seed), fx), fz);
}
float ridge_n(float a, uint32_t seed)
{
    return 1 - fabsf(2 * vn(a, 0.5f, seed) - 1);
}
// How high a region's ridge line stands at an azimuth: layer 0 far, 1 near.
float profile_of(int r, float az, int layer)
{
    const float a = az + 10;
    switch (r) {
    case AUTUMN:
        return layer == 0 ? 0.045f + 0.045f * vn(a * 3.0f, 0.5f, 191) + 0.012f * vn(a * 12, 0.5f, 192)
               : 0.016f + 0.035f * vn(a * 4.6f, 0.5f, 193) + 0.01f * vn(a * 15, 0.5f, 194);
    case DESERT:
        return layer == 0 ? 0.025f + 0.075f * smoothstep(0.46f, 0.5f, vn(a * 2.4f, 0.5f, 291)) + 0.006f * vn(a * 30, 0.5f, 292)
               : 0.012f + 0.05f * smoothstep(0.52f, 0.56f, vn(a * 4.2f, 0.5f, 293)) + 0.004f * vn(a * 40, 0.5f, 294);
    case SNOW:
        return layer == 0 ? 0.07f + 0.12f * ridge_n(a * 2.8f, 391) + 0.03f * ridge_n(a * 9, 392)
               : 0.03f + 0.06f * ridge_n(a * 5.5f, 393) + 0.015f * ridge_n(a * 17, 394);
    default:
        return layer == 0 ? 0.055f + 0.06f * vn(a * 3.2f, 0.5f, 91) + 0.02f * vn(a * 11, 0.5f, 92)
               : 0.02f + 0.05f * vn(a * 5.1f, 0.5f, 93) + 0.012f * vn(a * 17, 0.5f, 94);
    }
}
Blend g_sky_blend{0, 0, 0};
float sky_profile(void *, float az, int layer)
{
    const Blend &B = g_sky_blend;
    const float a = profile_of(B.a, az, layer);
    return B.k <= 0 ? a : mixf(a, profile_of(B.b, az, layer), B.k);
}

void dot_px(uint16_t *fb, float x, float y, uint16_t c, int size)
{
    const int x0 = int(x), y0 = int(y);
    for (int dy = 0; dy < size; ++dy) {
        for (int dx = 0; dx < size; ++dx) {
            const int px = x0 + dx, py = y0 + dy;
            if (px >= 0 && py >= 0 && px < W && py < H) {
                fb[py * W + px] = c;
            }
        }
    }
}

// Props: lit, snowed on top in the snow, lamps on at dusk.
constexpr uint32_t PROP_LAMP = 0xFFE6A1;
class PropShader : public ModelShader {
public:
    const Light *L = nullptr;
    float snow = 0, dusk = 0;
    uint32_t paint = 0;  // over its own colours, paint_k of it (a cairn's moss, or red)
    float paint_k = 0;
    C3 shade(const ShadeIn &in, const Camera &cam) const override
    {
        if (in.color == PROP_LAMP) {
            return dusk > 0.3f ? C3{255, 236, 170} : L->lit(0xB8A878, in.n, in.c, cam.pos, 0.4f);
        }
        C3 c = L->lit(paint_k > 0 ? mixhex(in.color, paint, paint_k) : in.color, in.n, in.c, cam.pos, in.gloss, in.emissive);
        if (snow > 0 && in.up > 0.6f) {
            c = mixc(c, ramp3(L->intensity(in.n), 0xB9C6DE, 0xE6ECF6, 0xF6F9FF, 1.f), std::min(1.f, snow * 1.2f));
        }
        return c;
    }
};

uint32_t rock_color(void *ctx, V3 n, float *gloss)
{
    *gloss = 0.05f;
    const uint32_t base = *static_cast<const uint32_t *>(ctx);
    return n.y > 0.5f ? mixhex(base, 0xFFFFFF, 0.08f) : n.y < -0.2f ? mixhex(base, 0, 0.2f) : base;
}
// A rough stone: the hull of a jittered ring of points.
int stone(Model &m, V3 c, float rx, float ry, uint32_t seed, uint32_t col)
{
    static uint32_t colour;
    colour = col;
    V3 p[14];
    int n = 0;
    for (int k = 0; k < 6; ++k) {
        const float a = float(k) * TAU / 6 + hash2(int(seed), k, 1);
        const float j = 0.8f + 0.35f * hash2(int(seed), k, 2);
        p[n++] = c + V3{rx * j * cosf(a), (hash2(int(seed), k, 3) - 0.5f) * ry * 0.4f, rx * j * sinf(a)};
    }
    for (int k = 0; k < 4; ++k) {
        const float a = float(k) * TAU / 4 + 0.4f + hash2(int(seed), k, 4);
        p[n++] = c + V3{rx * 0.55f * cosf(a), ry * (0.8f + 0.2f * hash2(int(seed), k, 5)), rx * 0.55f * sinf(a)};
    }
    p[n++] = c + V3{0, -ry * 0.6f, 0};
    return m.hull(p, n, rock_color, &colour);
}
uint32_t roof_of(void *ctx, V3 n, float *gloss)
{
    *gloss = 0.1f;
    const uint32_t *c = static_cast<const uint32_t *>(ctx);
    return n.y > 0.2f ? c[0] : c[1];
}
// A house: walls, a pitched roof (ridge along z), a door and windows on the
// +z end and the sides.
void house(Model &m, float w, float h, float d, uint32_t wall, uint32_t roof, bool lamp)
{
    const int b = m.box({-w / 2, 0, -d / 2}, {w / 2, h, d / 2}, wall, 0.05f);
    static uint32_t rc[2];
    rc[0] = roof, rc[1] = wall;
    const float o = 0.3f;
    const V3 pts[6] = {{-w / 2 - o, h - 0.05f, -d / 2 - o}, {w / 2 + o, h - 0.05f, -d / 2 - o}, {0, h + w * 0.42f, -d / 2 - o},
        {-w / 2 - o, h - 0.05f, d / 2 + o},  {w / 2 + o, h - 0.05f, d / 2 + o},  {0, h + w * 0.42f, d / 2 + o}
    };
    m.hull(pts, 6, roof_of, rc);
    V3 q[4];
    const int front = m.face(b, 5);
    q[0] = {-0.4f, 0, d / 2}, q[1] = {0.4f, 0, d / 2}, q[2] = {0.4f, 1.9f, d / 2}, q[3] = {-0.4f, 1.9f, d / 2};
    m.decal(front, q, 4, 0x2A2420);
    for (int s = -1; s <= 1; s += 2) {
        const float x = float(s) * w * 0.3f;
        q[0] = {x - 0.3f, 1.1f, d / 2}, q[1] = {x + 0.3f, 1.1f, d / 2}, q[2] = {x + 0.3f, 1.7f, d / 2}, q[3] = {x - 0.3f, 1.7f, d / 2};
        m.decal(front, q, 4, 0x3A4A58, 0.8f);
        const int side = m.face(b, s < 0 ? 0 : 1);
        const float sx = float(s) * w / 2;
        q[0] = {sx, 1.1f, -0.4f}, q[1] = {sx, 1.1f, 0.4f}, q[2] = {sx, 1.7f, 0.4f}, q[3] = {sx, 1.7f, -0.4f};
        m.decal(side, q, 4, 0x3A4A58, 0.8f);
    }
    if (lamp) {
        q[0] = {-0.12f, 2.1f, d / 2}, q[1] = {0.12f, 2.1f, d / 2}, q[2] = {0.12f, 2.3f, d / 2}, q[3] = {-0.12f, 2.3f, d / 2};
        m.decal(front, q, 4, PROP_LAMP, 0.5f);
    }
}
void post(Model &m, V3 base, float r, float h, uint32_t col)
{
    m.box(base - V3{r, 0, r}, base + V3{r, h, r}, col, 0.1f);
}
// An arch: two legs of rock and a span, in the rock's colour
void arch(Model &m, uint32_t rock)
{
    for (int s = -1; s <= 1; s += 2) {
        V3 p[8];
        for (int k = 0; k < 8; ++k) {
            const float a = float(k & 3) * TAU / 4 + 0.3f, y = (k < 4) ? 0 : 5.5f, r = k < 4 ? 1.5f : 1.1f;
            p[k] = {float(s) * 3.2f + r * cosf(a), y, r * sinf(a)};
        }
        m.hull(p, 8, rock_color, &rock);
    }
    V3 p[8];
    for (int k = 0; k < 8; ++k) {
        const float x = (k & 1) ? 4.4f : -4.4f, y = (k & 2) ? 7.6f : 5.4f, z = (k & 4) ? 1.0f : -1.0f;
        p[k] = {x * ((k & 2) ? 0.9f : 1.f), y + ((k & 1) ? 0.2f : 0), z};
    }
    m.hull(p, 8, rock_color, &rock);
}

void build_prop(Model &m, int kind)
{
    m.clear();
    switch (kind) {
    case CAMP: {  // a workshop, a fuel pump, a flag, a fire ring
        house(m, 4.4f, 2.8f, 3.6f, 0x9A7A56, ROOF_RED, true);
        const int pump = m.box({2.9f, 0, 1.4f}, {3.4f, 1.3f, 1.8f}, 0xC8382C, 0.4f, 0xE8E2D6);
        V3 q[4] = {{2.95f, 0.75f, 1.8f}, {3.35f, 0.75f, 1.8f}, {3.35f, 1.15f, 1.8f}, {2.95f, 1.15f, 1.8f}};
        m.decal(m.face(pump, 5), q, 4, 0xF2EEE4, 0.6f);
        post(m, {-3.2f, 0, 2.2f}, 0.05f, 5.2f, 0xD8D4CC);
        m.box({-3.15f, 4.4f, 2.17f}, {-2.0f, 5.1f, 2.23f}, ORANGE, 0.2f);
        for (int k = 0; k < 7; ++k) {  // stones round the fire
            const float a = float(k) * TAU / 7;
            stone(m, {1.0f + 0.7f * cosf(a), 0.08f, 4.6f + 0.7f * sinf(a)}, 0.2f, 0.16f, uint32_t(k + 3), STONE_GREY);
        }
        m.box({0.85f, 0, 4.45f}, {1.15f, 0.3f, 4.75f}, 0x3A2A1C, 0.05f);
        break;
    }
    case CAIRN:
        for (int k = 0; k < 5; ++k) {
            const float s = 1 - 0.17f * float(k);
            stone(m, {0.1f * sinf(float(k) * 2.1f), 0.25f + 0.62f * float(k) * (1 - 0.06f * float(k)), 0.1f * cosf(float(k) * 1.3f)}, 0.75f * s, 0.34f * s,
                  uint32_t(17 + k), k & 1 ? 0x8F8C84 : 0x7F7D75);
        }
        break;
    case TOWER: {  // a fire lookout on four legs
        for (int k = 0; k < 4; ++k) {
            const float x = (k & 1) ? 1.3f : -1.3f, z = (k & 2) ? 1.3f : -1.3f;
            post(m, {x, 0, z}, 0.1f, 7.0f, WOOD_DARK);
        }
        m.box({-1.5f, 7.0f, -1.5f}, {1.5f, 7.2f, 1.5f}, WOOD, 0.05f);
        const int cab = m.box({-1.2f, 7.2f, -1.2f}, {1.2f, 9.0f, 1.2f}, 0xB8A888, 0.05f);
        for (int f : {
                    0, 1, 4, 5
                }) {
            const MFace &mf = m.faces[size_t(m.face(cab, f))];
            const V3 n = mf.n, u = fabsf(n.x) > 0.5f ? V3{0, 0, 1} : V3{1, 0, 0};
            const V3 c = V3{n.x * 1.2f, 8.3f, n.z * 1.2f};
            V3 q[4] = {c - u * 0.9f - V3{0, 0.45f, 0}, c + u * 0.9f - V3{0, 0.45f, 0}, c + u * 0.9f + V3{0, 0.45f, 0}, c - u * 0.9f + V3{0, 0.45f, 0}};
            m.decal(m.face(cab, f), q, 4, 0x2C3A48, 0.9f);
        }
        const V3 roof[5] = {{-1.5f, 9.0f, -1.5f}, {1.5f, 9.0f, -1.5f}, {1.5f, 9.0f, 1.5f}, {-1.5f, 9.0f, 1.5f}, {0, 10.0f, 0}};
        static uint32_t rc[2] = {0x4A4A48, 0x4A4A48};
        m.hull(roof, 5, roof_of, rc);
        break;
    }
    case CABIN:
        house(m, 4.0f, 2.4f, 3.4f, 0x7A5638, 0x4E5A3A, false);
        m.box({1.0f, 2.4f, -1.0f}, {1.5f, 4.0f, -0.5f}, 0x6E6A62, 0.05f);  // the chimney
        break;
    case WRECK: {  // an old truck left to rust, its paint faded, a wheel gone
        const uint32_t paint = 0x6E9A90;
        const int body = m.box({-0.95f, 0.25f, -2.4f}, {0.95f, 1.05f, 2.4f}, paint, 0.15f, 0x86AEA4);
        const V3 A[4] = {{-0.9f, 1.05f, -0.5f}, {0.9f, 1.05f, -0.5f}, {0.9f, 1.05f, 1.0f}, {-0.9f, 1.05f, 1.0f}};
        const V3 B[4] = {{-0.8f, 1.85f, -0.45f}, {0.8f, 1.85f, -0.45f}, {0.8f, 1.85f, 0.5f}, {-0.8f, 1.85f, 0.5f}};
        const int cab = m.loft(A, B, 4, paint, 0.15f, paint, 0x86AEA4);
        V3 q[6];
        q[0] = {-0.7f, 1.2f, 0.98f}, q[1] = {0.7f, 1.2f, 0.98f}, q[2] = {0.62f, 1.75f, 0.55f}, q[3] = {-0.62f, 1.75f, 0.55f};
        m.decal(m.face(cab, 4), q, 4, 0x1E2226, 0.3f);
        for (int s = 0; s < 2; ++s) {  // rust blooming through the sides
            const int f = m.face(body, s);
            const float x = s == 0 ? -0.95f : 0.95f;
            for (int k = 0; k < 3; ++k) {
                const float z = -1.8f + 1.5f * float(k) + 0.3f * float(s), y = 0.3f + 0.15f * float(k & 1);
                q[0] = {x, y, z}, q[1] = {x, y, z + 0.7f}, q[2] = {x, y + 0.38f, z + 0.55f}, q[3] = {x, y + 0.45f, z + 0.1f};
                m.decal(f, q, 4, k == 1 ? RUST_DARK : RUST, 0.1f);
            }
        }
        for (int s = -1; s <= 1; s += 2) {  // three tyres, flat; one hub on a stone
            m.box({float(s) * 1.0f - 0.14f, 0.0f, 1.2f}, {float(s) * 1.0f + 0.14f, 0.55f, 1.9f}, 0x2A2826, 0.05f);
            if (s > 0) {
                m.box({float(s) * 1.0f - 0.14f, 0.0f, -1.9f}, {float(s) * 1.0f + 0.14f, 0.55f, -1.2f}, 0x2A2826, 0.05f);
            }
        }
        stone(m, {-0.9f, 0.1f, -1.5f}, 0.35f, 0.3f, 5, 0x7A766C);
        break;
    }
    case ARCH:  // two stone legs and a span
        arch(m, 0xB4563A);
        break;
    case FALLS: {  // water pouring white over a rock lip into a pool (+z: toward the river), the lip's rock round it
        // the notch: its face the cascade's, its top the stream running out from under the rock behind to the lip
        const int back = m.box({-1.5f, 0, -4.6f}, {1.5f, 4.0f, -1.0f}, 0x6A665E, 0.1f);
        constexpr uint32_t GREY = 0x8A857B, MOSS = 0x6E7650;  // (moss on the rock's tops)
        for (int s = -1; s <= 1; s += 2) {  // its shoulders: high by the notch, falling away outward and back
            const float x = float(s);
            const V3 a[4] = {{x * 1.3f, 0, -0.2f}, {x * 4.7f, 0, -0.9f}, {x * 4.4f, 0, -4.6f}, {x * 1.3f, 0, -5.0f}};
            const V3 b[4] = {{x * 1.45f, 5.0f + 0.3f * x, -0.9f}, {x * 3.8f, 2.4f, -1.6f}, {x * 3.6f, 2.0f, -3.9f}, {x * 1.45f, 5.4f, -4.3f}};
            m.loft(a, b, 4, GREY, 0.12f, GREY, MOSS);
        }
        const V3 a[4] = {{-2.3f, 0, -3.9f}, {2.2f, 0, -3.9f}, {1.9f, 0, -5.6f}, {-2.0f, 0, -5.8f}};  // the rock behind, over the notch
        const V3 b[4] = {{-1.7f, 5.3f, -4.1f}, {1.6f, 4.8f, -4.0f}, {1.3f, 5.6f, -5.0f}, {-1.2f, 4.9f, -5.3f}};
        m.loft(a, b, 4, GREY, 0.12f, GREY, MOSS);
        V3 q[4];
        for (int k = 0; k < 5; ++k) {  // the cascade down the lip's face
            const float x = -1.3f + 0.52f * float(k);
            q[0] = {x, 0.1f, -1.0f}, q[1] = {x + 0.46f, 0.1f, -1.0f}, q[2] = {x + 0.46f, 3.95f, -1.0f}, q[3] = {x, 3.95f, -1.0f};
            m.decal(m.face(back, 5), q, 4, (k & 1) ? 0xEAF6FC : 0xC4E2F2, 0.9f, 0.5f);
        }
        q[0] = {-1.3f, 4.0f, -3.9f}, q[1] = {1.3f, 4.0f, -3.9f}, q[2] = {1.3f, 4.0f, -1.6f}, q[3] = {-1.3f, 4.0f, -1.6f};
        m.decal(m.face(back, 3), q, 4, 0x6AA8C8, 0.9f);  // the stream above it
        q[0] = {-1.3f, 4.0f, -1.6f}, q[1] = {1.3f, 4.0f, -1.6f}, q[2] = {1.3f, 4.0f, -1.0f}, q[3] = {-1.3f, 4.0f, -1.0f};
        m.decal(m.face(back, 3), q, 4, 0xDCEEF6, 0.9f, 0.4f);  // white where it tips over the lip
        break;
    }
    case GIANT:  // drawn as a tree (Scenery::draw_site), its roots here
        for (int k = 0; k < 5; ++k) {
            const float a = float(k) * TAU / 5 + 0.3f;
            stone(m, {1.6f * cosf(a), 0.1f, 1.6f * sinf(a)}, 0.7f, 0.35f, uint32_t(40 + k), 0x5E4632);
        }
        break;
    case SPRING:  // stones round a steaming pool (the pool and steam: the game)
        for (int k = 0; k < 9; ++k) {
            const float a = float(k) * TAU / 9;
            stone(m, {2.3f * cosf(a), 0.1f, 2.3f * sinf(a)}, 0.45f, 0.3f, uint32_t(60 + k), 0x6E6A62);
        }
        break;
    case OVERLOOK: {  // a low wall, a bench, a post with a sign
        for (int k = -2; k <= 2; ++k) {
            stone(m, {float(k) * 0.9f, 0.25f, 2.2f}, 0.5f, 0.35f, uint32_t(80 + k), 0x8A857A);
        }
        m.box({-1.0f, 0.42f, 0.6f}, {1.0f, 0.5f, 1.0f}, WOOD, 0.1f);
        post(m, {-0.85f, 0, 0.8f}, 0.06f, 0.42f, WOOD_DARK);
        post(m, {0.85f, 0, 0.8f}, 0.06f, 0.42f, WOOD_DARK);
        post(m, {2.0f, 0, 1.2f}, 0.06f, 1.6f, WOOD_DARK);
        const int sign = m.box({1.5f, 1.3f, 1.14f}, {2.5f, 1.8f, 1.2f}, 0x2E5A3A, 0.2f);
        V3 q[4] = {{1.6f, 1.4f, 1.2f}, {2.4f, 1.4f, 1.2f}, {2.4f, 1.7f, 1.2f}, {1.6f, 1.7f, 1.2f}};
        m.decal(m.face(sign, 5), q, 4, 0xE8E2D0);
        break;
    }
    default:
        break;
    }
}

void build_gate(Model &m, bool open)
{
    m.clear();
    for (int s = -1; s <= 1; s += 2) {  // stone pillars at each side of the road
        m.box({float(s) * 4.2f - 0.4f, 0, -0.4f}, {float(s) * 4.2f + 0.4f, 2.2f, 0.4f}, 0x8A857A, 0.05f, 0xA29E94);
    }
    if (open) {  // the bar raised, striped
        for (int k = 0; k < 6; ++k) {
            m.box({-3.95f, 2.2f + 0.7f * float(k), -0.08f}, {-3.79f, 2.9f + 0.7f * float(k), 0.08f}, (k & 1) ? ORANGE : CREAM, 0.3f);
        }
    } else {  // the bar down across the road, a sign hanging from it
        for (int k = 0; k < 8; ++k) {
            const float x0 = -3.8f + 0.95f * float(k);
            m.box({x0, 1.45f, -0.08f}, {x0 + 0.95f, 1.65f, 0.08f}, (k & 1) ? 0xD03528 : CREAM, 0.3f);
        }
        const int sign = m.box({-0.7f, 0.8f, -0.1f}, {0.7f, 1.4f, -0.04f}, 0xD03528, 0.2f);
        V3 q[4] = {{-0.55f, 1.0f, -0.1f}, {0.55f, 1.0f, -0.1f}, {0.55f, 1.2f, -0.1f}, {-0.55f, 1.2f, -0.1f}};
        m.decal(m.face(sign, 4), q, 4, 0xF4F0E8);
    }
}

// A model built once: its memory no more than it holds (a vector grown a piece at a time keeps up to as much again spare)
void fit(Model &m)
{
    m.verts.shrink_to_fit(), m.faces.shrink_to_fit(), m.decals.shrink_to_fit(), m.parts.shrink_to_fit();
}

// A cabin put back in use: fuel drums, and a pennant on a pole by its door (the open cabin's, and by a named cabin's own look)
struct KitBox {
    V3 lo, hi;
    uint32_t col;
    float gloss;
};
constexpr KitBox KIT[4] = {{{2.4f, 0, 0.6f}, {3.0f, 0.9f, 1.2f}, 0xB8402E, 0.3f}, {{2.5f, 0, 1.35f}, {3.1f, 0.9f, 1.95f}, 0x3C6E8C, 0.3f},
    {{-2.65f, 0, 1.55f}, {-2.55f, 3.4f, 1.65f}, WOOD_DARK, 0.1f}, {{-2.55f, 2.85f, 1.57f}, {-1.75f, 3.35f, 1.63f}, 0xF0A030, 0.2f}
};
// A box in a model's space for this frame only: a part of the frame's (put in order with the model's)
void frame_box(ModelFrame &f, const Xf &xf, V3 lo, V3 hi, uint32_t col, float gloss)
{
    static constexpr int Q[6][4] = {{0, 2, 6, 4}, {1, 3, 7, 5}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 1, 3, 2}, {4, 5, 7, 6}};
    V3 c[8];
    for (int k = 0; k < 8; ++k) {
        c[k] = xf.at({(k & 1) ? hi.x : lo.x, (k & 2) ? hi.y : lo.y, (k & 4) ? hi.z : lo.z});
    }
    const V3 mid = xf.at((lo + hi) * 0.5f);
    f.begin_part();
    for (const auto &q : Q) {
        const V3 v[4] = {c[q[0]], c[q[1]], c[q[2]], c[q[3]]};
        f.add_face(v, 4, mid, col, gloss, (lo.y + hi.y) / 2);
    }
    f.end_part(xf);
}

// ---- the named places' own looks -----------------------------------------------------------------
// A place whose name says more than its kind: the trucks, carts and machines left out (not all one teal pickup), the
// masts, a windpump, a bell tower and a water tank (not all fire lookouts), Birch Hollow's arches in its own stone, a
// mill and the desert's adobe, the cairns their names tell of, the hollow's broadleaf giants. Each stands in its kind's
// footprint (what the truck runs into); a land builds those its places have.
enum Look : uint8_t {
    L_KIND,  // its kind's model
    L_LOGGER, L_SKIDDER, L_BUS, L_TRACTOR, L_LORRY, L_WAIN, L_CART, L_HOPPER, L_LIZZIE, L_SNOWCAT, L_PLOUGH, L_SNOWMOBILE,
    L_MAST, L_WINDPUMP, L_BELL, L_TANK, L_STONE_ARCH, L_IVY, L_MILL, L_ADOBE,
    L_MOSSY, L_PENNANTS, L_ANTLER, L_RED_CAIRN,  // (its kind's stones, painted, with its own on top: Scenery::draw_site)
    L_BROADLEAF,                                 // (a tree: Scenery::draw_site)
    NLOOK
};
static_assert(NLOOK == Scenery::NLOOKS, "a model a look");
constexpr uint8_t LOOK_KIND[NLOOK] = {NKINDS, WRECK, WRECK, WRECK, WRECK, WRECK, WRECK, WRECK, WRECK, WRECK, WRECK, WRECK, WRECK,
                                      TOWER,  TOWER, TOWER, TOWER, ARCH,  ARCH,  CABIN, CABIN, CAIRN, CAIRN, CAIRN, CAIRN, GIANT
                                     };
struct NamedLook {
    const char *name;
    uint8_t look;
};
constexpr NamedLook NAMED_LOOKS[] = {
    {"The Green Hauler", L_LOGGER}, {"The Rusty Skidder", L_SKIDDER}, {"The Lost Bus", L_BUS}, {"The Orchard Tractor", L_TRACTOR},
    {"The Milk Lorry", L_LORRY}, {"The Hay Wain", L_WAIN}, {"The Prospector's Cart", L_CART}, {"The Ore Hopper", L_HOPPER},
    {"The Tin Lizzie", L_LIZZIE}, {"The Snowcat", L_SNOWCAT}, {"The Plough Truck", L_PLOUGH}, {"The Lost Snowmobile", L_SNOWMOBILE},
    {"Ridge Mast", L_MAST}, {"Pine Mast Relay", L_MAST}, {"Weather Vane Mast", L_MAST}, {"Signal Butte Mast", L_MAST},
    {"Avalanche Mast", L_MAST}, {"Weather Station", L_MAST}, {"Old Windpump", L_WINDPUMP}, {"Bell Tower Ruin", L_BELL},
    {"Fire Tank Tower", L_TANK}, {"Copper Arch", L_STONE_ARCH}, {"Fox Gate", L_STONE_ARCH}, {"Ivy Bridge", L_IVY},
    {"Hollow Mill", L_MILL}, {"Adobe Station", L_ADOBE}, {"Stage Stop Ruin", L_ADOBE}, {"Assay Office", L_ADOBE},
    {"Mossback Cairn", L_MOSSY}, {"Pennant Cairn", L_PENNANTS}, {"Elk Horn Cairn", L_ANTLER}, {"Whiteout Cairn", L_RED_CAIRN},
    {"The Council Oak", L_BROADLEAF}, {"The Weeping Beech", L_BROADLEAF}, {"The Old Walnut", L_BROADLEAF}, {"The Hollow Elm", L_BROADLEAF},
};
float tow_nose(int look)  // where a wreck's strap goes on: its nose (model z)
{
    return look == L_HOPPER ? 1.15f : look == L_LIZZIE ? 1.6f : 1.9f;
}

constexpr uint32_t GLASS = 0x1E2226, TYRE = 0x2A2826;
// A rectangle on a face, from corner a to corner b (both on the face's plane)
void patch(Model &m, int face, V3 a, V3 b, uint32_t col, float gloss = 0.1f)
{
    V3 q[4] = {a, b, b, b};
    if (a.x == b.x) {
        q[1] = {a.x, a.y, b.z}, q[3] = {a.x, b.y, a.z};
    } else if (a.y == b.y) {
        q[1] = {b.x, a.y, a.z}, q[3] = {a.x, a.y, b.z};
    } else {
        q[1] = {b.x, a.y, a.z}, q[3] = {a.x, b.y, a.z};
    }
    m.decal(face, q, 4, col, gloss);
}
// A disc on an upright face (a wheel, a hub, ivy): n corners round c, across along u
void disc(Model &m, int face, V3 c, V3 u, float r, uint32_t col, int n = 6)
{
    V3 q[8];
    n = std::min(n, 8);
    for (int k = 0; k < n; ++k) {
        const float a = float(k) * TAU / float(n);
        q[k] = c + u * (r * cosf(a)) + V3{0, r * sinf(a), 0};
    }
    m.decal(face, q, n, col, 0.1f);
}
// A wheel, or a pair on their axle: a hexagonal prism from x0 to x1 round (z, y), flat on the ground under it
int wheel(Model &m, float z, float y, float r, float x0, float x1, uint32_t col = TYRE)
{
    P2 zy[6];
    for (int k = 0; k < 6; ++k) {
        const float a = float(k) * TAU / 6;
        zy[k] = {z + r * cosf(a), y + r * sinf(a)};
    }
    return m.loft_x(zy, 6, x0, x1, col, &col, 1, 0.05f);
}
// A log lying along z from a, len long: bark round, its cut ends pale
void timber(Model &m, V3 a, float len, float r)
{
    V3 A[6], B[6];
    for (int k = 0; k < 6; ++k) {
        const float t = float(k) * TAU / 6;
        A[k] = a + V3{r * cosf(t), r * sinf(t), 0}, B[k] = A[k] + V3{0, 0, len};
    }
    m.loft(A, B, 6, 0x6A4C36, 0.05f, 0xC9A878, 0xC9A878);
}
// A square-sectioned piece from a to b, t either side: upright (a leg) or lying along z (a pole)
int beam(Model &m, V3 a, V3 b, float t, uint32_t col, bool upright = true)
{
    V3 A[4], B[4];
    for (int i = 0; i < 4; ++i) {
        const float u = (i == 1 || i == 2) ? t : -t, v = i >= 2 ? t : -t;
        const V3 o = upright ? V3{u, 0, v} : V3{u, v, 0};
        A[i] = a + o, B[i] = b + o;
    }
    return m.loft(A, B, 4, col, 0.1f, col, col);
}
// Four legs from the corners on the ground (+-base) leaning in to +-top at h: a lattice tower's, as seen from afar
void legs(Model &m, float base, float top, float h, float t, uint32_t col)
{
    for (int k = 0; k < 4; ++k) {
        const float sx = (k & 1) ? 1.f : -1.f, sz = (k & 2) ? 1.f : -1.f;
        beam(m, {sx * base, 0, sz * base}, {sx * top, h, sz * top}, t, col);
    }
}

void build_look(Model &m, int look)
{
    m.clear();
    switch (look) {
    case L_LOGGER: {  // a logging truck off the bend: faded green, its last three logs still on, ferns up through the cab
        constexpr uint32_t GREEN = 0x5E7C4C, GREEN_TOP = 0x6E8C5A;
        const int bed = m.box({-0.85f, 0, -2.5f}, {0.85f, 0.7f, 0.6f}, 0x3A3632, 0.1f);
        const int cab = m.box({-0.95f, 0.3f, 0.6f}, {0.95f, 2.0f, 1.55f}, GREEN, 0.15f, GREEN_TOP);
        const int hood = m.box({-0.75f, 0, 1.55f}, {0.75f, 1.25f, 2.45f}, GREEN, 0.15f, GREEN_TOP);
        patch(m, m.face(cab, 5), {-0.8f, 1.25f, 1.55f}, {0.8f, 1.85f, 1.55f}, GLASS, 0.3f);
        patch(m, m.face(cab, 5), {-0.6f, 1.25f, 1.55f}, {0.1f, 1.62f, 1.55f}, 0x4E7A34);  // (the ferns)
        patch(m, m.face(hood, 5), {-0.55f, 0.35f, 2.45f}, {0.55f, 1.05f, 2.45f}, 0x2E2C2A, 0.3f);
        for (int s = 0; s < 2; ++s) {
            const float x = s ? 1.f : -1.f;
            patch(m, m.face(cab, s), {x * 0.95f, 1.25f, 0.8f}, {x * 0.95f, 1.85f, 1.35f}, GLASS, 0.3f);
            disc(m, m.face(bed, s), {x * 0.85f, 0.36f, -1.9f}, {0, 0, 1}, 0.34f, TYRE);
            disc(m, m.face(bed, s), {x * 0.85f, 0.36f, -1.0f}, {0, 0, 1}, 0.34f, TYRE);
            disc(m, m.face(hood, s), {x * 0.75f, 0.42f, 2.0f}, {0, 0, 1}, 0.38f, TYRE);
        }
        timber(m, {-0.42f, 1.03f, -2.75f}, 3.25f, 0.38f);
        timber(m, {0.42f, 1.03f, -2.7f}, 3.2f, 0.38f);
        timber(m, {0, 1.68f, -2.6f}, 3.0f, 0.36f);
        break;
    }
    case L_SKIDDER: {  // a log skidder: its dozer blade, engine and cage on four big tyres gone green with moss
        constexpr uint32_t PAINT = 0xB08E3A, PAINT_TOP = 0xC0A050;
        for (int k = 0; k < 4; ++k) {
            const float x = (k & 1) ? 1.f : -1.f, z = (k & 2) ? 1.3f : -1.3f;
            const int w = wheel(m, z, 0.6f, 0.68f, x > 0 ? 0.58f : -1.06f, x > 0 ? 1.06f : -0.58f, 0x3E4A2C);
            disc(m, m.face(w, x > 0 ? 1 : 0), {x * 1.06f, 0.6f, z}, {0, 0, 1}, 0.26f, PAINT);
        }
        m.box({-0.55f, 0.45f, -2.1f}, {0.55f, 1.4f, 2.0f}, PAINT, 0.15f, PAINT_TOP);
        const int cage = m.box({-0.55f, 1.4f, -0.9f}, {0.55f, 2.45f, 0.3f}, PAINT, 0.15f, PAINT_TOP);
        m.box({-1.1f, 0.1f, 2.0f}, {1.1f, 0.85f, 2.25f}, PAINT, 0.2f);  // the blade
        patch(m, m.face(cage, 5), {-0.45f, 1.5f, 0.3f}, {0.45f, 2.35f, 0.3f}, GLASS, 0.3f);
        patch(m, m.face(cage, 4), {-0.45f, 1.5f, -0.9f}, {0.45f, 2.35f, -0.9f}, GLASS, 0.3f);
        for (int s = 0; s < 2; ++s) {
            const float x = s ? 0.55f : -0.55f;
            patch(m, m.face(cage, s), {x, 1.5f, -0.8f}, {x, 2.35f, 0.2f}, GLASS, 0.3f);
        }
        break;
    }
    case L_BUS: {  // a short school bus sunk to its hubs, its yellow painted over twice (green, then blue), both flaking off
        constexpr uint32_t YELLOW = 0xD0A23E, YELLOW_TOP = 0xDCB458;
        const int body = m.box({-1.0f, 0.1f, -2.4f}, {1.0f, 2.3f, 1.75f}, YELLOW, 0.15f, YELLOW_TOP);
        const int hood = m.box({-0.8f, 0.1f, 1.75f}, {0.8f, 1.2f, 2.45f}, YELLOW, 0.15f, YELLOW_TOP);
        patch(m, m.face(body, 5), {-0.85f, 1.35f, 1.75f}, {0.85f, 2.1f, 1.75f}, GLASS, 0.3f);
        patch(m, m.face(body, 4), {-0.7f, 1.35f, -2.4f}, {0.7f, 2.1f, -2.4f}, GLASS, 0.3f);
        patch(m, m.face(hood, 5), {-0.55f, 0.35f, 2.45f}, {0.55f, 1.0f, 2.45f}, 0x3A3632, 0.3f);
        for (int s = 0; s < 2; ++s) {
            const float x = s ? 1.f : -1.f;
            const int f = m.face(body, s);
            patch(m, f, {x, 0.5f, -2.2f}, {x, 2.2f, -0.6f}, 0x5E7E5A);
            patch(m, f, {x, 0.3f, -1.4f}, {x, 1.3f, 0.2f}, 0x4E6A8C);
            for (int k = 0; k < 4; ++k) {
                const float z = -2.15f + 0.95f * float(k);
                patch(m, f, {x, 1.4f, z}, {x, 2.05f, z + 0.72f}, GLASS, 0.3f);
            }
            patch(m, f, {x, 1.05f, -2.4f}, {x, 1.17f, 1.75f}, 0x2E2C2A);
            disc(m, f, {x, 0.46f, -1.6f}, {0, 0, 1}, 0.36f, TYRE);
            disc(m, m.face(hood, s), {x * 0.8f, 0.46f, 2.1f}, {0, 0, 1}, 0.32f, TYRE);
        }
        break;
    }
    case L_TRACTOR: {  // a small orchard tractor: big rear wheels, a narrow red hood, its seat (an apple or two on it)
        constexpr uint32_t RED = 0xA84634, RED_TOP = 0xB85A44;
        for (int s = 0; s < 2; ++s) {
            const float x = s ? 1.f : -1.f;
            const int w = wheel(m, -0.45f, 0.65f, 0.75f, s ? 0.5f : -0.92f, s ? 0.92f : -0.5f);
            disc(m, m.face(w, s), {x * 0.92f, 0.65f, -0.45f}, {0, 0, 1}, 0.34f, 0xD0A83E);
        }
        wheel(m, 1.45f, 0.31f, 0.36f, -0.55f, 0.55f);  // the front pair
        const int body = m.box({-0.45f, 0.45f, -1.05f}, {0.45f, 1.0f, 0.05f}, RED, 0.2f, RED_TOP);
        const int hood = m.box({-0.3f, 0.66f, 0.05f}, {0.3f, 1.3f, 1.9f}, RED, 0.25f, RED_TOP);
        m.box({0.1f, 1.3f, 1.35f}, {0.18f, 2.05f, 1.43f}, 0x2E2C2A, 0.3f);  // the exhaust
        patch(m, m.face(hood, 5), {-0.22f, 0.75f, 1.9f}, {0.22f, 1.2f, 1.9f}, 0x3A3632, 0.3f);
        const int top = m.face(body, 3);
        patch(m, top, {-0.22f, 1.0f, -0.95f}, {0.22f, 1.0f, -0.5f}, 0x2E2C2A);  // the seat
        patch(m, top, {-0.12f, 1.0f, -0.82f}, {-0.02f, 1.0f, -0.72f}, 0xB8402A);
        patch(m, top, {0.06f, 1.0f, -0.66f}, {0.15f, 1.0f, -0.57f}, 0x9AA03A);
        break;
    }
    case L_LORRY: {  // a small milk lorry, dairy blue and cream: its churns still standing in a row on the back
        constexpr uint32_t BLUE = 0x5A7C9C;
        const int bed = m.box({-0.95f, 0, -2.4f}, {0.95f, 0.7f, 0.45f}, 0x6A5A48, 0.1f, WOOD);
        const int cab = m.box({-0.9f, 0.3f, 0.45f}, {0.9f, 1.95f, 1.4f}, BLUE, 0.2f, 0xE4DCC8);
        const int hood = m.box({-0.7f, 0, 1.4f}, {0.7f, 1.2f, 2.3f}, BLUE, 0.2f);
        patch(m, m.face(cab, 5), {-0.8f, 1.25f, 1.4f}, {0.8f, 1.8f, 1.4f}, GLASS, 0.3f);
        patch(m, m.face(hood, 5), {-0.5f, 0.3f, 2.3f}, {0.5f, 1.0f, 2.3f}, 0xA8A49C, 0.5f);  // its grille, dull chrome
        for (int s = 0; s < 2; ++s) {
            const float x = s ? 1.f : -1.f;
            patch(m, m.face(cab, s), {x * 0.9f, 1.25f, 0.6f}, {x * 0.9f, 1.8f, 1.25f}, GLASS, 0.3f);
            patch(m, m.face(bed, s), {x * 0.95f, 0.5f, -2.4f}, {x * 0.95f, 0.62f, 0.45f}, CREAM);
            disc(m, m.face(bed, s), {x * 0.95f, 0.36f, -1.6f}, {0, 0, 1}, 0.34f, TYRE);
            disc(m, m.face(hood, s), {x * 0.7f, 0.38f, 1.85f}, {0, 0, 1}, 0.36f, TYRE);
        }
        for (int k = 0; k < 3; ++k) {  // the churns
            const float x = -0.55f + 0.55f * float(k), z = -2.0f;
            V3 A[4], B[4];
            for (int i = 0; i < 4; ++i) {
                const float u = (i == 1 || i == 2) ? 1.f : -1.f, v = i >= 2 ? 1.f : -1.f;
                A[i] = {x + 0.2f * u, 0.7f, z + 0.2f * v}, B[i] = {x + 0.13f * u, 1.38f, z + 0.13f * v};
            }
            m.loft(A, B, 4, 0xB4B2AA, 0.5f, 0xB4B2AA, 0x8A8882);
        }
        break;
    }
    case L_WAIN: {  // a hay wain left mid-field: a long wooden bed heaped with old hay, its four wheels sunk to the hubs
        const int bed = m.box({-0.85f, 0.45f, -2.2f}, {0.85f, 0.8f, 1.5f}, WOOD, 0.05f);
        const V3 A[4] = {{-0.95f, 0.8f, -2.3f}, {0.95f, 0.8f, -2.3f}, {0.95f, 0.8f, 1.55f}, {-0.95f, 0.8f, 1.55f}};
        const V3 B[4] = {{-0.55f, 1.95f, -1.8f}, {0.55f, 1.95f, -1.8f}, {0.55f, 1.95f, 1.05f}, {-0.55f, 1.95f, 1.05f}};
        m.loft(A, B, 4, 0xC8A85A, 0.05f, 0xC8A85A, 0xD8BC6A);
        for (int k = 0; k < 2; ++k) {  // (the top halves of the wheels, a pair on its axle)
            const float z = k ? 0.95f : -1.55f;
            const P2 zy[4] = {{z - 0.5f, 0}, {z + 0.5f, 0}, {z + 0.25f, 0.43f}, {z - 0.25f, 0.43f}};
            const uint32_t rim = WOOD_DARK;
            const int w = m.loft_x(zy, 4, -0.97f, 0.97f, WOOD, &rim, 1, 0.05f);
            for (int s = 0; s < 2; ++s) {
                const float x = s ? 0.97f : -0.97f;
                patch(m, m.face(w, s), {x, 0, z - 0.04f}, {x, 0.42f, z + 0.04f}, WOOD_DARK);
            }
        }
        for (int s = 0; s < 2; ++s) {
            const float x = s ? 0.85f : -0.85f;
            patch(m, m.face(bed, s), {x, 0.6f, -2.2f}, {x, 0.64f, 1.5f}, WOOD_DARK);
        }
        beam(m, {0, 0.55f, 1.5f}, {0, 0.08f, 2.55f}, 0.06f, WOOD_DARK, false);  // its pole, down on the ground
        break;
    }
    case L_CART: {  // a prospector's cart: two tall wheels, a canvas over the load, its pole down on the ground
        for (int s = 0; s < 2; ++s) {
            const float x = s ? 1.f : -1.f;
            const int w = wheel(m, -0.1f, 0.6f, 0.66f, s ? 0.84f : -0.96f, s ? 0.96f : -0.84f, WOOD_DARK);
            disc(m, m.face(w, s), {x * 0.96f, 0.6f, -0.1f}, {0, 0, 1}, 0.16f, 0x3A3632);
        }
        const int bed = m.box({-0.78f, 0.62f, -1.1f}, {0.78f, 0.92f, 0.95f}, WOOD, 0.05f);
        const V3 A[4] = {{-0.78f, 0.92f, -1.05f}, {0.78f, 0.92f, -1.05f}, {0.78f, 0.92f, 0.9f}, {-0.78f, 0.92f, 0.9f}};
        const V3 B[4] = {{-0.4f, 1.62f, -0.8f}, {0.4f, 1.62f, -0.8f}, {0.4f, 1.62f, 0.62f}, {-0.4f, 1.62f, 0.62f}};
        m.loft(A, B, 4, 0xD2C6A6, 0.05f, 0xD2C6A6, 0xDED4B8);
        for (int s = 0; s < 2; ++s) {
            const float x = s ? 0.78f : -0.78f;
            patch(m, m.face(bed, s), {x, 0.75f, -1.1f}, {x, 0.79f, 0.95f}, WOOD_DARK);
        }
        beam(m, {0, 0.7f, 0.95f}, {0, 0.07f, 2.3f}, 0.06f, WOOD_DARK, false);
        break;
    }
    case L_HOPPER: {  // an ore car off the old rails beside it: a rusty iron tub on a low frame, half full of copper rock
        const int frame = m.box({-0.5f, 0, -1.1f}, {0.5f, 0.5f, 1.1f}, 0x3A3632, 0.2f);
        for (int s = 0; s < 2; ++s) {
            const float x = s ? 0.5f : -0.5f;
            disc(m, m.face(frame, s), {x, 0.25f, -0.65f}, {0, 0, 1}, 0.23f, 0x1E1C1A);
            disc(m, m.face(frame, s), {x, 0.25f, 0.65f}, {0, 0, 1}, 0.23f, 0x1E1C1A);
        }
        const V3 A[4] = {{-0.55f, 0.5f, -0.95f}, {0.55f, 0.5f, -0.95f}, {0.55f, 0.5f, 0.95f}, {-0.55f, 0.5f, 0.95f}};
        const V3 B[4] = {{-0.8f, 1.45f, -1.2f}, {0.8f, 1.45f, -1.2f}, {0.8f, 1.45f, 1.2f}, {-0.8f, 1.45f, 1.2f}};
        m.loft(A, B, 4, RUST, 0.15f, RUST_DARK, 0x7A8466);  // (its top: the ore)
        for (int k = 0; k < 2; ++k) {  // the rails it came off
            const float x = 1.25f + 0.62f * float(k);
            beam(m, {x, 0.06f, -2.5f}, {x + 0.4f, 0.06f, 2.5f}, 0.05f, 0x5E5048, false);
        }
        break;
    }
    case L_LIZZIE: {  // a very old car sand-blasted to bare metal: a tall closed body, a short hood, thin wheels
        constexpr uint32_t METAL = 0xA8A49A, METAL_TOP = 0xB8B4AA;
        wheel(m, -1.05f, 0.36f, 0.4f, -0.82f, 0.82f);
        wheel(m, 1.15f, 0.36f, 0.4f, -0.82f, 0.82f);
        const int body = m.box({-0.68f, 0.72f, -1.6f}, {0.68f, 2.05f, 0.55f}, METAL, 0.35f, METAL_TOP);
        const int hood = m.box({-0.42f, 0.72f, 0.55f}, {0.42f, 1.32f, 1.6f}, METAL, 0.35f, METAL_TOP);
        patch(m, m.face(body, 5), {-0.58f, 1.4f, 0.55f}, {0.58f, 1.95f, 0.55f}, GLASS, 0.3f);
        patch(m, m.face(body, 4), {-0.45f, 1.45f, -1.6f}, {0.45f, 1.9f, -1.6f}, GLASS, 0.3f);
        patch(m, m.face(hood, 5), {-0.34f, 0.8f, 1.6f}, {0.34f, 1.26f, 1.6f}, 0x8A7444, 0.4f);  // its radiator, the brass gone dull
        for (int s = 0; s < 2; ++s) {
            const float x = s ? 0.68f : -0.68f;
            patch(m, m.face(body, s), {x, 1.4f, -1.4f}, {x, 1.95f, -0.55f}, GLASS, 0.3f);
            patch(m, m.face(body, s), {x, 1.4f, -0.4f}, {x, 1.95f, 0.4f}, GLASS, 0.3f);
            patch(m, m.face(body, s), {x, 0.85f, -1.2f}, {x, 1.15f, -0.5f}, RUST);
        }
        break;
    }
    case L_SNOWCAT: {  // a snowcat: a boxy red cab with big windows on two wide tracks
        constexpr uint32_t RED = 0xB8462E, RED_TOP = 0xC85A40;
        for (int s = 0; s < 2; ++s) {
            const P2 zy[6] = {{-2.15f, 0.38f}, {-1.8f, 0.02f}, {1.6f, 0.02f}, {1.95f, 0.38f}, {1.6f, 0.76f}, {-1.8f, 0.76f}};
            const uint32_t tread = 0x2E3034;
            m.loft_x(zy, 6, s ? 0.55f : -1.05f, s ? 1.05f : -0.55f, 0x3A3C40, &tread, 1, 0.05f);
        }
        const int body = m.box({-1.0f, 0.78f, -2.0f}, {1.0f, 1.25f, 1.85f}, RED, 0.2f, RED_TOP);
        const int cab = m.box({-0.9f, 1.25f, -0.5f}, {0.9f, 2.3f, 1.45f}, RED, 0.2f, RED_TOP);
        patch(m, m.face(cab, 5), {-0.8f, 1.4f, 1.45f}, {0.8f, 2.15f, 1.45f}, GLASS, 0.3f);
        patch(m, m.face(cab, 4), {-0.7f, 1.45f, -0.5f}, {0.7f, 2.1f, -0.5f}, GLASS, 0.3f);
        for (int s = 0; s < 2; ++s) {
            const float x = s ? 1.f : -1.f;
            patch(m, m.face(cab, s), {x * 0.9f, 1.4f, -0.35f}, {x * 0.9f, 2.15f, 1.3f}, GLASS, 0.3f);
            patch(m, m.face(body, 5), {x * 0.45f, 0.9f, 1.85f}, {x * 0.75f, 1.1f, 1.85f}, 0xD8D6CC, 0.5f);  // its lamps
        }
        break;
    }
    case L_PLOUGH: {  // a snowplough truck, orange, its dump bed grey: its blade up off the ground, tipped at the sky
        constexpr uint32_t PAINT = 0xD0702C, PAINT_TOP = 0xDC8444;
        wheel(m, -1.5f, 0.45f, 0.5f, -1.0f, 1.0f);
        wheel(m, 0.95f, 0.45f, 0.5f, -1.0f, 1.0f);
        m.box({-1.0f, 0.9f, -2.45f}, {1.0f, 1.9f, -0.25f}, 0x6A6A68, 0.2f, 0x7A7A78);
        const int cab = m.box({-0.95f, 0.9f, -0.25f}, {0.95f, 2.35f, 0.9f}, PAINT, 0.2f, PAINT_TOP);
        const int hood = m.box({-0.8f, 0.9f, 0.9f}, {0.8f, 1.6f, 1.7f}, PAINT, 0.2f, PAINT_TOP);
        patch(m, m.face(cab, 5), {-0.85f, 1.65f, 0.9f}, {0.85f, 2.2f, 0.9f}, GLASS, 0.3f);
        for (int s = 0; s < 2; ++s) {
            const float x = s ? 0.95f : -0.95f;
            patch(m, m.face(cab, s), {x, 1.65f, -0.1f}, {x, 2.2f, 0.75f}, GLASS, 0.3f);
        }
        patch(m, m.face(hood, 5), {-0.55f, 0.98f, 1.7f}, {0.55f, 1.5f, 1.7f}, 0x3A3632, 0.3f);
        const V3 A[4] = {{-1.3f, 0.55f, 1.85f}, {1.3f, 0.55f, 1.85f}, {1.3f, 0.55f, 2.0f}, {-1.3f, 0.55f, 2.0f}};
        const V3 B[4] = {{-1.2f, 2.5f, 2.25f}, {1.2f, 2.5f, 2.25f}, {1.2f, 2.5f, 2.4f}, {-1.2f, 2.5f, 2.4f}};
        const int blade = m.loft(A, B, 4, 0xE0B030, 0.3f, 0x3A3632, 0xE0B030);
        auto on = [&](float u, float v) {  // (a point on its face, across and up)
            return (A[3] + (A[2] - A[3]) * u) * (1 - v) + (B[3] + (B[2] - B[3]) * u) * v;
        };
        for (int k = 0; k < 2; ++k) {  // dark stripes up it
            const float u = 0.22f + 0.36f * float(k);
            const V3 q[4] = {on(u, 0), on(u + 0.1f, 0), on(u + 0.3f, 1), on(u + 0.2f, 1)};
            m.decal(m.face(blade, 4), q, 4, 0x2E2C2A, 0.3f);
        }
        break;
    }
    case L_SNOWMOBILE: {  // a snowmobile half under a drift: its red nose and screen out of the snow, its lamp staring out
        V3 A[6], B[6];
        for (int k = 0; k < 6; ++k) {  // (the drift over its back half)
            const float a = float(k) * TAU / 6;
            A[k] = {1.05f * cosf(a), 0, -0.8f + 1.3f * sinf(a)}, B[k] = {0.52f * cosf(a), 0.85f, -1.0f + 0.65f * sinf(a)};
        }
        m.loft(A, B, 6, 0xE8EEF4, 0.05f, 0xE8EEF4, 0xF2F6FA);
        const V3 C[4] = {{-0.45f, 0.08f, 0.3f}, {0.45f, 0.08f, 0.3f}, {0.45f, 0.66f, 0.3f}, {-0.45f, 0.66f, 0.3f}};
        const V3 D[4] = {{-0.25f, 0.08f, 1.95f}, {0.25f, 0.08f, 1.95f}, {0.25f, 0.4f, 1.95f}, {-0.25f, 0.4f, 1.95f}};
        const int body = m.loft(C, D, 4, 0xC8362A, 0.3f, 0xC8362A, 0xB02E24);
        patch(m, m.face(body, 1), {-0.12f, 0.2f, 1.95f}, {0.12f, 0.32f, 1.95f}, PROP_LAMP);
        const V3 E[4] = {{-0.36f, 0.66f, 0.42f}, {0.36f, 0.66f, 0.42f}, {0.36f, 0.66f, 0.52f}, {-0.36f, 0.66f, 0.52f}};
        const V3 F[4] = {{-0.3f, 1.05f, 0.25f}, {0.3f, 1.05f, 0.25f}, {0.3f, 1.05f, 0.33f}, {-0.3f, 1.05f, 0.33f}};
        m.loft(E, F, 4, 0x4A5A68, 0.6f, 0x4A5A68, 0x4A5A68);
        break;
    }
    case L_MAST: {  // a radio mast: a steel lattice tower, its top mast banded red and white, a lamp on top
        constexpr uint32_t STEEL = 0x8C8E90;
        legs(m, 1.3f, 0.26f, 8.0f, 0.07f, STEEL);
        V3 A[4], B[4];
        for (int i = 0; i < 4; ++i) {
            const float u = (i == 1 || i == 2) ? 1.f : -1.f, v = i >= 2 ? 1.f : -1.f;
            A[i] = {0.2f * u, 8.0f, 0.2f * v}, B[i] = {0.08f * u, 10.8f, 0.08f * v};
        }
        const int top = m.loft(A, B, 4, 0xE6E2DA, 0.2f, STEEL, 0xE6E2DA);
        for (int i = 0; i < 4; ++i) {
            const int j = (i + 1) % 4;
            for (int b = 0; b < 2; ++b) {
                const float t0 = 0.18f + 0.42f * float(b), t1 = t0 + 0.2f;
                const V3 q[4] = {A[i] + (B[i] - A[i]) * t0, A[j] + (B[j] - A[j]) * t0, A[j] + (B[j] - A[j]) * t1, A[i] + (B[i] - A[i]) * t1};
                m.decal(m.face(top, 2 + i), q, 4, 0xC8402E, 0.2f);
            }
        }
        m.box({-0.13f, 10.8f, -0.13f}, {0.13f, 11.06f, 0.13f}, PROP_LAMP, 0.5f);
        break;
    }
    case L_WINDPUMP: {  // a windpump: a lattice tower, its wheel of blades to the wind, the tail vane behind
        legs(m, 1.3f, 0.2f, 7.4f, 0.07f, 0x8A8478);
        m.box({-0.2f, 7.4f, -0.4f}, {0.2f, 8.95f, 0.45f}, 0x6E6A62, 0.2f);  // its head: the gears, the wheel's shaft
        const int wheel_part = m.begin_poly_part();
        V3 front[8], back[8];
        for (int k = 0; k < 8; ++k) {
            const float a = float(k) * TAU / 8;
            front[k] = {1.3f * cosf(a), 8.75f + 1.3f * sinf(a), 0.5f}, back[7 - k] = {1.3f * cosf(a), 8.75f + 1.3f * sinf(a), 0.48f};
        }
        const int face = m.poly(front, 8, {0, 8.75f, 0}, 0xC8C2B4, 0.2f, 8.75f);
        m.poly(back, 8, {0, 8.75f, 1}, 0x8A857A, 0.2f, 8.75f);
        m.end_poly_part(wheel_part);
        for (int k = 0; k < 8; k += 2) {  // its blades, dark and light by turns
            const V3 q[3] = {{0, 8.75f, 0.5f}, front[k], front[k + 1]};
            m.decal(face, q, 3, 0x6E6A62, 0.2f);
        }
        disc(m, face, {0, 8.75f, 0.5f}, {1, 0, 0}, 0.22f, 0x3A3632);
        const int vane = m.begin_poly_part();  // the tail vane: a board edge on to the wind
        const V3 v[4] = {{0, 8.55f, -0.4f}, {0, 8.55f, -2.0f}, {0, 9.4f, -2.0f}, {0, 8.85f, -0.4f}};
        const V3 w[4] = {v[3], v[2], v[1], v[0]};
        m.poly(v, 4, {-1, 8.8f, -1.2f}, 0x9A948A, 0.1f, 8.8f);
        m.poly(w, 4, {1, 8.8f, -1.2f}, 0x9A948A, 0.1f, 8.8f);
        m.end_poly_part(vane);
        break;
    }
    case L_BELL: {  // a bell tower, its chapel gone: four stone piers, the belfry on them open to the wind, a slate roof
        constexpr uint32_t STONE = 0x9C968A, STONE_TOP = 0xA8A296;
        for (int k = 0; k < 4; ++k) {
            const float x = (k & 1) ? 1.3f : -1.3f, z = (k & 2) ? 1.3f : -1.3f;
            m.box({x - 0.27f, 0, z - 0.27f}, {x + 0.27f, 3.1f, z + 0.27f}, STONE, 0.05f, STONE_TOP);
        }
        const int tower = m.box({-1.57f, 3.1f, -1.57f}, {1.57f, 8.4f, 1.57f}, STONE, 0.05f, STONE_TOP);
        for (int f = 0; f < 6; ++f) {  // the belfry's openings, a bell in each
            const V3 n = m.faces[size_t(m.face(tower, f))].n, u = fabsf(n.x) > 0.5f ? V3{0, 0, 1} : V3{1, 0, 0};
            if (fabsf(n.y) > 0.5f) {
                continue;
            }
            const V3 c{n.x * 1.57f, 0, n.z * 1.57f}, y0{0, 6.3f, 0}, y1{0, 7.6f, 0};
            const V3 opening[5] = {c - u * 0.55f + y0, c + u * 0.55f + y0, c + u * 0.55f + y1, c + V3{0, 8.05f, 0}, c - u * 0.55f + y1};
            m.decal(m.face(tower, f), opening, 5, 0x2A2622);
            const V3 bell[4] = {c - u * 0.32f + V3{0, 6.55f, 0}, c + u * 0.32f + V3{0, 6.55f, 0}, c + u * 0.18f + V3{0, 7.25f, 0}, c - u * 0.18f + V3{0, 7.25f, 0}};
            m.decal(m.face(tower, f), bell, 4, 0x8A6A3A, 0.5f);
        }
        const V3 roof[5] = {{-1.75f, 8.4f, -1.75f}, {1.75f, 8.4f, -1.75f}, {1.75f, 8.4f, 1.75f}, {-1.75f, 8.4f, 1.75f}, {0, 10.3f, 0}};
        uint32_t slate[2] = {0x4A4C50, 0x4A4C50};
        m.hull(roof, 5, roof_of, slate);
        break;
    }
    case L_TANK: {  // a water tank on legs: a steel stand, the round tank on it, a cone roof, a ladder up its side
        legs(m, 1.3f, 1.0f, 6.2f, 0.1f, 0x6E6A62);
        V3 A[8], B[8], cone[9];
        for (int k = 0; k < 8; ++k) {
            const float a = float(k) * TAU / 8 + TAU / 16, c = cosf(a), s = sinf(a);
            A[k] = {1.65f * c, 6.2f, 1.65f * s}, B[k] = {1.65f * c, 8.4f, 1.65f * s}, cone[k] = {1.8f * c, 8.4f, 1.8f * s};
        }
        cone[8] = {0, 9.4f, 0};
        const int tank = m.loft(A, B, 8, 0xA05A44, 0.3f, 0x6E3E30, 0xA05A44);
        uint32_t roof[2] = {0x8A8A86, 0x6E6E6A};
        m.hull(cone, 9, roof_of, roof);
        const float z = 1.65f * cosf(TAU / 16);  // (its +z side)
        for (int s = 0; s < 2; ++s) {
            const float x = s ? 0.22f : -0.22f;
            patch(m, m.face(tank, 3), {x - 0.03f, 6.2f, z}, {x + 0.03f, 8.4f, z}, 0x3A3632, 0.3f);
        }
        break;
    }
    case L_STONE_ARCH:  // Birch Hollow's: its own grey stone, not the mesa's red
        arch(m, 0x8C8676);
        break;
    case L_IVY: {  // a stone bridge left standing in the woods: dressed stone, its vault dark, a date stone, ivy over it
        constexpr uint32_t ASHLAR = 0x9A9284, MOSS_TOP = 0x7E8656, IVY = 0x3E6A2E, IVY_LIGHT = 0x5A8238;
        const int left = m.box({-4.4f, 0, -1.0f}, {-2.0f, 4.0f, 1.0f}, ASHLAR, 0.05f, MOSS_TOP);
        const int right = m.box({2.0f, 0, -1.0f}, {4.4f, 4.0f, 1.0f}, ASHLAR, 0.05f, MOSS_TOP);
        const int span = m.box({-4.4f, 4.0f, -1.0f}, {4.4f, 5.7f, 1.0f}, ASHLAR, 0.05f, MOSS_TOP);
        for (int f = 4; f <= 5; ++f) {  // either side: the arch's ring of stones, the vault dark inside it, its key stone
            const float z = f == 5 ? 1.0f : -1.0f;
            V3 ring[7], vault[7];
            for (int k = 0; k < 7; ++k) {
                const float a = float(k) * PI / 6;
                ring[k] = {2.35f * cosf(a), 4.0f + 1.45f * sinf(a), z}, vault[k] = {2.0f * cosf(a), 4.0f + 1.1f * sinf(a), z};
            }
            m.decal(m.face(span, f), ring, 7, 0xB4AC9C);
            m.decal(m.face(span, f), vault, 7, 0x3A3630);
            patch(m, m.face(span, f), {-0.22f, 5.12f, z}, {0.22f, 5.6f, z}, 0xC4BCAA);
        }
        disc(m, m.face(span, 5), {-3.3f, 4.7f, 1.0f}, {1, 0, 0}, 0.8f, IVY, 7);
        disc(m, m.face(span, 5), {-3.1f, 4.9f, 1.0f}, {1, 0, 0}, 0.4f, IVY_LIGHT, 7);
        disc(m, m.face(span, 5), {3.0f, 5.1f, 1.0f}, {1, 0, 0}, 0.55f, IVY, 7);
        disc(m, m.face(left, 5), {-3.5f, 2.3f, 1.0f}, {1, 0, 0}, 0.85f, IVY, 7);
        disc(m, m.face(left, 5), {-3.3f, 2.6f, 1.0f}, {1, 0, 0}, 0.4f, IVY_LIGHT, 7);
        disc(m, m.face(right, 4), {3.2f, 1.6f, -1.0f}, {1, 0, 0}, 0.8f, IVY, 7);
        disc(m, m.face(span, 4), {-2.9f, 5.1f, -1.0f}, {1, 0, 0}, 0.5f, IVY, 7);
        disc(m, m.face(span, 4), {-2.8f, 5.25f, -1.0f}, {1, 0, 0}, 0.25f, IVY_LIGHT, 7);
        break;
    }
    case L_MILL: {  // a saw mill's office: a weathered board house, its chimney, the old water wheel at its side
        house(m, 4.0f, 2.4f, 3.4f, 0x7E6A52, 0x5A4C3E, false);
        m.box({1.0f, 2.4f, -1.0f}, {1.5f, 4.0f, -0.5f}, 0x6E6A62, 0.05f);  // the chimney
        P2 zy[8];
        for (int k = 0; k < 8; ++k) {
            const float a = float(k) * TAU / 8 + TAU / 16;
            zy[k] = {-0.3f + 1.35f * cosf(a), 1.3f + 1.35f * sinf(a)};
        }
        const uint32_t rim = 0x4E3A28;
        const int w = m.loft_x(zy, 8, -2.45f, -2.15f, 0x6A5038, &rim, 1, 0.05f);
        const int out = m.face(w, 0);  // (its outer side: the spokes, the hub)
        patch(m, out, {-2.45f, 1.22f, -1.5f}, {-2.45f, 1.38f, 0.9f}, rim);
        patch(m, out, {-2.45f, 0.1f, -0.38f}, {-2.45f, 2.5f, -0.22f}, rim);
        disc(m, out, {-2.45f, 1.3f, -0.3f}, {0, 0, 1}, 0.25f, 0x3A3632);
        break;
    }
    case L_ADOBE: {  // adobe: thick earth walls, a flat roof with its beams' ends out, a door, small windows, a stovepipe
        constexpr uint32_t BEAM = 0x5A3E28, DARK = 0x3A3226;
        const int walls = m.box({-2.0f, 0, -1.7f}, {2.0f, 2.6f, 1.7f}, 0xC49A70, 0.03f, 0xAE8A64);
        m.box({1.05f, 2.6f, -0.95f}, {1.45f, 3.7f, -0.55f}, 0x7E7266, 0.1f);  // (where an open cabin's smoke comes from)
        const int front = m.face(walls, 5);
        patch(m, front, {-0.42f, 0, 1.7f}, {0.42f, 1.9f, 1.7f}, 0x6A4A30);
        for (int s = 0; s < 2; ++s) {
            const float x = s ? 1.f : -1.f;
            patch(m, front, {x * 0.9f, 1.1f, 1.7f}, {x * 1.5f, 1.7f, 1.7f}, DARK, 0.4f);
            patch(m, m.face(walls, s), {x * 2.0f, 1.1f, -0.35f}, {x * 2.0f, 1.7f, 0.35f}, DARK, 0.4f);
            for (int k = 0; k < 2; ++k) {
                const float z = -0.9f + 1.8f * float(k);
                patch(m, m.face(walls, s), {x * 2.0f, 2.25f, z - 0.08f}, {x * 2.0f, 2.42f, z + 0.08f}, BEAM);
            }
        }
        for (int k = 0; k < 4; ++k) {
            const float x = -1.5f + 1.0f * float(k);
            patch(m, front, {x - 0.08f, 2.25f, 1.7f}, {x + 0.08f, 2.42f, 1.7f}, BEAM);
        }
        break;
    }
    // (a cairn's look: its kind's stones, painted (Scenery::draw_site), with what it has on top)
    case L_PENNANTS: {  // a pole on top, its pennants faded and all blown one way
        beam(m, {0.085f, 2.2f, 0.047f}, {0.085f, 4.6f, 0.047f}, 0.03f, 0xB4A88E);
        constexpr uint32_t FADED[3] = {0xB86A5A, 0x6C88A6, 0xC8B464};
        for (int k = 0; k < 3; ++k) {
            const float y = 4.55f - 0.42f * float(k), z = 0.047f;
            const V3 a[3] = {{0.115f, y, z}, {0.115f, y - 0.3f, z}, {0.9f - 0.08f * float(k), y - 0.15f, z}}, b[3] = {a[2], a[1], a[0]};
            const int part = m.begin_poly_part();
            m.poly(a, 3, {0.4f, y - 0.15f, z - 1}, FADED[k], 0.1f, y);
            m.poly(b, 3, {0.4f, y - 0.15f, z + 1}, FADED[k], 0.1f, y);
            m.end_poly_part(part);
        }
        break;
    }
    case L_ANTLER: {  // an elk's antler on top
        constexpr uint32_t BONE = 0xD6CBB0;
        const V3 base{0.085f, 2.27f, -0.3f}, mid{0.085f, 2.42f, 0.2f}, tip{0.085f, 2.75f, 0.55f};
        beam(m, base, mid, 0.045f, BONE, false);
        beam(m, mid, tip, 0.04f, BONE, false);
        const V3 tines[3][2] = {{{0.085f, 2.31f, -0.15f}, {0, 2.62f, -0.08f}}, {{0.085f, 2.38f, 0.06f}, {0.17f, 2.7f, 0.14f}}, {{0.085f, 2.52f, 0.33f}, {0.02f, 2.84f, 0.36f}}};
        for (const auto &t : tines) {
            beam(m, t[0], t[1], 0.03f, BONE);
        }
        break;
    }
    case L_RED_CAIRN:  // a marker pole on top, red and white, to be found in a whiteout
        for (int k = 0; k < 4; ++k) {
            post(m, {0.085f, 2.2f + 0.5f * float(k), 0.047f}, 0.05f, 0.5f, k & 1 ? 0xE8E4DC : 0xB8402E);
        }
        break;
    default:  // (its kind's model; a broadleaf giant: a tree)
        break;
    }
}
// The animals as drawn (draw_animal; the body's middle above the ground: ANIMAL_HIP)
struct AnimalShape {
    float len, tall, wide, head;  // body half sizes, the head's half size
    uint32_t col, belly;
    uint8_t ears, tail, horns;  // 0 none; ears: 1 short, 2 long, 3 tufted; tail: 1 short, 2 bushy; horns: 1 antlers, 2 curled, 3 an elk's
};
constexpr AnimalShape ANIMAL_SHAPES[NSPECIES] = {
    {0.62f, 0.26f, 0.19f, 0.15f, 0x8C5A34, 0xD8C0A0, 1, 1, 1},  // deer
    {0.34f, 0.12f, 0.10f, 0.10f, 0xD2692A, 0xF2E8DC, 1, 2, 0},  // fox
    {0.48f, 0.24f, 0.21f, 0.15f, 0x4C3C32, 0x5E4A3E, 1, 1, 0},  // boar
    {0.19f, 0.11f, 0.09f, 0.08f, 0x9C8A6C, 0xE6DCCC, 2, 1, 0},  // jackrabbit
    {0.44f, 0.15f, 0.12f, 0.11f, 0xA48A68, 0xE0D4C0, 1, 2, 0},  // coyote
    {0.48f, 0.24f, 0.19f, 0.13f, 0xEAE6DC, 0xF6F4EE, 1, 1, 2},  // mountain goat
    {0.17f, 0.10f, 0.08f, 0.07f, 0xF2F4F6, 0xFFFFFF, 2, 1, 0},  // snow hare
    {0.82f, 0.32f, 0.24f, 0.19f, 0x6E4A2E, 0xD0B48A, 1, 1, 3},  // elk
    {0.40f, 0.16f, 0.12f, 0.12f, 0xB09A80, 0xEDE6DA, 3, 1, 0},  // lynx
    {0.26f, 0.10f, 0.20f, 0.06f, 0x6A6438, 0xB8A468, 0, 1, 0},  // desert tortoise
};
}  // namespace

int site_look(int i)
{
    const char *name = site_name(i);
    for (const NamedLook &n : NAMED_LOOKS) {
        if (strcmp(name, n.name) == 0) {
            return n.look;
        }
    }
    return L_KIND;
}
size_t Scenery::look_bytes() const
{
    size_t n = 0;
    for (const Model &m : looks_) {
        n += m.verts.capacity() * sizeof(V3) + m.faces.capacity() * sizeof(MFace) + m.decals.capacity() * sizeof(MDecal) + m.parts.capacity() * sizeof(MPart);
    }
    return n;
}

// ---- small solids drawn on the fly (trees) -------------------------------------------------------
void Scenery::f3(std::initializer_list<V3> pts, V3 inside, uint32_t col)
{
    if (nf3_ >= MAX_F3) {
        return;
    }
    F3 &f = f3_[nf3_++];
    f.n = 0;
    V3 c{0, 0, 0}, n{0, 0, 0};
    for (const V3 &p : pts) {
        f.v[f.n++] = p;
        c = c + p;
    }
    f.c = c * (1.f / float(f.n));
    for (int i = 0; i < f.n; ++i) {
        const V3 &a = f.v[i], &b = f.v[(i + 1) % f.n];
        n.x += (a.y - b.y) * (a.z + b.z);
        n.y += (a.z - b.z) * (a.x + b.x);
        n.z += (a.x - b.x) * (a.y + b.y);
    }
    f.nrm = norm(n);
    if (dot(f.nrm, f.c - inside) < 0) {
        f.nrm = f.nrm * -1;
    }
    f.col = col;
}

void Scenery::solid(uint16_t *fb, const Camera &cam, const Light &l, float gloss, float glow, float dist)
{
    int n = 0;
    for (int i = 0; i < nf3_; ++i) {  // only the faces turned to the camera
        const V3 to = cam.pos - f3_[i].c;
        if (dot(f3_[i].nrm, to) > 0) {
            f3_[i].d = dot(to, to);
            f3_[n++] = f3_[i];
        }
    }
    for (int i = 1; i < n; ++i) {  // far first (insertion: a few dozen faces)
        const F3 f = f3_[i];
        int j = i - 1;
        while (j >= 0 && f3_[j].d < f.d) {
            f3_[j + 1] = f3_[j];
            --j;
        }
        f3_[j + 1] = f;
    }
    if (n > 0) {
        const float d = dist >= 0 ? dist : sqrtf(f3_[0].d);
        const int fog = int(l.fog(d) * 32 + 0.5f);
        const uint16_t haze = to565(c3(l.haze));
        for (int i = 0; i < n; ++i) {
            const F3 &f = f3_[i];
            const uint16_t c = to565(l.lit(f.col, f.nrm, f.c, cam.pos, gloss, glow));  // (the headlamps on rocks, trunks and walls too)
            cam.poly_world(fb, f.v, f.n, fog > 0 ? mix565(c, haze, fog) : c);
        }
    }
    nf3_ = 0;
}

void Scenery::prism(V3 base, float r, float h, int n, uint32_t col, float r_top, V3 lean)
{
    const V3 mid = base + V3{0, h / 2, 0};
    V3 lo[8], hi[8];
    n = std::min(n, 8);
    const float rt = r_top < 0 ? r : r_top;
    for (int k = 0; k < n; ++k) {
        const float a = float(k) * TAU / float(n);
        lo[k] = base + V3{r * cosf(a), 0, r * sinf(a)};
        hi[k] = base + lean + V3{rt * cosf(a), h, rt * sinf(a)};
    }
    for (int k = 0; k < n; ++k) {
        const int j = (k + 1) % n;
        f3({lo[k], lo[j], hi[j], hi[k]}, mid, col);
    }
}

void Scenery::ball(V3 c, float rx, float ry, uint32_t col, uint32_t seed, bool coarse)
{
    if (coarse) {  // far: a jittered octahedron
        static const V3 OV[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
        static const uint8_t OF[8][3] = {{0, 2, 4}, {4, 2, 1}, {1, 2, 5}, {5, 2, 0}, {0, 4, 3}, {4, 1, 3}, {1, 5, 3}, {5, 0, 3}};
        V3 v[6];
        for (int k = 0; k < 6; ++k) {
            const float j = 0.9f + 0.2f * hash2(int(seed), k, 16);
            v[k] = c + V3{OV[k].x * rx * j, OV[k].y * ry * j, OV[k].z * rx * j};
        }
        for (int k = 0; k < 8; ++k) {
            const int first = nf3_;
            f3({v[OF[k][0]], v[OF[k][1]], v[OF[k][2]]}, c, col);
            if (first < nf3_) {
                F3 &f = f3_[first];
                f.col = mixhex(col, f.nrm.y > 0.3f ? 0xFFF0B0 : 0x000000, f.nrm.y > 0.3f ? 0.14f : 0.06f);
            }
        }
        return;
    }
    static const float P = 1.618034f;
    static const V3 IV[12] = {{-1, P, 0}, {1, P, 0}, {-1, -P, 0}, {1, -P, 0}, {0, -1, P}, {0, 1, P}, {0, -1, -P}, {0, 1, -P}, {P, 0, -1}, {P, 0, 1}, {-P, 0, -1}, {-P, 0, 1}};
    static const uint8_t FI[20][3] = {{0, 11, 5}, {0, 5, 1},  {0, 1, 7},  {0, 7, 10}, {0, 10, 11}, {1, 5, 9}, {5, 11, 4}, {11, 10, 2}, {10, 7, 6}, {7, 1, 8},
        {3, 9, 4},  {3, 4, 2},  {3, 2, 6},  {3, 6, 8},  {3, 8, 9},   {4, 9, 5}, {2, 4, 11}, {6, 2, 10},  {8, 6, 7},  {9, 8, 1}
    };
    V3 v[12];
    for (int k = 0; k < 12; ++k) {
        const V3 u = norm(IV[k]);
        const float j = 0.84f + 0.3f * hash2(int(seed), k, 16);
        v[k] = c + V3{u.x * rx * j, u.y * ry * j, u.z * rx * j};
    }
    for (int k = 0; k < 20; ++k) {
        const int first = nf3_;
        f3({v[FI[k][0]], v[FI[k][1]], v[FI[k][2]]}, c, col);
        if (first < nf3_) {
            F3 &f = f3_[first];
            f.col = mixhex(col, f.nrm.y > 0.3f ? 0xFFF0B0 : 0x000000, f.nrm.y > 0.3f ? 0.14f : 0.08f * hash2(int(seed), k, 17));
        }
    }
}

void Scenery::blob(V3 c, float rx, float ry, uint32_t col, uint32_t seed, V3 sway)
{
    V3 ring[8];
    for (int k = 0; k < 8; ++k) {
        const float a = float(k) * TAU / 8 + hash2(int(seed), 1, 3);
        const float j = 0.85f + 0.3f * hash2(int(seed), k, 4);
        ring[k] = c + V3{rx * j * cosf(a), ry * 0.15f * (hash2(int(seed), k, 5) - 0.5f), rx * j * sinf(a)} + sway * 0.6f;
    }
    const V3 top = c + V3{0, ry, 0} + sway, bot = c - V3{0, ry * 0.7f, 0};
    for (int k = 0; k < 8; ++k) {
        const int j = (k + 1) % 8;
        f3({ring[k], ring[j], top}, c, (k & 1) ? col : mixhex(col, 0xFFFFFF, 0.08f));
        f3({ring[j], ring[k], bot}, c, mixhex(col, 0, 0.15f));
    }
}

// ---- building ----------------------------------------------------------------------------------
float Scenery::ridge_profile(void *ctx, float az, int layer)
{
    const Scenery &s = *static_cast<const Scenery *>(ctx);
    float u = (az + PI) * (float(RIDGE_N) / TAU);
    u = u - floorf(u / float(RIDGE_N)) * float(RIDGE_N);
    const int i = std::min(int(u), RIDGE_N - 1);
    return mixf(s.ridge_[layer][i], s.ridge_[layer][i + 1], u - float(i));
}

void Scenery::ridge_profile4(void *ctx, float az, bool landmarks, float out[4])  // (all four layers: the index once)
{
    const Scenery &s = *static_cast<const Scenery *>(ctx);
    float u = (az + PI) * (float(RIDGE_N) / TAU);
    u = u - floorf(u / float(RIDGE_N)) * float(RIDGE_N);
    const int i = std::min(int(u), RIDGE_N - 1);
    const float f = u - float(i);
    out[0] = mixf(s.ridge_[0][i], s.ridge_[0][i + 1], f);
    out[1] = mixf(s.ridge_[1][i], s.ridge_[1][i + 1], f);
    out[2] = landmarks ? mixf(s.ridge_[2][i], s.ridge_[2][i + 1], f) : -1.f;
    out[3] = out[2] > -0.5f ? mixf(s.ridge_[3][i], s.ridge_[3][i + 1], f) : 9.f;
}

void Scenery::build(World &world)
{
    sky_at_ = {1e9f, 0, 1e9f}, sky_next_ = -1, sky_have_ = false, ridge_dirty_ = true;  // (a new land: its own skyline)
    rock_blocks_.forget();
    ridge_a_ = ridge_b_ = ridge_k_ = -1;
    sky_.set_profile(ridge_profile, this);
    sky_.set_profile4(ridge_profile4);
    sky_.set_cover(cover_);
    sky_.make_clouds(world.seed() + 99, 7);
    for (int k = 0; k < NKINDS; ++k) {
        build_prop(props_[k], k);
        fit(props_[k]);
    }
    // the named places' own looks: those of this land's places (a land of mixed places draws any of its region's
    // names), each where the name's kind is the place's; the others' memory given back
    bool need[NLOOK] = {};
    for (int s = 0; s < MAX_SITES; ++s) {
        const int look = s < world.site_count() ? site_look(world.site(s).name) : L_KIND;
        site_look_[s] = uint8_t(s < world.site_count() && LOOK_KIND[look] == world.site(s).kind ? look : L_KIND);
        need[site_look_[s]] = true;
    }
    for (int k = 0; k < NLOOK; ++k) {
        build_look(looks_[k], need[k] ? k : L_KIND);
        fit(looks_[k]);
    }
    build_gate(gate_open_, true);
    build_gate(gate_shut_, false);
    {
        // an old work truck stuck in the mud (a recovery job): faded yellow, its wheels sunk
        Model &m = stranded_;
        m.clear();
        const uint32_t paint = 0xC89A3C;
        m.box({-0.95f, 0.5f, -2.3f}, {0.95f, 1.15f, 2.3f}, paint, 0.2f, 0xD8B25A);
        const V3 A[4] = {{-0.9f, 1.15f, -0.2f}, {0.9f, 1.15f, -0.2f}, {0.9f, 1.15f, 1.2f}, {-0.9f, 1.15f, 1.2f}};
        const V3 B[4] = {{-0.8f, 1.95f, -0.15f}, {0.8f, 1.95f, -0.15f}, {0.8f, 1.95f, 0.75f}, {-0.8f, 1.95f, 0.75f}};
        const int cab = m.loft(A, B, 4, paint, 0.2f, paint, 0xD8B25A);
        V3 q[4] = {{-0.7f, 1.3f, 1.18f}, {0.7f, 1.3f, 1.18f}, {0.62f, 1.85f, 0.78f}, {-0.62f, 1.85f, 0.78f}};
        m.decal(m.face(cab, 4), q, 4, 0x1E2226, 0.3f);
        for (int k = 0; k < 4; ++k) {  // its wheels
            const float x = (k & 1) ? 0.98f : -0.98f, z = (k & 2) ? 1.45f : -1.45f;
            m.box({x - 0.17f, 0.05f, z - 0.42f}, {x + 0.17f, 0.9f, z + 0.42f}, 0x2A2C2E, 0.3f);
        }
        m.box({-0.85f, 0.95f, 2.3f}, {0.85f, 1.1f, 2.4f}, 0x6E6A62, 0.4f);  // a bumper to hook on
    }
    for (int k = 0; k < 4; ++k) {
        // a gale's fallen trunk, a pine's (dark bark, green needles) and a birch's (white bark, autumn's gold): its root
        // plate torn up on end, the trunk lying along +z on the ground, three snapped limbs, its crown crushed flat; and
        // each plainer for past 15 m (k 2, 3), where its limbs are a pixel or two thick: a six-sided plate, no limbs, the
        // crown one heap
        const bool plain = k >= 2;
        Model &m = plain ? fallen_far_[k & 1] : fallen_[k];
        m.clear();
        const uint32_t bark = k & 1 ? 0xD8D4C8 : 0x6A4C36, limb = k & 1 ? 0x8C8478 : 0x5A402E;
        static uint32_t leaf;
        leaf = k & 1 ? 0xC88A28 : 0x2E5530;
        V3 A[8], B[8];
        const int plate = plain ? 6 : 8;
        for (int i = 0; i < plate; ++i) {  // (the root plate: earth and roots, on end)
            const float a = float(i) * TAU / float(plate) + 0.2f, r = 1.05f * (0.85f + 0.15f * float(i & 1));
            A[i] = {r * cosf(a), 0.5f + r * sinf(a), -0.3f}, B[i] = {0.85f * r * cosf(a), 0.5f + 0.85f * r * sinf(a), 0.08f};
        }
        m.loft(A, B, plate, 0x4E3A28, 0.05f, 0x5C4632, 0x4E3A28);
        for (int i = 0; i < 6; ++i) {  // (the trunk: thick at the root, lying on the ground)
            const float a = float(i) * TAU / 6;
            A[i] = {0.3f * cosf(a), 0.3f + 0.3f * sinf(a), 0.05f}, B[i] = {0.16f * cosf(a), 0.16f + 0.16f * sinf(a), 8.6f};
        }
        m.loft(A, B, 6, bark, 0.1f, bark, 0xC9A878);
        static constexpr float LIMB[3][4] = {{3.6f, 1, 0.9f, 1.1f}, {5.2f, -1, 1.1f, 0.8f}, {6.8f, 1, 0.7f, 1.3f}};  // along, side, up, out
        for (int l = plain ? 3 : 0; l < 3; ++l) {  // (snapped limbs)
            const float *b = LIMB[l];
            const float z = b[0], s = b[1];
            const V3 base{s * 0.12f, 0.32f, z}, tip{s * (0.15f + b[3]), 0.32f + b[2], z + 0.5f};
            const V3 Q[4] = {{-0.07f, -0.07f, 0}, {0.07f, -0.07f, 0}, {0.07f, 0.07f, 0}, {-0.07f, 0.07f, 0}};
            V3 qa[4], qb[4];
            for (int i = 0; i < 4; ++i) {
                qa[i] = base + Q[i], qb[i] = tip + Q[i] * 0.6f;
            }
            m.loft(qa, qb, 4, limb, 0.05f, limb, 0xC9A878);
        }
        // (side, along, up, wide; the last the three as one heap, the plain one's)
        static constexpr float CROWN[4][4] = {{-0.5f, 8.7f, 1.0f, 1.3f}, {0.6f, 9.3f, 0.9f, 1.2f}, {0.f, 10.1f, 0.8f, 1.0f}, {0.05f, 9.4f, 1.0f, 1.65f}};
        for (int h = plain ? 3 : 0; h < (plain ? 4 : 3); ++h) {  // (its crown: crushed flat)
            const float *c = CROWN[h];
            V3 p[9];
            for (int i = 0; i < 8; ++i) {
                const float a = float(i) * TAU / 8 + 0.3f * c[0];
                p[i] = {c[0] + c[3] * cosf(a), 0.1f + (i & 1 ? 0.25f : 0.f) * c[2], c[1] + 0.8f * c[3] * sinf(a)};
            }
            p[8] = {c[0], c[2], c[1]};
            m.hull(p, 9, rock_color, &leaf);
        }
        fit(m);
    }
    {
        // a cabin put back in use: fresh boards, a mended roof, a lamp, fuel drums and a pennant
        Model &m = cabin_open_;
        m.clear();
        house(m, 4.0f, 2.4f, 3.4f, 0x94683E, 0x3E6A4A, true);
        m.box({1.0f, 2.4f, -1.0f}, {1.5f, 4.0f, -0.5f}, 0x7A746A, 0.05f);  // the chimney
        for (const KitBox &b : KIT) {  // fuel drums, a pennant on its pole
            m.box(b.lo, b.hi, b.col, b.gloss);
        }
    }
    {
        // a trailhead: a board on two posts, an orange arrow on it, a flag above
        Model &m = trailhead_;
        m.clear();
        post(m, {-0.7f, 0, 0}, 0.07f, 2.1f, WOOD_DARK);
        post(m, {0.7f, 0, 0}, 0.07f, 2.6f, WOOD_DARK);
        const int board = m.box({-0.85f, 1.15f, -0.05f}, {0.85f, 1.95f, 0.05f}, 0x8A6A48, 0.1f);
        for (int f : {
                    4, 5
                }) {
            const float z = f == 4 ? -0.05f : 0.05f;
            V3 q[4] = {{-0.6f, 1.45f, z}, {0.3f, 1.45f, z}, {0.3f, 1.65f, z}, {-0.6f, 1.65f, z}};
            m.decal(m.face(board, f), q, 4, ORANGE, 0.3f);
            V3 tip[3] = {{0.3f, 1.3f, z}, {0.65f, 1.55f, z}, {0.3f, 1.8f, z}};
            m.decal(m.face(board, f), tip, 3, ORANGE, 0.3f);
        }
        m.box({0.74f, 2.05f, -0.02f}, {1.35f, 2.5f, 0.02f}, ORANGE, 0.2f);
    }
}

// A meteorite: a dark, glassy stone half in the ground, glowing violet-blue,
// sparks rising off it; it rises as the winch pulls it out.
void Scenery::draw_meteor(uint16_t *fb, const Camera &cam, World &w, const View &v, int i, float dist)
{
    const Meteorite &m = v.meteors[i];
    const float r = 0.35f + 0.22f * m.size;
    const V3 c{m.p.x, w.hf.ground(m.p.x, m.p.z).h - r * (0.45f - 0.5f * m.pull), m.p.z};
    const float pulse = 0.7f + 0.3f * sinf(v.time * 3 + float(i));
    cam.glow_at(fb, c + V3{0, r * 0.4f, 0}, r * (2.2f + v.dusk), rgb(int(70 * pulse), int(60 * pulse), int(150 * pulse)), 0.25f, 30);
    ball(c, r, r * 0.8f, 0x2A2440, uint32_t(i * 977 + 13), dist > 8);
    for (int k = 0; k < nf3_; ++k) {  // its cracks glow
        if (hash2(i, k, 5) > 0.6f) {
            f3_[k].col = 0x9A8CFF;
        }
    }
    solid(fb, cam, v.light, 0.6f, 0.3f, dist);
    for (int k = 0; k < 4; ++k) {  // sparks rising off it
        const float t = fmodf(v.time * 0.7f + float(k) * 0.25f, 1.f), a = float(k) * 2.3f + float(i);
        const V3 sp = c + V3{0.3f * cosf(a) * (1 - t), r + t * 1.6f, 0.3f * sinf(a) * (1 - t)};
        P2 s;
        if (cam.screen(sp, &s)) {
            dot_px(fb, s.x, s.y, mix565(rgb(200, 190, 255), rgb(120, 100, 220), int(t * 32)), 1);
        }
    }
}

// A crate someone left: weathered planks, a rope round it, now and then a glint.
void Scenery::draw_crate(uint16_t *fb, const Camera &cam, World &w, const View &v, int i, float dist)
{
    const V3 c = w.crate(i);
    const V3 base{c.x, w.hf.ground(c.x, c.z).h - 0.05f, c.z};
    prism(base, 0.55f, 0.8f, 4, 0xC8985A, 0.4f);
    solid(fb, cam, v.light, 0, 0, dist);
    prism(base + V3{0, 0.34f, 0}, 0.57f, 0.13f, 4, 0xF07A2A);  // an orange strap round it: easy to spot
    solid(fb, cam, v.light, 0, 0.2f, dist);
    if (v.dusk > 0.3f) {
        cam.glow_at(fb, base + V3{0, 0.5f, 0}, 0.6f, rgb(150, 90, 30), 0.3f, 12);
    }
    const float t = fmodf(v.time * 0.6f + float(i) * 0.37f, 1.f);
    if (t < 0.12f) {  // a glint off a buckle
        P2 s;
        if (cam.screen(base + V3{0.25f, 0.8f, 0.25f}, &s)) {
            const int k = int(32 * (1 - fabsf(t - 0.06f) / 0.06f));
            const uint16_t g = mix565(rgb(200, 180, 120), rgb(255, 255, 240), std::clamp(k, 0, 32));
            line(fb, s.x - 3, s.y, s.x + 3, s.y, g);
            line(fb, s.x, s.y - 3, s.x, s.y + 3, g);
        }
    }
    if (w.crate_climb(i)) {
        draw_pennant(fb, cam, w, v, i, dist);
    }
}

// A crate up a climb from far off: its pole and a red pennant, swaying, in the haze as far things are.
void Scenery::draw_pennant(uint16_t *fb, const Camera &cam, World &w, const View &v, int i, float dist)
{
    const V3 c = w.crate(i);
    const V3 base{c.x + 0.7f, w.hf.ground(c.x + 0.7f, c.z).h, c.z};
    P2 a, b;
    if (!cam.screen(base, &a) || !cam.screen(base + V3{0, 3.2f, 0}, &b)) {
        return;
    }
    // (red, to stand out from sand and grass alike; dimmed at night as the land is; never less than ~3 px)
    const float fog = v.light.fog(dist), dark = 1 - 0.6f * v.dusk;
    const uint16_t pole = to565(mixc(C3{236, 232, 222} * dark, c3(v.light.haze), fog)), flag = to565(mixc(C3{232, 44, 40} * dark, c3(v.light.haze), fog));
    line(fb, a.x, a.y, b.x, b.y, pole);
    const float h = std::max(3.f, (a.y - b.y) * 0.3f), sway = sinf(v.time * 2.1f + float(i)) * h * 0.25f;
    for (int r = 0; r < int(h); ++r) {  // (a small triangle off the pole's top)
        const float k = 1 - float(r) / h;
        line(fb, b.x + 1, b.y + float(r), b.x + 1 + k * h * 1.6f + sway * k, b.y + float(r) + sway * 0.2f, flag);
    }
}

// A trail's flag: a post with a pennant (the next one bright, with a glow); flag 0, the trailhead's sign.
void Scenery::draw_flag(uint16_t *fb, const Camera &cam, World &w, const View &v, int trail, int flag, float dist)
{
    const Challenge &ch = w.challenge(trail);
    const V3 base{ch.flag[flag].x, w.hf.ground(ch.flag[flag].x, ch.flag[flag].z).h, ch.flag[flag].z};
    const bool done = v.trails_done >> trail & 1, next = v.trail == trail && flag == v.trail_next;
    if (flag == 0) {
        const V3 to = ch.flag[1] - ch.flag[0];
        const float yaw = atan2f(to.x, to.z) + PI / 2;  // the board faces along the way in
        const Xf xf{base, {cosf(yaw), 0, -sinf(yaw)}, {0, 1, 0}, {sinf(yaw), 0, cosf(yaw)}};
        PropShader sh;
        sh.L = &v.light;
        sh.snow = ch.region == SNOW ? 1.f : 0;
        frame_.clear();
        ModelDrawOpts o;
        o.outline = 0;
        draw_model(fb, cam, v.light, trailhead_, xf, frame_, sh, o, nullptr, nullptr, nullptr);
        if (!done && v.trail != trail && dist < 60) {
            cam.glow_at(fb, base + V3{0, 2.3f, 0}, 0.5f, rgb(160, 90, 30), 0.3f, 14);
        }
        return;
    }
    const float wave = sinf(v.time * 5 + float(flag)) * 0.08f;
    const uint32_t col = next ? (int(v.time * 3) & 1 ? 0xFFB050 : 0xFF6A2B) : flag == ch.n - 1 ? 0x58C060 : 0xE0602A;
    prism(base, 0.045f, 2.2f, 4, 0xD8D0C0);
    solid(fb, cam, v.light, 0, 0, dist);
    const V3 top = base + V3{0, 2.2f, 0}, side = norm(cross(V3{0, 1, 0}, cam.fwd));
    const V3 tri[3] = {top, top + side * 0.7f + V3{0, -0.22f + wave, 0}, top + V3{0, -0.5f, 0}};
    cam.poly_world(fb, tri, 3, v.light.px(col, norm(cam.pos - top), top, cam.pos, 0, next ? 0.6f : 0.2f));
    if (next) {
        cam.glow_at(fb, top + V3{0, -0.2f, 0}, 0.6f, rgb(200, 110, 40), 0.3f, 18);
    }
}

// A summit: a cairn of three stones and a pole with a pennant (blue till reached, then green).
void Scenery::draw_summit(uint16_t *fb, const Camera &cam, World &w, const View &v, int i, float dist)
{
    const V3 b = w.summit(i);
    const uint32_t stone = w.landform(i).region == DESERT ? 0xB06A48 : 0x8C887E;
    ball(b + V3{0, 0.25f, 0}, 0.95f, 0.55f, stone, uint32_t(i * 31 + 1), true);
    ball(b + V3{0.1f, 0.85f, 0.05f}, 0.62f, 0.42f, mixhex(stone, 0xFFFFFF, 0.08f), uint32_t(i * 31 + 2), true);
    ball(b + V3{-0.05f, 1.3f, 0}, 0.38f, 0.3f, stone, uint32_t(i * 31 + 3), true);
    prism(b + V3{0, 1.4f, 0}, 0.05f, 3.4f, 4, 0xD8D0C0);
    solid(fb, cam, v.light, 0, 0, dist);
    const float wave = sinf(v.time * 4 + float(i)) * 0.1f;
    const V3 top = b + V3{0, 4.8f, 0}, side = norm(cross(V3{0, 1, 0}, cam.fwd));
    const V3 tri[3] = {top, top + side * 1.1f + V3{0, -0.3f + wave, 0}, top + V3{0, -0.75f, 0}};
    const uint32_t col = (v.summits_done >> i & 1) ? 0x58C060 : 0x4A8CFF;
    cam.poly_world(fb, tri, 3, v.light.px(col, norm(cam.pos - top), top, cam.pos, 0, 0.3f));
}

// A trail's fill over a ravine: a timber rail either side of it on posts, two bars high, the length of the gap (in the
// desert's sun bleached grey, in the snow dark and capped white), so a crossing reads from afar and the edge at night.
void Scenery::draw_bridge(uint16_t *fb, const Camera &cam, World &w, const View &v, int i, float dist)
{
    const Crossing &x = w.crossing(i);
    const int reg = w.brk(x.brk).region;
    const V3 way{x.dx, 0, x.dz}, side{x.dz, 0, -x.dx};
    const uint32_t post = reg == DESERT ? 0x9C8468 : reg == SNOW ? 0x4E3A2A : 0x6E5034, bar = reg == DESERT ? 0xB49C7E : reg == SNOW ? 0x6A503A : 0x8A6A48;
    const int n = x.span > 8 ? 4 : 3;  // posts a side
    for (int s = -1; s <= 1; s += 2) {
        V3 top[4];
        for (int k = 0; k < n; ++k) {
            const float u = -x.span + 2 * x.span * float(k) / float(n - 1);
            const V3 at = x.p + way * u + side * (3.1f * float(s));
            const V3 base{at.x, w.hf.ground(at.x, at.z).h - 0.1f, at.z};
            prism(base, 0.09f, 1.05f, 4, post);
            if (reg == SNOW) {
                prism(base + V3{0, 1.05f, 0}, 0.1f, 0.1f, 4, 0xF2F6FA);  // (snow on its top)
            }
            top[k] = base + V3{0, 1.0f, 0};
        }
        const V3 inner = x.p + V3{0, 1, 0}, outer = x.p + side * (12.f * float(s)) + V3{0, 1, 0};
        for (int k = 0; k + 1 < n; ++k) {
            static const float BARS[2] = {0.f, -0.45f};  // (the top bar and the middle one: each a plank, a face out and a face in)
            for (float y : BARS) {
                const V3 a = top[k] + V3{0, y, 0}, b = top[k + 1] + V3{0, y, 0}, lo{0, -0.16f, 0};
                f3({a, b, b + lo, a + lo}, inner, bar);
                f3({a, b, b + lo, a + lo}, outer, bar);
            }
        }
    }
    solid(fb, cam, v.light, 0, 0, dist);
}

// A trail's marker, a lamp to steer by: in the woods a wooden post with a lantern on top, on the mesas a cairn with
// one on its top stone, in the snow a tall pole whose red tip is the lamp. They light at dusk (warm, the snow's red)
// with a halo, so a trail at night is a line of lights; by day the glass is dark and catches the headlamps.
// Far off: a stroke and a fleck of its lamp (bright through the haze once lit).
void Scenery::draw_post(uint16_t *fb, const Camera &cam, World &w, const View &v, int i, float dist)
{
    const V3 b{w.post(i).x, w.hf.ground(w.post(i).x, w.post(i).z).h, w.post(i).z};
    const int reg = region_at(b.z);
    const float tall = post_lamp_height(reg);
    const V3 lamp = b + V3{0, tall, 0};  // the lamp's glass
    const float on = smoothstep(0.3f, 0.55f, std::max(v.dusk, 0.8f * v.weather.storm));  // (and in a storm's gloom)
    const bool snow = reg == SNOW;
    const C3 lit_col = snow ? C3{255, 70, 54} : C3{255, 204, 120};
    const uint32_t stem = snow ? 0x2E2E34 : reg == DESERT ? 0xB06A48 : 0x6E5034, iron = 0x2C2824;
    const float k = std::min(1.f, on + v.light.lamp_at(lamp));  // (by day the headlamps can't, but at dusk they add)
    if (dist > 36) {  // far: a stroke, its lamp a fleck (in the haze as far things are, until it is lit)
        P2 a, t;
        if (!cam.screen(b, &a) || !cam.screen(lamp, &t)) {
            return;
        }
        const float fog = v.light.fog(dist), dark = 1 - 0.6f * v.dusk;
        const uint16_t pole = to565(mixc(c3(stem) * dark, c3(v.light.haze), fog));
        line(fb, a.x, a.y, t.x, t.y, pole);  // (two pixels wide: it holds up as a mark to steer by)
        line(fb, a.x + 1, a.y, t.x + 1, t.y, pole);
        const C3 glass = mixc(c3(snow ? 0xD8382A : 0xF2EEE4) * dark, lit_col, on);
        const uint16_t c = to565(mixc(glass, c3(v.light.haze), fog * (0.85f - 0.6f * on)));
        line(fb, t.x, t.y, t.x, t.y + 1, c);
        line(fb, t.x + 1, t.y, t.x + 1, t.y + 1, c);
        if (on > 0.05f) {
            cam.glow_at(fb, lamp, 0.9f, to565(lit_col * (0.55f * on * (1 - 0.5f * fog))), 0.4f, 5);
        }
        return;
    }
    switch (reg) {
    case DESERT:
        ball(b + V3{0, 0.2f, 0}, 0.42f, 0.26f, 0xB06A48, uint32_t(i * 7 + 1), true);
        ball(b + V3{0.04f, 0.55f, 0}, 0.3f, 0.2f, 0xA45E40, uint32_t(i * 7 + 2), true);
        ball(b + V3{0, 0.84f, 0.02f}, 0.2f, 0.15f, 0xEFE8DA, uint32_t(i * 7 + 3), true);
        prism(lamp + V3{0, -0.11f, 0}, 0.07f, 0.05f, 4, iron);  // the lantern's foot on the top stone
        break;
    case SNOW:
        prism(b, 0.05f, tall - 0.45f, 4, stem);
        prism(b + V3{0, tall - 0.45f, 0}, 0.05f, 0.38f, 4, 0xD8382A);
        break;
    default:
        prism(b, 0.09f, tall - 0.12f, 4, stem);
        prism(lamp + V3{0, -0.12f, 0}, 0.1f, 0.05f, 4, iron);  // the lantern's foot
    }
    if (!snow) {  // the lantern's hood
        prism(lamp + V3{0, 0.07f, 0}, 0.1f, 0.05f, 4, iron, 0.03f);
    }
    solid(fb, cam, v.light, 0, 0, dist);
    // the glass: dark by day (a glint of the sky in it), lit at dusk
    if (snow) {
        prism(lamp + V3{0, -0.07f, 0}, 0.055f, 0.12f, 4, 0xF04838);
    } else {
        prism(lamp + V3{0, -0.07f, 0}, 0.075f, 0.14f, 4, 0xF6D690);
    }
    solid(fb, cam, v.light, 0.6f, std::max(on, 0.15f), dist);
    if (k > 0.02f) {
        cam.glow_at(fb, lamp, 0.2f + 0.45f * k, to565(lit_col * (0.75f * k)), 0.5f, 5 + 13 * k);
    }
}

// A wreck being salvaged: the old truck where it is now, turned to the hitch, sitting level on its wheels; on the
// strap, a dark line from the truck's hitch to its front.
void Scenery::draw_tow(uint16_t *fb, const Camera &cam, World &w, const View &v)
{
    const V3 p{v.tow_p.x, w.hf.ground(v.tow_p.x, v.tow_p.z).h - 0.05f, v.tow_p.z};
    const float yaw = v.tow_yaw;
    const Xf xf{p, {cosf(yaw), 0, -sinf(yaw)}, {0, 1, 0}, {sinf(yaw), 0, cosf(yaw)}};
    PropShader sh;
    sh.L = &v.light;
    sh.snow = region_at(p.z) == SNOW ? 1.f : 0;
    sh.dusk = v.dusk;
    frame_.clear();
    ModelDrawOpts o;
    o.outline = 0;
    const int look = v.tow >= 0 ? int(site_look_[v.tow]) : int(L_KIND);  // (a named wreck: its own)
    draw_model(fb, cam, v.light, looks_[look].parts.empty() ? props_[WRECK] : looks_[look], xf, frame_, sh, o, nullptr, nullptr, nullptr);
    if (v.tow_strap) {
        const V3 front = xf.at({0, 0.45f, tow_nose(look)});
        cam.edge_world(fb, v.tow_hitch, front, v.light.px(0x2A2622, {0, 1, 0}, front, cam.pos));
        cam.edge_world(fb, v.tow_hitch + V3{0, 0.03f, 0}, front + V3{0, 0.03f, 0}, v.light.px(0x6A5A40, {0, 1, 0}, front, cam.pos));
    }
}

// A gale's fallen trunk: lying from its root plate to its crown along the ground between them.
void Scenery::draw_fallen(uint16_t *fb, const Camera &cam, World &w, const View &v)
{
    const V3 a{v.fallen_root.x, w.hf.ground(v.fallen_root.x, v.fallen_root.z).h - 0.05f, v.fallen_root.z};
    const V3 b{v.fallen_top.x, w.hf.ground(v.fallen_top.x, v.fallen_top.z).h - 0.05f, v.fallen_top.z};
    Xf xf;
    xf.o = a, xf.z = norm(b - a);
    xf.x = norm(cross(V3{0, 1, 0}, xf.z)), xf.y = cross(xf.z, xf.x);
    PropShader sh;
    sh.L = &v.light;
    sh.snow = 0;
    sh.dusk = v.dusk;
    frame_.clear();
    ModelDrawOpts o;
    o.outline = 0;
    const V3 c = cam.pos - a, ab = b - a, off = c - ab * clampf(dot(c, ab) / std::max(dot(ab, ab), 1e-3f), 0, 1);
    const bool plain = dot(off, off) > 15 * 15;  // (past 15 m from its nearest point: the plainer one)
    draw_model(fb, cam, v.light, (plain ? fallen_far_ : fallen_)[v.fallen_kind & 1], xf, frame_, sh, o, nullptr, nullptr, nullptr);
}

// An animal: a box of a body, a head, legs that swing as it runs (lines), ears, a tail, antlers or horns (a tortoise:
// a domed shell, drawn in when it is scared).
void Scenery::blob_shadow(uint16_t *fb, const Camera &cam, World &w, const Light &l, V3 base, float rr, float height)
{
    static constexpr float C8[8] = {1, 0.7071f, 0, -0.7071f, -1, -0.7071f, 0, 0.7071f}, S8[8] = {0, 0.7071f, 1, 0.7071f, 0, -0.7071f, -1, -0.7071f};
    const V3 sf = norm(V3{l.sun.x, 0, l.sun.z} + V3{1e-4f, 0, 0});
    const V3 away = sf * -std::min(2.5f, height * 0.5f / std::max(0.25f, l.sun.y));
    V3 q[8];
    for (int k = 0; k < 8; ++k) {  // (the half turned from the sun carried out along it: a round end at each side)
        const V3 d{C8[k], 0, S8[k]};
        const V3 p = base + d * rr + (dot(d, sf) < -0.01f ? away : V3{0, 0, 0});
        q[k] = {p.x, w.hf.ground(p.x, p.z).h + 0.05f, p.z};
    }
    cam.tint_world(fb, q, 8, 0, int(9 * l.sun_k + 2));
}

// (over the land it stands on, as a rock is: drawn after the cells under it, nose to tail; keyed as itself, the far
// half of a 4 m cell drawn after it covered its legs and body)
float Scenery::animal_key(const Camera &cam, const World &w, const Animal &a) const
{
    float d = cam.to_cam(a.p + V3{0, 0.5f, 0}).z;
    const AnimalShape &sh = ANIMAL_SHAPES[a.kind % NSPECIES];
    const V3 along = V3{sinf(a.yaw), 0, cosf(a.yaw)} * (sh.len + 1.8f * sh.head);
    constexpr int G = 2 * BIG_R + 1;
    for (int k = -1; k <= 1; ++k) {
        const V3 q = a.p + along * float(k);
        const int bi = int(floorf(q.x / (2 * CELL))), bj = int(floorf(q.z / (2 * CELL)));
        const bool small = std::abs(bi - small_ci_) <= small_r_ && std::abs(bj - small_cj_) <= small_r_ && small_[(bj - small_cj_ + BIG_R) * G + (bi - small_ci_ + BIG_R)];
        const int i = int(floorf(q.x / CELL)), j = int(floorf(q.z / CELL));
        const V3 mid = small ? V3{(float(i) + 0.5f) * CELL, w.hf.vh(i, j), (float(j) + 0.5f) * CELL}
                       : V3{(float(bi) + 0.5f) * 2 * CELL, w.hf.vh(bi * 2 + 1, bj * 2 + 1), (float(bj) + 0.5f) * 2 * CELL};
        d = std::min(d, cam.to_cam(mid).z - 0.01f);
    }
    return d;
}

void Scenery::draw_animal(uint16_t *fb, const Camera &cam, World &w, const View &v, const Animal &a, float dist)
{
    const AnimalShape &sh = ANIMAL_SHAPES[a.kind % NSPECIES];
    const float hip = ANIMAL_HIP[a.kind % NSPECIES];
    if (dist < 30) {  // its shadow (it would float without)
        blob_shadow(fb, cam, w, v.light, a.p, (sh.len + sh.wide) * 0.55f, hip + sh.tall);
    }
    const V3 f{sinf(a.yaw), 0, cosf(a.yaw)}, r{f.z, 0, -f.x}, up{0, 1, 0};
    const float hop = (a.kind == JACKRABBIT || a.kind == HARE) && a.speed > 1 ? fabsf(sinf(a.phase)) * 0.25f : 0;
    const V3 c = a.p + up * (hip + hop);
    const bool shell = a.kind == TORTOISE, drawn_in = shell && a.flee > 0;  // (a tortoise scared: no head nor legs)
    auto box = [&](V3 m, float hl, float hh, float hw, uint32_t col) {
        V3 p[8];
        for (int k = 0; k < 8; ++k) {
            p[k] = m + f * ((k & 1) ? hl : -hl) + up * ((k & 2) ? hh : -hh) + r * ((k & 4) ? hw : -hw);
        }
        f3({p[0], p[1], p[3], p[2]}, m, col), f3({p[4], p[6], p[7], p[5]}, m, col);  // the sides
        f3({p[2], p[3], p[7], p[6]}, m, col), f3({p[0], p[4], p[5], p[1]}, m, col);  // top, bottom
        f3({p[1], p[5], p[7], p[3]}, m, col), f3({p[0], p[2], p[6], p[4]}, m, col);  // front, back
    };
    box(c, sh.len, sh.tall, sh.wide, sh.col);
    const bool low = a.kind == BOAR || shell;  // (the head carried low)
    const V3 neck = c + f * (sh.len + sh.head * 0.6f) + up * (sh.tall * (low ? 0.1f : 0.9f) - (a.speed < 0.2f && !low ? 0.35f * sh.tall : 0));
    if (shell) {  // the shell's dome, its plates darker
        box(c + up * (sh.tall * 1.6f), sh.len * 0.72f, sh.tall * 0.6f, sh.wide * 0.72f, mixhex(sh.col, 0x2A2410, 0.3f));
    }
    if (!drawn_in) {
        box(neck, sh.head * 1.2f, sh.head, sh.head * 0.85f, shell ? sh.belly : sh.col);
    }
    solid(fb, cam, v.light, 0, 0, dist);
    const uint16_t dark = v.light.px(mixhex(sh.col, 0x201810, 0.5f), up, c, cam.pos);
    const float swing = a.speed > 0.2f ? sinf(a.phase) * std::min(0.5f, a.speed * 0.08f) : 0;
    for (int k = 0; k < 4 && !drawn_in; ++k) {  // legs: front pair and back pair swing opposite
        const float along = (k < 2 ? 0.8f : -0.8f) * sh.len, side = (k & 1 ? 0.7f : -0.7f) * sh.wide;
        const float sw = (k < 2 ? swing : -swing) * ((k & 1) ? 1.f : -1.f);
        const V3 top = c + f * along + r * side - up * sh.tall;
        cam.edge_world(fb, top, a.p + up * hop + f * (along + sw * hip) + r * side, dark);
    }
    const V3 head_top = neck + up * sh.head;
    if (sh.ears) {
        const float el = sh.ears == 2 ? sh.head * 2.6f : sh.head * 0.9f;
        cam.edge_world(fb, head_top + r * sh.head * 0.5f, head_top + r * sh.head * 0.7f + up * el - f * el * 0.3f, dark);
        cam.edge_world(fb, head_top - r * sh.head * 0.5f, head_top - r * sh.head * 0.7f + up * el - f * el * 0.3f, dark);
        if (sh.ears == 3) {  // (a lynx's black tufts, straight up off their tips)
            const uint16_t tuft = v.light.px(0x1A1612, up, c, cam.pos);
            for (int s = -1; s <= 1; s += 2) {
                const V3 tip = head_top + r * (sh.head * 0.7f * float(s)) + up * el - f * el * 0.3f;
                cam.edge_world(fb, tip, tip + up * (sh.head * 0.6f), tuft);
            }
        }
    }
    if (sh.horns == 1 && (a.p.x > 0) == (a.p.z > 0)) {  // (some of the deer: a stag's antlers)
        for (int s = -1; s <= 1; s += 2) {
            const V3 b = head_top + r * (sh.head * 0.4f * float(s)), t = b + up * 0.45f + r * (0.18f * float(s)) - f * 0.1f;
            cam.edge_world(fb, b, t, dark);
            cam.edge_world(fb, b + (t - b) * 0.5f, b + (t - b) * 0.5f + f * 0.16f + up * 0.08f, dark);
        }
    } else if (sh.horns == 2) {
        for (int s = -1; s <= 1; s += 2) {
            cam.edge_world(fb, head_top + r * (sh.head * 0.4f * float(s)), head_top + r * (sh.head * 0.5f * float(s)) + up * 0.12f - f * 0.22f, dark);
        }
    } else if (sh.horns == 3) {  // an elk's: a long beam swept back, three tines forward off it
        for (int s = -1; s <= 1; s += 2) {
            const V3 b = head_top + r * (sh.head * 0.4f * float(s)), t = b + up * 0.85f + r * (0.32f * float(s)) - f * 0.45f;
            cam.edge_world(fb, b, t, dark);
            for (int k = 1; k <= 3; ++k) {
                const V3 on = b + (t - b) * (float(k) * 0.25f);
                cam.edge_world(fb, on, on + f * 0.24f + up * 0.1f, dark);
            }
        }
    }
    // by night, caught in the headlamps: two eyes shine back (green-white; a fox's and a coyote's yellower)
    const V3 eyes = neck + f * (sh.head * 1.15f) + up * (sh.head * 0.3f);
    const float k = v.light.lamp_at(eyes);
    if (k > 0.05f && dot(f, cam.pos - eyes) > 0 && !drawn_in) {
        const uint16_t shine = a.kind == FOX || a.kind == COYOTE || a.kind == LYNX ? rgb(255, 235, 140) : rgb(215, 255, 200);
        for (int s = -1; s <= 1; s += 2) {
            cam.glow_at(fb, eyes + r * (sh.head * 0.42f * float(s)), 0.05f + 0.05f * k, shine, 0.7f, 2 + 4 * k);
        }
    }
    const V3 rump = c - f * sh.len + up * sh.tall * 0.5f;
    const uint16_t tail = v.light.px(sh.tail == 2 ? mixhex(sh.col, 0xFFFFFF, 0.15f) : sh.belly, up, c, cam.pos);
    cam.edge_world(fb, rump, rump - f * (sh.tail == 2 ? sh.len * 1.1f : sh.len * 0.25f) - up * (sh.tail == 2 ? sh.tall * 0.8f : 0), tail);
    if (sh.tail == 2) {
        cam.edge_world(fb, rump + up * 0.03f, rump - f * sh.len * 1.05f - up * sh.tall * 0.7f + up * 0.03f, tail);
    }
}

// A lightning bolt in the strike's first instant: from the cloud base down behind the land (drawn before the land,
// which hides its foot), jagged, a fork off it, a white core in a violet glow.
void Scenery::draw_bolt(uint16_t *fb, const Camera &cam, const View &v)
{
    const V3 fwd = norm(V3{cam.fwd.x, 0, cam.fwd.z} + V3{1e-4f, 0, 0}), right{fwd.z, 0, -fwd.x};
    const uint32_t sd = bolt_seed_;
    const V3 foot = cam.pos + fwd * 420 + right * ((hash2(int(sd), 1, 61) - 0.5f) * 520) + V3{0, -12, 0};
    P2 bottom, top;
    if (!cam.screen(foot, &bottom) || !cam.screen(foot + V3{0, 150, 0}, &top)) {
        return;
    }
    top.y = std::max(2.f, top.y);
    const uint16_t core = to565(C3{250, 250, 255}), glow = to565(mixc(C3{190, 175, 255}, c3(v.light.haze), 0.3f));
    auto stroke = [&](float x0, float y0, float x1, float y1) {
        line(fb, x0 + 1, y0, x1 + 1, y1, glow, cam.transposed);
        line(fb, x0 - 1, y0, x1 - 1, y1, glow, cam.transposed);
        line(fb, x0, y0, x1, y1, core, cam.transposed);
    };
    constexpr int SEGS = 9;
    float x = top.x, y = top.y, fork_x = 0, fork_y = 0;
    const float dy = (bottom.y - top.y) / float(SEGS);
    for (int k = 0; k < SEGS; ++k) {
        const float nx = x + (hash2(int(sd), k, 62) - 0.5f) * 16, ny = y + dy * (0.8f + 0.4f * hash2(int(sd), k, 63));
        stroke(x, y, nx, k == SEGS - 1 ? bottom.y : ny);
        if (k == 3) {
            fork_x = nx, fork_y = ny;
        }
        x = nx, y = ny;
    }
    const float side = hash2(int(sd), 9, 64) < 0.5f ? -1.f : 1.f;  // the fork: shorter, off to one side
    for (int k = 0; k < 4; ++k) {
        const float nx = fork_x + side * (5 + 6 * hash2(int(sd), k, 65)), ny = fork_y + dy * 0.7f;
        line(fb, fork_x, fork_y, nx, ny, k < 2 ? core : glow, cam.transposed);
        fork_x = nx, fork_y = ny;
    }
}

// ---- the land ------------------------------------------------------------------------------------
float Scenery::cloud_shadow(float x, float z) const
{
    if (cs_k_ <= 0) {
        return 0;
    }
    // value noise, ~46 m across, moving with the drift (its own floor: the library's is slow on the board)
    const float u = (x + cs_ox_) * (1 / 46.f), t = (z + cs_oz_) * (1 / 46.f);
    int iu = int(u), it = int(t);
    iu -= int(u < float(iu)), it -= int(t < float(it));
    float fu = u - float(iu), ft = t - float(it);
    fu = fu * fu * (3 - 2 * fu), ft = ft * ft * (3 - 2 * ft);
    const float n = mixf(mixf(hash2(iu, it, 131), hash2(iu + 1, it, 131), fu), mixf(hash2(iu, it + 1, 131), hash2(iu + 1, it + 1, 131), fu), ft);
    return cs_k_ * smoothstep(cs_thr_, cs_thr_ + 0.14f, n);
}

const uint16_t *Scenery::lit_cell(World &w, const View &v, const Camera &cam, int i, int j)
{
    const CellInfo &c = w.cell(i, j);
    if (c.lit_for != light_v_) {  // lit again only when the light has changed
        const Light &l = sky_light_;
        const int reg = region_at((float(j) + 0.5f) * CELL);
        // (the rain on it, and the ground soaked after: darker, a sheen)
        const float gloss = reg == SNOW ? 0.12f : 0, wet_ground = reg == SNOW || reg == DESERT ? 0 : std::max(v.weather.rain * 0.25f, w.wet * 0.3f);
        const V3 p00 = w.hf.vertex(i, j), p11 = w.hf.vertex(i + 1, j + 1);
        const V3 mids[2] = {(p00 + w.hf.vertex(i + 1, j) + p11) * (1.f / 3), (p00 + p11 + w.hf.vertex(i, j + 1)) * (1.f / 3)};
        for (int k = 0; k < 2; ++k) {
            uint32_t col = wet_ground > 0 ? mixhex(c.col[k], 0x2A2420, wet_ground) : c.col[k];
            // (a snowfall whitens the ground, the trails and all, till it settles; a sandstorm drifts sand over it)
            const float cover = reg == SNOW || reg == DESERT ? w.condition(c.mat[k], reg) : 0.f;
            if (cover > 0.02f) {
                col = mixhex(col, reg == SNOW ? 0xF2F5FA : 0xDDAE70, cover * (reg == SNOW ? 0.7f : 0.6f));
            }
            c.lit[k] = to565(l.lit(col, c.n[k], mids[k], cam.pos, gloss + wet_ground * 0.5f));
        }
        c.lit_for = light_v_;
    }
    return c.lit;
}

void Scenery::draw_cell(uint16_t *fb, const Camera &cam, World &w, const View &v, int i, int j, float dist)
{
    const Light &l = v.light;
    const CellInfo &c = w.cell(i, j);
    const V3 p00 = w.hf.vertex(i, j), p10 = w.hf.vertex(i + 1, j), p01 = w.hf.vertex(i, j + 1), p11 = w.hf.vertex(i + 1, j + 1);
    const V3 tris[2][3] = {{p00, p10, p11}, {p00, p11, p01}};
    const float x0 = float(i) * CELL, z0 = float(j) * CELL;
    const int reg = region_at(z0 + CELL / 2);
    lit_cell(w, v, cam, i, j);
    const uint16_t haze = to565(c3(l.haze));
    const int fog = int(l.fog(dist) * 32 + 0.5f);
    const float cloud = cloud_shadow(x0 + CELL / 2, z0 + CELL / 2);
    auto tri = [&](int k) {  // (a cloud's shadow on it; the truck's lamps; then the haze)
        const uint16_t sc = shaded(c.lit[k], cloud);
        const uint16_t lc = l.lamps_on() ? l.lamp565(sc, (tris[k][0] + tris[k][1] + tris[k][2]) * (1.f / 3)) : sc;
        cam.poly_world(fb, tris[k], 3, fog > 0 ? mix565(lc, haze, fog) : lc);
    };
    if (!c.wet) {
        tri(0);
        tri(1);
    } else {
        // (the surface slopes along the river, from its level at this cell's one edge to the other's: no steps)
        const float w0 = w.river_top(reg, x0), w1 = w.river_top(reg, x0 + CELL);
        auto wl = [&](float x) {
            return w0 + (w1 - w0) * (x - x0) * (1 / CELL);
        };
        C3 wc{0, 0, 0};  // (the water's colour: its foam's too)
        for (int pass = 0; pass < 2; ++pass) {
            for (int k = 0; k < 2; ++k) {
                const V3 ctr = (tris[k][0] + tris[k][1] + tris[k][2]) * (1.f / 3);
                if ((pass == 0) == (ctr.y < wl(ctr.x))) {
                    tri(k);
                }
            }
            if (pass == 1) {
                break;
            }
            if (reg != SNOW) {  // water over what is under it, the sky in it, glints running downstream
                V3 q[4] = {{x0, w0, z0}, {x0 + CELL, w1, z0}, {x0 + CELL, w1, z0 + CELL}, {x0, w0, z0 + CELL}};
                for (V3 &p : q) {
                    p.y += 0.035f * sinf(v.time * 1.6f + p.x * 0.9f + p.z * 0.5f);
                }
                // its own colour lit, the sky's zenith in it (as the ruts' puddles hold it), more of it seen at a slant,
                // the sun's glint and a soft rim; the deeper, the less of its bed through it (by day a bright rim and
                // the bed's sand through a pale blue made it look like ice; by night the rim is the moonlit sheen)
                const V3 to = cam.pos - q[0];
                const float slant = ipow(1 - fabsf(to.y) / std::max(0.1f, length(to)), 3);
                wc = mixc(l.lit(palette(reg).water, {0, 1, 0}, q[0], cam.pos), v.sky.zenith * 0.8f, (0.5f + 0.3f * slant) * (1 - 0.7f * v.dusk));
                wc = wc + l.shine({0, 1, 0}, q[0], cam.pos, 2.13f, 30) + l.amb_col * (mixf(0.07f, 0.21f, v.dusk) * slant);
                const float depth = (w0 + w1) * 0.5f - (p00.y + p10.y + p01.y + p11.y) * 0.25f;
                cam.tint_world(fb, q, 4, to565(mixc(wc, c3(l.haze), l.fog(dist) * 0.7f)), std::clamp(int(20 + 8 * depth + 0.5f), 20, 28));
                const float u = fmodf(hash2(i, j, 71) + v.time * 0.35f, 1.f);
                if (sinf(v.time * 2.3f + hash2(i, j, 76) * 20) > 0.2f) {
                    const float gx = x0 + CELL * u;
                    const V3 gp{gx, wl(gx) + 0.03f, z0 + CELL * hash2(i, j, 72)};
                    cam.edge_world(fb, gp, {gx + 0.22f, wl(gx + 0.22f) + 0.03f, gp.z}, to565(mixc(c3(0xF4FAFF), c3(l.haze), l.fog(dist))));
                }
            } else {  // ice: pale, cracked
                const V3 q[4] = {{x0, w0, z0}, {x0 + CELL, w1, z0}, {x0 + CELL, w1, z0 + CELL}, {x0, w0, z0 + CELL}};
                cam.tint_world(fb, q, 4, l.px(palette(SNOW).water, {0, 1, 0}, q[0], cam.pos, 0.8f), 27);
                if (hash2(i, j, 73) > 0.55f) {
                    const float ax = x0 + CELL * hash2(i, j, 74), az = z0 + CELL * hash2(i, j, 75);
                    const V3 a{ax, wl(ax) + 0.01f, az};
                    const uint16_t cc = to565(mixc(c3(0xFFFFFF), c3(l.haze), l.fog(dist)));
                    cam.edge_world(fb, a, {ax + 0.7f, wl(ax + 0.7f) + 0.01f, az + 0.4f}, cc);
                    cam.edge_world(fb, a, {ax - 0.3f, wl(ax - 0.3f) + 0.01f, az + 0.6f}, cc);
                }
            }
        }
        if (reg != SNOW && dist < 28) {  // foam where it meets the bank, in pieces, lapping up and back
            const float lap = 0.04f * sinf(v.time * 1.7f + hash2(i, j, 87) * 6);
            const uint16_t fc = to565(mixc(mixc(wc, modulate(C3{240, 246, 250}, l.light_at({0, 1, 0})), 0.5f), c3(l.haze), l.fog(dist)));
            for (int k = 0; k < 2; ++k) {
                if (hash2(i * 2 + k, j, 88) > 0.7f) {
                    continue;
                }
                V3 ends[2];
                int ne = 0;
                for (int e = 0; e < 3; ++e) {  // (where the triangle's edges cross the water's line)
                    const V3 a = tris[k][e], b = tris[k][(e + 1) % 3];
                    const float da = wl(a.x) + lap - a.y, db = wl(b.x) + lap - b.y;
                    if ((da > 0) != (db > 0) && ne < 2) {
                        ends[ne++] = a + (b - a) * (da / (da - db)) + V3{0, 0.03f, 0};
                    }
                }
                if (ne == 2) {
                    cam.edge_world(fb, ends[0], ends[1], fc);
                }
            }
        }
    }
    if (c.stream && dist < 24) {  // a falls' stream: a glint running down it
        const World::Stream &m = w.stream(c.stream - 1);
        const V3 mid{x0 + CELL / 2, 0, z0 + CELL / 2};
        int e = 0;
        float best = 1e9f;
        for (int k = 0; k + 1 < World::Stream::N; ++k) {  // (the piece of it nearest)
            const V3 d = (m.p[k] + m.p[k + 1]) * 0.5f - mid;
            if (d.x * d.x + d.z * d.z < best) {
                best = d.x * d.x + d.z * d.z, e = k;
            }
        }
        const V3 d = norm(V3{m.p[e + 1].x - m.p[e].x, 0, m.p[e + 1].z - m.p[e].z});
        const V3 g = mid + d * (2.4f * fmodf(v.time * 0.8f + hash2(i, j, 83), 1.f) - 1.2f) + V3{d.z, 0, -d.x} * (0.6f * hash2(i, j, 84) - 0.3f);
        if (g.x > x0 && g.x < x0 + CELL && g.z > z0 && g.z < z0 + CELL) {
            const V3 g2 = g + d * 0.3f;
            cam.edge_world(fb, {g.x, w.hf.ground(g.x, g.z).h + 0.05f, g.z}, {g2.x, w.hf.ground(g2.x, g2.z).h + 0.05f, g2.z},
                           to565(mixc(c3(0xE8F4FA), c3(l.haze), l.fog(dist))));
        }
    }
    // ruts worn into the trail (fresh snow and drifted sand fill them); after rain, puddles in them that hold the sky
    const float filled = reg == SNOW || reg == DESERT ? w.condition(GROUND, reg) : 0.f;
    if (c.trail < 2.6f && !c.wet && dist < 26 && reg != SNOW && reg != DESERT && w.wet > 0.25f && hash2(i, j, 77) < (w.wet - 0.2f) * 0.9f) {
        const V3 way{c.tdx, 0, c.tdz}, across{c.tdz, 0, -c.tdx};
        const float s = hash2(i, j, 78) < 0.5f ? -1.f : 1.f, len = 0.45f + 0.5f * hash2(i, j, 79) * w.wet, wid = 0.2f + 0.12f * w.wet;
        const V3 o = V3{x0 + CELL / 2, 0, z0 + CELL / 2} + across * (s * 0.97f - c.toff) + way * (hash2(i, j, 80) - 0.5f);
        V3 pd[8];
        for (int k = 0; k < 8; ++k) {  // a long, uneven oval along the rut, just over the ground
            const float a = float(k) * TAU / 8;
            const V3 q = o + way * (cosf(a) * len) + across * (sinf(a) * wid * (0.8f + 0.4f * hash2(i + k, j, 81)));
            pd[k] = {q.x, w.hf.ground(q.x, q.z).h + 0.03f, q.z};
        }
        // the sky in it, muddied (darker by night, as the sky is), a little of the haze far off; a bright far edge
        const C3 sky = mixc(mixc(mixc(v.sky.zenith, v.sky.haze, 0.35f), c3(0x2A2420), 0.3f), c3(l.haze), l.fog(dist));
        cam.tint_world(fb, pd, 8, to565(sky), 17);
        cam.edge_world(fb, pd[2], pd[3], to565(mixc(mixc(v.sky.haze, C3{255, 255, 255}, 0.3f), c3(l.haze), l.fog(dist))));
    }
    if (c.trail < 2.6f && !c.wet && dist < 24 && filled < 0.9f) {
        const V3 way{c.tdx, 0, c.tdz}, across{c.tdz, 0, -c.tdx};
        const V3 mid{x0 + CELL / 2, 0, z0 + CELL / 2};
        const uint16_t tc = to565(c3(palette(reg).track));
        for (int s = -1; s <= 1; s += 2) {
            const V3 o = mid + across * (float(s) * 0.97f - c.toff);  // on the rut's line, level with the centre
            V3 r4[4];
            const V3 a = o - way * 1.05f, b = o + way * 1.05f;
            const V3 h = across * 0.17f;
            const V3 corners[4] = {a - h, a + h, b + h, b - h};
            bool inside = true;
            for (int k = 0; k < 4; ++k) {
                const V3 q = corners[k];
                inside = inside && q.x > x0 - 0.6f && q.x < x0 + CELL + 0.6f && q.z > z0 - 0.6f && q.z < z0 + CELL + 0.6f;
                r4[k] = {q.x, w.hf.ground(q.x, q.z).h + 0.025f, q.z};
            }
            if (inside) {
                cam.tint_world(fb, r4, 4, tc, std::max(1, int(6 * (1 - filled) + 0.5f)));
            }
        }
    }
    if (dist < 32) {
        if (v.tracks) {
            v.tracks->draw_cell(fb, cam, i, j, v.time);
        }
        if (v.ripples) {
            v.ripples->draw_cell(fb, cam, i, j, v.time);
        }
        if (v.splats) {
            v.splats->draw_cell(fb, cam, l, w, i, j, v.time, light_screen(cam, l.sun));
        }
    }
    // tufts, flowers and leaves on the ground nearby
    if (dist < 9 && !c.wet && c.trail > 2.4f) {
        const int nb = 1;
        const Palette &pal = palette(reg);
        for (int k = 0; k < nb; ++k) {
            if (c.mat[k] != GROUND) {
                continue;
            }
            const float x = x0 + CELL * hash2(i, j * 3 + k, 81), z = z0 + CELL * hash2(i, j * 3 + k, 82);
            const float gh = w.hf.ground(x, z).h;
            if (reg == AUTUMN && hash2(i, j, 85 + k) < 0.5f) {  // fallen leaves (half the tufts' places)
                for (int e = 0; e < 3; ++e) {
                    const V3 p{x + 0.3f * float(e) - 0.3f, gh + 0.02f, z + 0.2f * float(e % 2)};
                    const V3 q[4] = {p, p + V3{0.12f, 0, 0.03f}, p + V3{0.1f, 0, 0.12f}, p + V3{-0.02f, 0, 0.09f}};
                    cam.poly_world(fb, q, 4, l.px(e == 1 ? 0xD0642A : 0xE6A834, {0, 1, 0}, p, cam.pos));
                }
                continue;
            }
            const float hgt = reg == SNOW ? 0.35f : reg == DESERT ? 0.3f : 0.32f;
            const float bend = gust(v.time, x, z) * 0.12f + 0.05f;
            const uint16_t tc = l.px(pal.tuft, {0, 1, 0}, V3{x, gh, z}, cam.pos), tc2 = mix565(tc, 0xFFFF, 4);
            const V3 side = norm(cross(V3{0, 1, 0}, cam.fwd)) * 0.04f;
            for (int bl = 0; bl < 2; ++bl) {
                const float a = float(bl) * 2.6f + hash2(i, j, 84 + k) * 3;
                const V3 base{x + 0.06f * cosf(a), gh - 0.02f, z + 0.06f * sinf(a)};
                const V3 tip = base + V3{0.12f * cosf(a) + v.wind.x * bend, hgt * (0.85f + 0.25f * float(bl)), 0.12f * sinf(a) + v.wind.z * bend};
                const V3 t3[3] = {base - side, base + side, tip};
                cam.poly_world(fb, t3, 3, bl ? tc2 : tc);
            }
            if (reg != SNOW && hash2(i, j + k, 85) > 0.72f) {  // a flower
                const V3 f{x + v.wind.x * bend, gh + hgt + 0.02f, z + v.wind.z * bend};
                P2 s;
                if (cam.screen(f, &s)) {
                    const uint32_t fc = reg == PINE ? (hash2(i, j, 86) > 0.5f ? pal.flower : 0xF2D04A) : pal.flower;
                    dot_px(fb, s.x - 0.5f, s.y - 0.5f, l.px(fc, {0, 1, 0}, f, cam.pos, 0, 0.4f), dist < 7 ? 2 : 1);
                }
            }
        }
    }
}

void Scenery::draw_big(uint16_t *fb, const Camera &cam, World &w, const View &v, int bi, int bj, float dist, int fan)
{
    const Light &l = v.light;
    const int i = bi * 2, j = bj * 2;
    const uint16_t haze = to565(c3(l.haze));
    const int fog = int(l.fog(dist) * 32 + 0.5f);
    auto shade = [&](uint16_t c) {
        return fog > 0 ? mix565(c, haze, fog) : c;
    };
    const float cloud = cloud_shadow(float(i + 1) * CELL, float(j + 1) * CELL);
    if (fan) {  // beside full-detail cells: triangles round its middle, with the middle corner of each side that faces them
        static const uint8_t RIM[8] = {0, 1, 2, 5, 8, 7, 6, 3};  // corners and middles round the edge (lattice 3 x 3)
        int rim[8], n = 0;
        for (int k = 0; k < 8; ++k) {
            if ((k & 1) == 0 || (fan >> (k / 2) & 1)) {  // a corner, or the middle of a side that needs it
                rim[n++] = RIM[k];
            }
        }
        const V3 mid = w.hf.vertex(i + 1, j + 1);
        for (int k = 0; k < n; ++k) {
            const int a = rim[k], b = rim[(k + 1) % n];
            const V3 t[3] = {mid, w.hf.vertex(i + a % 3, j + a / 3), w.hf.vertex(i + b % 3, j + b / 3)};
            const float cx = float(a % 3 + b % 3 + 1) / 3, cz = float(a / 3 + b / 3 + 1) / 3;  // where it lies, in lattice steps
            const int ci = std::min(1, int(cx)), cj = std::min(1, int(cz));
            const uint16_t *lit = lit_cell(w, v, cam, i + ci, j + cj);
            const uint16_t lc = shaded(lit[(cx - float(ci)) > (cz - float(cj)) ? 0 : 1], cloud);
            cam.poly_world(fb, t, 3, shade(l.lamps_on() ? l.lamp565(lc, (t[0] + t[1] + t[2]) * (1.f / 3)) : lc));
        }
    } else {
        const V3 p00 = w.hf.vertex(i, j), p10 = w.hf.vertex(i + 2, j), p01 = w.hf.vertex(i, j + 2), p11 = w.hf.vertex(i + 2, j + 2);
        const V3 ta[3] = {p00, p10, p11}, tb[3] = {p00, p11, p01};
        // each half the average of the small cells' halves it covers: when it splits into them, near the camera,
        // its colour does not jump (one small cell's colour for the whole block made the land change as it drove)
        const uint16_t *c00 = lit_cell(w, v, cam, i, j), *c10 = lit_cell(w, v, cam, i + 1, j), *c01 = lit_cell(w, v, cam, i, j + 1),
                        *c11 = lit_cell(w, v, cam, i + 1, j + 1);
        auto avg4 = [](uint16_t a, uint16_t b, uint16_t c, uint16_t d) {
            const int r = ((a >> 11) + (b >> 11) + (c >> 11) + (d >> 11) + 2) >> 2, g = (((a >> 5) & 63) + ((b >> 5) & 63) + ((c >> 5) & 63) + ((d >> 5) & 63) + 2) >> 2;
            const int bl = ((a & 31) + (b & 31) + (c & 31) + (d & 31) + 2) >> 2;
            return uint16_t(r << 11 | g << 5 | bl);
        };
        uint16_t ca = shaded(avg4(c00[0], c10[0], c10[1], c11[0]), cloud), cb = shaded(avg4(c00[1], c01[0], c01[1], c11[1]), cloud);
        if (l.lamps_on()) {  // (the truck's lamps on it, and any glow)
            ca = l.lamp565(ca, (p00 + p10 + p11) * (1.f / 3)), cb = l.lamp565(cb, (p00 + p11 + p01) * (1.f / 3));
        }
        cam.poly_world(fb, ta, 3, shade(ca));
        cam.poly_world(fb, tb, 3, shade(cb));
    }
    if (dist < 32) {  // tracks, mud and ripples in the four cells it holds
        for (int k = 0; k < 4; ++k) {
            const int ci = i + (k & 1), cj = j + (k >> 1);
            if (v.tracks) {
                v.tracks->draw_cell(fb, cam, ci, cj, v.time);
            }
            if (v.ripples) {
                v.ripples->draw_cell(fb, cam, ci, cj, v.time);
            }
            if (v.splats) {
                v.splats->draw_cell(fb, cam, l, w, ci, cj, v.time, light_screen(cam, l.sun));
            }
        }
    }
}

void Scenery::draw_rock(uint16_t *fb, const Camera &cam, const Light &l, const Rock &r, float dist)
{
    if (dist > 10) {  // past a few metres: a jittered octahedron
        const Palette &pal = palette(r.region);
        const uint32_t base = hash2(int(r.seed), 1, 9) > 0.5f ? pal.rock[0] : pal.rock[1];
        ball(r.c, r.r, r.ry, r.region == SNOW ? mixhex(base, 0xF0F4F8, 0.5f) : base, r.seed, true);
        solid(fb, cam, l, 0, 0, dist);
        return;
    }
    static const float P = 1.618034f;
    static const V3 IV[12] = {{-1, P, 0}, {1, P, 0}, {-1, -P, 0}, {1, -P, 0}, {0, -1, P}, {0, 1, P}, {0, -1, -P}, {0, 1, -P}, {P, 0, -1}, {P, 0, 1}, {-P, 0, -1}, {-P, 0, 1}};
    static const uint8_t FI[20][3] = {{0, 11, 5}, {0, 5, 1},  {0, 1, 7},  {0, 7, 10}, {0, 10, 11}, {1, 5, 9}, {5, 11, 4}, {11, 10, 2}, {10, 7, 6}, {7, 1, 8},
        {3, 9, 4},  {3, 4, 2},  {3, 2, 6},  {3, 6, 8},  {3, 8, 9},   {4, 9, 5}, {2, 4, 11}, {6, 2, 10},  {8, 6, 7},  {9, 8, 1}
    };
    V3 vv[12];
    const float turn = hash2(int(r.seed), 3, 5) * TAU, ct = cosf(turn), st = sinf(turn);
    for (int k = 0; k < 12; ++k) {
        const V3 u = norm(IV[k]);
        const float j = 0.86f + 0.24f * hash2(int(r.seed), k, 6);
        const float x = u.x * ct - u.z * st, z = u.x * st + u.z * ct;
        vv[k] = r.c + V3{x * r.r * j, u.y * r.ry * j, z * r.r * j};
    }
    const Palette &pal = palette(r.region);
    const uint32_t base = hash2(int(r.seed), 1, 9) > 0.5f ? pal.rock[0] : pal.rock[1];
    for (int k = 0; k < 20; ++k) {
        const V3 a = vv[FI[k][0]], b = vv[FI[k][1]], c = vv[FI[k][2]];
        const V3 ctr = (a + b + c) * (1.f / 3);
        V3 n = norm(cross(b - a, c - a));
        if (dot(n, ctr - r.c) < 0) {
            n = n * -1;
        }
        if (dot(n, cam.pos - ctr) <= 0) {
            continue;
        }
        uint32_t col = base;
        if (r.region == SNOW && n.y > 0.45f) {
            col = 0xF0F4F8;
        } else if (r.region == DESERT && (int(floorf((ctr.y - r.c.y) * 6)) & 1)) {
            col = mixhex(base, pal.strata, 0.6f);
        } else if ((r.region == AUTUMN || r.region == PINE) && n.y > 0.6f) {
            col = mixhex(base, 0x6E7A3A, 0.5f);  // moss
        }
        const V3 t[3] = {a, b, c};
        cam.poly_world(fb, t, 3, l.px(col, n, ctr, cam.pos, r.region == SNOW ? 0.1f : 0));
    }
}

void Scenery::draw_tree(uint16_t *fb, const Camera &cam, World &w, const View &v, const Tree &t, float dist)
{
    const Light &l = v.light;
    const float g = gust(v.time, t.base.x, t.base.z);
    auto sway = [&](float frac) {  // how far the wind leans a height
        return V3{v.wind.x, 0, v.wind.z} * (0.05f * frac * frac * t.h * (0.6f + 0.4f * g));
    };
    auto as = [&](float k, auto &&draw) {  // draws at k of its strength (seen through below 1: coming in, or going)
        const int fade = int(float(cam.fade) * std::min(1.f, k) + 0.5f);
        if (fade >= cam.fade) {
            draw(cam);
        } else if (fade > 0) {
            Camera c = cam;
            c.fade = fade;
            draw(c);
        }
    };
    if (dist < 16) {  // its shadow, cast away from the sun (coming in over 2 m)
        as((16 - dist) * 0.5f, [&](const Camera & c) {
            const V3 sf = norm(V3{l.sun.x, 0, l.sun.z});
            const float len = std::min(3.f, t.h * 0.35f / std::max(0.25f, l.sun.y));
            const float rr = t.kind == 3 ? t.h * 0.6f : t.kind == 2 ? 0.35f : t.h * 0.22f;
            V3 q[8];
            static constexpr float C8[8] = {1, 0.7071f, 0, -0.7071f, -1, -0.7071f, 0, 0.7071f}, S8[8] = {0, 0.7071f, 1, 0.7071f, 0, -0.7071f, -1, -0.7071f};
            for (int k = 0; k < 8; ++k) {
                const V3 p = t.base - sf * len + V3{rr * C8[k] * 1.2f, 0, rr * S8[k] * 1.2f};
                q[k] = {p.x, w.hf.ground(p.x, p.z).h + 0.05f, p.z};
            }
            c.tint_world(fb, q, 8, 0, int(9 * l.sun_k + 2));
        });
    }
    // what changes with distance (lod 0 within 8 m, 1 to 15 m, 2 past): a cactus's arms, a birch's marks and crowns, a
    // pine's tiers
    auto shape = [&](const Camera & c, int lod) {
        const bool far = lod == 2, med = lod > 0;
        if (t.kind == 2) {  // a cactus's arms, out then up
            for (int arm = 0; arm < 2 && !far; ++arm) {
                if (hash2(int(t.seed), arm, 7) < 0.25f) {
                    continue;
                }
                const float s = arm == 0 ? -1.f : 1.f, y = t.h * (0.35f + 0.2f * hash2(int(t.seed), arm, 8));
                const V3 out = t.base + V3{s * 0.55f, y, 0};
                prism(out, 0.13f, t.h * 0.35f, 6, mixhex(t.tone, 0xFFFFFF, 0.05f), 0.11f, sway(0.9f));
                const V3 h0 = t.base + V3{s * 0.15f, y - 0.05f, 0}, h1 = out + V3{0, 0.15f, 0};
                f3({h0 + V3{0, 0, -0.11f}, h1 + V3{0, 0, -0.11f}, h1 + V3{0, 0, 0.11f}, h0 + V3{0, 0, 0.11f}}, h0 + V3{0, -1, 0}, t.tone);
                f3({h0 + V3{0, -0.2f, 0}, h1 + V3{0, -0.2f, 0}, h1 + V3{0, 0, -0.11f}, h0 + V3{0, 0, -0.11f}}, h0 + V3{0, 0, 1}, t.tone);
                solid(fb, c, l, 0, 0, dist);
            }
            return;
        }
        if (t.kind == 1 || t.kind == 5) {  // a birch's dark marks and three rounded crowns (one, bigger, far off); a giant's crowns
            if (!far && t.kind == 1) {
                for (int k = 0; k < 4; ++k) {
                    const float y = t.h * (0.12f + 0.15f * float(k));
                    const V3 p = t.base + sway(y / t.h) + V3{0, y, 0};
                    const V3 side = norm(cross(V3{0, 1, 0}, c.fwd)) * 0.07f;
                    const V3 q[4] = {p - side, p + side * 0.4f, p + side * 0.4f + V3{0, 0.05f, 0}, p - side + V3{0, 0.05f, 0}};
                    c.poly_world(fb, q, 4, l.px(0x2A2622, {0, 0, -1}, p, c.pos));
                }
            }
            for (int k = far ? 1 : 0; k < (far ? 2 : 3); ++k) {
                const float fr = 0.55f + 0.17f * float(k);
                const V3 off{(hash2(int(t.seed), k, 11) - 0.5f) * 0.9f, 0, (hash2(int(t.seed), k, 12) - 0.5f) * 0.9f};
                const uint32_t col = k == 1 ? mixhex(t.tone, 0xFFE080, 0.25f) : t.tone;
                const float sc = far ? 1.25f : 1;
                ball(t.base + off + V3{0, t.h * fr, 0} + sway(fr), t.h * (0.25f - 0.035f * float(k)) * sc, t.h * 0.19f * sc, col, t.seed + uint32_t(k), med);
                solid(fb, c, l, 0, 0.35f, dist);
            }
            return;
        }
        // a pine's tiers (snowy in the pass); their rings worked out once: N 5 or 6 points, turned a radian more each tier
        static float ring_c[2][3][7], ring_s[2][3][7];
        static bool rings = false;
        if (!rings) {
            for (int n = 0; n < 2; ++n) {
                for (int ly = 0; ly < 3; ++ly) {
                    for (int k = 0; k <= 6; ++k) {
                        const float a = float(k) * TAU / float(5 + n) + float(ly);
                        ring_c[n][ly][k] = cosf(a), ring_s[n][ly][k] = sinf(a);
                    }
                }
            }
            rings = true;
        }
        const int layers = far ? 1 : med ? 2 : 3;
        for (int layer = 0; layer < layers; ++layer) {
            const float y0 = t.h * (0.18f + (med ? 0.34f : 0.24f) * float(layer)), y1 = far ? t.h : y0 + t.h * (med ? 0.56f : 0.46f);
            const float rr = t.h * (0.3f - (med ? 0.1f : 0.07f) * float(layer));
            const V3 sw0 = sway(y0 / t.h), sw1 = sway(y1 / t.h);
            const V3 apex = t.base + V3{0, y1, 0} + sw1, mid = t.base + V3{0, (y0 + y1) / 2, 0} + (sw0 + sw1) * 0.5f;
            const int N = med ? 5 : 6;
            const float *rc = ring_c[N - 5][layer], *rs = ring_s[N - 5][layer];
            for (int k = 0; k < N; ++k) {
                const V3 p0 = t.base + sw0 + V3{rr * rc[k], y0, rr * rs[k]}, p1 = t.base + sw0 + V3{rr * rc[k + 1], y0, rr * rs[k + 1]};
                const int fi = nf3_;
                f3({p0, p1, apex}, mid, t.tone);
                if (t.kind == 4 && fi < nf3_) {  // snow on the tips and on top of each tier
                    const F3 face = f3_[fi];
                    const V3 q0 = p0 + (apex - p0) * 0.16f, q1 = p1 + (apex - p1) * 0.16f;
                    f3({p0, p1, q1, q0}, mid, 0xF2F6FA);
                    if (nf3_ > fi + 1) {
                        f3_[nf3_ - 1].c = face.c - (face.c - c.pos) * 0.001f;
                        f3_[nf3_ - 1].nrm = face.nrm;
                    }
                    const V3 c0 = p0 + (apex - p0) * 0.62f, c1 = p1 + (apex - p1) * 0.62f;
                    f3({c0, c1, apex}, mid, 0xF4F7FA);
                    if (nf3_ > fi + 2) {
                        f3_[nf3_ - 1].c = face.c - (face.c - c.pos) * 0.002f;
                        f3_[nf3_ - 1].nrm = face.nrm;
                    }
                }
            }
            solid(fb, c, l, 0, 0, dist);
        }
    };
    switch (t.kind) {  // what stays: the trunk, a cactus's column, a bush
    case 2:  // a cactus: a column, arms out then up
        prism(t.base, 0.2f, t.h, 6, t.tone, 0.17f, sway(1));
        solid(fb, cam, l, 0, 0, dist);
        break;
    case 3:  // a bush
        blob(t.base + V3{0, t.h * 0.4f, 0}, t.h * 0.7f, t.h * 0.5f, t.tone, t.seed, sway(0.6f));
        solid(fb, cam, l, 0, 0, dist);
        return;
    case 1:    // a birch: a white trunk with dark marks, three rounded crowns
    case 5: {  // (a broadleaf giant: the crowns on a thick dark trunk)
        const float tr = (t.kind == 5 ? 0.16f : 0.09f) * std::max(1.f, t.h / 6.5f);
        prism(t.base, tr, t.h * 0.75f, 5, t.kind == 5 ? 0x5C4631 : 0xE8E2D6, tr * 0.66f, sway(0.75f));
        solid(fb, cam, l, 0, 0, dist);
        break;
    }
    default:  // pines: a trunk (coming in over 2 m) under tiers
        if (dist < 30) {
            as((30 - dist) * 0.5f, [&](const Camera & c) {
                const float tr = 0.13f * std::max(1.f, t.h / 6.f);
                prism(t.base, tr, t.h * 0.32f, 5, 0x5C4631, tr * 0.8f);
                solid(fb, c, l, 0, 0, dist);
            });
        }
    }
    // over the metre about each change the two shapes cross-fade, not one turning into the other in a frame: the plainer
    // under, coming in over the band's first half, the fuller over it, going over its second (a tree in the band draws
    // both, so it is no wider than it takes for no step to show more than the tree's own growing)
    const int fuller = dist < 11.5f ? 0 : 1;  // (the fuller shape about the nearer change)
    const float f = std::clamp(dist - (fuller ? 14.5f : 7.5f), 0.f, 1.f);  // (0 all it, 1 all the plainer)
    as(2 * f, [&](const Camera & c) {
        shape(c, fuller + 1);
    });
    as(2 - 2 * f, [&](const Camera & c) {
        shape(c, fuller);
    });
}

// A tree out on the far land, in outline, flat to the camera and never under a pixel wide: a pine's cone (its sunny
// side lighter, less so further off, one shade past 70 m; a snowy one's top white, to 90 m), a birch's round crown on
// its pale stem, a cactus's column (a bush: too small to show); lit as the land round it is, in its haze. (What all
// of them share this frame: outline_.)
void Scenery::draw_outline(uint16_t *fb, const Camera &cam, const Light &l, const Tree &t, float dist)
{
    const OutlineLook &o = outline_;
    const V3 b = cam.to_cam(t.base);
    if (t.kind == 3 || b.z < 1) {
        return;
    }
    const float px = dist / cam.focal, fog = l.fog(dist);
    const C3 haze = c3(l.haze);
    auto shade = [&](uint32_t hex, C3 lit) {
        return mixc(modulate(c3(hex), lit), haze, fog);
    };
    auto col = [&](uint32_t hex, C3 lit) {
        return to565(shade(hex, lit));
    };
    if (t.kind == 2 || t.kind == 1) {  // a column: a cactus, a birch's stem
        const V3 w = o.side * std::max(t.kind == 2 ? 0.2f : 0.09f, px * 0.5f), y1 = o.up * (t.kind == 2 ? t.h : t.h * 0.6f);
        const V3 q[4] = {b - w, b + w, b + w + y1, b - w + y1};
        cam.poly(fb, q, 4, col(t.kind == 2 ? t.tone : 0xE8E2D6, o.lit[3]));
    }
    if (t.kind == 2) {
        return;
    }
    if (t.kind == 1) {
        static constexpr float C6[6] = {1, 0.5f, -0.5f, -1, -0.5f, 0.5f}, S6[6] = {0, 0.866f, 0.866f, 0, -0.866f, -0.866f};
        const V3 c = b + o.up * (t.h * 0.72f), rx = o.side * std::max(t.h * 0.27f, px), ry = o.up * (t.h * 0.24f);
        V3 q[6];
        for (int k = 0; k < 6; ++k) {
            q[k] = c + rx * C6[k] + ry * S6[k];
        }
        cam.poly(fb, q, 6, col(t.tone, o.lit[2]));
        return;
    }
    const V3 r = o.side * std::max(t.h * 0.3f, px), lo = b + o.up * (t.h * 0.18f), top = b + o.up * t.h;
    const C3 mid = (o.lit[0] + o.lit[1]) * 0.5f;
    const float sides = 1 - smoothstep(50, 70, dist);  // (the halves' difference: none past 70 m, where one is drawn)
    if (sides > 0) {
        const V3 left[3] = {lo - r, lo, top}, right[3] = {lo, lo + r, top};
        cam.poly(fb, left, 3, col(t.tone, mixc(mid, o.lit[0], sides)));
        cam.poly(fb, right, 3, col(t.tone, mixc(mid, o.lit[1], sides)));
    } else {
        const V3 cone[3] = {lo - r, lo + r, top};
        cam.poly(fb, cone, 3, col(t.tone, mid));
    }
    if (t.kind == 4 && dist < 90) {
        const V3 y = lo + (top - lo) * 0.62f;
        const V3 cap[3] = {y - r * 0.38f, y + r * 0.38f, top};
        cam.poly(fb, cap, 3, to565(mixc(shade(0xF4F7FA, o.lit[4]), shade(t.tone, mid), smoothstep(75, 90, dist))));
    }
}

// ---- places, gates, the beam ---------------------------------------------------------------------
void Scenery::draw_site(uint16_t *fb, const Camera &cam, World &w, const View &v, int s)
{
    const Site &site = w.site(s);
    const float yaw = w.place_yaw(s);
    const V3 p{site.p.x, w.hf.ground(site.p.x, site.p.z).h - 0.05f, site.p.z};
    const int look = site_look_[s];  // (its own, by its name)
    PropShader sh;
    sh.L = &v.light;
    sh.snow = site.region == SNOW ? 1.f : 0;
    sh.dusk = v.dusk;
    if (site.kind == GIANT) {  // the old giant: a tree three times the others
        const int tree = look == L_BROADLEAF ? 5 : site.region == AUTUMN ? 1 : site.region == SNOW ? 4 : 0;
        Tree t{p, 17.f, uint8_t(tree), site.region == AUTUMN ? 0xEA7430u : 0x2F5C3Au, uint32_t(s * 31)};
        draw_tree(fb, cam, w, v, t, length(p - cam.pos));
    }
    if (site.kind == SPRING) {  // the pool: steaming, pale blue-green
        V3 q[12];
        for (int k = 0; k < 12; ++k) {
            const float a = float(k) * TAU / 12;
            q[k] = {p.x + 2.0f * cosf(a), w.hf.ground(p.x + 2.0f * cosf(a), p.z + 2.0f * sinf(a)).h + 0.06f, p.z + 2.0f * sinf(a)};
        }
        cam.poly_world(fb, q, 12, v.light.px(0x7FC8C0, {0, 1, 0}, p, cam.pos, 1.0f));
        // steam off it, rising from all over it and drifting downwind, thinning as it goes
        const V3 side = norm(cross(V3{0, 1, 0}, cam.fwd)), up{0, 1, 0};
        const float dist = length(p - cam.pos);
        const uint16_t steam = to565(mixc(modulate(C3{210, 218, 230}, v.light.light_at({0, 1, 0})), c3(v.light.haze), v.light.fog(dist)));
        for (int k = 0; k < 7; ++k) {
            const float t = fmodf(v.time * 0.18f + float(k) / 7, 1.f), r = 0.5f + 1.3f * t, a = float(k) * 2.4f;
            const V3 c = p + V3{1.2f * cosf(a) * (1 - 0.6f * t), 0.3f + 4.6f * t, 1.2f * sinf(a) * (1 - 0.6f * t)} + v.wind * (1.8f * t);
            for (int i = 0; i < 6; ++i) {
                q[i] = c + side * (r * cosf(float(i) * TAU / 6)) + up * (r * 0.75f * sinf(float(i) * TAU / 6));
            }
            cam.tint_world(fb, q, 6, steam, int(20 * (1 - t) * std::min(1.f, t * 6) + 0.5f));
        }
    }
    Xf xf{p, {cosf(yaw), 0, -sinf(yaw)}, {0, 1, 0}, {sinf(yaw), 0, cosf(yaw)}};
    if (site.kind == WRECK) {  // down on the corner that lost its wheel
        const float roll = -0.1f;
        xf.x = xf.x * cosf(roll) + xf.y * sinf(roll);
        xf.y = norm(cross(xf.z, xf.x));
    }
    const float dist = length(p - cam.pos);
    if (site.kind == FALLS && dist > DRAW) {  // the pool at its foot, out past the near land (on it, its cells' colour)
        V3 q[12];
        for (int k = 0; k < 12; ++k) {
            const float a = float(k) * TAU / 12;
            const V3 c = xf.at({2.6f * cosf(a), 0, 0.9f + 1.7f * sinf(a)});
            q[k] = {c.x, w.hf.ground(c.x, c.z).h + 0.07f, c.z};
        }
        cam.poly_world(fb, q, 12, v.light.px(0x5A9CC0, {0, 1, 0}, p, cam.pos, 1.0f));
    }
    frame_.clear();
    ModelDrawOpts o;
    o.outline = 0;
    const bool cairn = look >= L_MOSSY && look <= L_RED_CAIRN;  // (a cairn's look: its kind's stones, painted; its own on top)
    sh.paint = look == L_MOSSY ? 0x5E7A3E : 0xA83A2C, sh.paint_k = look == L_MOSSY ? 0.5f : look == L_RED_CAIRN ? 0.75f : 0;
    const bool open = site.kind == CABIN && (v.restored >> s & 1), own = !cairn && !looks_[look].parts.empty();
    if (open && own) {  // a named cabin put back in use: an open cabin's drums, pennant and lamp by its own look
        for (const KitBox &b : KIT) {
            frame_box(frame_, xf, b.lo, b.hi, b.col, b.gloss);
        }
        const V3 q[4] = {{-0.12f, 2.1f, 1.7f}, {0.12f, 2.1f, 1.7f}, {0.12f, 2.3f, 1.7f}, {-0.12f, 2.3f, 1.7f}};
        frame_.extra(looks_[look].face(0, 5), q, 4, PROP_LAMP, 0.5f);
    }
    draw_model(fb, cam, v.light, own ? looks_[look] : open ? cabin_open_ : props_[site.kind], xf, frame_, sh, o, nullptr, nullptr, nullptr);
    if (cairn && !looks_[look].parts.empty()) {  // (what it has on top, unpainted)
        sh.paint_k = 0;
        frame_.order.n = -1;  // (in an order of its own: the frame keeps the stones' while the eye stays put)
        draw_model(fb, cam, v.light, looks_[look], xf, frame_, sh, o, nullptr, nullptr, nullptr);
        frame_.order.n = -1;  // (and the stones theirs next time)
    }
    const float facing = dot(xf.z, cam.pos - xf.at({0, 0, -1}));
    if (site.kind == FALLS && dist < 45 && facing > -1) {
        // white water running down the face, a streak at a time (seen from in front), and spray off the pool, rising
        // and drifting on the wind (not from behind the rock)
        const Light &l = v.light;
        const uint16_t white = to565(mixc(l.lit(0xF4FAFF, xf.z, p, cam.pos, 0, 0.5f), c3(l.haze), l.fog(dist)));
        for (int k = 0; k < 4 && facing > 0; ++k) {
            const float x = -1.05f + 0.62f * float(k), y = 3.9f - fmodf(v.time * 3.4f + hash2(s, k, 31) * 4, 3.8f), y0 = std::max(0.1f, y - 0.8f);
            const V3 q[4] = {xf.at({x - 0.08f, y, -0.97f}), xf.at({x + 0.08f, y, -0.97f}), xf.at({x + 0.08f, y0, -0.97f}), xf.at({x - 0.08f, y0, -0.97f})};
            cam.tint_world(fb, q, 4, white, 20);
        }
        const V3 side = norm(cross(V3{0, 1, 0}, cam.fwd)), up{0, 1, 0};
        for (int k = 0; k < 2 && dist < 30; ++k) {
            const float t = fmodf(v.time * 0.55f + float(k) / 2, 1.f), r = 0.35f + 0.4f * t;
            const V3 c = xf.at({-0.5f + 1.0f * float(k), 0.4f + 1.3f * t, -0.6f + 1.1f * t}) + v.wind * (0.4f * t);
            V3 q[6];
            for (int i = 0; i < 6; ++i) {
                const float a = float(i) * TAU / 6;
                q[i] = c + side * (r * cosf(a)) + up * (r * 0.8f * sinf(a));
            }
            cam.tint_world(fb, q, 6, white, int(13 * (1 - t)) + 3);
        }
    }
    if (open) {  // smoke from the chimney, drifting with the wind; the windows lit at dusk
        const V3 side = norm(cross(V3{0, 1, 0}, cam.fwd)), up{0, 1, 0};
        for (int k = 0; k < 4; ++k) {
            const float t = fmodf(v.time * 0.3f + float(k) * 0.25f, 1.f), r = 0.3f + 0.7f * t;
            const V3 c = xf.at({1.25f, 4.2f + 3.2f * t, -0.75f}) + v.wind * (2.2f * t);
            V3 q[6];
            for (int i = 0; i < 6; ++i) {
                const float a = float(i) * TAU / 6;
                q[i] = c + side * (r * cosf(a)) + up * (r * 0.8f * sinf(a));
            }
            cam.tint_world(fb, q, 6, rgb(150, 152, 158), int(20 * (1 - t)));
        }
        if (v.dusk > 0.3f) {
            cam.glow_at(fb, xf.at({-1.2f, 1.4f, 1.75f}), 0.5f, rgb(170, 120, 50), 0.35f, 18);
            cam.glow_at(fb, xf.at({1.2f, 1.4f, 1.75f}), 0.5f, rgb(170, 120, 50), 0.35f, 18);
            cam.glow_at(fb, xf.at({0, 2.2f, 1.8f}), 0.7f, rgb(170, 130, 60), 0.3f, 24);
        }
    }
    if (site.kind == CAMP && v.dusk > 0.3f) {
        cam.glow_at(fb, xf.at({0, 2.2f, 1.9f}), 0.6f, rgb(150, 120, 60), 0.3f, 22);
        cam.glow_at(fb, xf.at({1.0f, 0.4f, 4.6f}), 0.9f, rgb(190, 90, 30), 0.35f, 26);  // the fire
    }
    if (site.kind == CAMP) {  // (by day, its smoke)
        draw_plume(fb, cam, v, xf.at({1.0f, 0.4f, 4.6f}), length(p - cam.pos), 1);
    }
}

// A camp's fire by day: a thin plume of smoke, leaning downwind and waving as it rises, thinning to nothing at the top,
// so a camp shows from afar (there two pixels wide at least, three past 100 m; the haze less on it than on the land, and
// past 80 m strong to its top); k: how much of it (a camp coming into the land's reach)
void Scenery::draw_plume(uint16_t *fb, const Camera &cam, const View &v, V3 at, float dist, float k)
{
    k *= 1 - smoothstep(0.3f, 0.6f, v.dusk);
    if (k < 0.03f) {
        return;
    }
    const V3 side = norm(cross(V3{0, 1, 0}, cam.fwd));
    const float px = dist / cam.focal * (1 + 0.5f * smoothstep(90, 110, dist));  // (a pixel there, in metres; past 100 m, a half more)
    const uint16_t col = to565(mixc(modulate(C3{132, 134, 138}, v.light.light_at({0, 1, 0})), c3(v.light.haze), v.light.fog(dist) * 0.4f));
    const float least = 12 * k * smoothstep(70, 90, dist);  // (of 32)
    V3 lo[2];
    for (int s = 0; s <= 6; ++s) {
        const float t = float(s) / 6;
        const V3 c = at + V3{0, 14 * t, 0} + v.wind * (4 * t * t) + side * (0.5f * t * sinf(v.time * 0.7f + t * 6));
        const float hw = std::max(0.12f + 0.55f * t, px);
        const V3 hi[2] = {c - side * hw, c + side * hw};
        if (s > 0) {
            const V3 q[4] = {lo[0], lo[1], hi[1], hi[0]};
            cam.tint_world(fb, q, 4, col, int(std::max(20 * k * (1.17f - t), least) + 0.5f));
        }
        lo[0] = hi[0], lo[1] = hi[1];
    }
}

void Scenery::draw_gate(uint16_t *fb, const Camera &cam, World &w, const View &v, int k)
{
    const V3 g = w.gate(k);
    const V3 p{g.x, w.hf.ground(g.x, g.z).h, g.z};
    const Xf xf{p, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    PropShader sh;
    sh.L = &v.light;
    sh.snow = k + 1 == SNOW ? 1.f : 0;
    sh.dusk = v.dusk;
    frame_.clear();
    ModelDrawOpts o;
    o.outline = 0;
    draw_model(fb, cam, v.light, k + 1 < w.open_regions ? gate_open_ : gate_shut_, xf, frame_, sh, o, nullptr, nullptr, nullptr);
}

void Scenery::draw_beacon(uint16_t *fb, const Camera &cam, World &w, const View &, V3 at)
{
    const V3 base{at.x, w.hf.ground(at.x, at.z).h, at.z};
    const V3 side = norm(cross(V3{0, 1, 0}, cam.fwd)) * 0.6f;
    for (int k = 0; k < 8; ++k) {  // a column of light, fading upward
        const float y0 = float(k) * 5, y1 = y0 + 5;
        const V3 q[4] = {base - side + V3{0, y0, 0}, base + side + V3{0, y0, 0}, base + side * 0.7f + V3{0, y1, 0}, base - side * 0.7f + V3{0, y1, 0}};
        cam.tint_world(fb, q, 4, rgb(255, 170, 70), std::max(2, 18 - 2 * k));
    }
    cam.glow_at(fb, base + V3{0, 1, 0}, 1.4f, rgb(170, 110, 40), 0.3f, 30);
}

// A truck stuck in the mud, down by the nose and leaning, in a wallow of mud.
void Scenery::draw_stranded(uint16_t *fb, const Camera &cam, World &w, const View &v)
{
    const V3 c = v.stranded;
    const float gy = w.hf.ground(c.x, c.z).h;
    V3 q[10];
    for (int k = 0; k < 10; ++k) {
        const float a = float(k) * TAU / 10;
        const float x = c.x + 2.0f * cosf(a + v.stranded_yaw), z = c.z + 3.1f * sinf(a + v.stranded_yaw);
        q[k] = {x, w.hf.ground(x, z).h + 0.04f, z};
    }
    cam.poly_world(fb, q, 10, v.light.px(0x3E2C1E, {0, 1, 0}, c, cam.pos, 0.3f));
    const float yaw = v.stranded_yaw, pitch = 0.1f, roll = 0.09f;
    Xf xf{{c.x, gy - 0.35f, c.z}, {cosf(yaw), 0, -sinf(yaw)}, {0, 1, 0}, {sinf(yaw), 0, cosf(yaw)}};
    xf.x = norm(xf.x * cosf(roll) + xf.y * sinf(roll));
    xf.z = norm(xf.z * cosf(pitch) - xf.y * sinf(pitch));
    xf.y = norm(cross(xf.z, xf.x));
    PropShader sh;
    sh.L = &v.light;
    sh.dusk = v.dusk;
    frame_.clear();
    ModelDrawOpts o;
    o.outline = 0;
    draw_model(fb, cam, v.light, stranded_, xf, frame_, sh, o, nullptr, nullptr, nullptr);
}

// The trail board's leader: a pale truck you can see through (a body and a cab, the faces towards the view tinted
// over what lies behind), where the leader was this far into their run.
void Scenery::draw_ghost(uint16_t *fb, const Camera &cam, World &w, const View &v)
{
    const V3 c = v.ghost;
    const V3 at{c.x, w.hf.ground(c.x, c.z).h, c.z};
    const V3 f{sinf(v.ghost_yaw), 0, cosf(v.ghost_yaw)}, r{f.z, 0, -f.x}, up{0, 1, 0};
    struct Box {
        float z0, z1, hw, y0, y1;
    };
    static const Box BOXES[2] = {{-2.f, 2.05f, 0.88f, 0.5f, 1.08f}, {-0.75f, 0.8f, 0.78f, 1.08f, 1.78f}};  // the body, the cab
    static const int FACE[5][4] = {{0, 1, 3, 2}, {4, 6, 7, 5}, {0, 2, 6, 4}, {1, 5, 7, 3}, {2, 3, 7, 6}};
    const bool night = v.dusk > 0.5f;
    const uint16_t col = night ? rgb(150, 190, 255) : rgb(236, 246, 255), tyre = night ? rgb(40, 60, 110) : rgb(70, 86, 110);
    for (const Box &b : BOXES) {
        V3 p[8];
        for (int k = 0; k < 8; ++k) {
            p[k] = at + r * ((k & 1) ? b.hw : -b.hw) + up * ((k & 2) ? b.y1 : b.y0) + f * ((k & 4) ? b.z1 : b.z0);
        }
        const V3 normal[5] = {f * -1.f, f, r * -1.f, r, up};
        for (int s = 0; s < 5; ++s) {
            const V3 q[4] = {p[FACE[s][0]], p[FACE[s][1]], p[FACE[s][2]], p[FACE[s][3]]};
            if (dot(normal[s], cam.pos - (q[0] + q[2]) * 0.5f) > 0) {
                cam.tint_world(fb, q, 4, col, s == 4 ? 14 : 10);
            }
        }
    }
    for (int k = 0; k < 4; ++k) {  // the wheels: a darker square each, on the side towards the view
        const float sx = (k & 1) ? 1.f : -1.f, wz = (k & 2) ? -1.3f : 1.35f;
        if (dot(r * sx, cam.pos - (at + r * sx)) <= 0) {
            continue;
        }
        const V3 o = at + r * (sx * 0.92f) + f * wz;
        const V3 q[4] = {o + up * 0.02f - f * 0.38f, o + up * 0.02f + f * 0.38f, o + up * 0.78f + f * 0.38f, o + up * 0.78f - f * 0.38f};
        cam.tint_world(fb, q, 4, tyre, 14);
    }
}

// ---- the frame -----------------------------------------------------------------------------------
// The far land: the 8 m grid's cells between r0 and r1 in view, far first, each a quad lit by its slope and
// fogged by its distance (the near land draws over its inner edge). Costs a quad a cell: about 150 in view.
void Scenery::draw_far(uint16_t *fb, const Camera &cam, World &w, const View &v, float r0, float r1)
{
    // 16 m blocks (four of the 8 m cells): one quad past COARSE, their four cells nearer in (a seam at the
    // change is thin, in the haze). Far first.
    const Light &l = v.light;
    constexpr float F = World::FAR_CELL, COARSE = 120;  // (past the driving reach: no cells turning to blocks as it drives)
    const C3 haze = c3(l.haze);
    const int bi0 = std::max(0, int((cam.pos.x - r1 + HALF_W) / (2 * F))), bi1 = std::min((World::FAR_NX - 1) / 2, int((cam.pos.x + r1 + HALF_W) / (2 * F)));
    const int bj0 = std::max(0, int((cam.pos.z - r1) / (2 * F))), bj1 = std::min((World::FAR_NZ - 1) / 2, int((cam.pos.z + r1) / (2 * F)));
    // the blocks not yet worked out, nearest first, as many as ~2.5 ms of this frame allows (one at least): new land
    // close by is never a hole that fills in later; the rest drawn from the coarse heights meanwhile
    {
        int todo[24], nt = 0;
        float td[24];
        const int B = World::FAR_B;
        for (int bj = int((cam.pos.z - r1) / (B * F)); bj <= int((cam.pos.z + r1) / (B * F)); ++bj) {
            for (int bi = int((cam.pos.x - r1 + HALF_W) / (B * F)); bi <= int((cam.pos.x + r1 + HALF_W) / (B * F)); ++bi) {
                const int i = bi * B, j = bj * B;
                if (bi < 0 || bj < 0 || i >= World::FAR_NX || j >= World::FAR_NZ || w.far_known(i, j)) {
                    continue;
                }
                const float cx = (float(i) + B * 0.5f) * F - HALF_W, cz = (float(j) + B * 0.5f) * F;
                const float d = sqrtf((cx - cam.pos.x) * (cx - cam.pos.x) + (cz - cam.pos.z) * (cz - cam.pos.z));
                if (d > r1 + B * F * 0.71f) {
                    continue;
                }
                if (nt == 24 && td[23] <= d) {
                    continue;  // (full, and nearer ones held)
                }
                int k = nt < 24 ? nt++ : 23;
                for (; k > 0 && td[k - 1] > d; --k) {
                    todo[k] = todo[k - 1], td[k] = td[k - 1];
                }
                todo[k] = bj * 10000 + bi, td[k] = d;
            }
        }
        const int64_t t0 = clock_us ? clock_us() : 0;
        for (int k = 0; k < nt; ++k) {
            if (k > 0 && (!clock_us || clock_us() - t0 > 2500)) {
                break;
            }
            w.far_budget = 1;
            w.far_ready((todo[k] % 10000) * B, (todo[k] / 10000) * B);
        }
        w.far_budget = 0;
    }
    int n = 0;
    auto take = [&](int i, int j, int kind) {  // a cell (1), a block (2) or a block not worked out yet (3) at cell (i, j), if in view
        const int size = kind == 3 ? 2 : kind;
        const float cx = (float(i) + 0.5f * float(size)) * F - HALF_W, cz = (float(j) + 0.5f * float(size)) * F;
        const float dd = sqrtf((cx - cam.pos.x) * (cx - cam.pos.x) + (cz - cam.pos.z) * (cz - cam.pos.z));
        if (dd > r1 + F * 0.7f * float(size) || dd < r0 - F * 0.7f * float(size) || n >= MAX_FAR) {
            return;
        }
        const float hy = kind == 3 ? w.coarse_h((float(i) + 1) * F - HALF_W, (float(j) + 1) * F) : (w.far_h(i, j) + w.far_h(i + size, j + size)) * 0.5f;
        float d;
        if (in_view(cam, {cx, hy, cz}, F * 0.8f * float(size) + 3, r1 + F * float(size), &d)) {
            far_[n++] = {d, int16_t(i), int16_t(j | (kind == 2 ? 0x4000 : kind == 3 ? 0x2000 : 0))};
        }
    };
    for (int bj = bj0; bj <= bj1; ++bj) {
        for (int bi = bi0; bi <= bi1; ++bi) {
            const int i = bi * 2, j = bj * 2;
            if (i + 1 >= World::FAR_NX || j + 1 >= World::FAR_NZ) {
                continue;
            }
            if (!w.far_known(i, j)) {  // (not worked out yet: the coarse heights, this once)
                take(i, j, 3);
                continue;
            }
            const float cx = (float(i) + 1) * F - HALF_W, cz = (float(j) + 1) * F;
            if (sqrtf((cx - cam.pos.x) * (cx - cam.pos.x) + (cz - cam.pos.z) * (cz - cam.pos.z)) > COARSE + 2 * F) {
                take(i, j, 2);
            } else {
                take(i, j, 1), take(i + 1, j, 1), take(i, j + 1, 1), take(i + 1, j + 1, 1);
            }
        }
    }
    std::sort(far_, far_ + n, [](const FarItem & a, const FarItem & b) {
        return a.d > b.d;
    });
    // The outer edge fades into the outer ring over its last stretch (two fifths of the far land's depth, 10 to
    // 32 m), done a metre in: a cell that comes in there looks as the ring did, and gains its detail as it nears.
    constexpr float OS = World::OUTER;
    static_assert(World::OUTER == 2 * World::COARSE, "the outer ring's blocks are two coarse cells");
    const float fade1 = r1 - 1, fade0 = fade1 - std::clamp((r1 - r0) * 0.4f, 10.f, 32.f);
    auto dist = [&](float x, float z) {
        return sqrtf((x - cam.pos.x) * (x - cam.pos.x) + (z - cam.pos.z) * (z - cam.pos.z));
    };
    auto fade = [&](float x, float z) {
        return smoothstep(fade0, fade1, dist(x, z));
    };
    int tree = 0;
    auto trees = [&](float d) {  // the trees in outline past depth d (Scenery::draw gathered them, far first)
        for (; tree < n_far_trees_ && far_trees_[tree].key > d; ++tree) {
            const FarTree &f = far_trees_[tree];
            const Tree *t = w.tree(f.i, f.j);
            if (t && f.fade < 32) {
                Camera c = cam;
                c.fade = f.fade;
                draw_outline(fb, c, l, *t, f.d);
            } else if (t) {
                draw_outline(fb, cam, l, *t, f.d);
            }
        }
    };
    for (int k = 0; k < n; ++k) {
        trees(far_[k].d);
        if (far_[k].j & 0x2000) {  // a block not worked out yet: from the coarse heights, coloured as the land past it is
            const int i = far_[k].i, j = far_[k].j & 0x1FFF;
            const float x0 = float(i) * F - HALF_W, z0 = float(j) * F, S = 2 * F;
            const float h00 = w.coarse_h(x0, z0), h10 = w.coarse_h(x0 + S, z0), h01 = w.coarse_h(x0, z0 + S), h11 = w.coarse_h(x0 + S, z0 + S);
            const V3 q[4] = {{x0, h00, z0}, {x0 + S, h10, z0}, {x0 + S, h11, z0 + S}, {x0, h01, z0 + S}};
            const V3 nrm = norm(V3{(h00 + h01 - h10 - h11) * 0.5f, S, (h00 + h10 - h01 - h11) * 0.5f});
            const uint32_t base = w.outer_colour(x0 + S / 2, z0 + S / 2, (h00 + h10 + h01 + h11) * 0.25f, uint32_t(hash2(i, j, 91) * 255));
            cam.poly_world(fb, q, 4, shaded(to565(mixc(modulate(c3(base), l.light_at(nrm)), haze, l.fog(far_[k].d))),
                                            cloud_shadow(x0 + S / 2, z0 + S / 2) * (1 - l.fog(far_[k].d))));
            continue;
        }
        const int size = far_[k].j & 0x4000 ? 2 : 1, i = far_[k].i, j = far_[k].j & 0x3FFF;
        const float x0 = float(i) * F - HALF_W, z0 = float(j) * F, S = F * float(size);
        float h00 = w.far_h(i, j), h10 = w.far_h(i + size, j), h01 = w.far_h(i, j + size), h11 = w.far_h(i + size, j + size);
        const V3 nrm = norm(V3{(h00 + h01 - h10 - h11) * 0.5f, S, (h00 + h10 - h01 - h11) * 0.5f});
        uint32_t base = w.far_col(i, j);
        if (base == 0 || (size == 2 && (w.far_col(i + 1, j) == 0 || w.far_col(i, j + 1) == 0 || w.far_col(i + 1, j + 1) == 0))) {
            continue;  // (the world's rim)
        }
        if (size == 2) {  // the block's four colours, mixed
            base = mixhex(mixhex(base, w.far_col(i + 1, j), 0.5f), mixhex(w.far_col(i, j + 1), w.far_col(i + 1, j + 1), 0.5f), 0.5f);
        }
        C3 col = mixc(modulate(c3(base), l.light_at(nrm)), haze, l.fog(far_[k].d));
        if (dist(x0 + S / 2, z0 + S / 2) > fade0 - S) {
            // its edge: the heights eased onto the outer ring's block under it (its two triangles, as drawn) and the
            // colour onto that block's own, so what comes in at the edge as the truck drives is what was there
            const int oi = int((x0 + HALF_W) / OS), oj = int(z0 / OS);
            const float bx = float(oi) * OS - HALF_W, bz = float(oj) * OS;
            const float o00 = w.coarse_at(2 * oi, 2 * oj), o10 = w.coarse_at(2 * oi + 2, 2 * oj), o01 = w.coarse_at(2 * oi, 2 * oj + 2), o11 = w.coarse_at(2 * oi + 2, 2 * oj + 2);
            auto ease = [&](float & h, float x, float z) {
                const float fx = (x - bx) / OS, fz = (z - bz) / OS;
                const float oy = fx >= fz ? o00 + (o10 - o00) * fx + (o11 - o10) * fz : o00 + (o11 - o01) * fx + (o01 - o00) * fz;
                h += (oy - h) * fade(x, z);
            };
            ease(h00, x0, z0), ease(h10, x0 + S, z0), ease(h01, x0, z0 + S), ease(h11, x0 + S, z0 + S);
            const float m = fade(x0 + S / 2, z0 + S / 2);
            if (m > 0) {
                const V3 on = norm(V3{(o00 + o01 - o10 - o11) * 0.5f, OS, (o00 + o10 - o01 - o11) * 0.5f});
                const float od = cam.to_cam({bx + OS / 2, w.coarse_at(2 * oi + 1, 2 * oj + 1), bz + OS / 2}).z;
                col = mixc(col, mixc(modulate(c3(w.outer_block_colour(oi, oj)), l.light_at(on)), haze, l.fog(od)), m);
            }
        }
        const V3 q[4] = {{x0, h00, z0}, {x0 + S, h10, z0}, {x0 + S, h11, z0 + S}, {x0, h01, z0 + S}};
        cam.poly_world(fb, q, 4, shaded(to565(col), cloud_shadow(x0 + S / 2, z0 + S / 2) * (1 - l.fog(far_[k].d))));
    }
    trees(-1e9f);
}

void Scenery::draw_outer(uint16_t *fb, const Camera &cam, const World &w, const View &v, float r0, float r1)
{
    const Light &l = v.light;
    constexpr float S = 2 * World::COARSE;  // a block: 2 x 2 coarse cells, 32 m
    const C3 haze = c3(l.haze);
    // a region's landmark (its mark on the skyline from 330 m on) drawn out to 330 m whatever the far range, hazed
    // toward the tone the skyline gives it there rather than into the haze: from 200 m in, a shape that comes off the
    // skyline whole, not a pale smudge that the haze takes before the skyline has it (one or the other: from where
    // the skyline was worked out, as it has it)
    const World::Landform *mark[NREGIONS];
    float reach2[NREGIONS];
    int nm = 0;
    for (int f = 0; f < w.landform_count() && nm < NREGIONS; ++f) {
        const World::Landform &L = w.landform(f);
        const float d = sqrtf((L.x - cam.pos.x) * (L.x - cam.pos.x) + (L.z - cam.pos.z) * (L.z - cam.pos.z));
        // (its footprint's reach, below: a mesa's ramp, a ridge's e^-1.6q at 2.44, a peak's bell)
        const float reach = (L.kind == 1 ? std::max(std::max(2.6f * L.len, 5.2f * L.h), std::max(L.len, L.r)) : L.kind == 0 ? 1.57f * std::max(L.len, L.r) : L.r) + S;
        if (L.marked && d + reach > 140 && (L.x - sky_at_.x) * (L.x - sky_at_.x) + (L.z - sky_at_.z) * (L.z - sky_at_.z) < OUTER_MAX * OUTER_MAX) {
            reach2[nm] = reach * reach, mark[nm++] = &L;
        }
    }
    // (inside a mark's footprint: 0 where it raises the land a fiftieth of its height or less, 1 from a seventh, by
    // its shape as World::landform_h raises it: a ridge by e^-1.6q, a peak by (1 - q)^2; *upper: by a third or more)
    auto foot = [&](float x, float z, bool * upper) {
        float m = 0;
        *upper = false;
        for (int k = 0; k < nm; ++k) {
            const World::Landform &L = *mark[k];
            const float dx = x - L.x, dz = z - L.z;
            if (dx * dx + dz * dz > reach2[k]) {
                continue;
            }
            const float u = dx * L.ca + dz * L.sa, a = dz * L.ca - dx * L.sa;
            if (L.kind == 0) {
                const float q = (u / L.len) * (u / L.len) + (a / L.r) * (a / L.r);
                m = std::max(m, smoothstep(2.44f, 1.19f, q)), *upper |= q < 0.66f;
            } else if (L.kind == 1) {  // (a mesa: its top, and the ramp up its +long end)
                float h = smoothstep(1.f, 0.82f, sqrtf((u / L.len) * (u / L.len) + (a / L.r) * (a / L.r)));
                const float wide = L.r * 0.5f, ramp = std::max(2.6f * L.len, 5.2f * L.h);
                if (u > 0 && fabsf(a) < wide + 22) {
                    h = std::max(h, smoothstep(ramp, 0.36f * ramp, u) * smoothstep(wide + 22, wide, fabsf(a)));
                }
                m = std::max(m, smoothstep(0.02f, 0.15f, h)), *upper |= h > 0.33f;
            } else {
                const float q = (u * u + a * a) / (L.r * L.r);
                m = std::max(m, smoothstep(0.86f, 0.61f, q)), *upper |= q < 0.42f;
            }
        }
        return m;
    };
    static_assert(WORLD_Z / (2 * World::COARSE) <= 256, "a block's row in j's low byte (above it, its mark's footprint)");
    int n = 0;
    auto add = [&](int i, int j, float reach, bool past) {  // (in view: past the ring, a mark's upper slopes alone)
        const float cx = (float(i) + 0.5f) * S - HALF_W, cz = (float(j) + 0.5f) * S;
        bool upper = false;
        float m = past ? foot(cx, cz, &upper) : 0, d;
        if ((past && !upper) || !in_view(cam, {cx, w.coarse_h(cx, cz), cz}, S * 0.8f + 4, reach + S, &d)) {
            return;
        }
        m = nm && !past ? foot(cx, cz, &upper) : m;
        far_[n++] = {d, int16_t(i), int16_t(j | int(m * 63 + 0.5f) << 8 | (past ? 0x4000 : 0))};
    };
    const int i0 = std::max(0, int((cam.pos.x - r1 + HALF_W) / S)), i1 = std::min(int(2 * HALF_W / S) - 1, int((cam.pos.x + r1 + HALF_W) / S));
    const int j0 = std::max(0, int((cam.pos.z - r1) / S)), j1 = std::min(int(WORLD_Z / S) - 1, int((cam.pos.z + r1) / S));
    for (int j = j0; j <= j1; ++j) {
        for (int i = i0; i <= i1; ++i) {
            const float cx = (float(i) + 0.5f) * S - HALF_W, cz = (float(j) + 0.5f) * S;
            const float dd = sqrtf((cx - cam.pos.x) * (cx - cam.pos.x) + (cz - cam.pos.z) * (cz - cam.pos.z));
            if (dd >= r0 - S * 0.7f && dd <= r1 + S * 0.7f && n < MAX_FAR) {
                add(i, j, r1, false);
            }
        }
    }
    for (int k = 0; k < nm; ++k) {  // past the ring to 330 m, a mark's upper slopes (its foot there is out of sight)
        const World::Landform &L = *mark[k];
        const float up = L.kind == 1 ? std::max(std::max(L.len, L.r), 0.75f * std::max(2.6f * L.len, 5.2f * L.h)) : L.kind == 0 ? 0.82f * std::max(L.len, L.r) : 0.65f * L.r;
        const int bi0 = std::max(0, int((L.x - up + HALF_W) / S)), bi1 = std::min(int(2 * HALF_W / S) - 1, int((L.x + up + HALF_W) / S));
        const int bj0 = std::max(0, int((L.z - up) / S)), bj1 = std::min(int(WORLD_Z / S) - 1, int((L.z + up) / S));
        for (int j = bj0; j <= bj1; ++j) {
            for (int i = bi0; i <= bi1; ++i) {
                const float cx = (float(i) + 0.5f) * S - HALF_W, cz = (float(j) + 0.5f) * S;
                const float dd = sqrtf((cx - cam.pos.x) * (cx - cam.pos.x) + (cz - cam.pos.z) * (cz - cam.pos.z));
                if (dd > r1 + S * 0.7f && dd <= OUTER_MAX && n < MAX_FAR) {
                    add(i, j, OUTER_MAX, true);
                }
            }
        }
    }
    // (the skyline's mark: its tone as the sky draws it, a little under its top; all of it in clear air, none in a
    // storm's or the night's thick air, where the haze closes in short of r1)
    const float clear = clampf(l.fog1 / std::max(r1, 1.f), 0, 1);
    const C3 tone = mixc(v.sky.landmark, v.sky.haze, 0.4f);
    std::sort(far_, far_ + n, [](const FarItem & a, const FarItem & b) {
        return a.d > b.d;
    });
    for (int k = 0; k < n; ++k) {
        const int i = far_[k].i, j = far_[k].j & 0xFF;
        const float x0 = float(i) * S - HALF_W, z0 = float(j) * S;
        const float h00 = w.coarse_h(x0, z0), h10 = w.coarse_h(x0 + S, z0), h01 = w.coarse_h(x0, z0 + S), h11 = w.coarse_h(x0 + S, z0 + S);
        if (fabsf(x0) > HALF_W - S || fabsf(x0 + S) > HALF_W - S) {
            continue;  // (the world's rim)
        }
        const V3 q[4] = {{x0, h00, z0}, {x0 + S, h10, z0}, {x0 + S, h11, z0 + S}, {x0, h01, z0 + S}};
        const V3 nrm = norm(V3{(h00 + h01 - h10 - h11) * 0.5f, S, (h00 + h10 - h01 - h11) * 0.5f});
        if ((far_[k].j & 0x4000) && dot(nrm, cam.pos - q[0]) <= 0) {
            continue;  // (a mark's far side, past the ring: behind its near side)
        }
        const uint32_t base = w.outer_block_colour(i, j);  // (woods, water, snow)
        const C3 lit = modulate(c3(base), l.light_at(nrm));
        float fog = l.fog(far_[k].d);
        C3 col = mixc(lit, haze, fog);
        const float m = float(far_[k].j >> 8 & 63) * (1.f / 63) * smoothstep(r0 + 8, r0 + 70, far_[k].d) * clear * clear;
        if (m > 0) {  // (a landmark's: hazed as if the haze reached further, and into its skyline tone by 330 m)
            const float g = std::min(fog, 0.97f * smoothstep(l.fog0, 1.25f * OUTER_MAX, far_[k].d));
            col = mixc(col, mixc(mixc(lit, haze, g), tone, smoothstep(OUTER_MAX - 90, OUTER_MAX, far_[k].d)), m);
            fog = mixf(fog, g, m);
        }
        cam.poly_world(fb, q, 4, shaded(to565(col), cloud_shadow(x0 + S / 2, z0 + S / 2) * (1 - fog)));
    }
}

void Scenery::draw(uint16_t *fb, const Camera &cam, World &w, const View &v, DrawStats *st)
{
    const Light &l = v.light;
    g_sky_blend = blend_at(cam.pos.z);
    {
        // the ridge lines: the regions' outline (when the regions round the camera change) ...
        const Blend &B = g_sky_blend;
        const int k = int(B.k * 50 + 0.5f);
        if (B.a != ridge_a_ || B.b != ridge_b_ || k != ridge_k_) {
            ridge_a_ = B.a, ridge_b_ = B.b, ridge_k_ = k;
            for (int i = 0; i <= RIDGE_N; ++i) {
                const float az = float(i) * TAU / float(RIDGE_N) - PI;
                ridge_noise_[0][i] = 0.8f * sky_profile(nullptr, az, 0);
                ridge_noise_[1][i] = 0.5f * sky_profile(nullptr, az, 1);
            }
            ridge_dirty_ = true;
        }
        // ... and the real land's skyline: highest of the land 112-330 m (near) and 330-680 m (far) out along
        // each azimuth, as seen from the camera; worked out again, 64 azimuths a frame, once it has moved on
        if (sky_next_ < 0 && ((cam.pos.x - sky_at_.x) * (cam.pos.x - sky_at_.x) + (cam.pos.z - sky_at_.z) * (cam.pos.z - sky_at_.z) > 25 * 25 || fabsf(cam.pos.y - sky_at_.y) > 5)) {
            sky_next_ = 0, sky_at_ = cam.pos;
        }
        if (sky_next_ >= 0) {
            static const float NEAR_D[8] = {112, 128, 150, 175, 205, 240, 282, 330}, FAR_D[5] = {385, 445, 515, 595, 680};
            const int end = std::min(RIDGE_N + 1, sky_next_ + 64);
            // the big landforms past the land drawn (beyond 330 m, to the far side of the world): their outlines on
            // the skyline's nearer layer, each by its shape (a peak's bell, a mesa's block and butte, a ridge's long back)
            SkyLandform *lf = sky_lf_;  // (the object's, not the stack's)
            int nlf = 0;
            auto elev = [&](float h, float d) {
                const float t = h + 3 - sky_at_.y;
                return t / sqrtf(d * d + t * t);
            };
            for (int f = 0; f < w.landform_count() && nlf < MAX_SKY_LANDFORMS - 1; ++f) {
                const World::Landform &L = w.landform(f);
                const float dx = L.x - sky_at_.x, dz = L.z - sky_at_.z, d = sqrtf(dx * dx + dz * dz);
                if (d < 330) {
                    continue;  // (drawn as land)
                }
                // how wide it stands across the view: a long one end-on is narrow (its axis ca, sa against the way to it)
                const float along = fabsf(dx * L.ca + dz * L.sa) / d, across = sqrtf(std::max(0.f, 1 - along * along));
                const float ext = L.kind == 2 ? 0.75f * L.r : sqrtf(L.len * across * L.len * across + L.r * along * L.r * along) * (L.kind == 1 ? 0.9f : 0.8f);
                // (a painter's distance: the further off, the bigger it stands over the haze, in height and breadth alike,
                // from its true size at the land's edge to 1.65 times at 900 m: known from anywhere, still looming as you
                // come, no jump where it is drawn as land)
                // (and past 700 m a region's mark keeps the size it has there, whatever the distance: a goal on the skyline,
                // not a speck, and one that only grows as you come)
                const float big = L.marked && d > 700 ? sqrtf(700.f / 330) * d / 700 : sqrtf(d / 330), az = atan2f(dx, dz);
                const bool snow = L.region == SNOW && L.kind == 2;
                // (a region's landmark stands clear of the far outline behind it, known from anywhere: that outline worked
                // out here and now along its bearing, not the last pass's (which may be from another place); the lift fading
                // in from 330 to 520 m, so there is no jump where it is drawn as land)
                float clear = -1;
                if (L.marked) {
                    float u = (az + PI) * (float(RIDGE_N) / TAU);
                    const int ci = std::clamp(int(u - floorf(u / float(RIDGE_N)) * float(RIDGE_N)), 0, RIDGE_N);
                    float far = ridge_noise_[0][ci];
                    const float ux = dx / d, uz = dz / d;
                    for (const float fd : FAR_D) {
                        const float x = sky_at_.x + ux * fd, z = sky_at_.z + uz * fd;
                        if (fabsf(x) > HALF_W - 52 || z < 20 || z > WORLD_Z - 20) {
                            break;
                        }
                        const float dh = w.coarse_h(x, z) + 3 - sky_at_.y;
                        far = std::max(far, dh / sqrtf(fd * fd + dh * dh));
                    }
                    clear = far + 0.016f * (1 + smoothstep(520, 700, d));  // (a wider margin far off: still a shape, not a sliver)
                }
                const float own = elev(L.top - L.h + L.h * big, d), foot = elev(L.top - L.h, d);
                const float top = own + std::max(0.f, clear - own) * smoothstep(330, 520, d);
                lf[nlf++] = {az, atanf(ext * big / d), top, foot, L.kind, snow, L.marked, d};
                if (L.landmark && L.kind == 1) {  // (and its butte, where it stands at the top's far end: half its own height again)
                    const float bx = L.x - L.ca * 0.55f * L.len - sky_at_.x, bz = L.z - L.sa * 0.55f * L.len - sky_at_.z, bd = sqrtf(bx * bx + bz * bz);
                    lf[nlf++] = {atan2f(bx, bz), atanf(14 * big / bd), top + 0.5f * (own - foot), top, 3, false, true, bd};
                }
            }
            // (a mark behind a nearer one, in line with it from here: its top peeks over, the far snow cap seen from the start)
            for (int a = 0; a < nlf; ++a) {
                for (int b = 0; b < nlf; ++b) {
                    float da = lf[a].az - lf[b].az;
                    da -= TAU * floorf((da + PI) / TAU);
                    // (eased in as the two come into line, so it rises as you move, never jumps; a butte is no mark of its own)
                    if (a != b && lf[a].mark && lf[b].mark && lf[b].kind != 3 && lf[a].d > lf[b].d + 60 && fabsf(da) < lf[b].half &&
                            lf[a].top < lf[b].top + 0.02f) {
                        lf[a].top += (lf[b].top + 0.02f - lf[a].top) * smoothstep(1.f, 0.5f, fabsf(da) / lf[b].half);
                    }
                }
            }
            for (int i = sky_next_; i < end; ++i) {
                const float az = float(i) * TAU / float(RIDGE_N) - PI, dx = sinf(az), dz = cosf(az);
                float best[3] = {-1, -1, -1}, snowline = 9;  // (9: no snow)
                for (int layer = 0; layer < 2; ++layer) {
                    const float *D = layer ? NEAR_D : FAR_D;
                    const int nd = layer ? 8 : 5;
                    for (int q = 0; q < nd; ++q) {
                        const float x = sky_at_.x + dx * D[q], z = sky_at_.z + dz * D[q];
                        if (fabsf(x) > HALF_W - 52 || z < 20 || z > WORLD_Z - 20) {
                            break;  // (the world's rim and past it: the regions' own outline stands for it)
                        }
                        const float dh = w.coarse_h(x, z) + 3 - sky_at_.y;  // (+3: the woods on it)
                        best[layer] = std::max(best[layer], dh / sqrtf(D[q] * D[q] + dh * dh));
                    }
                }
                for (int f = 0; f < nlf; ++f) {
                    float da = az - lf[f].az;
                    da -= TAU * floorf((da + PI) / TAU);
                    const float q = fabsf(da) / lf[f].half;
                    if (q < 1) {
                        const uint8_t k = lf[f].kind;
                        // (a peak: a mountain's pointed top, not a mound)
                        const float shape = k == 1 ? smoothstep(1.f, 0.75f, q) : k == 3 ? smoothstep(1.f, 0.55f, q) : k == 2 ? (1 - q) * (1 - 0.35f * q) / (1 + 0.6f * q) : expf(-2.4f * q * q);
                        const float e = lf[f].base + (lf[f].top - lf[f].base) * shape;  // (their own layer: a shape against the far hills)
                        if (e > best[2]) {  // (a snowy peak: white above two thirds of its height, a cap, not its outline)
                            // (its top always white, however little of it shows over what stands in front)
                            best[2] = e, snowline = lf[f].snow ? std::min(lf[f].base + 0.65f * (lf[f].top - lf[f].base), lf[f].top - 0.008f) : 9.f;
                        }
                    }
                }
                sky_work_[0][i] = std::max(best[0], best[1] * 0.98f), sky_work_[1][i] = best[1], sky_work_[2][i] = best[2], sky_work_[3][i] = snowline;
            }
            sky_next_ = end;
            if (sky_next_ > RIDGE_N) {
                memcpy(sky_real_, sky_work_, sizeof(sky_real_));
                sky_next_ = -1, sky_have_ = true, ridge_dirty_ = true;
            }
        }
        if (ridge_dirty_) {
            ridge_dirty_ = false;
            for (int l = 0; l < 2; ++l) {
                for (int i = 0; i <= RIDGE_N; ++i) {
                    ridge_[l][i] = sky_have_ ? std::max(ridge_noise_[l][i], sky_real_[l][i]) : ridge_noise_[l][i] * (l ? 2.f : 1.25f);
                }
            }
            for (int i = 0; i <= RIDGE_N; ++i) {
                ridge_[2][i] = sky_have_ ? sky_real_[2][i] : -1.f;
                ridge_[3][i] = sky_have_ ? sky_real_[3][i] : 9.f;
            }
        }
    }
    {
        // a new light version when the light has moved on enough to show
        const float dc = fabsf(l.sun_col.r - lit_sun_col_.r) + fabsf(l.sun_col.g - lit_sun_col_.g) + fabsf(l.amb_col.r - lit_amb_col_.r) +
                         fabsf(l.amb_col.b - lit_amb_col_.b);
        const float wet_now = std::max(v.weather.rain, w.wet), cover_now = std::max(w.drift, w.fresh);
        if (dot(l.sun, lit_sun_) < 0.9995f || dc > 4 || fabsf(l.sun_k + l.amb_k - lit_k_) > 0.01f || fabsf(wet_now - lit_wet_) > 0.05f ||
                fabsf(cover_now - lit_cover_) > 0.04f) {
            lit_sun_ = l.sun, lit_sun_col_ = l.sun_col, lit_amb_col_ = l.amb_col, lit_k_ = l.sun_k + l.amb_k, lit_wet_ = wet_now, lit_cover_ = cover_now;
            light_v_ = uint16_t(light_v_ % 65535 + 1);
        }
        sky_light_ = l, sky_light_.lamp_k = 0, sky_light_.n_glows = 0;
    }
    {
        // the clouds' shadows: by day (none under an overcast, where the sun is weak, or at night), more of them as
        // the sky fills; drifting downwind
        const float dt = cs_t_ < 0 ? 0.f : clampf(v.time - cs_t_, 0, 0.5f);
        cs_t_ = v.time;
        cs_ox_ -= v.wind.x * dt * 3, cs_oz_ -= v.wind.z * dt * 3;
        cs_k_ = 0.3f * smoothstep(0.26f, 0.5f, l.sun_k) * smoothstep(0.08f, 0.3f, l.sun.y);
        cs_thr_ = 0.66f - 0.26f * v.weather.cloud;
    }
    DrawStats stats;
    const bool timing = clock_us && v.timing;
    int64_t t_mark = timing ? clock_us() : 0;
    {
        // the land's outline, sampled every 4th column: the sky need not be drawn under it
        constexpr int STEP = 4, NS = 8;
        static const float DIST[NS] = {3, 6, 10, 15, 21, 28, 34, 40};
        const float reach0 = std::min(DRAW, l.fog1 + 4);
        float lo[W / 2 / STEP + 2];
        for (int k = 0; k <= W / 2 / STEP; ++k) {
            const float a = (float(std::min(k * STEP, W / 2 - 1) * 2) + 1 - cam.cx) / cam.focal;
            const V3 d = cam.right * a + cam.fwd;
            const V3 dh = norm(V3{d.x, 0, d.z});
            float best = -1;
            for (int s = 0; s < NS && DIST[s] < reach0 - 2; ++s) {
                const V3 p = cam.pos + dh * DIST[s];
                const float dy = w.hf.ground(p.x, p.z).h - cam.pos.y;
                best = std::max(best, dy / sqrtf(DIST[s] * DIST[s] + dy * dy));
            }
            lo[k] = best - 0.012f;
        }
        for (int bx = 0; bx < W / 2; ++bx) {  // between samples: the lower of the two (the land may dip between)
            const int k = bx / STEP;
            cover_[bx] = std::min(lo[k], lo[std::min(k + 1, W / 2 / STEP)]);
        }
    }
    sky_.draw(fb, cam, l, v.sky, v.time);
    if (v.weather.flash > flash_was_ + 0.3f) {  // a new strike: a new bolt
        bolt_seed_ = uint32_t(v.time * 977.f) ^ 0x5BD1E995u;
    }
    flash_was_ = v.weather.flash;
    if (v.weather.flash > 0.6f) {
        draw_bolt(fb, cam, v);
    }
    if (timing) {
        const int64_t t = clock_us();
        stats.us[10] += t - t_mark;
        t_mark = t;
    }
    scene_.clear();
    const float reach = std::min(DRAW, l.fog1 + 4);
    auto flat_dist = [&](V3 p) {  // (from the camera, across the ground)
        return sqrtf((p.x - cam.pos.x) * (p.x - cam.pos.x) + (p.z - cam.pos.z) * (p.z - cam.pos.z));
    };
    // Things beyond the near land, drawn over the sky: tall places as silhouettes in the haze, trailheads not yet
    // run (a marker pole with a pennant), meteorites (a faint pillar of light), the job's beam. Those past the far
    // land go first; then the far land; then those on it, unless a far hill stands between.
    const float far = v.far > reach + World::FAR_CELL ? v.far : 0;
    auto hidden = [&](V3 top, float dxz) {  // behind the far land's own rise on the way there
        if (far <= 0 || dxz <= reach) {
            return false;
        }
        const float ux = (top.x - cam.pos.x) / dxz, uz = (top.z - cam.pos.z) / dxz, slope = (top.y - cam.pos.y) / dxz;
        for (float s = reach + 4; s < std::min(dxz, far) - 6; s += 10) {
            // (the far land's height there, between its grid's corners, and half a metre's grace: no blinking at the edge)
            const float fx = (cam.pos.x + ux * s + HALF_W) / World::FAR_CELL, fz = (cam.pos.z + uz * s) / World::FAR_CELL;
            const int i = int(fx), j = int(fz);
            if (i >= 0 && j >= 0 && i + 1 < World::FAR_NX && j + 1 < World::FAR_NZ && w.far_ready(i, j) && w.far_ready(i + 1, j + 1) &&
                    w.far_ready(i + 1, j) && w.far_ready(i, j + 1)) {  // (all four corners built: none read as 0)
                const float tx = fx - float(i), tz = fz - float(j);
                const float h = (w.far_h(i, j) * (1 - tx) + w.far_h(i + 1, j) * tx) * (1 - tz) + (w.far_h(i, j + 1) * (1 - tx) + w.far_h(i + 1, j + 1) * tx) * tz;
                if ((h - 0.5f - cam.pos.y) / s > slope) {
                    return true;
                }
            }
        }
        return false;
    };
    auto beyond = [&](float lo, float hi) {  // those between lo and hi (m, across the ground)
        auto band = [&](float dxz) {
            return dxz > lo && dxz <= hi;
        };
        if (v.beacon_on) {
            const V3 bp = v.beacon_at;
            if (band(length(V3{bp.x - cam.pos.x, 0, bp.z - cam.pos.z}))) {
                draw_beacon(fb, cam, w, v, bp);
            }
        }
        View hazy = v;
        hazy.light.fog0 = reach - 6, hazy.light.fog1 = std::max(210.f, far * 1.6f);
        for (int s = 0; s < w.site_count(); ++s) {
            const Site &site = w.site(s);
            if (site.kind != TOWER && site.kind != GIANT && site.kind != ARCH && site.kind != FALLS) {
                continue;
            }
            const float dxz = length(V3{site.p.x - cam.pos.x, 0, site.p.z - cam.pos.z});
            float d;
            if (band(dxz) && dxz < 170 && in_view(cam, site.p + V3{0, 5, 0}, 10, 180, &d) && !hidden(site.p + V3{0, 7, 0}, dxz)) {
                draw_site(fb, cam, w, hazy, s);
            }
        }
        // camps past the land's reach: their fire's glow at night, its smoke by day, so a camp shows from afar (giving
        // way to the camp itself over the reach's last 8 m)
        for (int s = 0; s < w.site_count(); ++s) {
            const Site &site = w.site(s);
            if (site.kind != CAMP) {
                continue;
            }
            const float yaw = site_yaw(s);  // (where draw_site has its fire)
            const float ox = cosf(yaw) + 4.6f * sinf(yaw), oz = 4.6f * cosf(yaw) - sinf(yaw);
            const float dxz = length(V3{site.p.x + ox - cam.pos.x, 0, site.p.z + oz - cam.pos.z});
            if (!band(dxz) || dxz > 240) {
                continue;  // (its ground not looked up: off the heightfield's square round the camera, it is worked out afresh)
            }
            const V3 at = V3{site.p.x, w.hf.ground(site.p.x, site.p.z).h + 0.35f, site.p.z} + V3{ox, 0, oz};
            float d;
            if (!in_view(cam, at + V3{0, 7, 0}, 9, 250, &d) || hidden(at + V3{0, 3, 0}, dxz)) {
                continue;
            }
            const float k = smoothstep(reach - 2, reach + 6, dxz);
            draw_plume(fb, cam, hazy, at, dxz, k);
            if (v.dusk > 0.3f) {
                const float px = dxz / cam.focal, f = k * smoothstep(0.3f, 0.6f, v.dusk) * (1 - 0.6f * hazy.light.fog(dxz));
                cam.glow_at(fb, at + V3{0, 0.8f, 0}, std::max(0.9f, 2.5f * px), rgb(int(200 * f), int(110 * f), int(40 * f)), 0.3f, 12);
            }
        }
        for (int t = 0; t < w.challenge_count(); ++t) {
            const Challenge &ch = w.challenge(t);
            const V3 b = ch.flag[0];
            const float dxz = length(V3{b.x - cam.pos.x, 0, b.z - cam.pos.z});
            float d;
            if (ch.region >= w.open_regions || (v.trails_done >> t & 1) || v.trail == t || !band(dxz) || dxz > 150 ||
                    !in_view(cam, b + V3{0, 3, 0}, 4, 160, &d) || hidden(b + V3{0, 6, 0}, dxz)) {
                continue;
            }
            const int k = int(20 * (1 - (dxz - reach) / (150 - reach))) + 4;
            const V3 top = b + V3{0, 6, 0}, side = norm(cross(V3{0, 1, 0}, cam.fwd));
            const V3 pole[4] = {b - side * 0.25f, b + side * 0.25f, top + side * 0.25f, top - side * 0.25f};
            cam.tint_world(fb, pole, 4, rgb(235, 225, 205), k);
            const V3 pennant[3] = {top, top + side * 2.2f + V3{0, -0.6f, 0}, top + V3{0, -1.3f, 0}};
            cam.tint_world(fb, pennant, 3, rgb(255, 120, 40), k + 4);
        }
        for (int i = 0; i < w.landform_count(); ++i) {  // summits: a pole on the top, to head for
            const V3 b = w.summit(i);
            const float dxz = length(V3{b.x - cam.pos.x, 0, b.z - cam.pos.z});
            float d;
            if (w.landform(i).region >= w.open_regions || !band(dxz) || dxz > 400 || !in_view(cam, b + V3{0, 4, 0}, 6, 410, &d) ||
                    hidden(b + V3{0, 7, 0}, dxz)) {
                continue;
            }
            const int k = int(18 * (1 - (dxz - reach) / (400 - reach))) + 5;
            const float wd = std::max(0.25f, 0.004f * dxz);
            const V3 top = b + V3{0, 7.5f, 0}, side = norm(cross(V3{0, 1, 0}, cam.fwd));
            const V3 pole[4] = {b - side * wd, b + side * wd, top + side * wd, top - side * wd};
            cam.tint_world(fb, pole, 4, rgb(240, 236, 228), k);
            const V3 pennant[3] = {top, top + side * (2.6f + 0.01f * dxz) + V3{0, -0.7f, 0}, top + V3{0, -1.5f - 0.004f * dxz, 0}};
            cam.tint_world(fb, pennant, 3, (v.summits_done >> i & 1) ? rgb(90, 200, 100) : rgb(80, 150, 255), k + 6);
        }
        for (int i = 0; v.meteors && i < MAX_METEORS; ++i) {  // a column a few pixels wide, a brighter core, a glow where it stands
            const Meteorite &m = v.meteors[i];
            const float dxz = m.on ? length(V3{m.p.x - cam.pos.x, 0, m.p.z - cam.pos.z}) : 0;
            if (!m.on || !band(dxz) || dxz >= 420 || hidden(m.p + V3{0, 20, 0}, dxz)) {
                continue;
            }
            const V3 across = norm(cross(V3{0, 1, 0}, cam.fwd));
            const V3 side = across * std::max(0.9f, 0.012f * dxz), core = across * std::max(0.3f, 0.004f * dxz);
            const int k = int((10 + 14 * v.dusk) * (1 - dxz / 420));
            for (int sg = 0; sg < 8 && k > 0; ++sg) {
                const float y0 = float(sg) * 8, y1 = y0 + 8;
                const V3 q[4] = {m.p - side + V3{0, y0, 0}, m.p + side + V3{0, y0, 0}, m.p + side * 0.8f + V3{0, y1, 0}, m.p - side * 0.8f + V3{0, y1, 0}};
                cam.tint_world(fb, q, 4, rgb(150, 130, 255), std::max(1, k - 2 * sg));
                const V3 c[4] = {m.p - core + V3{0, y0, 0}, m.p + core + V3{0, y0, 0}, m.p + core + V3{0, y1, 0}, m.p - core + V3{0, y1, 0}};
                cam.tint_world(fb, c, 4, rgb(225, 215, 255), std::max(1, k - 3 * sg));
            }
            if (v.dusk > 0.3f) {
                cam.glow_at(fb, m.p + V3{0, 1, 0}, std::max(1.5f, 0.02f * dxz), rgb(90, 75, 170), 0.3f, 16);
            }
        }
    };
    // The trees past the land's reach, in outline on the far land (drawn among its cells): the nearest v.far_trees,
    // by how far past the reach each stands stretched or shrunk a little its own way (where they stop is ragged, not
    // a ring), the last sixteen of those fading by their rank, and all fading out by the far land's edge. Those
    // still coming in are the near land's (their outlines under them, going as they come in).
    const bool outlines = far > 0 && v.far_trees > 0;
    auto on_far = [&w](V3 p) {  // (on the far land as drawn, worked out: not the world's rim, left to the sky's far ridges)
        const int i = int(floorf((p.x + HALF_W) / World::FAR_CELL)), j = int(floorf(p.z / World::FAR_CELL));
        return i >= 0 && j >= 0 && i < World::FAR_NX && j < World::FAR_NZ && w.far_col(i, j) != 0;
    };
    n_far_trees_ = 0;
    outline_.k = 0;
    const V3 fh{cam.fwd.x, 0, cam.fwd.z};
    if (outlines && length(fh) > 0.1f) {
        const V3 ahead = norm(fh), across{-ahead.z, 0, ahead.x}, up{0, 1, 0}, side = norm(cross(up, cam.fwd));
        auto way = [&](V3 d) {  // (a way, in the camera's frame)
            return V3{dot(d, cam.right), dot(d, cam.up), dot(d, cam.fwd)};
        };
        outline_.side = way(side), outline_.up = way(up);
        outline_.lit[0] = l.light_at(norm(ahead * -1 - side * 0.8f + up * 0.4f));
        outline_.lit[1] = l.light_at(norm(ahead * -1 + side * 0.8f + up * 0.4f));
        outline_.lit[2] = l.light_at(norm(ahead * -1 + up * 0.8f));
        outline_.lit[3] = l.light_at(norm(ahead * -1 + up * 0.3f));
        outline_.lit[4] = l.light_at(norm(ahead * -1 + up));
        const int most = std::min(v.far_trees, FAR_TREES);
        outline_.k = std::min(1.f, float(most) / 16);  // (as they come in: the near land's too)
        const float r1 = std::min(far, 110.f), T = CELL * 3;
        float x0 = cam.pos.x, x1 = x0, z0 = cam.pos.z, z1 = z0;  // (the view's wedge out to r1: its box)
        for (float s = -0.85f; s < 1; s += 0.85f) {
            const V3 e = cam.pos + norm(ahead + across * s) * r1;
            x0 = std::min(x0, e.x), x1 = std::max(x1, e.x), z0 = std::min(z0, e.z), z1 = std::max(z1, e.z);
        }
        auto by_key = [](const FarTree & a, const FarTree & b) {
            return a.key < b.key;
        };
        for (int j = int(floorf((z0 - 7) / T)); j <= int(floorf((z1 + 7) / T)); ++j) {
            // (the row's blocks whose middles lie in the wedge, from reach - 6 to r1 + 6 ahead, a little wider than
            // the view: from where across the ground, x, they start to where they end)
            const float zc = (float(j) + 0.5f) * T - cam.pos.z;
            float lo = x0 - 7 - cam.pos.x, hi = x1 + 7 - cam.pos.x;
            auto limit = [&](float a, float c) {  // a x <= c
                if (a > 1e-4f) {
                    hi = std::min(hi, c / a);
                } else if (a < -1e-4f) {
                    lo = std::max(lo, c / a);
                } else if (c < 0) {
                    hi = lo - 1;
                }
            };
            limit(-ahead.x, ahead.z * zc - (reach - 6));
            limit(ahead.x, r1 + 6 - ahead.z * zc);
            limit(across.x - 0.85f * ahead.x, 10 - (across.z - 0.85f * ahead.z) * zc);
            limit(-across.x - 0.85f * ahead.x, 10 + (across.z + 0.85f * ahead.z) * zc);
            for (int i = int(ceilf((lo + cam.pos.x) / T - 0.5f)); i <= int(floorf((hi + cam.pos.x) / T - 0.5f)); ++i) {
                const Tree *t = w.tree(i, j);
                float d;
                if (!t || t->kind == 3 || !in_view(cam, t->base + V3{0, t->h / 2, 0}, t->h, r1, &d)) {
                    continue;
                }
                const float dxz = flat_dist(t->base);
                if (dxz > r1 || std::min(reach + t->h - d, reach + 4 - dxz) > 0 || !on_far(t->base)) {
                    continue;
                }
                const float key = reach + (dxz - reach) * (0.7f + 0.6f * hash2(i, j, 89));
                if (n_far_trees_ == most && key >= far_trees_[0].key) {
                    continue;
                }
                if (n_far_trees_ == most) {
                    std::pop_heap(far_trees_, far_trees_ + n_far_trees_--, by_key);
                }
                far_trees_[n_far_trees_++] = {key, d, dxz, int16_t(i), int16_t(j), 32};
                std::push_heap(far_trees_, far_trees_ + n_far_trees_, by_key);
            }
        }
        std::sort_heap(far_trees_, far_trees_ + n_far_trees_, by_key);
        int n = 0;
        for (int k = 0; k < n_far_trees_; ++k) {
            FarTree f = far_trees_[k];
            f.fade = int(32 * std::min(1.f, float(most - k) / 16) * (1 - smoothstep(r1 - 14, r1 - 2, f.dxz)) + 0.5f);
            f.key = f.d - World::FAR_CELL / 2;  // (among the cells: after its own)
            if (f.fade > 0) {
                far_trees_[n++] = f;
            }
        }
        n_far_trees_ = n;
        std::sort(far_trees_, far_trees_ + n, [](const FarTree & a, const FarTree & b) {
            return a.key > b.key;
        });
    }
    stats.outlines = n_far_trees_;
    if (far > 0) {
        w.far_budget = 1;
        draw_outer(fb, cam, w, v, far - 8, std::min(OUTER_MAX, far + OUTER_EXTRA));
        beyond(far, 1e9f);
        draw_far(fb, cam, w, v, reach - 2, far);
        beyond(reach, far);
    } else {
        beyond(reach, 1e9f);
    }
    if (timing) {
        const int64_t t = clock_us();
        stats.us[10] += t - t_mark;  // (with the sky)
        t_mark = t;
    }
    // the land: 4 m cells far out, the four 2 m cells they hold near the camera
    const int ci = int(floorf(cam.pos.x / (2 * CELL))), cj = int(floorf(cam.pos.z / (2 * CELL)));
    const int R = std::min(BIG_R, int(reach / (2 * CELL)) + 1), G = 2 * BIG_R + 1;
    for (int bj = cj - R; bj <= cj + R; ++bj) {  // which are drawn as their four cells: near ones, and water
        for (int bi = ci - R; bi <= ci + R; ++bi) {
            const float dxz = length(V3{(float(bi) + 0.5f) * 2 * CELL - cam.pos.x, 0, (float(bj) + 0.5f) * 2 * CELL - cam.pos.z});
            bool small = dxz <= NEAR + 2;
            for (int k = 0; k < 4 && !small && dxz <= reach + 6; ++k) {
                small = w.cell(bi * 2 + (k & 1), bj * 2 + (k >> 1)).wet;
            }
            small_[(bj - cj + BIG_R) * G + (bi - ci + BIG_R)] = small;
        }
    }
    small_ci_ = ci, small_cj_ = cj, small_r_ = R;
    auto is_small = [&](int bi, int bj) {
        return std::abs(bi - ci) <= R && std::abs(bj - cj) <= R && small_[(bj - cj + BIG_R) * G + (bi - ci + BIG_R)];
    };
    auto big_mid = [&](int bi, int bj) {  // (where a 4 m cell is keyed, and a 2 m one)
        return V3{(float(bi) + 0.5f) * 2 * CELL, w.hf.vh(bi * 2 + 1, bj * 2 + 1), (float(bj) + 0.5f) * 2 * CELL};
    };
    auto cell_mid = [&](int i, int j) {
        return V3{(float(i) + 0.5f) * CELL, w.hf.vh(i, j), (float(j) + 0.5f) * CELL};
    };
    for (int bj = cj - R; bj <= cj + R; ++bj) {
        for (int bi = ci - R; bi <= ci + R; ++bi) {
            const V3 c = big_mid(bi, bj);
            const float dxz = length(V3{c.x - cam.pos.x, 0, c.z - cam.pos.z});
            if (dxz > reach + 3) {
                continue;
            }
            float d;
            if (!in_view(cam, c, 2 * CELL * 1.5f, reach, &d)) {
                continue;
            }
            if (!is_small(bi, bj)) {
                const int fan = int(is_small(bi, bj - 1)) | int(is_small(bi + 1, bj)) << 1 | int(is_small(bi, bj + 1)) << 2 | int(is_small(bi - 1, bj)) << 3;
                if (fan) {
                    scene_.add(d, K_FAN, bi, bj * 16 + fan);
                } else {
                    scene_.add(d, K_BIG, bi, bj);
                }
            } else {
                for (int k = 0; k < 4; ++k) {
                    const int i = bi * 2 + (k & 1), j = bj * 2 + (k >> 1);
                    const V3 cc = cell_mid(i, j);
                    float dd;
                    if (in_view(cam, cc, CELL * 1.5f, reach, &dd)) {
                        scene_.add(dd, K_CELL, i, j);
                    }
                }
            }
        }
    }
    // rocks (a cell's own), trees (a 6 m block's own)
    {
        const float rr = std::min(reach, 30.f);
        const int b0x = int(floorf((cam.pos.x - rr) / (CELL * 8))), b1x = int(floorf((cam.pos.x + rr) / (CELL * 8)));
        const int b0z = int(floorf((cam.pos.z - rr) / (CELL * 8))), b1z = int(floorf((cam.pos.z + rr) / (CELL * 8)));
        for (int bj = b0z; bj <= b1z; ++bj) {
            for (int bi = b0x; bi <= b1x; ++bi) {
                const RockBlock &rb = rock_blocks_.get(bi, bj, [&w](int x, int z, RockBlock * b) {
                    b->n = 0;
                    for (int k = 0; k < 64 && b->n < 14; ++k) {
                        if (w.cell(x * 8 + (k & 7), z * 8 + (k >> 3)).rock) {
                            b->cell[b->n++] = uint8_t(k);
                        }
                    }
                });
                for (int k = 0; k < rb.n; ++k) {
                    const int i = bi * 8 + (rb.cell[k] & 7), j = bj * 8 + (rb.cell[k] >> 3);
                    const CellInfo &c = w.cell(i, j);
                    float d;
                    // (within rr across the ground too, all of which the blocks hold: none comes in at their edge)
                    if (c.rock && in_view(cam, c.rk.c, c.rk.r, rr, &d) && (d < 24 || c.rk.r > 0.6f) && flat_dist(c.rk.c) < rr) {
                        scene_.add(d - c.rk.r * 0.8f, K_ROCK, i, j);
                    }
                }
            }
        }
    }
    // a tree standing between the camera and the truck is left out, so the truck never hides behind one
    P2 truck_px{0, 0};
    float truck_r = 0, truck_z = -1;
    if (v.truck) {
        const V3 tc = cam.to_cam(v.truck->p);
        if (tc.z > 0.5f) {
            truck_px = cam.project(tc), truck_r = 1.9f * cam.focal / tc.z, truck_z = tc.z;
        }
    }
    // (within reach + 4 across the ground too, all of which the blocks looked at hold: none comes in at their edge)
    const int ti = int(floorf(cam.pos.x / (CELL * 3))), tj = int(floorf(cam.pos.z / (CELL * 3))), RB = int((reach + 4) / (CELL * 3)) + 1;
    for (int j = tj - RB; j <= tj + RB; ++j) {
        for (int i = ti - RB; i <= ti + RB; ++i) {
            const Tree *t = w.tree(i, j);
            float d;
            if (t && in_view(cam, t->base + V3{0, t->h / 2, 0}, t->h, reach, &d) && flat_dist(t->base) < reach + 4) {
                const V3 bc = cam.to_cam(t->base);
                if (truck_z > 0 && bc.z > 0.3f && bc.z < truck_z - 1.2f) {
                    const P2 bp = cam.project(bc);
                    const float half = 0.3f * t->h * cam.focal / bc.z;  // about the crown's half width
                    if (fabsf(bp.x - truck_px.x) < half + truck_r && bp.y > truck_px.y - truck_r) {
                        continue;
                    }
                }
                scene_.add(d, K_TREE, i, j);
            }
        }
    }
    for (int s = 0; s < w.site_count(); ++s) {
        const Site &site = w.site(s);
        float d;
        if (site.kind == WRECK && ((v.salvaged >> s & 1) || s == v.tow)) {  // (hauled away, or on the winch: drawn where it is now)
            continue;
        }
        if (in_view(cam, site.p + V3{0, 2, 0}, site.kind == GIANT ? 10.f : 6.f, reach, &d)) {
            scene_.add(d, K_SITE, s);
        }
    }
    if (v.tow >= 0) {
        float d;
        if (in_view(cam, v.tow_p + V3{0, 1, 0}, 4.f, reach, &d)) {
            scene_.add(d, K_TOW, 0);
        }
    }
    if (v.fallen_on) {  // (keyed by its nearer end: over the ground it lies on, as a rock is)
        float d;
        if (in_view(cam, (v.fallen_root + v.fallen_top) * 0.5f + V3{0, 0.6f, 0}, 6.f, reach, &d)) {
            scene_.add(std::min(d, std::min(cam.to_cam(v.fallen_root).z, cam.to_cam(v.fallen_top).z)) - 0.5f, K_FALLEN, 0);
        }
    }
    for (int k = 0; k < NREGIONS - 1; ++k) {
        const V3 g = w.gate(k);
        float d;
        if (in_view(cam, {g.x, w.hf.ground(g.x, g.z).h + 1.5f, g.z}, 5, reach, &d)) {
            scene_.add(d, K_GATE, k);
        }
    }
    if (v.beacon_on) {
        const V3 bp = v.beacon_at;
        float d;
        if (length(V3{bp.x - cam.pos.x, 0, bp.z - cam.pos.z}) <= reach && in_view(cam, bp + V3{0, 10, 0}, 20, reach, &d)) {
            scene_.add(d, K_BEACON, 0);
        }
    }
    if (v.stranded_on) {
        float d;
        if (in_view(cam, v.stranded + V3{0, 1, 0}, 3, reach, &d)) {
            scene_.add(d, K_STRANDED, 0);
        }
    }
    if (v.ghost_on) {
        float d;
        if (in_view(cam, v.ghost + V3{0, 1, 0}, 3, reach, &d)) {
            scene_.add(d - 2.5f, K_GHOST, 0);  // (its near end's depth: over the ground it stands on, as a rock is)
        }
    }
    if (v.meteors) {  // meteorites: near ones in the scene (far ones: their pillars, above)
        for (int i = 0; i < MAX_METEORS; ++i) {
            const Meteorite &m = v.meteors[i];
            if (!m.on) {
                continue;
            }
            const float dxz = length(V3{m.p.x - cam.pos.x, 0, m.p.z - cam.pos.z});
            float d;
            if (dxz <= reach && in_view(cam, m.p, 1.5f, reach, &d)) {
                scene_.add(d, K_METEOR, i);
            }
        }
    }
    if (v.streak >= 0 && v.streak <= 1) {  // a falling star: a bright head and a fading tail across the sky
        const V3 a = cam.pos + v.streak_from * 900, b = cam.pos + v.streak_to * 900;
        const float t = v.streak;
        const V3 head = a + (b - a) * t, tail = a + (b - a) * std::max(0.f, t - 0.25f);
        P2 sh, st;
        if (cam.screen(head, &sh) && cam.screen(tail, &st)) {
            line(fb, st.x, st.y, sh.x, sh.y, rgb(200, 200, 255));
            line(fb, st.x, st.y + 1, sh.x, sh.y + 1, rgb(140, 140, 220));
            dot_px(fb, sh.x - 1, sh.y - 1, rgb(255, 255, 255), 3);
        }
    }
    for (int i = 0; i < World::CRATES; ++i) {  // crates not yet found (and in a region open to the truck)
        float d;
        if ((v.crates_found >> i & 1) || region_at(w.crate(i).z) >= w.open_regions) {
            continue;
        }
        if (in_view(cam, w.crate(i) + V3{0, 0.3f, 0}, 0.6f, std::min(reach, 26.f), &d)) {
            scene_.add(d, K_CRATE, i);
        } else if (w.crate_climb(i) && in_view(cam, w.crate(i) + V3{0, 1.5f, 0}, 1.6f, 140, &d) && d > 26 &&
                   !hidden(w.crate(i) + V3{0, 3.2f, 0}, sqrtf((w.crate(i).x - cam.pos.x) * (w.crate(i).x - cam.pos.x) + (w.crate(i).z - cam.pos.z) * (w.crate(i).z - cam.pos.z)))) {  // up a climb: its pennant
            scene_.add(d, K_CRATE, i, 2);
        } else if (in_view(cam, w.crate(i) + V3{0, 0.5f, 0}, 0.6f, 70, &d) && d > 26) {  // farther: now and then a glint off it
            scene_.add(d, K_CRATE, i, 1);
        }
    }
    for (int i = 0; v.animals && i < MAX_ANIMALS; ++i) {  // wildlife
        const Animal &a = v.animals[i];
        float d;
        if (a.on && in_view(cam, a.p + V3{0, 0.5f, 0}, 1.2f, reach, &d)) {
            scene_.add(animal_key(cam, w, a), K_ANIMAL, i);
        }
    }
    for (int i = 0; i < w.landform_count(); ++i) {  // the summits' cairns
        float d;
        if (w.landform(i).region < w.open_regions && in_view(cam, w.summit(i) + V3{0, 2, 0}, 3, reach, &d)) {
            scene_.add(d, K_SUMMIT, i);
        }
    }
    for (int i = 0; i < w.post_count(); ++i) {  // the trails' marker posts, to 70 m (past the near land, unless a far hill hides one)
        float d;
        const V3 p = w.post(i);
        if (in_view(cam, p + V3{0, 0.9f, 0}, 1.2f, 70, &d)) {
            const float dxz = sqrtf((p.x - cam.pos.x) * (p.x - cam.pos.x) + (p.z - cam.pos.z) * (p.z - cam.pos.z));
            if (!hidden(p + V3{0, 1.2f, 0}, dxz)) {
                scene_.add(d, K_POST, i);
            }
        }
    }
    for (int i = 0; i < w.crossing_count(); ++i) {  // a ravine's fill under a trail: its rails, to 60 m
        const Crossing &x = w.crossing(i);
        float d;
        if (w.brk(x.brk).kind == 0 && in_view(cam, x.p + V3{0, 1, 0}, x.span + 1, 60, &d)) {
            const float dxz = sqrtf((x.p.x - cam.pos.x) * (x.p.x - cam.pos.x) + (x.p.z - cam.pos.z) * (x.p.z - cam.pos.z));
            if (!hidden(x.p + V3{0, 1.2f, 0}, dxz)) {
                scene_.add(d, K_BRIDGE, i);
            }
        }
    }
    for (int t = 0; t < w.challenge_count(); ++t) {  // trailheads, and the next flags of the trail under way
        const Challenge &ch = w.challenge(t);
        const int first = v.trail == t ? std::max(1, v.trail_next) : 0, last = v.trail == t ? std::min(ch.n - 1, v.trail_next + 3) : 0;
        for (int f = first; f <= last; ++f) {
            float d;
            if (in_view(cam, ch.flag[f] + V3{0, 1.2f, 0}, 2.5f, reach, &d)) {
                scene_.add(d, K_FLAG, t, f);
            }
        }
    }
    // the truck, and effects and weather at their own depth: those nearer than
    // the truck's middle go after it (in front), the rest before it
    float truck_d = -1e9f, truck_key = -1e9f;
    FxView fv;
    fv.light = light_screen(cam, l.sun);
    // (the dust's budget: a sand plume behind a truck at speed would cover the screen many times over, 15 ms of a
    // frame on the board; held to about 24k pixels, ~3 ms, its puffs smaller; and while frames run long, as the
    // effects thin out (to 60%), down to a third of that)
    fv.cloud_scale = v.fx ? v.fx->cloud_scale(cam, 24000 * (1 - 1.67f * (1 - std::max(0.6f, v.fx->density)))) : 1.f;
    if (v.truck) {
        truck_d = cam.to_cam(v.truck->p).z;
        truck_key = truck_d - 2.6f;
        if (truck_d > 0.5f) {
            const P2 ts = cam.project(cam.to_cam(v.truck->p + v.truck->by * 0.5f));
            fv.avoid_x = ts.x, fv.avoid_y = ts.y, fv.avoid_r = 2.2f * cam.focal / truck_d, fv.avoid_depth = truck_d;
        }
        scene_.add(truck_key, K_TRUCK, 0);
    }
    auto fx_key = [&](float d) {
        return v.truck && d < truck_d ? std::min(d, truck_key - 0.001f) : d;
    };
    const float tx = (cam.cx + 6) / cam.focal;
    if (v.fx) {
        for (int k = 0; k < v.fx->count(); ++k) {
            const V3 c = cam.to_cam(v.fx->bit(k).p);
            if (c.z > 0.35f && c.z < reach && fabsf(c.x) < c.z * tx + 3 && fabsf(c.y) < c.z * tx + 3) {
                scene_.add(fx_key(c.z), K_FX, k);
            }
        }
    }
    if (v.air) {
        for (int k = 0; k < std::min(v.motes, v.air->count()); ++k) {
            const V3 c = cam.to_cam(v.air->pos(k));
            if (c.z > 1.2f && fabsf(c.x) < c.z * tx + 1 && fabsf(c.y) < c.z * tx + 1) {
                scene_.add(fx_key(c.z), K_MOTE, k);
            }
        }
    }
    scene_.sort();
    if (v.tracks) {
        v.tracks->index(CELL);
    }
    if (v.splats) {
        v.splats->index(CELL);
    }
    if (v.ripples) {
        v.ripples->index(CELL);
    }
    stats.items = scene_.size();
    if (timing) {
        t_mark = clock_us();
    }
    // what comes into the land's reach fades in over its last 8 m (a tree, a rock, a place), not whole in one frame:
    // by how far inside the edge it came in at it stands, room (in_view's reach and radius above, across the ground)
    Camera faded = cam;
    auto fading = [&](float room) -> const Camera & {
        faded.fade = std::clamp(int(room * 4 + 0.5f), 0, 32);
        return faded.fade < 32 ? faded : cam;
    };
    for (int n = 0; n < scene_.size(); ++n) {
        const SceneItem &it = scene_[n];
        if (timing && n > 0) {
            const int64_t t = clock_us();
            stats.us[stat_slot(scene_[n - 1].kind)] += t - t_mark;
            t_mark = t;
        }
        switch (it.kind) {
        case K_CELL: {
            const float dist = length(V3{(float(it.a) + 0.5f) * CELL - cam.pos.x, 0, (float(it.b) + 0.5f) * CELL - cam.pos.z});
            draw_cell(fb, cam, w, v, it.a, it.b, dist);
            ++stats.cells;
            break;
        }
        case K_FAN:
        case K_BIG: {
            const int bj = it.kind == K_FAN ? (it.b >> 4) : it.b;  // (a fan carries its sides in the low bits)
            draw_big(fb, cam, w, v, it.a, bj, length(V3{(float(it.a) + 0.5f) * 2 * CELL - cam.pos.x, 0, (float(bj) + 0.5f) * 2 * CELL - cam.pos.z}),
                     it.kind == K_FAN ? (it.b & 15) : 0);
        }
        ++stats.big;
        break;
        case K_ROCK: {
            const Rock &rk = w.cell(it.a, it.b).rk;
            const float rr = std::min(reach, 30.f), edge = rk.r > 0.6f ? rr + rk.r : std::min(24.f, rr + rk.r);
            const Camera &c = fading(std::min(edge - it.depth - rk.r * 0.8f, rr - flat_dist(rk.c)));
            if (it.depth < 26) {  // its shadow: a rock sits on the ground, not over it
                blob_shadow(fb, c, w, l, rk.c, rk.r * 1.05f, rk.ry * 1.4f);
            }
            draw_rock(fb, c, l, rk, it.depth);
            break;
        }
        case K_TREE: {
            const Tree *t = w.tree(it.a, it.b);
            if (t) {
                const Camera &c = fading(std::min(reach + t->h - it.depth, reach + 4 - flat_dist(t->base)));
                if (outline_.k > 0 && c.fade < 32 && on_far(t->base)) {  // (its outline on the far land under it, going as it comes in)
                    Camera o = cam;
                    o.fade = int(float(32 - c.fade) * outline_.k + 0.5f);
                    draw_outline(fb, o, l, *t, it.depth);
                }
                draw_tree(fb, c, w, v, *t, it.depth);
            }
            break;
        }
        case K_SITE: {
            // (a lookout, an arch, falls or a giant tree shows past the reach too, hazy, until the near one stands
            // over it whole: not faded, or it would thin out as the hazy one goes)
            const int kind = w.site(it.a).kind;
            const bool far_too = kind == TOWER || kind == GIANT || kind == ARCH || kind == FALLS;
            draw_site(fb, far_too ? cam : fading(reach + 6 - it.depth), w, v, it.a);
            break;
        }
        case K_GATE:
            draw_gate(fb, fading(reach + 5 - it.depth), w, v, it.a);
            break;
        case K_BEACON:
            draw_beacon(fb, cam, w, v, v.beacon_at);
            break;
        case K_GHOST:
            draw_ghost(fb, fading(reach + 0.5f - it.depth), w, v);
            break;
        case K_STRANDED:
            draw_stranded(fb, fading(reach + 3 - it.depth), w, v);
            break;
        case K_FLAG:
            draw_flag(fb, fading(reach + 2.5f - it.depth), w, v, it.a, it.b, it.depth);
            break;
        case K_SUMMIT:
            draw_summit(fb, fading(reach + 3 - it.depth), w, v, it.a, it.depth);
            break;
        case K_POST:
            draw_post(fb, cam, w, v, it.a, it.depth);
            break;
        case K_BRIDGE:
            draw_bridge(fb, cam, w, v, it.a, it.depth);
            break;
        case K_TOW:
            draw_tow(fb, cam, w, v);
            break;
        case K_FALLEN:  // (a fallen tree fades in at the reach as a standing one does: by its middle, where in_view let it in)
            draw_fallen(fb, fading(reach + 6 - cam.to_cam((v.fallen_root + v.fallen_top) * 0.5f + V3{0, 0.6f, 0}).z), w, v);
            break;
        case K_ANIMAL: {  // (its haze and shadow by its own depth: its key may be nearer)
            const Animal &a = v.animals[it.a];
            draw_animal(fb, cam, w, v, a, cam.to_cam(a.p + V3{0, 0.5f, 0}).z);
            break;
        }
        case K_METEOR:
            draw_meteor(fb, cam, w, v, it.a, it.depth);
            break;
        case K_CRATE:
            if (it.b == 2) {  // a far one up a climb: a pole and a red pennant over it, fogged as far things are
                draw_pennant(fb, cam, w, v, it.a, it.depth);
            } else if (it.b) {  // a far one: only its glint, every few seconds by day
                const float t = fmodf(v.time * 0.35f + float(it.a) * 0.37f, 1.f);
                P2 s;
                if (t < 0.07f && v.dusk < 0.5f && cam.screen(w.crate(it.a) + V3{0, 0.8f, 0}, &s)) {
                    const int r = t < 0.035f ? 3 : 2;
                    const uint16_t g = rgb(255, 250, 225);
                    line(fb, s.x - r, s.y, s.x + r, s.y, g);
                    line(fb, s.x, s.y - r, s.x, s.y + r, g);
                }
            } else {
                draw_crate(fb, fading(std::min(reach, 26.f) + 0.6f - it.depth), w, v, it.a, it.depth);
            }
            break;
        case K_FX:
            v.fx->draw(fb, cam, l, it.a, fv);
            break;
        case K_MOTE:
            v.air->draw(fb, cam, l, it.a, v.mote, v.time);
            break;
        case K_TRUCK:
            if (v.truck_model && v.look) {
                v.truck_model->draw(fb, cam, l, *v.truck, *v.look, w, v.mask);
            }
            break;
        default:
            break;
        }
    }
    if (timing && scene_.size() > 0) {
        stats.us[stat_slot(scene_[scene_.size() - 1].kind)] += clock_us() - t_mark;
    }
    if (st) {
        *st = stats;
    }
}

}  // namespace rb
}  // namespace games
