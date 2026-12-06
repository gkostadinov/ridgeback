// SPDX-License-Identifier: Apache-2.0
// Ridgeback's truck: an original short-bed 4x4 pickup built from convex parts
// (games_model.h) once, its kit (winch, snorkel, rack, light bar, armour)
// as the garage fits it; each frame its wheels, its load and the mud on it
// are added, and a shader paints it: the livery's own shades, charcoal trims
// that keep their order, mud low down, dust on top, snow on what faces up,
// wet and shining after water.
#include "ridgeback.h"

namespace games {
namespace rb {

namespace {
const Livery LIVERIES[NLIVERIES] = {
    {0x9A5424, 0xEE9A30, 0xFFC26A, "Ember"}, {0x781C1C, 0xD23A2C, 0xF6765A, "Crimson"}, {0x13525A, 0x2A9A98, 0x72CFC6, "Lagoon"},
    {0x3A4222, 0x6E7A3C, 0xA2AE68, "Olive"}, {0x8A7350, 0xC9AC7C, 0xEBD3A6, "Dune"},    {0x2E3A48, 0x4E6478, 0x8098B0, "Slate"},
    {0x24402A, 0x3F7A4A, 0x7CC08A, "Moss"},  {0x8A2C1A, 0xE0602A, 0xFFB060, "Sunburst"}, {0x9CA8B6, 0xE2E8EE, 0xFFFFFF, "Polar"},
    {0x1A1C2E, 0x34385A, 0x6A70A8, "Midnight"},
};

// Marker colours: faces this colour take the livery's (or the lamps') shades.
constexpr uint32_t PAINT = 0xEE9A30, PAINT_HI = 0xEE9A31, PAINT_WET = 0xEE9A32, PAINT_DENT = 0xEE9A33;
constexpr uint32_t TAIL = 0xD03529, BAR_LAMP = 0xF4E8B1, REVERSE = 0xF4F0E9;
constexpr uint32_t ROOF = 0xEEEAE0, TRIM = 0x46443F, BEVEL = 0x6E6B63, RACK = 0x7A7872, DARK = 0x242321, ACCENT = 0xB8332A, GLASS = 0x22303C,
                   GLASS_HI = 0x5A7286, LAMP = 0xFFF4D6, AMBER = 0xF0A030, LINER = 0x34322E, TREAD = 0x45433F, GROOVE = 0x33322F, TYRE = 0x242321;
constexpr float ZF = 1.88f, ZB = -1.92f;
constexpr float OX_HOOD_Y = 0.8f, OX_NOSE_Y = 0.68f;  // the Ox's bonnet: its top at the windscreen's foot, at its nose
constexpr float OX_LAMP_X = 0.49f, OX_LAMP_Y = 0.425f;  // its headlamps, high in the front with the grille between
constexpr float TW = 0.4f;

bool is_glass(uint32_t c)
{
    return c == GLASS || c == GLASS_HI;
}
bool is_tyre(uint32_t c)
{
    return c == TREAD || c == GROOVE || c == TYRE;
}
float sq(float x)
{
    return x * x;
}

WheelStyle wheel_style()
{
    WheelStyle w;
    w.tread = TREAD, w.groove = GROOVE, w.tyre = TYRE, w.shoulder = GROOVE;
    w.segments = 20;  // ten lugs, shallow grooves: round at the size it is drawn
    w.groove_r = 0.955f;
    w.letters_on = false;
    return w;
}

class TruckShader : public ModelShader {
public:
    const Light *L = nullptr;
    const TruckLook *t = nullptr;
    const Livery *liv = nullptr;
    V3 spec_at{0, 0, 0};
    V3 h{0, 1, 0}, view{0, 0, 1};  // the half-way vector and the way to the eye, for the whole truck (prepare())
    mutable V3 last_n_{0, 0, 0};
    mutable C3 last_lc_{0, 0, 0};
    void prepare(const Camera &cam)
    {
        view = norm(cam.pos - spec_at);
        h = norm(L->sun + view);
    }

    // The charcoal trims keep their order (tyres always the darkest).
    bool trim(uint32_t base, float I, C3 *out) const
    {
        switch (base) {
        case TRIM:
            *out = ramp3(I, 0x423C33, 0x575045, 0x7C7263, 0.8f);
            return true;
        case BEVEL:
            *out = ramp3(I, 0x575045, 0x72695B, 0x9A8F7E, 0.8f);
            return true;
        case RACK:
            *out = ramp3(I, 0x56544F, 0x7A7872, 0xA29E96, 0.8f);
            return true;
        case ROOF:
            *out = ramp3(I, 0xCFC9BD, 0xEEEAE0, 0xFFFFFF, 0.8f);
            return true;
        case TREAD:
            *out = ramp3(I, 0x2B2D30, 0x3A3C3F, 0x5A5C60, 0.8f);
            return true;
        case GROOVE:
            *out = ramp3(I, 0x232527, 0x2F3134, 0x4A4C50, 0.8f);
            return true;
        case TYRE:
            *out = ramp3(I, 0x1F2123, 0x292B2D, 0x424447, 0.8f);
            return true;
        default:
            return false;
        }
    }

    C3 shade(const ShadeIn &in, const Camera &) const override
    {
        const Light &l = *L;
        uint32_t base = in.color;
        float gloss = in.gloss, emissive = in.emissive;
        const bool lamps = t->dusk > 0.3f;
        if (base == TAIL) {
            base = t->braking ? 0xFF5A40 : 0xD03528;
            emissive = t->braking || lamps ? 1 : 0.45f;
        } else if (base == BAR_LAMP) {
            base = lamps ? LAMP : 0xF4E8B0;
            emissive = lamps ? 1 : 0.35f;
        } else if (base == REVERSE) {
            base = 0xF4F0E8;
            emissive = t->reversing ? 1 : 0.5f;
        }
        const bool glass = is_glass(base), tyre = is_tyre(base);
        // mud lies below the sills and in the arches, not on the doors
        float dirt = t->dirt * smoothstep(0.36f, 0.04f, in.dy) * 0.95f;
        if (in.decal) {
            dirt = emissive > 0.5f ? 0 : dirt * (glass ? 0.5f : 1);
        }
        const float ao = 0.84f + 0.16f * clampf((in.dy + 0.1f) / 0.7f, 0, 1);
        if (in.n.x != last_n_.x || in.n.y != last_n_.y || in.n.z != last_n_.z) {  // a face's decals come right after it: same light
            last_n_ = in.n;
            last_lc_ = l.light_at(in.n);
        }
        const C3 lc = last_lc_;  // the light on this face, for every colour on it
        const float I = lum(lc);
        C3 c;
        if (base == PAINT || base == PAINT_HI || base == PAINT_WET || base == PAINT_DENT) {
            c = base == PAINT_HI ? mixc(c3(liv->mid), c3(liv->light), 0.85f) : ramp3(I, liv->shadow, liv->mid, liv->light, 0.55f);
            c = l.tint(c) + l.shine_h(in.n, h, gloss * (1 - dirt));
            if (base == PAINT_WET) {
                c = c * 0.78f;
            } else if (base == PAINT_DENT) {  // (pushed in: in its own shadow)
                c = c * 0.55f;
            }
            if (dirt > 0) {
                c = mixc(c, modulate(t->dirt_col, lc), dirt);
            }
        } else if (trim(base, I, &c)) {
            c = l.tint(c);
            if (dirt > 0) {
                c = mixc(c, modulate(t->dirt_col, lc), dirt);
            }
        } else {
            const C3 b = dirt > 0 ? mixc(c3(base), t->dirt_col, dirt) : c3(base);
            c = modulate(b, lc);
            const float g = gloss * (1 - dirt);
            if (g > 0) {  // a highlight, and a bright rim at grazing angles
                c = c + l.sun_col * (ipow(std::max(0.f, dot(in.n, h)), 30) * g * l.sun_k * 1.6f) + l.amb_col * (ipow(1 - fabsf(dot(in.n, view)), 3) * 0.175f * g);
            }
            if (emissive > 0) {
                c = mixc(c, c3(base), emissive);
            }
        }
        if (emissive <= 0) {
            c = c * ao;
        }
        if (emissive < 0.5f) {  // what the truck wears
            const float up = in.up;
            if (t->wet > 0) {  // wet: darker and richer, the sky in what faces up, a sharp shine
                c = c * (1 - 0.17f * t->wet);
                c = mixc(c, l.amb_col * 0.95f, t->wet * 0.22f * std::max(0.f, up) * (glass ? 0.5f : 1));
                // (at most 0.3 of the sun's light a face: driving into a low sun, a bed floor or a bonnet glared white whole)
                const float shine = (ipow(std::max(0.f, dot(in.n, h)), 40) * 1.6f + ipow(1 - fabsf(dot(in.n, view)), 4) * 0.25f) * t->wet * l.sun_k;
                c = c + l.sun_col * std::min(shine, 0.3f);
            }
            if (t->dust > 0) {  // a film of dust, thickest on top
                c = mixc(c, modulate(t->dust_col, lc) * ao, t->dust * (glass ? 0.3f : 0.32f + 0.3f * std::max(0.f, up)));
            }
            if (t->snow > 0) {  // snow on what faces up, in snow's own shades; frost on the glass
                const float k = glass ? std::min(0.85f, t->snow * 0.95f) : std::min(1.f, 1.4f * t->snow * smoothstep(0.42f, 0.8f, up)) * (tyre ? 0.4f : 1);
                if (k > 0) {
                    const C3 snowc = glass ? C3{200, 215, 235} : ramp3(I, 0xB9C6DE, 0xE6ECF6, 0xF0F5FF, 1.f);
                    c = mixc(c, snowc, k > 0.55f && !glass && !tyre ? 1.f : k);
                }
            }
        }
        return c;
    }
};

V3 lerp3(V3 a, V3 b, float k)
{
    return a + (b - a) * k;
}

// The tub's hull colours: under and its chamfers dark, the hood's front edge lit.
uint32_t tub_color(void *, V3 n, float *gloss)
{
    *gloss = 0.55f;
    return n.y < -0.3f ? TRIM : (n.z > 0.3f && n.y > 0.3f) ? PAINT_HI : PAINT;
}
uint32_t paint_color(void *, V3, float *gloss)
{
    *gloss = 0.55f;
    return PAINT;
}
uint32_t roof_color(void *, V3, float *gloss)
{
    *gloss = 0.5f;
    return ROOF;
}

// A side decal in (z, y) on the tub, split between its upright face (above y
// 0.4) and the tucked face under it: fills pts[0..] for one of them.
int side_split(const P2 *zy, int n, bool upper, float sx, V3 *out)
{
    int m = 0;
    for (int i = 0; i < n && m < 15; ++i) {
        const P2 &a = zy[i], &b = zy[(i + 1) % n];
        const bool ia = upper ? a.y >= 0.4f : a.y < 0.4f, ib = upper ? b.y >= 0.4f : b.y < 0.4f;
        P2 q[2];
        int k = 0;
        if (ia) {
            q[k++] = a;
        }
        if (ia != ib) {
            const float t2 = (0.4f - a.y) / (b.y - a.y);
            q[k++] = {a.x + (b.x - a.x) * t2, 0.4f};
        }
        for (int j = 0; j < k && m < 16; ++j) {
            const float x = upper ? 0.76f : 0.67f + 0.09f * (q[j].y - 0.05f) / 0.35f;
            out[m++] = {x * sx, q[j].y, q[j].x};
        }
    }
    return m;
}
}  // namespace

Livery custom_livery = {0x6A6A6A, 0xB0B0B0, 0xDADADA, "Your colour"};

const Livery &livery(int i)
{
    return i == CUSTOM_LIVERY ? custom_livery : LIVERIES[std::clamp(i, 0, NLIVERIES - 1)];
}

void set_custom_livery(uint32_t rgb)
{
    // A camera's colour is dull (a print, a sweater in room light): lifted until it reads as paint, and a little
    // richer, before its shadow and its light are made from it.
    float c[3] = {float(rgb >> 16 & 255), float(rgb >> 8 & 255), float(rgb & 255)};
    const float top = std::max({c[0], c[1], c[2], 1.f}), grey = (c[0] + c[1] + c[2]) / 3;
    const float lift = top < 200 ? 200 / top : 1;
    uint32_t mid = 0, shadow = 0, light = 0;
    for (int k = 0; k < 3; ++k) {
        const float v = std::clamp((grey + (c[k] - grey) * 1.3f) * lift, 0.f, 255.f);
        mid = mid << 8 | uint32_t(v);
        shadow = shadow << 8 | uint32_t(v * 0.55f);
        light = light << 8 | uint32_t(v + (255 - v) * 0.45f);
    }
    custom_livery.shadow = shadow, custom_livery.mid = mid, custom_livery.light = light;
}

// ---- building ----------------------------------------------------------------------------------
void TruckModel::build(const Kit &kit)
{
    for (SpotShape &sh : spot_shape_) {  // (their faces are this body's)
        sh.side = 255;
    }
    kit_ = kit;
    Model &M = model;
    M.clear();
    // the Burro is the pickup with its back third pulled in (a short bed, a short wheelbase)
    const float K = kit.body == BURRO ? 0.6f : 1.f, KNEE = -0.6f;
    const bool jackal = kit.body == JACKAL, ox = kit.body == OX;
    // the cab by body: its foot at the waist (z from, to), its top at the roof (height; z from, to; half width): the
    // Jackal's low and raked, the Ox's tallest, its screen raked less and its roof drawn in (a truck's, not a tractor's)
    const float CZ0 = jackal ? -0.5f : ox ? -0.34f : -0.56f, CZ1 = jackal ? 1.06f : ox ? 0.86f : 1.04f;
    const float RY = jackal ? 1.18f : ox ? 1.42f : 1.32f, TZ0 = jackal ? -0.34f : ox ? -0.3f : -0.5f, TZ1 = jackal ? 0.3f : ox ? 0.58f : 0.48f;
    const float TX = jackal ? 0.63f : ox ? 0.66f : 0.66f;
    const float DY = RY - 1.32f;  // (what stands on the roof stands this much higher)
    auto Zr = [&](float z) {
        return z < KNEE ? KNEE + (z - KNEE) * K : z;
    };
    rear_z_ = Zr(-1.3f), back_z_ = Zr(ZB), antenna_z_ = Zr(-1.86f);
    auto Q = [](float x0, float x1, float y0, float y1, float z, V3 * q) {
        q[0] = {x0, y0, z}, q[1] = {x1, y0, z}, q[2] = {x1, y1, z}, q[3] = {x0, y1, z};
    };
    V3 q[16];
    // ---- the tub: a hull, its sides upright above y 0.4 and tucked under below ----
    {
        V3 pts[22];
        int n = 0;
        for (float s : {
                    -1.f, 1.f
                }) {
            const float x = 0.76f * s, xl = 0.67f * s, xn = 0.64f * s;
            for (V3 p : {
                        V3{xl, 0.16f, ZB}, V3{x, 0.4f, ZB}, V3{x, 0.54f, ZB}, V3{xl, 0.05f, -1.8f}, V3{xl, 0.05f, 1.6f}, V3{x, 0.4f, 1.6f}, V3{x, 0.54f, 1.6f},
                        V3{xn * 0.93f, 0.07f, 1.74f}, V3{xn, 0.2f, ZF}, V3{xn, 0.52f, ZF}, V3{xn, 0.54f, 1.83f}
                    }) {
                pts[n++] = p;
            }
        }
        const int tub = M.hull(pts, n, tub_color, nullptr);
        for (int s = 0; s < 2; ++s) {
            const float sx = s == 0 ? -1.f : 1.f;
            side_up_[s] = M.face_by_normal(tub, {sx, 0, 0});
            side_low_[s] = M.face_by_normal(tub, norm(V3{sx, -0.26f, 0}));
            auto side = [&](std::initializer_list<P2> zy, uint32_t col, float gloss) {
                P2 a[16];
                int k = 0;
                for (const P2 &p : zy) {
                    a[k++] = p;
                }
                for (int part = 0; part < 2; ++part) {
                    const int m = side_split(a, k, part == 0, sx, q);
                    if (m >= 3) {
                        M.decal(part == 0 ? side_up_[s] : side_low_[s], q, m, col, gloss);
                    }
                }
            };
            side({{-1.76f, 0.05f}, {1.56f, 0.05f}, {1.56f, 0.2f}, {-1.76f, 0.2f}}, TRIM, 0.15f);              // rocker
            side({{ZB + 0.02f, 0.44f}, {1.58f, 0.44f}, {1.58f, 0.52f}, {ZB + 0.02f, 0.52f}}, 0x2E2C28, 0.3f);  // the band
            side({{-0.645f, 0.2f}, {-0.575f, 0.2f}, {-0.575f, 0.54f}, {-0.645f, 0.54f}}, 0x24221F, 0.1f);      // cab and bed apart
            for (float wz : {
                        1.32f, -1.30f
                    }) {  // the wheel wells
                P2 well[10];
                const float r = kit.arch_r, yc = kit.arch_y, y0 = 0.05f;
                const float dz0 = sqrtf(r * r - sq(y0 - yc));
                well[0] = {clampf(wz + dz0, ZB + 0.03f, 1.58f), y0};
                for (int k = 1; k < 8; ++k) {
                    const float an = float(k) * PI / 8;
                    well[k] = {clampf(wz + r * cosf(an), ZB + 0.03f, 1.58f), std::min(0.53f, yc + r * sinf(an))};
                }
                well[8] = {clampf(wz - dz0, ZB + 0.03f, 1.58f), y0};
                for (int part = 0; part < 2; ++part) {
                    const int m = side_split(well, 9, part == 0, sx, q);
                    if (m >= 3) {
                        M.decal(part == 0 ? side_up_[s] : side_low_[s], q, m, 0x2C2924, 0);
                    }
                }
            }
            if (s == 1) {
                side({{-1.5f, 0.42f}, {-1.38f, 0.42f}, {-1.38f, 0.52f}, {-1.5f, 0.52f}}, 0x3E3C38, 0.3f);  // fuel door
            }
        }
        {
            // the front: a grey grille with dark slots, big round lamps
            const int f = M.face_by_normal(tub, {0, 0, 1});
            if (ox) {  // (the Ox: lamps and grille in one band up under the bonnet's nose, a dark valance down to the bumper)
                Q(-0.6f, 0.6f, 0.2f, 0.315f, ZF, q);
                M.decal(f, q, 4, 0x2A2926, 0.2f);
                Q(-0.34f, 0.34f, 0.335f, 0.515f, ZF, q);
                M.decal(f, q, 4, 0x2A2926, 0.3f);
                Q(-0.325f, 0.325f, 0.35f, 0.5f, ZF, q);
                M.decal(f, q, 4, 0x9A968C, 0.5f);
                for (int k = -3; k <= 3; ++k) {
                    const float x = 0.08f * float(k);
                    Q(x - 0.02f, x + 0.02f, 0.365f, 0.485f, ZF, q);
                    M.decal(f, q, 4, 0x1A1918);
                }
            } else if (kit.body == BURRO) {  // (the Burro: seven tall narrow slots, the old way)
                for (int k = -3; k <= 3; ++k) {
                    const float x = 0.085f * float(k);
                    Q(x - 0.026f, x + 0.026f, 0.24f, 0.5f, ZF, q);
                    M.decal(f, q, 4, 0x1A1918);
                }
            } else if (kit.body == BISON) {  // (the Bison: a broad grey grille of three wide bars)
                Q(-0.35f, 0.35f, 0.25f, 0.5f, ZF, q);
                M.decal(f, q, 4, 0x67645C, 0.3f);
                for (int k = 0; k < 3; ++k) {
                    const float y = 0.285f + 0.07f * float(k);
                    Q(-0.31f, 0.31f, y, y + 0.038f, ZF, q);
                    M.decal(f, q, 4, 0x1A1918);
                }
            } else if (jackal) {  // (the Jackal: a low wide intake, dark, a bright splitter under it)
                Q(-0.42f, 0.42f, 0.22f, 0.37f, ZF, q);
                M.decal(f, q, 4, 0x1C1B19, 0.2f);
                for (int k = -2; k <= 2; ++k) {
                    const float x = 0.15f * float(k);
                    Q(x - 0.012f, x + 0.012f, 0.23f, 0.36f, ZF, q);
                    M.decal(f, q, 4, 0x3E3C38, 0.3f);
                }
                Q(-0.46f, 0.46f, 0.2f, 0.225f, ZF, q);
                M.decal(f, q, 4, 0xC8C4BA, 0.5f);
            } else {  // (the Ridgeback: five slots in a grey surround)
                Q(-0.33f, 0.33f, 0.25f, 0.5f, ZF, q);
                M.decal(f, q, 4, 0x67645C, 0.3f);
                for (int k = -2; k <= 2; ++k) {
                    const float x = 0.11f * float(k);
                    Q(x - 0.028f, x + 0.028f, 0.28f, 0.47f, ZF, q);
                    M.decal(f, q, 4, 0x1A1918);
                }
            }
            for (int s = -1; s <= 1; s += 2) {  // the headlamps: round, the Bison's square, the Jackal's slim slants
                const float x = 0.505f * float(s);
                if (kit.body == BISON) {
                    Q(x - 0.12f, x + 0.12f, 0.27f, 0.48f, ZF, q);
                    M.decal(f, q, 4, 0x2A2926, 0.4f);
                    Q(x - 0.09f, x + 0.09f, 0.3f, 0.45f, ZF, q);
                    M.decal(f, q, 4, LAMP, 0.9f, 1);
                    continue;
                }
                if (jackal) {  // (higher at the outside)
                    const float xi = x - 0.13f * float(s), xo = x + 0.13f * float(s);
                    q[0] = {xi, 0.38f, ZF}, q[1] = {xo, 0.42f, ZF}, q[2] = {xo, 0.5f, ZF}, q[3] = {xi, 0.45f, ZF};
                    M.decal(f, q, 4, 0x2A2926, 0.4f);
                    q[0] = {xi + 0.02f * float(s), 0.395f, ZF}, q[1] = {xo - 0.015f * float(s), 0.43f, ZF}, q[2] = {xo - 0.015f * float(s), 0.485f, ZF},
                                                                                                                   q[3] = {xi + 0.02f * float(s), 0.44f, ZF};
                    M.decal(f, q, 4, LAMP, 0.9f, 1);
                    continue;
                }
                const float lx = ox ? OX_LAMP_X * float(s) : x, ly = ox ? OX_LAMP_Y : 0.375f, lr = ox ? 0.088f : 0.125f;
                for (int ring = 0; ring < 2; ++ring) {
                    const float r = ring == 0 ? lr : lr * 0.74f;
                    for (int k = 0; k < 10; ++k) {
                        const float a = float(k) * TAU / 10;
                        q[k] = {lx + r * cosf(a), ly + r * sinf(a), ZF};
                    }
                    M.decal(f, q, 10, ring == 0 ? 0x2A2926 : LAMP, ring == 0 ? 0.4f : 0.9f, ring == 0 ? 0 : 1);
                }
            }
        }
        {
            // the bed's liner
            const int f = M.face_by_normal(tub, {0, 1, 0});
            q[0] = {-0.7f, 0.54f, -1.88f}, q[1] = {0.7f, 0.54f, -1.88f}, q[2] = {0.7f, 0.54f, -0.57f}, q[3] = {-0.7f, 0.54f, -0.57f};
            M.decal(f, q, 4, LINER, 0.1f);
        }
        {
            // the back: lamps (brake, reverse), the plate
            back_face_ = M.face_by_normal(tub, {0, 0, -1});
            for (int s = -1; s <= 1; s += 2) {
                const float a = float(s);
                Q(0.53f * a, 0.73f * a, 0.27f, 0.53f, ZB, q);
                M.decal(back_face_, q, 4, 0x2A2926);
                Q(0.56f * a, 0.70f * a, 0.36f, 0.5f, ZB, q);
                M.decal(back_face_, q, 4, TAIL, 0.8f);
                Q(0.56f * a, 0.70f * a, 0.3f, 0.345f, ZB, q);
                M.decal(back_face_, q, 4, REVERSE, 0.8f);
            }
            Q(-0.18f, 0.18f, 0.19f, 0.33f, ZB, q);
            M.decal(back_face_, q, 4, 0x1E1D1B);
            Q(-0.16f, 0.16f, 0.205f, 0.315f, ZB, q);
            M.decal(back_face_, q, 4, 0xE6E2D6, 0.3f);
            if (kit.lockers > 0) {  // the lockers' badge on the tail: a dark plate, a white stripe a tier
                Q(0.21f, 0.5f, 0.36f, 0.52f, ZB, q);
                M.decal(back_face_, q, 4, 0x24231F, 0.4f);
                for (int k = 0; k < kit.lockers; ++k) {
                    const float x0 = 0.25f + 0.085f * float(k);
                    Q(x0, x0 + 0.05f, 0.39f, 0.49f, ZB, q);
                    M.decal(back_face_, q, 4, 0xF2EEE4, 0.6f);
                }
            }
        }
    }
    if (ox) {
        // the Ox's bonnet: raised clear of its wings, from the windscreen's foot sloping down a little to a short nose
        // (from the front its top shows, not a wall); the maker's badge on the nose
        constexpr float HZ0 = 0.84f, HZ1 = 1.8f, HB = 0.48f, HT = 0.43f;
        const V3 pts[8] = {{-HB, 0.54f, HZ0}, {HB, 0.54f, HZ0}, {HB, 0.54f, HZ1}, {-HB, 0.54f, HZ1},
            {-HT, OX_HOOD_Y, HZ0}, {HT, OX_HOOD_Y, HZ0}, {HT, OX_NOSE_Y, HZ1 - 0.02f}, {-HT, OX_NOSE_Y, HZ1 - 0.02f}
        };
        const int hood = M.hull(pts, 8, paint_color, nullptr);
        const int f = M.face_by_normal(hood, {0, 0, 1});
        for (int ring = 0; ring < 2; ++ring) {  // the badge: a bright ring, a dark middle
            const float r = ring == 0 ? 0.034f : 0.021f;
            for (int k = 0; k < 8; ++k) {
                const float a = float(k) * TAU / 8 + TAU / 16;
                const float y = 0.61f + r * sinf(a);
                q[k] = {r * cosf(a), y, HZ1 - 0.02f * (y - 0.54f) / (OX_NOSE_Y - 0.54f)};
            }
            M.decal(f, q, 8, ring == 0 ? 0xC8C4BA : 0x2A2926, ring == 0 ? 0.7f : 0.3f);
        }
    } else {
        // the hood's raised middle, its sides sloped to catch the light
        const V3 pts[8] = {{-0.3f, 0.54f, 1.1f},     {0.3f, 0.54f, 1.1f},     {0.3f, 0.54f, 1.64f},    {-0.3f, 0.54f, 1.64f},
            {-0.21f, 0.605f, 1.17f}, {0.21f, 0.605f, 1.17f}, {0.21f, 0.605f, 1.57f}, {-0.21f, 0.605f, 1.57f}
        };
        const int hood = M.hull(pts, 8, paint_color, nullptr);
        if (jackal) {  // (a dark stripe up the Jackal's hood)
            q[0] = {-0.07f, 0.605f, 1.17f}, q[1] = {0.07f, 0.605f, 1.17f}, q[2] = {0.07f, 0.605f, 1.57f}, q[3] = {-0.07f, 0.605f, 1.57f};
            M.decal(M.face_by_normal(hood, {0, 1, 0}), q, 4, 0x24221F, 0.4f);
        }
    }
    // ---- the cab: flush with the body below, its windscreen raked (the Ox's upright) ----
    {
        const V3 A[4] = {{-0.76f, 0.54f, CZ0}, {0.76f, 0.54f, CZ0}, {0.76f, 0.54f, CZ1}, {-0.76f, 0.54f, CZ1}};
        const V3 T[4] = {{-TX, RY, TZ0}, {TX, RY, TZ0}, {TX, RY, TZ1}, {-TX, RY, TZ1}};
        const int cab = M.loft(A, T, 4, PAINT, 0.55f, PAINT, ROOF);
        // faces: 2 back, 3 right, 4 front, 5 left
        auto glass_quad = [&](int f, V3 p00, V3 p10, V3 p11, V3 p01, bool streak) {
            V3 g[4] = {p00, p10, p11, p01};
            M.decal(f, g, 4, GLASS, 1.0f);
            if (streak) {
                V3 h[4] = {lerp3(p00, p10, 0.16f), lerp3(p00, p10, 0.36f), lerp3(p01, p11, 0.64f), lerp3(p01, p11, 0.44f)};
                M.decal(f, h, 4, GLASS_HI, 1.0f);
            }
        };
        for (int s = 0; s < 2; ++s) {
            const int f = M.face(cab, s == 0 ? 5 : 3);
            const float sx = s == 0 ? -1.f : 1.f;
            const V3 b0{0.76f * sx, 0.54f, CZ0}, b1{0.76f * sx, 0.54f, CZ1}, t0{TX * sx, RY, TZ0}, t1{TX * sx, RY, TZ1};
            auto P = [&](float u, float v) {
                return lerp3(lerp3(b0, t0, v), lerp3(b1, t1, v), u);
            };
            glass_quad(f, P(0.05f, 0.42f), P(0.42f, 0.42f), P(0.42f, 0.9f), P(0.07f, 0.9f), true);
            glass_quad(f, P(0.48f, 0.42f), P(0.94f, 0.42f), P(0.9f, 0.9f), P(0.48f, 0.9f), true);
            q[0] = P(0.52f, 0.29f), q[1] = P(0.63f, 0.29f), q[2] = P(0.63f, 0.36f), q[3] = P(0.52f, 0.36f);
            M.decal(f, q, 4, TRIM, 0.4f);  // the door handle
            if (jackal) {  // a race roundel on each door: white, a dark 7
                const float u0 = s == 0 ? 0.62f : 0.38f, dir = s == 0 ? 1.f : -1.f;  // (u runs back to front: the 7 the right way round)
                for (int k = 0; k < 12; ++k) {
                    const float a = float(k) * TAU / 12;
                    q[k] = P(u0 + 0.075f * cosf(a), 0.19f + 0.16f * sinf(a));
                }
                M.decal(f, q, 12, 0xF2EEE4, 0.3f);
                q[0] = P(u0 - 0.03f * dir, 0.25f), q[1] = P(u0 + 0.032f * dir, 0.25f), q[2] = P(u0 + 0.032f * dir, 0.28f), q[3] = P(u0 - 0.03f * dir, 0.28f);
                M.decal(f, q, 4, 0x1E1D1B);
                q[0] = P(u0 + 0.014f * dir, 0.25f), q[1] = P(u0 + 0.032f * dir, 0.25f), q[2] = P(u0 - 0.004f * dir, 0.1f), q[3] = P(u0 - 0.022f * dir, 0.1f);
                M.decal(f, q, 4, 0x1E1D1B);
            }
        }
        {
            screen_face_ = M.face(cab, 4);
            const V3 b0{-0.76f, 0.54f, CZ1}, b1{0.76f, 0.54f, CZ1}, t0{-TX, RY, TZ1}, t1{TX, RY, TZ1};
            screen_[0] = b0, screen_[1] = b1, screen_[2] = t0, screen_[3] = t1;
            auto P = [&](float u, float v) {
                return lerp3(lerp3(b0, t0, v), lerp3(b1, t1, v), u);
            };
            if (ox) {  // (two flat panes either side of a post, above the bonnet)
                const float v0 = (OX_HOOD_Y + 0.03f - 0.54f) / (RY - 0.54f);
                glass_quad(screen_face_, P(0.08f, v0), P(0.47f, v0), P(0.47f, 0.86f), P(0.08f, 0.86f), true);
                glass_quad(screen_face_, P(0.53f, v0), P(0.92f, v0), P(0.92f, 0.86f), P(0.53f, 0.86f), true);
            } else {
                glass_quad(screen_face_, P(0.08f, 0.25f), P(0.92f, 0.25f), P(0.93f, 0.86f), P(0.07f, 0.86f), true);
            }
            q[0] = P(0.07f, 0.86f), q[1] = P(0.93f, 0.86f), q[2] = P(0.94f, 0.93f), q[3] = P(0.06f, 0.93f);
            M.decal(screen_face_, q, 4, TRIM, 0.3f);  // a dark visor strip
        }
        {
            const int f = M.face(cab, 2);
            const V3 b0{-0.76f, 0.54f, CZ0}, b1{0.76f, 0.54f, CZ0}, t0{-TX, RY, TZ0}, t1{TX, RY, TZ0};
            auto P = [&](float u, float v) {
                return lerp3(lerp3(b0, t0, v), lerp3(b1, t1, v), u);
            };
            glass_quad(f, P(0.14f, 0.5f), P(0.86f, 0.5f), P(0.86f, 0.88f), P(0.14f, 0.88f), false);
        }
    }
    // ---- the roof: a white slab, corners cut, deep enough to show from the side ----
    {
        V3 pts[16];
        int n = 0;
        const float x = TX + 0.05f, z0 = TZ0 - 0.05f, z1 = TZ1 + 0.09f, c = 0.1f;
        for (float y : {
                    RY, RY + 0.08f
                }) {
            for (V3 p : {
                        V3{-x + c, y, z0}, V3{x - c, y, z0}, V3{x, y, z0 + c}, V3{x, y, z1 - c}, V3{x - c, y, z1}, V3{-x + c, y, z1}, V3{-x, y, z1 - c},
                        V3{-x, y, z0 + c}
                    }) {
                pts[n++] = p;
            }
        }
        const int roof = M.hull(pts, n, roof_color, nullptr);
        const int front = M.face_by_normal(roof, {0, 0, 1});
        for (int k = -1; k <= 1; ++k) {  // marker lamps on the visor
            const float xx = 0.15f * float(k);
            Q(xx - 0.045f, xx + 0.045f, RY + 0.015f, RY + 0.065f, z1, q);
            M.decal(front, q, 4, AMBER, 0.6f, 0.8f);
        }
    }
    // ---- mirrors on the doors ----
    for (int sd = -1; sd <= 1; sd += 2) {
        const float sx = float(sd);
        const int m = M.box({sd < 0 ? -0.92f : 0.78f, 0.86f, 0.86f}, {sd < 0 ? -0.78f : 0.92f, 0.98f, 0.95f}, TRIM, 0.3f, BEVEL);
        q[0] = {0.81f * sx, 0.875f, 0.86f}, q[1] = {0.9f * sx, 0.875f, 0.86f}, q[2] = {0.9f * sx, 0.965f, 0.86f}, q[3] = {0.81f * sx, 0.965f, 0.86f};
        M.decal(M.face(m, 4), q, 4, GLASS_HI, 1.0f);
        M.box({sd < 0 ? -0.8f : 0.69f, 0.86f, 0.87f}, {sd < 0 ? -0.69f : 0.8f, 0.93f, 0.94f}, TRIM, 0.3f, BEVEL);  // its base, into the pillar
    }
    // ---- a rack of two wide bars on feet, a bag; the light bar ----
    if (kit.rack > 0) {
        const float BARS[3] = {jackal ? -0.25f : ox ? -0.2f : -0.3f, jackal ? 0.15f : ox ? 0.2f : 0.1f, ox ? 0.56f : -0.7f};
        for (int bi = 0; bi < (kit.rack >= 2 && !jackal ? 3 : 2); ++bi) {  // (the Jackal's short roof: two bars)
            const float z0 = BARS[bi];
            for (int s = -1; s <= 1; s += 2) {
                M.box({s < 0 ? -0.58f : 0.54f, 1.4f + DY, z0 + 0.01f}, {s < 0 ? -0.54f : 0.58f, 1.45f + DY, z0 + 0.07f}, TRIM, 0.3f);
            }
            M.box({-0.62f, 1.45f + DY, z0}, {0.62f, 1.5f + DY, z0 + 0.08f}, RACK, 0.4f, BEVEL);
        }
        const int bag = M.box({-0.36f, 1.5f + DY, -0.32f}, {0.36f, 1.64f + DY, 0.18f}, 0x5E6644, 0.05f);
        for (int k = 0; k < 2; ++k) {
            const float x = k == 0 ? -0.2f : 0.14f;
            q[0] = {x, 1.64f + DY, -0.32f}, q[1] = {x + 0.06f, 1.64f + DY, -0.32f}, q[2] = {x + 0.06f, 1.64f + DY, 0.18f}, q[3] = {x, 1.64f + DY, 0.18f};
            M.decal(M.face(bag, 3), q, 4, 0x2E2D2A);
        }
        if (kit.rack >= 2 && !jackal) {  // a crate strapped on behind the bag (the Ox's before it; the Jackal's rides on its cage)
            const float cz = ox ? 0.6f : -0.4f;
            const int c = M.box({-0.3f, 1.5f + DY, cz - 0.34f}, {0.3f, 1.72f + DY, cz}, 0xC49A62, 0.1f);
            Q(-0.3f, 0.3f, 1.6f + DY, 1.63f + DY, cz, q);
            M.decal(M.face(c, 5), q, 4, 0x8A6A40);
        }
        if (kit.rack >= 3) {  // and a second spare, flat on the front of the rack
            WheelStyle st = wheel_style();
            st.segments = 10;
            const int p = M.begin_poly_part();
            add_wheel(M, st, {0, 1.72f + DY, -0.07f}, {0, 1, 0}, {0, 0, 1}, {1, 0, 0}, 0.3f, 0.32f, 0.2f, 0.75f);
            M.end_poly_part(p);
        }
    }
    if (kit.lights > 0) {  // the light bar; wider with six lamps from the bright bar on
        const bool wide = kit.lights >= 2;
        const float hw = wide ? 0.68f : 0.52f, lz = TZ1 - 0.08f;  // (at the roof's front edge)
        for (int s = -1; s <= 1; s += 2) {
            M.box({s < 0 ? -0.44f : 0.4f, 1.4f + DY, lz + 0.02f}, {s < 0 ? -0.4f : 0.44f, 1.46f + DY, lz + 0.08f}, TRIM, 0.3f);
        }
        const int bar = M.box({-hw, 1.46f + DY, lz}, {hw, 1.54f + DY, lz + 0.1f}, TRIM, 0.3f, BEVEL);
        for (int k = 0; k < (wide ? 6 : 4); ++k) {
            const float x = wide ? -0.55f + 0.22f * float(k) : -0.39f + 0.26f * float(k);
            for (int j = 0; j < 8; ++j) {
                const float a = float(j) * TAU / 8 + PI / 8;
                q[j] = {x + 0.034f * cosf(a), 1.5f + DY + 0.034f * sinf(a), lz + 0.1f};
            }
            M.decal(M.face(bar, 5), q, 8, BAR_LAMP, 0.9f);
        }
    }
    // ---- the bed: walls (dark inside, lit rails), tailgate, a sports bar, cans, a box ----
    // (the Jackal's: low rails under a tube cage; the Ox's: a flatbed with wooden stake sides)
    lbar_y_ = 1.5f + DY, lbar_z_ = TZ1 + 0.04f;
    if (ox) {
        constexpr uint32_t POST = 0x4E3C28, PLANK = 0x9A7A50, PLANK_HI = 0xBE9C6C;
        for (int s = -1; s <= 1; s += 2) {
            const float x0 = s < 0 ? -0.76f : 0.7f, x1 = s < 0 ? -0.7f : 0.76f;
            for (const float z : {
                        ZB + 0.02f, -1.5f, -1.07f, -0.7f
                    }) {
                M.box({x0, 0.54f, z}, {x1, 1.02f, z + 0.07f}, POST, 0.1f);
            }
            for (const float y : {
                        0.62f, 0.8f
                    }) {
                M.box({x0 + 0.01f, y, ZB}, {x1 - 0.01f, y + 0.12f, -0.66f}, PLANK, 0.1f, PLANK_HI);
            }
        }
        for (const float y : {
                    0.62f, 0.8f
                }) {
            M.box({-0.7f, y, ZB}, {0.7f, y + 0.12f, ZB + 0.06f}, PLANK, 0.1f, PLANK_HI);
        }
        M.box({-0.74f, 0.54f, -0.66f}, {0.74f, 0.84f, CZ0 - 0.02f}, TRIM, 0.3f, BEVEL);  // a toolbox between the cab and the bed
    } else if (jackal) {
        for (int s = -1; s <= 1; s += 2) {
            M.box({s < 0 ? -0.76f : 0.68f, 0.54f, ZB}, {s < 0 ? -0.68f : 0.76f, 0.64f, -0.64f}, PAINT, 0.55f, PAINT_HI);
        }
        M.box({-0.68f, 0.54f, ZB}, {0.68f, 0.64f, ZB + 0.07f}, PAINT, 0.55f, PAINT_HI);
        // the cage: a hoop behind the cab, one at the tail, rails between, a cross brace
        for (const float z : {
                    -0.72f, -1.78f
                }) {
            for (int s = -1; s <= 1; s += 2) {
                M.box({s < 0 ? -0.66f : 0.6f, 0.54f, z}, {s < 0 ? -0.6f : 0.66f, 1.14f, z + 0.06f}, RACK, 0.4f);
            }
            M.box({-0.66f, 1.08f, z}, {0.66f, 1.14f, z + 0.06f}, RACK, 0.4f, BEVEL);
        }
        for (int s = -1; s <= 1; s += 2) {
            M.box({s < 0 ? -0.66f : 0.6f, 1.08f, -1.78f}, {s < 0 ? -0.6f : 0.66f, 1.14f, -0.66f}, RACK, 0.4f, BEVEL);
        }
        M.box({-0.06f, 1.08f, -1.72f}, {0.06f, 1.14f, -0.78f}, RACK, 0.4f, BEVEL);
        WheelStyle st = wheel_style();  // the spare, flat on the cage
        st.segments = 12;
        const int p = M.begin_poly_part();
        add_wheel(M, st, {0, 1.28f, -1.25f}, {0, 1, 0}, {0, 0, 1}, {1, 0, 0}, 0.4f, 0.4f, 0.28f, 0.9f);
        M.end_poly_part(p);
        if (kit.rack >= 2) {  // the crate, strapped on behind it
            M.box({-0.28f, 1.14f, -1.74f}, {0.28f, 1.36f, -1.5f}, 0xC49A62, 0.1f);
        }
    } else {
        for (int s = -1; s <= 1; s += 2) {
            const int w = M.box({s < 0 ? -0.76f : 0.68f, 0.54f, ZB}, {s < 0 ? -0.68f : 0.76f, 0.8f, -0.64f}, PAINT, 0.55f, PAINT_HI);
            M.set_color(M.face(w, s < 0 ? 1 : 0), LINER);
        }
        const int g = M.box({-0.68f, 0.54f, ZB}, {0.68f, 0.8f, ZB + 0.07f}, PAINT, 0.55f, PAINT_HI);
        M.set_color(M.face(g, 5), LINER);
        Q(-0.13f, 0.13f, 0.68f, 0.75f, ZB, q);
        M.decal(M.face(g, 4), q, 4, TRIM, 0.4f);
    }
    if (kit.body == PICKUP) {  // (the Burro's tilt and the Bison's canopy stand where this rack would)
        for (int s = -1; s <= 1; s += 2) {
            M.box({s < 0 ? -0.62f : 0.56f, 0.54f, -0.8f}, {s < 0 ? -0.56f : 0.62f, 1.36f, -0.74f}, RACK, 0.4f);
        }
        M.box({-0.62f, 1.36f, -0.8f}, {0.62f, 1.42f, -0.74f}, RACK, 0.4f, BEVEL);
    }
    if (kit.tank >= 1) {  // a long-range tank in the bed, behind the cab (bigger with the tank's tiers)
        const float len = 0.5f + 0.2f * float(kit.tank);  // (bright aluminium, standing above the bed's walls)
        const float tz = kit.body == OX ? -0.42f : 0.f;  // (the Ox's toolbox stands where it would: behind that)
        M.box({-0.6f, 0.54f, -0.8f + tz}, {-0.6f + len, 0.94f, -0.6f + tz}, 0xA6A8AA, 0.6f, 0xD2D4D6);
        M.box({-0.56f, 0.94f, -0.74f + tz}, {-0.46f, 0.99f, -0.66f + tz}, 0xC0392B, 0.4f);  // (its cap, red)
    }
    for (int k = 0; k < kit.cans; ++k) {  // jerry cans
        const float z0 = k == 0 ? -1.84f : -1.62f;
        const int c = M.box({0.42f, 0.54f, z0}, {0.6f, 0.78f, z0 + 0.18f}, 0xB8392C, 0.4f);
        q[0] = {0.6f, 0.58f, z0 + 0.02f}, q[1] = {0.6f, 0.58f, z0 + 0.06f}, q[2] = {0.6f, 0.74f, z0 + 0.16f}, q[3] = {0.6f, 0.74f, z0 + 0.12f};
        M.decal(M.face(c, 1), q, 4, 0x7E2620);
        q[0] = {0.6f, 0.74f, z0 + 0.02f}, q[1] = {0.6f, 0.74f, z0 + 0.06f}, q[2] = {0.6f, 0.58f, z0 + 0.16f}, q[3] = {0.6f, 0.58f, z0 + 0.12f};
        M.decal(M.face(c, 1), q, 4, 0x7E2620);
        q[0] = {0.46f, 0.78f, z0 + 0.04f}, q[1] = {0.56f, 0.78f, z0 + 0.04f}, q[2] = {0.56f, 0.78f, z0 + 0.14f}, q[3] = {0.46f, 0.78f, z0 + 0.14f};
        M.decal(M.face(c, 3), q, 4, 0x2E2D2A);
    }
    {
        const int c = M.box({-0.62f, 0.54f, -1.84f}, {-0.44f, 0.76f, -1.66f}, 0xC49A62, 0.1f);
        for (int f = 0; f < 2; ++f) {
            const float x = f == 0 ? -0.62f : -0.44f;
            q[0] = {x, 0.64f, -1.82f}, q[1] = {x, 0.64f, -1.68f}, q[2] = {x, 0.665f, -1.68f}, q[3] = {x, 0.665f, -1.82f};
            M.decal(M.face(c, f), q, 4, 0x8A6A40);
        }
    }
    if (kit.body == PICKUP) {  // the spare, lying flat in the bed
        WheelStyle st = wheel_style();
        st.segments = 12;
        const int p = M.begin_poly_part();
        add_wheel(M, st, {0, 0.7f, -1.24f}, {0, 1, 0}, {0, 0, 1}, {1, 0, 0}, 0.4f, 0.4f, 0.3f, 0.9f);
        M.end_poly_part(p);
    }
    // ---- bumpers: lighter top bevels; winch, signals, shackles, hitch ----
    {
        const P2 zy[6] = {{ZF, 0.06f}, {2.0f, 0.06f}, {2.05f, 0.11f}, {2.05f, 0.22f}, {2.0f, 0.26f}, {ZF, 0.26f}};
        const uint32_t edges[6] = {TRIM, TRIM, TRIM, BEVEL, BEVEL, TRIM};
        const int b = M.loft_x(zy, 6, -0.84f, 0.84f, TRIM, edges, 6, 0.25f);
        for (int s = -1; s <= 1; s += 2) {
            const float a = float(s);
            q[0] = {0.62f * a, 0.135f, 2.05f}, q[1] = {0.78f * a, 0.135f, 2.05f}, q[2] = {0.78f * a, 0.2f, 2.05f}, q[3] = {0.62f * a, 0.2f, 2.05f};
            M.decal(M.face(b, 4), q, 4, AMBER, 0.6f, 0.7f);
        }
        if (kit.winch) {  // the winch: from the 13 kN on, a big drum in a steel bumper with a roller fairlead
            const bool big = kit.winch >= 3;
            const float hw = 0.2f + 0.045f * float(kit.winch - 1), d = 0.08f + 0.02f * float(kit.winch - 1);
            const int w = M.box({-hw, 0.06f, 2.05f}, {hw, big ? 0.27f : 0.23f, 2.05f + d}, big ? 0x46453F : 0x5A5852, 0.4f, BEVEL);
            Q(-hw + 0.02f, hw - 0.02f, 0.13f, 0.18f, 2.05f + d, q);
            M.decal(M.face(w, 5), q, 4, 0x8A867C, 0.5f);
            M.box({-0.035f, 0.11f, 2.05f + d}, {0.035f, 0.2f, 2.09f + d}, ACCENT, 0.5f);
            if (kit.winch >= 3) {  // the bigger winches' hook, red
                M.box({-0.05f, 0.08f, 2.1f + d}, {0.05f, 0.16f, 2.15f + d}, 0xC0392B, 0.5f);
            }
        }
        if (kit.lights >= 3) {  // spot lamps on the bumper
            for (int s = -1; s <= 1; s += 2) {
                const float x = 0.46f * float(s);
                M.box({x - 0.02f, 0.26f, 2.0f}, {x + 0.02f, 0.32f, 2.04f}, TRIM, 0.3f);
                const int l = M.box({x - 0.09f, 0.32f, 1.98f}, {x + 0.09f, 0.46f, 2.08f}, TRIM, 0.4f, BEVEL);
                for (int k = 0; k < 8; ++k) {
                    const float a = float(k) * TAU / 8;
                    q[k] = {x + 0.06f * cosf(a), 0.39f + 0.06f * sinf(a), 2.08f};
                }
                M.decal(M.face(l, 5), q, 8, BAR_LAMP, 0.9f);
            }
        }
        for (int s = -1; s <= 1; s += 2) {
            M.box({s < 0 ? -0.68f : 0.6f, 0.0f, 1.94f}, {s < 0 ? -0.6f : 0.68f, 0.06f, 2.02f}, ACCENT, 0.5f);
        }
    }
    {
        const P2 zy[6] = {{ZB, 0.1f}, {ZB, 0.29f}, {-2.04f, 0.29f}, {-2.09f, 0.25f}, {-2.09f, 0.15f}, {-2.05f, 0.1f}};
        const uint32_t edges[6] = {TRIM, BEVEL, BEVEL, TRIM, TRIM, TRIM};
        M.loft_x(zy, 6, -0.8f, 0.8f, TRIM, edges, 6, 0.25f);
        M.box({-0.05f, 0.12f, -2.2f}, {0.05f, 0.19f, -2.09f}, DARK, 0.3f);
    }
    if (kit.lockers > 0) {  // the locked axles' diff guards: steel under the axles' middles
        M.box({-0.22f, 0.02f, -1.44f}, {0.22f, 0.2f, -1.16f}, 0x46453F, 0.5f, 0x7A776E);  // (the rear axle's, before the back is pulled in)
        M.box({-0.22f, 0.02f, 1.32f}, {0.22f, 0.2f, 1.6f}, 0x46453F, 0.5f, 0x7A776E);
    }
    if (kit.armour) {  // a skid plate under the nose; from the sliders on, rock tubes down the sides; full armour, a bull bar
        M.box({-0.5f, -0.02f, 0.9f}, {0.5f, 0.05f, 1.86f}, 0x5C5A55, 0.45f, 0x8A8780);
        if (kit.armour >= 2) {
            for (int s = -1; s <= 1; s += 2) {
                M.box({s < 0 ? -0.96f : 0.86f, 0.04f, -0.62f}, {s < 0 ? -0.86f : 0.96f, 0.13f, 0.66f}, 0x3E3D3A, 0.5f, 0x6E6C66);
            }
        }
        if (kit.armour >= 3) {
            for (int s = -1; s <= 1; s += 2) {
                const float x = 0.42f * float(s);
                M.box({x - 0.04f, 0.26f, 2.06f}, {x + 0.04f, 0.78f, 2.14f}, 0x3E3D3A, 0.5f, 0x6E6C66);
            }
            M.box({-0.46f, 0.74f, 2.04f}, {0.46f, 0.82f, 2.12f}, 0x3E3D3A, 0.5f, 0x6E6C66);
        }
    }
    if (K != 1) {  // pull the back in: everything built so far behind the knee
        for (V3 &v : M.verts) {
            v.z = Zr(v.z);
        }
        for (MPart &p : M.parts) {
            p.lo.z = Zr(p.lo.z), p.hi.z = Zr(p.hi.z);
        }
    }
    if (kit.body == BISON) {  // a canopy over the bed: painted sides with windows, a white top
        const float z0 = ZB + 0.03f, z1 = -0.63f;
        const V3 A[4] = {{-0.75f, 0.8f, z0}, {0.75f, 0.8f, z0}, {0.75f, 0.8f, z1}, {-0.75f, 0.8f, z1}};
        const V3 T[4] = {{-0.69f, 1.31f, z0 + 0.04f}, {0.69f, 1.31f, z0 + 0.04f}, {0.69f, 1.31f, z1}, {-0.69f, 1.31f, z1}};
        const int cp = M.loft(A, T, 4, PAINT, 0.55f, PAINT, ROOF);  // faces: 2 back, 3 right, 4 front, 5 left
        for (int sd = 0; sd < 2; ++sd) {
            const float sx = sd == 0 ? -1.f : 1.f;
            for (int w = 0; w < 2; ++w) {
                const float za = z0 + 0.12f + float(w) * 0.6f, zb = za + 0.5f;
                q[0] = {0.74f * sx, 0.88f, za}, q[1] = {0.74f * sx, 0.88f, zb}, q[2] = {0.7f * sx, 1.22f, zb}, q[3] = {0.7f * sx, 1.22f, za};
                M.decal(M.face(cp, sd == 0 ? 5 : 3), q, 4, GLASS, 1.0f);
            }
        }
        q[0] = {-0.5f, 0.9f, z0}, q[1] = {0.5f, 0.9f, z0}, q[2] = {0.46f, 1.24f, z0 + 0.03f}, q[3] = {-0.46f, 1.24f, z0 + 0.03f};
        M.decal(M.face(cp, 2), q, 4, GLASS, 1.0f);
    }
    if (kit.body == BURRO) {  // a canvas tilt over the short bed, arched on its bows, the back flap rolled up on the dark inside
        constexpr uint32_t CANVAS = 0xB4A07A, CANVAS_D = 0x8A7856;
        const float z0 = back_z_ + 0.04f, z1 = -0.64f;
        const P2 arch[8] = {{-0.74f, 0.8f}, {0.74f, 0.8f}, {0.74f, 1.14f}, {0.62f, 1.3f}, {0.4f, 1.38f}, {-0.4f, 1.38f}, {-0.62f, 1.3f}, {-0.74f, 1.14f}};
        V3 A[8], B[8];
        for (int k = 0; k < 8; ++k) {
            A[k] = {arch[k].x, arch[k].y, z0}, B[k] = {arch[k].x, arch[k].y, z1};
        }
        const int tp = M.loft(A, B, 8, CANVAS, 0.08f, CANVAS, CANVAS);  // faces: 0 the back, 1 the front, then round the arch
        q[0] = {-0.52f, 0.86f, z0}, q[1] = {0.52f, 0.86f, z0}, q[2] = {0.5f, 1.2f, z0}, q[3] = {-0.5f, 1.2f, z0};
        M.decal(M.face(tp, 0), q, 4, 0x2A251E);
        M.box({-0.56f, 1.2f, z0 - 0.08f}, {0.56f, 1.3f, z0 + 0.01f}, CANVAS_D, 0.1f, CANVAS);  // (the flap, rolled)
        const float bows[2] = {z0 + 0.22f, z1 - 0.2f};
        for (const float zb : bows) {  // the bows under it show as straps over the top
            M.box({-0.42f, 1.37f, zb - 0.03f}, {0.42f, 1.4f, zb + 0.03f}, CANVAS_D, 0.1f);
        }
    }
    if (kit.body != PICKUP && !jackal) {  // the spare, upright on the back
        WheelStyle st = wheel_style();
        st.segments = 12;
        const int p = M.begin_poly_part();
        add_wheel(M, st, {0, kit.body == BISON ? 0.98f : 0.72f, back_z_ - 0.13f}, {0, 0, -1}, {1, 0, 0}, {0, 1, 0}, 0.3f, 0.38f, 0.22f, 0.7f);
        M.end_poly_part(p);
    }
    // ---- flares: chamfered all round, lighter on top; mud flaps; steps ----
    for (int k = 0; k < 4; ++k) {
        const float side = (k & 1) ? 1.f : -1.f, zc = k < 2 ? 1.32f : rear_z_;
        const float xi = 0.76f * side, xo = 1.04f * side, yc = kit.arch_y, r0 = kit.arch_r, r1 = kit.arch_r + 0.08f;
        // (round the tyre from 15 degrees up to 165, but cut short where a big arch would reach past the bumpers)
        const float lo = acosf(clampf((ZF + 0.12f - 1.32f) / r1, -1, 1)), hi = PI - acosf(clampf((zc - back_z_ + 0.1f) / r1, -1, 1));
        const float e0 = std::max(15 * PI / 180, k < 2 ? lo : 0.f), e1 = std::min(165 * PI / 180, k < 2 ? PI : hi);
        const float ang[4] = {e0, e0 + 0.27f * (e1 - e0), e1 - 0.27f * (e1 - e0), e1};
        const float rm = (r0 + r1) * 0.5f, hr = (r1 - r0) * 0.5f * 0.72f;  // (the outer face: the band's middle, narrower)
        for (int j = 0; j < 3; ++j) {
            const float a0 = ang[j], a1 = ang[j + 1];
            const V3 in[4] = {{xi, yc + r0 * sinf(a0), zc + r0 * cosf(a0)}, {xi, yc + r1 * sinf(a0), zc + r1 * cosf(a0)},
                {xi, yc + r1 * sinf(a1), zc + r1 * cosf(a1)}, {xi, yc + r0 * sinf(a1), zc + r0 * cosf(a1)}
            };
            // (the pieces meet flush; only the band's two ends are drawn in, so no notch shows between them)
            const float b0 = j == 0 ? a0 + 0.08f : a0, b1 = j == 2 ? a1 - 0.08f : a1;
            const V3 out[4] = {{xo, yc + (rm - hr) * sinf(b0), zc + (rm - hr) * cosf(b0)}, {xo, yc + (rm + hr) * sinf(b0), zc + (rm + hr) * cosf(b0)},
                {xo, yc + (rm + hr) * sinf(b1), zc + (rm + hr) * cosf(b1)}, {xo, yc + (rm - hr) * sinf(b1), zc + (rm - hr) * cosf(b1)}
            };
            const int f = M.loft(in, out, 4, TRIM, 0.15f, TRIM, TRIM);
            M.set_color(M.face(f, 3), BEVEL);
        }
        if (k >= 2) {  // mud flaps behind the rear wheels (clear of the tyres, however big)
            const float fz = std::max(back_z_ + 0.02f, rear_z_ - kit.tyre_r - 0.14f);
            M.box({side < 0 ? -1.0f : 0.8f, -0.06f, fz - 0.1f}, {side < 0 ? -0.8f : 1.0f, 0.11f, fz}, TRIM, 0.1f, BEVEL);
        }
    }
    for (int s = -1; s <= 1; s += 2) {
        M.box({s < 0 ? -0.86f : 0.77f, 0.1f, -0.58f}, {s < 0 ? -0.77f : 0.86f, 0.18f, 0.56f}, kit.armour ? 0x5C5A55 : TRIM, 0.35f, kit.armour ? 0x8A8780 : BEVEL);
    }
    // ---- the snorkel: slim, an intake facing forward on top ----
    if (kit.snorkel) {
        auto sq4 = [](float y, float z0, float x0, V3 * o) {
            o[0] = {x0, y, z0}, o[1] = {x0 + 0.06f, y, z0}, o[2] = {x0 + 0.06f, y, z0 + 0.06f}, o[3] = {x0, y, z0 + 0.06f};
        };
        auto zat = [](float y) {
            return 0.79f - (y - 0.56f) / 0.68f * 0.22f;
        };
        auto xat = [](float y) {
            return 0.77f - (y - 0.56f) / 0.68f * 0.04f;
        };
        const float ys[4] = {0.56f, 0.8f, 1.0f, 1.24f};
        for (int k = 0; k < 3; ++k) {
            V3 a[4], b[4];
            sq4(ys[k], zat(ys[k]), xat(ys[k]), a);
            sq4(ys[k + 1], zat(ys[k + 1]), xat(ys[k + 1]), b);
            M.loft(a, b, 4, TRIM, 0.3f, TRIM, TRIM);
        }
        const float top = kit.snorkel >= 3 ? 1.45f : kit.snorkel >= 2 ? 1.38f : 1.33f;  // (deeper wading: the intake higher)
        if (top > 1.34f) {
            V3 a[4], b[4];
            sq4(1.24f, zat(1.24f), xat(1.24f), a);
            sq4(top - 0.09f, zat(1.24f), xat(1.24f), b);
            M.loft(a, b, 4, TRIM, 0.3f, TRIM, TRIM);
        }
        const int h = M.box({0.71f, top - 0.09f, 0.53f}, {0.8f, top, 0.69f}, TRIM, 0.3f, BEVEL);
        q[0] = {0.72f, top - 0.08f, 0.69f}, q[1] = {0.79f, top - 0.08f, 0.69f}, q[2] = {0.79f, top - 0.01f, 0.69f}, q[3] = {0.72f, top - 0.01f, 0.69f};
        M.decal(M.face(h, 5), q, 4, 0x1A1918);
    }
    if (kit.engine >= 1) {  // the bigger engines breathe through a scoop on the hood, taller with each
        const float b = ox ? OX_NOSE_Y + 0.02f : 0.6f, t = (ox ? 0.755f : b + 0.035f) + 0.03f * float(kit.engine);  // (up on the Ox's bonnet)
        const int sc = M.box({-0.15f, b, 1.24f}, {0.15f, t, 1.52f}, PAINT, 0.55f, PAINT_HI);
        Q(-0.12f, 0.12f, b + 0.02f, t - 0.015f, 1.52f, q);
        M.decal(M.face(sc, 5), q, 4, 0x1A1918);
    }
    M.special({-0.9f, 0.8f, antenna_z_ - 0.24f}, {-0.55f, 1.85f, antenna_z_ + 0.16f}, 1);  // the antenna
}

// ---- drawing -----------------------------------------------------------------------------------
// A wheel's middle as drawn: where the suspension has it, but never higher up the body than lets the tyre fit under its
// arch (a hard knock stuffs the wheel up past that for a moment: it is drawn a touch into the ground instead of
// through the flare).
V3 TruckModel::drawn_centre(const Vehicle &v, int k) const
{
    const float top = kit_.arch_y + kit_.arch_r - v.spec.radius - 0.025f;  // (the highest the middle may be, body space)
    return v.at(v.spec.mounts[k]) - v.by * std::max(v.wheel[k].ext, v.spec.mounts[k].y - top);
}

void TruckModel::side_extra(int s, const P2 *zy, int n, uint32_t col, float gloss)
{
    V3 q[16];
    for (int part = 0; part < 2; ++part) {
        const int m = side_split(zy, n, part == 0, s == 0 ? -1.f : 1.f, q);
        if (m >= 3) {
            frame_.extra(part == 0 ? side_up_[s] : side_low_[s], q, m, col, gloss);
        }
    }
}

void TruckModel::frame_box(const Xf &xf, V3 lo, V3 hi, uint32_t color, uint32_t slats)
{
    V3 c[8];
    for (int k = 0; k < 8; ++k) {
        c[k] = xf.at({(k & 1) ? hi.x : lo.x, (k & 2) ? hi.y : lo.y, (k & 4) ? hi.z : lo.z});
    }
    const V3 mid = xf.at((lo + hi) * 0.5f);
    static const int F[6][4] = {{0, 2, 6, 4}, {1, 3, 7, 5}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 1, 3, 2}, {4, 5, 7, 6}};
    frame_.begin_part();
    for (int f = 0; f < 6; ++f) {
        const V3 v[4] = {c[F[f][0]], c[F[f][1]], c[F[f][2]], c[F[f][3]]};
        const int face = frame_.add_face(v, 4, mid, color, 0.1f, (lo.y + hi.y) / 2);
        if (f != 2 && slats) {  // a dark slat round the middle
            const V3 a = (v[0] + v[3]) * 0.5f, b = (v[1] + v[2]) * 0.5f, up = (v[3] - v[0]) * 0.08f;
            const V3 s[4] = {a - up, b - up, b + up, a + up};
            frame_.add_decal(face, s, 4, slats);
        }
    }
    frame_.end_part(xf);
}

void TruckModel::special(void *ctx, int id, uint16_t *fb, const Camera &cam)
{
    const TruckModel &m = *static_cast<TruckModel *>(ctx);
    if (id != 1 || !m.v_) {
        return;
    }
    const Vehicle &v = *m.v_;
    const TruckLook &t = *m.look_;
    const Light &l = *m.light_;
    const V3 base{-0.72f, 0.8f, m.antenna_z_};
    V3 prev = v.at(base);
    const float L = 0.95f;
    for (int k = 1; k <= 6; ++k) {
        const float s = float(k) / 6;
        const V3 p = v.at(base + V3{t.ant_x * s * s, L * s, -0.12f * s + t.ant_z * s * s});
        cam.edge_world(fb, prev, p, to565(mixc(c3(0x8A8780), c3(l.haze), l.fog(length(p - cam.pos)))));
        prev = p;
    }
    const V3 tip = base + V3{t.ant_x, L, -0.12f + t.ant_z};  // a little flag, streaming back and out (seen from behind too)
    const float flap = 0.04f * sinf(t.time * 13);
    V3 tri[3] = {v.at(tip), v.at(tip + V3{flap - 0.16f, -0.12f, -0.21f}), v.at(tip + V3{0, -0.2f, 0})};
    cam.poly_world(fb, tri, 3, to565(mixc(c3(t.pennant), c3(l.haze), l.fog(length(tri[0] - cam.pos)))));
}

namespace {
// A bar seen side on: a thin quad turned to the camera.
void bar(uint16_t *fb, const Camera &cam, const Light &l, V3 a, V3 b, float w, uint32_t color)
{
    const V3 side = norm(cross(b - a, cam.pos - a)) * (w / 2);
    const V3 q[4] = {a - side, b - side, b + side, a + side};
    const V3 n = norm(cam.pos - (a + b) * 0.5f);
    cam.poly_world(fb, q, 4, l.px(color, n, (a + b) * 0.5f, cam.pos, 0.3f));
}
}  // namespace

// A battered truck: the front bumper's right end torn loose and hanging, turned down about where it still holds; the
// dark gap behind where it was.
void TruckModel::hanging_bumper(uint16_t *fb, const Camera &cam, const Light &light, const Vehicle &v, bool front_seen) const
{
    const bool side_seen = dot(v.bx, cam.pos - v.at({0.84f, 0.16f, 1.96f})) > 0;
    if (!front_seen && !side_seen) {
        return;
    }
    constexpr float X0 = 0.5f, YP = 0.26f, TH = 0.4f;
    const float cs = cosf(TH), sn = sinf(TH);
    auto P = [&](float x, float y, float z) {
        const float dx = x - X0, dy = y - YP;
        return v.at({X0 + dx * cs + dy * sn, YP - dx * sn + dy * cs, z});
    };
    auto N = [&](float x, float y, float z) {
        return v.bx * (x * cs + y * sn) + v.by * (-x * sn + y * cs) + v.bz * z;
    };
    if (front_seen) {
        const V3 gap[4] = {v.at({X0, 0.06f, 2.052f}), v.at({0.84f, 0.06f, 2.052f}), v.at({0.84f, 0.26f, 2.052f}), v.at({X0, 0.26f, 2.052f})};
        cam.tint_world(fb, gap, 4, rgb(18, 17, 16), 22);
    }
    if (side_seen) {
        const V3 gap[4] = {v.at({0.842f, 0.06f, ZF}), v.at({0.842f, 0.06f, 2.05f}), v.at({0.842f, 0.26f, 2.05f}), v.at({0.842f, 0.26f, ZF})};
        cam.tint_world(fb, gap, 4, rgb(18, 17, 16), 22);
    }
    struct Face {
        V3 q[4], n;
        uint32_t col;
    };
    const Face faces[3] = {
        {{P(X0, 0.06f, 2.06f), P(0.84f, 0.06f, 2.06f), P(0.84f, 0.26f, 2.06f), P(X0, 0.26f, 2.06f)}, N(0, 0, 1), TRIM},
        {{P(X0, 0.26f, ZF), P(X0, 0.26f, 2.06f), P(0.84f, 0.26f, 2.06f), P(0.84f, 0.26f, ZF)}, N(0, 1, 0), BEVEL},
        {{P(0.84f, 0.06f, ZF), P(0.84f, 0.06f, 2.06f), P(0.84f, 0.26f, 2.06f), P(0.84f, 0.26f, ZF)}, N(1, 0, 0), TRIM},
    };
    for (const Face &f : faces) {
        const V3 c = (f.q[0] + f.q[2]) * 0.5f;
        if (dot(f.n, cam.pos - c) > 0) {
            cam.poly_world(fb, f.q, 4, light.px(f.col == TRIM ? 0x4A463F : f.col, f.n, c, cam.pos, 0.25f));
        }
    }
    if (dot(faces[0].n, cam.pos - faces[0].q[0]) > 0) {  // its signal lamp, still on it
        const V3 q[4] = {P(0.62f, 0.135f, 2.062f), P(0.78f, 0.135f, 2.062f), P(0.78f, 0.2f, 2.062f), P(0.62f, 0.2f, 2.062f)};
        cam.poly_world(fb, q, 4, light.px(AMBER, faces[0].n, q[0], cam.pos, 0.6f, 0.3f));
    }
}

void TruckModel::draw(uint16_t *fb, const Camera &cam, const Light &light, const Vehicle &v, const TruckLook &look, World &world, uint16_t *mask)
{
    const Xf xf{v.at({0, 0, 0}), v.bx, v.by, v.bz};
    int64_t tm = clock_us ? clock_us() : 0;
    auto lap = [&](int k) {
        if (clock_us) {
            const int64_t t = clock_us();
            us[k] += t - tm;
            tm = t;
        }
    };
    const float lift = v.p.y - world.ground(v.p.x, v.p.z);
    // the shadow under it, stretched away from the sun (long when it is low), and a darker one under each tyre
    {
        const V3 sf = norm(V3{light.sun.x, 0, light.sun.z} + V3{1e-4f, 0, 0});
        const V3 away = sf * -std::min(2.2f, 0.75f / std::max(0.25f, light.sun.y));
        V3 s[10];
        for (int k = 0; k < 10; ++k) {
            const float a = float(k) * TAU / 10;
            const V3 d = v.bx * (1.12f * cosf(a)) + v.bz * (2.35f * sinf(a));
            const V3 w = v.p + d - v.bz * 0.1f + (dot(d, sf) < -0.01f ? away : V3{0, 0, 0});
            s[k] = {w.x, world.ground(w.x, w.z) + 0.05f, w.z};
        }
        cam.tint_world(fb, s, 10, 0, std::max(2, int(12 - lift * 4)));
    }
    lap(0);
    // the suspension under it: arms, the drive shaft, the coil-over
    for (int k = 0; k < 4; ++k) {
        V3 ax, fw, up;
        v.wheel_axes(k, &ax, &fw, &up);
        const float side = (k & 1) ? 1.f : -1.f, mz = v.spec.mounts[k].z;
        const V3 c = drawn_centre(v, k), knuckle = c - ax * (TW / 2 + 0.05f);
        bar(fb, cam, light, v.at({0.26f * side, 0.08f, mz + 0.28f}), knuckle - v.by * 0.13f, 0.06f, 0x3C3B37);
        bar(fb, cam, light, v.at({0.26f * side, 0.08f, mz - 0.28f}), knuckle - v.by * 0.13f, 0.06f, 0x3C3B37);
        bar(fb, cam, light, v.at({0.34f * side, 0.36f, mz}), knuckle + v.by * 0.12f, 0.05f, 0x3C3B37);
        bar(fb, cam, light, v.at({0.1f * side, 0.14f, mz}), knuckle, 0.07f, 0x5E5C56);
        const V3 top = v.at({0.52f * side, 0.5f, mz}), bot = knuckle + v.by * 0.04f;
        bar(fb, cam, light, top, bot, 0.05f, 0x6E6C66);
        // (the springs show the suspension: stock grey, a lift kit's yellow, long travel's red, remote reservoirs blue,
        // each a little fatter, the last with its reservoir beside)
        static const uint32_t COIL[4] = {0x6A6862, 0xE8C030, 0xE04A2A, 0x3C7DD9};
        const int st = std::clamp(kit_.suspension, 0, 3);
        const V3 axis = bot - top, sd = norm(cross(axis, cam.pos - top)) * (0.06f + 0.014f * float(st));
        const uint16_t coil = to565(mixc(light.lit(COIL[st], {0, 1, 0}, c, cam.pos, 0.3f), c3(light.haze), light.fog(length(c - cam.pos))));
        if (st >= 3) {
            bar(fb, cam, light, top + axis * 0.1f - fw * 0.12f, top + axis * 0.55f - fw * 0.12f, 0.06f, 0x3C7DD9);
        }
        V3 prev = top + axis * 0.14f + sd;
        for (int j = 1; j <= 10; ++j) {
            const V3 p = top + axis * (0.14f + 0.66f * float(j) / 10) + sd * ((j & 1) ? -1.f : 1.f);
            cam.edge_world(fb, prev, p, coil);
            prev = p;
        }
    }
    lap(1);
    // this frame's parts: the wheels at their turn, the load; the mud on it
    frame_.clear();
    WheelStyle ws = wheel_style();
    for (int k = 0; k < 4; ++k) {
        V3 ax, fw, up;
        v.wheel_axes(k, &ax, &fw, &up);
        frame_.begin_part();
        // (drawn small, as behind it: its grooves under a pixel deep, the lugs drawn as bands; close, as they are)
        const V3 wc = drawn_centre(v, k), wcam = cam.to_cam(wc);
        ws.flat_lugs = wcam.z > 0.5f && v.spec.radius * cam.focal / wcam.z < 22;
        add_wheel(frame_, ws, wc, ax, fw, up, v.wheel[k].spin, v.spec.radius, TW, -0.1f);
        // dug in (soft ground, spinning): buried as deep as it has dug (the springs let it down only a third of that), a lip
        // of the ground's own round it, a dark rut churned under it
        const VehicleWheel &wh = v.wheel[k];
        if (wh.contact && wh.sink > 0.03f) {
            const float g = world.ground(wh.cp.x, wh.cp.z);
            const bool snow = wh.surface % NMATS == SOFT && wh.surface / NMATS % NREGIONS == SNOW;
            const C3 mud = look.dirt_col;
            const uint32_t lip = snow ? 0xF6F9FC : hexc(mud * 1.15f), under = snow ? 0x9AAAC0 : hexc(mud * 0.6f);
            frame_.end_part(xf, g + 0.65f * wh.sink, lip, under);
            V3 rut[8];
            for (int j = 0; j < 8; ++j) {
                const float a = float(j) * TAU / 8;
                const V3 q = wh.cp + fw * (cosf(a) * (v.spec.radius * 0.9f + wh.sink)) + ax * (sinf(a) * (TW * 0.75f + 0.5f * wh.sink));
                rut[j] = {q.x, world.ground(q.x, q.z) + 0.04f, q.z};
            }
            cam.tint_world(fb, rut, 8, to565(snow ? C3{150, 165, 190} : mud * 0.45f), std::min(20, int(6 + 40 * wh.sink)));
        } else {
            frame_.end_part(xf);
        }
    }
    for (int k = 0; k < std::min(look.cargo, 4) && kit_.body == PICKUP; ++k) {  // (the Bison's are under its canopy, the Burro's its tilt)
        const float x0 = (k & 1) ? 0.03f : -0.37f, z0 = kit_.body == BURRO ? -1.3f : (k & 2) ? -1.2f : -1.62f;
        frame_box(xf, {x0, 0.86f, z0}, {x0 + 0.34f, 1.14f, z0 + 0.36f}, 0xC49A62, 0x8A6A40);
    }
    if (look.tide > 0.1f && look.wet > 0.2f) {  // soaked to the depth it waded
        const float t = std::min(0.53f, look.tide);
        for (int s = 0; s < 2; ++s) {
            const P2 a[4] = {{back_z_ + 0.02f, 0.2f}, {1.58f, 0.2f}, {1.58f, t}, {back_z_ + 0.02f, t}};
            side_extra(s, a, 4, PAINT_WET, 0.6f);
            const float t2 = std::min(0.53f, look.tide + 0.012f), t1 = std::min(0.52f, look.tide);
            const P2 b[4] = {{back_z_ + 0.02f, t1}, {1.58f, t1}, {1.58f, t2}, {back_z_ + 0.02f, t2}};
            side_extra(s, b, 4, 0x3A2A18, 0.2f);
        }
    }
    for (int i = 0; i < look.n_spots; ++i) {  // mud thrown up onto the sides and the back (each one's outline worked out once)
        const Spot &sp = look.spots[i];
        SpotShape &sh = spot_shape_[i];
        if (sh.side != sp.side || sh.key[0] != sp.u || sh.key[1] != sp.y || sh.key[2] != sp.r || sh.key[3] != sp.turn) {
            sh.side = sp.side, sh.key[0] = sp.u, sh.key[1] = sp.y, sh.key[2] = sp.r, sh.key[3] = sp.turn;
            P2 blob[6];
            for (int k = 0; k < 6; ++k) {
                const float a = sp.turn + float(k) * TAU / 6, rr = sp.r * (0.6f + 0.5f * fabsf(sinf(sp.turn * 3 + float(k) * 1.7f)));
                if (sp.side < 2) {
                    blob[k] = {clampf(sp.u + rr * cosf(a) * 1.3f, back_z_ + 0.02f, 1.58f), clampf(sp.y + rr * sinf(a), 0.06f, 0.53f)};
                } else {
                    blob[k] = {clampf(sp.u + rr * cosf(a) * 1.2f, -0.74f, 0.74f), clampf(sp.y + rr * sinf(a), 0.17f, 0.53f)};
                }
            }
            if (sp.side < 2) {
                for (int part = 0; part < 2; ++part) {
                    sh.n[part] = side_split(blob, 6, part == 0, sp.side == 0 ? -1.f : 1.f, sh.q[part]);
                    sh.face[part] = part == 0 ? side_up_[sp.side] : side_low_[sp.side];
                }
            } else {
                for (int k = 0; k < 6; ++k) {
                    sh.q[0][k] = {blob[k].x, blob[k].y, back_z_};
                }
                sh.n[0] = 6, sh.face[0] = back_face_, sh.n[1] = 0;
            }
        }
        for (int part = 0; part < 2; ++part) {
            if (sh.n[part] >= 3) {
                frame_.extra(sh.face[part], sh.q[part], std::min(sh.n[part], 16), sp.col, 0.3f);
            }
        }
    }
    if (look.wear > 0.25f) {  // knocks it has taken: dents between the wheels (dark, light caught on the lip below), a scrape
        const int n = look.wear > 0.65f ? 3 : look.wear > 0.45f ? 2 : 1;
        const float u_lo = rear_z_ + 0.62f, u_hi = std::min(1.58f, v.spec.mounts[0].z - 0.62f);
        for (int s = 0; s < 2; ++s) {
            for (int k = 0; k < n; ++k) {
                const float h1 = hash2(s, k, 71), h2 = hash2(s, k, 72), h3 = hash2(s, k, 73);
                const float u = u_lo + (u_hi - u_lo) * (float(k) + 0.2f + 0.6f * h1) / float(n), y = 0.27f + 0.13f * h2;
                const float ru = 0.13f + 0.07f * h3, ry = 0.075f + 0.03f * h3;
                P2 d[6];
                for (int j = 0; j < 6; ++j) {
                    const float a = float(j) * TAU / 6 + h1 * 3, rr = 0.75f + 0.25f * hash2(s * 8 + k, j, 74);
                    d[j] = {u + ru * rr * cosf(a), y + ry * rr * sinf(a)};
                }
                side_extra(s, d, 6, PAINT_DENT, 0);
                const P2 lip[4] = {{u - ru * 0.75f, y - ry * 1.0f}, {u + ru * 0.75f, y - ry * 1.0f}, {u + ru * 0.6f, y - ry * 0.72f}, {u - ru * 0.6f, y - ry * 0.72f}};
                side_extra(s, lip, 4, PAINT_HI, 0.4f);
            }
            const float u0 = u_lo + (u_hi - u_lo) * 0.3f * hash2(s, 9, 75), len = 0.5f + 0.6f * look.wear, y0 = 0.37f + 0.03f * hash2(s, 9, 76);
            const P2 sc[4] = {{u0, y0}, {std::min(1.58f, u0 + len), y0 - 0.04f}, {std::min(1.58f, u0 + len), y0 - 0.022f}, {u0, y0 + 0.022f}};
            side_extra(s, sc, 4, 0xB0ACA2, 0.5f);  // (bare metal)
        }
    }
    {
        const float film = std::max(look.dirt * 0.6f, look.dust * 0.8f);
        if (film > 0.25f) {  // a film of mud or dust on the screen, two clean arcs where the wipers swept
            const V3 b0 = screen_[0], b1 = screen_[1], t0 = screen_[2], t1 = screen_[3];
            auto P = [&](float u, float w) {
                return lerp3(lerp3(b0, t0, w), lerp3(b1, t1, w), u);
            };
            const uint32_t fc = mixhex(GLASS, hexc(look.dirt * 0.6f > look.dust * 0.8f ? look.dirt_col : look.dust_col), std::min(0.4f, film));
            const V3 q[4] = {P(0.08f, 0.25f), P(0.92f, 0.25f), P(0.93f, 0.86f), P(0.07f, 0.86f)};
            frame_.extra(screen_face_, q, 4, fc, 0.3f);
            for (float cu : {
                        0.3f, 0.72f
                    }) {
                V3 arc[8];
                arc[0] = P(cu, 0.27f);
                for (int k = 0; k <= 6; ++k) {
                    const float an = PI * float(k) / 6;
                    arc[k + 1] = P(cu + 0.2f * cosf(an), 0.27f + 0.5f * sinf(an));
                }
                frame_.extra(screen_face_, arc, 8, GLASS, 1.0f);
            }
        }
    }
    lap(2);
    TruckShader sh;
    sh.L = &light;
    sh.t = &look;
    sh.liv = &livery(kit_.livery);
    sh.spec_at = v.p + V3{0, 1, 0};
    sh.prepare(cam);
    ModelDrawOpts o;
    o.outline = 0;  // (no dark line round it: it read as a black border, and darkened the gaps under the flares to holes)
    if (look.cut_y > -1e8f) {
        o.cut_y = look.cut_y;
        o.cut_hide = look.cut_snow;
        o.cut_tint = 0x46788C;
        o.cut_k = 19;
    }
    v_ = &v, look_ = &look, light_ = &light;
    draw_model(fb, cam, light, model, xf, frame_, sh, o, &TruckModel::special, this, mask);
    // lamps glowing at dusk, brake lamps when braking: a lamp glows only to the side it faces
    const bool front_seen = dot(v.bz, cam.pos - v.at({0, 0.4f, 1.9f})) > 0;
    const bool back_seen = dot(v.bz, cam.pos - v.at({0, 0.4f, -1.95f})) < 0;
    const bool cracked = look.wear > 0.5f, spots = kit_.lights >= 3;  // (a cracked lamp: the left; the spot lamp in front of it, fitted)
    if (look.wear > 0.7f) {
        hanging_bumper(fb, cam, light, v, front_seen);
    }
    if (cracked && front_seen) {  // a cracked lamp: dimmed, a star of cracks across its glass
        const V3 c = spots ? v.at({-0.46f, 0.39f, 2.085f}) : v.at({-(kit_.body == OX ? OX_LAMP_X : 0.505f), kit_.body == OX ? OX_LAMP_Y : kit_.body == JACKAL ? 0.44f : 0.375f, ZF + 0.01f});
        const float r = spots ? 0.065f : kit_.body == OX ? 0.07f : 0.09f;
        V3 disc[8];
        for (int k = 0; k < 8; ++k) {
            const float a = float(k) * TAU / 8;
            disc[k] = c + v.bx * (r * cosf(a)) + v.by * (r * sinf(a) * (kit_.body == JACKAL ? 0.5f : 1.f));
        }
        cam.tint_world(fb, disc, 8, rgb(24, 22, 20), 15);
        const uint16_t crack = to565(mixc(C3{228, 226, 214}, c3(light.haze), light.fog(length(c - cam.pos))));
        const V3 hub = c + v.bx * (r * 0.2f) + v.by * (r * 0.15f);
        for (int j = 0; j < 4; ++j) {
            const float a = 0.5f + float(j) * 1.65f;
            cam.edge_world(fb, hub, c + (v.bx * cosf(a) + v.by * (sinf(a) * (kit_.body == JACKAL ? 0.5f : 1.f))) * (r * 0.95f), crack);
        }
    }
    if (look.dusk > 0.3f && front_seen) {
        for (int s = -1; s <= 1; s += 2) {
            if (cracked && !spots && s < 0) {
                continue;
            }
            cam.glow_at(fb, v.at({(kit_.body == OX ? OX_LAMP_X : 0.505f) * float(s), kit_.body == OX ? OX_LAMP_Y : 0.375f, 1.92f}), 0.34f, rgb(150, 140, 110), 0.25f, 18);
        }
        if (kit_.lights > 0) {
            const bool wide = kit_.lights >= 2;
            for (int k = 0; k < (wide ? 6 : 4); ++k) {
                cam.glow_at(fb, v.at({wide ? -0.55f + 0.22f * float(k) : -0.39f + 0.26f * float(k), lbar_y_, lbar_z_}), 0.16f, rgb(110, 105, 85), 0.3f, 10);
            }
        }
        if (kit_.lights >= 3) {
            for (int s = cracked ? 1 : -1; s <= 1; s += 2) {
                cam.glow_at(fb, v.at({0.46f * float(s), 0.39f, 2.1f}), 0.22f, rgb(150, 140, 110), 0.3f, 14);
            }
        }
    }
    if ((look.braking || look.dusk > 0.3f) && back_seen) {
        const int r = look.braking ? 150 : 70;
        for (int s = -1; s <= 1; s += 2) {
            cam.glow_at(fb, v.at({0.63f * float(s), 0.43f, -1.95f}), 0.2f, rgb(r, r / 6, r / 8), 0.3f, 12);
        }
    }
}

}  // namespace rb
}  // namespace games
