// SPDX-License-Identifier: Apache-2.0
// Ridgeback: an off-road expedition across four regions. Private to the
// Games app: the world (ridgeback_world.cpp), the truck's model and its
// paint, mud, snow and wet (ridgeback_truck.cpp), the drawing
// (ridgeback_draw.cpp) and the game (game_ridgeback.cpp).
#pragma once

#include "games_engine.h"
#include "games_fx.h"
#include "games_model.h"
#include "games_sky.h"
#include "games_terrain.h"
#include "games_vehicle.h"

#include <vector>

namespace games {
namespace rb {

// ---- the world ----------------------------------------------------------------------------------
enum Region { PINE, AUTUMN, DESERT, SNOW, NREGIONS };
constexpr float BAND = 360, CELL = 2.0f, HALF_W = 460;  // regions are bands along z, 360 m deep
constexpr float WORLD_Z = BAND * float(NREGIONS);
const char *region_name(int r);

struct Palette {
    uint32_t zenith, haze, far_hills, near_hills, cloud;
    uint32_t sun_col, amb_col;  // (the sun's way across the sky is the whole land's: Ridgeback::set_light)
    float sun_k, amb_k, fog0, fog1;
    uint32_t ground[3], high[2], tuft, flower, trail[2], soft[2], stone[2], strata, bank[2], water, rock[2], track;
};
const Palette &palette(int region);

enum Mat : uint8_t { GROUND, TRAIL, SOFT, STONE, BANK, ICE, NMATS };
enum SiteKind : uint8_t { CAMP, CAIRN, TOWER, CABIN, WRECK, ARCH, FALLS, GIANT, SPRING, OVERLOOK, NKINDS };
struct Site {
    V3 p;
    uint8_t kind, region;
    uint8_t name;  // index into the name list
};
constexpr int MAX_SITES = 48, MAX_TRAIL = 2400;
constexpr uint32_t FIRST_LAND = 0x2B1D9E5u;  // the first expedition's land (the title screen's too): its ground, places and names never change
// The family's lands: the first, then one for each land number (every driver's second land the same land, its trail
// board and ghosts shared by them all); never the first again.
constexpr uint32_t family_land(int n)
{
    uint32_t h = FIRST_LAND ^ uint32_t(n) * 0x9E3779B9u;
    h ^= h >> 16, h *= 0x7feb352du, h ^= h >> 15, h *= 0x846ca68bu, h ^= h >> 16;
    return n <= 0 ? FIRST_LAND : h == FIRST_LAND ? h ^ 1 : h;
}
// Challenge trails: routes through hard ground marked by flag posts, from a
// trailhead (flag 0) to a finish (the last flag); three a region.
constexpr int MAX_CHALLENGES = 16, MAX_FLAGS = 32;  // (three a region, then each region's ridge crawl: 12..15)
struct Challenge {
    V3 flag[MAX_FLAGS];
    int n;
    uint8_t region, level;  // level 1..3: how hard; 4 a ridge crawl
    uint8_t name;           // challenge_name()'s: three a region in turn, then the regions' crawls (12 + region)
};
const char *challenge_name(int i);

// Breaks: ravines and rock walls across the open country between the places, so the straight way from one to another
// is seldom the way: the trails cross a ravine on a fill (rails along it) and a wall through a cut, and here and there a
// notch eases one enough to cross off the trail. More of them, longer and deeper, the further on: by region, and by how
// rough the land is. A ravine's floor (a creek bed, an arroyo's sand, a crevasse's ice) runs out at its ends.
struct Break {
    static constexpr int MAX_PTS = 20;
    V3 p[MAX_PTS];      // its line (y unused), a point every 40 m
    float s[MAX_PTS];   // how far along it each point is (m)
    int n = 0;
    float len = 0;
    float depth = 0;    // how deep a ravine, how high a wall (m)
    float half = 0;     // half its width: a ravine's at the rim, a wall's at the foot
    float notch[4] = {};  // where along it a notch eases it (m)
    int n_notch = 0;
    float x0 = 0, z0 = 0, x1 = 0, z1 = 0;  // its reach
    uint32_t shown[6] = {};  // every 4 m along it: deep or high enough to draw on the map (not a notch, its ends, a trail's crossing)
    uint8_t kind = 0;    // 0 a ravine, 1 a wall
    uint8_t region = 0;
};
// A trail across a break: over a ravine on a fill (its rails drawn) or through a wall in a cut.
struct Crossing {
    V3 p;          // the trail's middle there
    float dx, dz;  // the trail's way (unit)
    float span;    // how far along the trail the gap runs either side of p (a ravine's rails that long)
    uint8_t brk;
};
const char *break_name(int kind, int region);  // "a gully", "an arroyo", "a crevasse", "a rock fin"...
// Ledges: a shelf cut round a steep flank at one level (a rock wall above it, the drop below), one a region where a
// flank on the way allows: the region's second trail runs its length, by the edge, boulders fallen against the wall.
struct Ledge {
    static constexpr int MAX_PTS = 24;
    static constexpr float STEP = 5;     // (its points' spacing, roughly)
    static constexpr float HALF = 3.6f;  // half the shelf's width (the land's 2 m grid takes a metre or so of it into the wall)
    static constexpr float RUN = 16;     // how far past each end it eases back into the flank
    V3 p[MAX_PTS];   // its line round the flank (y: the shelf's level); the trail comes in at the first
    V3 up[MAX_PTS];  // uphill across it at each (unit, level)
    float s[MAX_PTS];  // how far along each is
    int n = 0;
    float len = 0;
    float in = 0, out = 0;  // where a trail comes onto it and leaves it (along: on gentle ground past each run-out)
    float x0 = 0, z0 = 0, x1 = 0, z1 = 0;  // its reach: the shelf, its run-outs and its faces
    uint8_t region = 0;
    // The point s along it (past its ends: straight on) and d across (uphill +); its way there if asked
    V3 at(float along, float across, V3 *way = nullptr) const;
    // The nearest point of its line to (x, z): how far along it (past its ends: along their way), across it (uphill +),
    // and the shelf's level there. False: out of its reach.
    bool nearest(float x, float z, float *along, float *across, float *level) const;
};

// Where a region blends into the next (near the ridge between them): a, b, k.
struct Blend {
    int a, b;
    float k;
};
Blend blend_at(float z);
int region_at(float z);
// A trail marker's lamp, above the marker's foot (the snow's poles are tall, the mesas' cairns low).
inline float post_lamp_height(int region)
{
    return region == SNOW ? 1.85f : region == DESERT ? 1.12f : 1.2f;
}
// The wind's gusts at a place, as the trees sway with them (about -0.85 to 0.85).
inline float gust(float t, float x, float z)
{
    return sinf(t * 1.7f + x * 0.35f + z * 0.21f) * 0.6f + sinf(t * 2.9f + x * 0.8f) * 0.25f;
}

struct Tree {
    V3 base;
    float h;
    uint8_t kind;  // 0 pine, 1 birch, 2 cactus, 3 bush, 4 snowy pine, 5 broadleaf (a named giant's)
    uint32_t tone, seed;
};
struct Rock {
    V3 c;
    float r, ry;
    uint32_t seed;
    uint8_t region;
};

// What a cell holds, worked out once (CellCache).
struct CellInfo {
    float trail;      // distance to the nearest trail, m
    float water;      // the water's level here (-1e9: none)
    uint32_t col[2];  // each triangle's colour (unlit)
    V3 n[2];          // and its normal
    uint8_t mat[2];   // each triangle's material
    bool wet;         // a corner under the water (or the ice)
    bool rock;        // a rock in it
    float tdx, tdz, toff;  // the nearest trail's way (unit) and the centre's offset across it (ruts)
    Rock rk;
    mutable uint16_t lit[2];   // each triangle lit (before fog), for the light of
    mutable uint16_t lit_for;  // this light version (Scenery's; 0: none yet)
    uint8_t stream;            // a falls' pool or stream in it (its triangles' colour: the water's): 1 + its index (0: none)
};
struct TreeSlot {
    bool has;
    Tree t;
};

class World : public VehicleWorld, public WheelFxWorld {
public:
    // A land from its seed. rough (0..1) grows with each new land the garage crosses to: more mud and rock on
    // the trails, softer mud (0, the first land, as it always was). mixed: each region's places drawn from all its
    // names, so it holds a mix of kinds of its own (each new land now; false: a place to each name's slot, as every
    // land had before, so a land kept in a save stays as it was). The land already built: nothing to do (false),
    // as all of it follows from these (on the board, making one takes seconds).
    bool build(uint32_t seed, float rough = 0, bool mixed = false);
    uint64_t digest();  // the land in one number (not const: the caches answer, as they do for the game)
    bool built() const
    {
        return built_;
    }
    float rough() const
    {
        return rough_;
    }
    uint32_t seed() const
    {
        return seed_;
    }
    bool mixed() const
    {
        return mixed_;
    }
    // land
    float height_fn(float x, float z) const;  // the costly one (the cache's source)
    float ground(float x, float z) const override;
    Ground terrain(float x, float z);
    Contact touch(float x, float z) const override;
    bool solid(V3 p, float *depth, V3 *n) const override;
    float grip(uint8_t surface, bool aired) const override;
    float drag(uint8_t surface) const override;
    float sink(uint8_t surface) const override;
    float sink_at(float x, float z, uint8_t surface) const override;  // the softest spots: a bog, axle deep
    bool water(float x, float z, float *level) const override;
    void land(const FxBit &b, bool wet) override;
    SurfaceLook surface_look(uint8_t surface) const override;
    float grip_k = 1;  // the tyres' own grip (the garage), times the rain's
    float sand_k = 1;  // how deep the tyres sink in the desert's sand, times (the truck's: the Jackal's float)
    // The ground as the weather leaves it (0..1, Ridgeback::weather_step): soaked by rain in the woods (dirt to mud),
    // sand drifted over the mesas by a sandstorm, fresh snow deep on the peaks. Each eases off after.
    float wet = 0, drift = 0, fresh = 0;
    float condition(int mat, int region) const  // how much of it lies on this ground (none on rock or ice)
    {
        return mat == STONE || mat == ICE ? 0.f : region == DESERT ? drift : region == SNOW ? fresh : wet;
    }
    float river_z(int region, float x) const;  // the river's line
    float river_level(int region, float x) const;  // its water (or ice), kept below the land on its banks
    float river_top(int region, float x) const  // its surface as drawn and driven on (the ice a little lower)
    {
        return river_level(region, x) - (region == SNOW ? 0.1f : 0.f);
    }
    float water_level(int region) const
    {
        return water_[region];
    }
    // The distance to the nearest trail; its way there (unit) and which
    // side of it the point lies (signed offset) if asked.
    float trail_distance(float x, float z, V3 *way = nullptr, float *off = nullptr, int *seg = nullptr) const;  // seg: the nearest piece's first point
    const CellInfo &cell(int i, int j) const;
    const Tree *tree(int bi, int bj) const;  // the tree in a 6 m block, if any (cached)
    bool rock_in(int i, int j, Rock *out) const;
    bool tree_in(int bi, int bj, Tree *out) const;
    Mat material(float x, float z, float ny, float h) const;
    uint32_t soil(Mat m, int region) const;
    // sites
    int site_count() const
    {
        return n_sites_;
    }
    const Site &site(int i) const
    {
        return sites_[i];
    }
    // The nearest camp (in a region, or in any region open: below open_regions).
    int nearest_camp(V3 p, int region = -1) const;
    // A falls' stream (World::build): from the pool at its foot down to its river and a little way into the water (a
    // dry river: to a pool on its bed; a falls in a hollow: only its pool), its course on the ground (p's y: 0), the
    // falls turned to face down it; its box (x0, z0 - x1, z1), its pools in it. The cells it crosses have its water's
    // colour (World::cell: no more to draw).
    struct Stream {
        static constexpr int N = 7;
        static constexpr float HALF = 0.75f;  // its half width by the pool (a third wider at the river)
        V3 p[N];
        float yaw;  // the falls' heading (+z of its frame: sin, cos): toward the river
        float x0, z0, x1, z1;
        int site;
        bool dry;  // the river dry where it comes to it (its water low there): it ends in a pool in the bed
    };
    static constexpr int MAX_STREAMS = 8;
    int stream_count() const
    {
        return n_streams_;
    }
    const Stream &stream(int k) const
    {
        return streams_[k];
    }
    // How a place's buildings stand: a falls faces its river, down its stream; the rest as site_yaw has them (and a
    // falls' trail end and a truck's spot by it are still site_yaw's).
    float place_yaw(int s) const;
    int stream_at(float x, float z) const;  // a falls' pool or stream there (its water): its index (-1: none)
    int challenge_count() const
    {
        return n_challenges_;
    }
    const Challenge &challenge(int i) const
    {
        return challenges_[i];
    }
    // Big landforms, three a region from the seed: forested ridges, rolling hills, mesas with a ramp up, broad
    // peaks; each one's top is a summit to reach (and the view from it).
    struct Landform {
        float x, z, h, r, len, ca, sa;  // centre, height, half width and half length (m), its long axis (cos, sin)
        float top;                      // the ground at its top (m)
        V3 way[4];                      // its track, roughly: the foot, a third and two thirds of the way, the top
        int16_t track = -1;             // its track's first point (World::trail_points, on to the top by trail_next)
        uint8_t kind, region;           // 0 a ridge or hill, 1 a mesa (a ramp up its +long end), 2 a peak
        bool landmark = false;          // its region's landmark (a mesa's has a butte at its far end)
        bool marked = false;            // known from afar on the skyline: the landmark, or (none found room) the region's tallest
    };
    static constexpr int MAX_LANDFORMS = 3 * NREGIONS;
    int landform_count() const
    {
        return n_landforms_;
    }
    const Landform &landform(int i) const
    {
        return landforms_[i];
    }
    V3 summit(int i) const;              // its top
    const char *summit_name(int i) const;
    float landform_h(float x, float z) const;  // what the landforms add to the ground there
    float knoll_h(float x, float z) const;     // what a lookout's knoll adds there (a rise of its own to look out from)
    bool ramp_blocked(const Landform &mesa, const Landform &o) const;  // another landform on a mesa's ramp (or its foot)
    // The land's colour seen from far off (the outer ring): its ground, the woods darker, the river, snow on the heights.
    uint32_t outer_colour(float x, float z, float h, uint32_t hash) const;
    // The outer ring's 32 m block (i, j) as it draws it: its colour, worked out once (the far land's edge fades to it)
    static constexpr float OUTER = 32;
    static constexpr int OUTER_NX = int(2 * HALF_W / OUTER), OUTER_NZ = int(WORLD_Z / OUTER);
    uint32_t outer_block_colour(int i, int j) const;
    // Crates hidden off the trails, four a region (paint, spares, Marks inside).
    static constexpr int CRATES = 4 * NREGIONS;
    // a region's crate up a climb from a trail (tried for one of its later two; 5 m up and 14 degrees on the way, or
    // failing that 4 m and 8.5), a pennant over it seen from afar
    static bool crate_climb_slot(int i)
    {
        return i >= 2 * NREGIONS && (i - 2 * NREGIONS) % 2 == 0;
    }
    // Marker posts beside the trails, every ~30 m and on alternate sides, to follow a trail by (a post in the woods
    // and on the mesas a cairn, in the snow a tall pole).
    int post_count() const
    {
        return n_posts_;
    }
    V3 post(int i) const
    {
        return posts_[i];
    }
    bool crate_climb(int i) const  // up a climb, a lesser one too: its pennant
    {
        return i >= 0 && i < CRATES && crate_up_[i] > 0;
    }
    bool crate_hard(int i) const  // up a real climb (5 m and 14 degrees): a climbing part inside
    {
        return i >= 0 && i < CRATES && crate_up_[i] == 2;
    }
    V3 crate(int i) const
    {
        return crates_[i];
    }
    float rockiness(float x, float z) const;  // > 0.68: a rock field
    float softness(float x, float z) const;   // > 0.7: mud, soft sand, deep snow
    float woods(float x, float z) const;      // > 0.55: woods (in the desert, sparse)
    // The breaks (ravines and walls) and the trails' crossings of them.
    int break_count() const
    {
        return n_breaks_;
    }
    const Break &brk(int i) const
    {
        return breaks_[i];
    }
    int crossing_count() const
    {
        return n_crossings_;
    }
    const Crossing &crossing(int i) const
    {
        return crossings_[i];
    }
    // What the breaks do to the ground there (- a ravine, + a wall), a trail's distance td away (a trail keeps its bed; td < 0: worked out if needed);
    // floor: how far onto a ravine's floor or a wall's top (0..1); which: the break.
    float break_h(float x, float z, float td, float *floor = nullptr, int *which = nullptr) const;
    // In a break, or at its foot or rim (none of the land's things stand there): the break, or -1.
    int in_break(float x, float z, float margin = 0) const;
    int ledge_count() const
    {
        return n_ledges_;
    }
    const Ledge &ledge(int i) const
    {
        return ledges_[i];
    }
    // (x, z) by a ledge (its shelf, its run-outs and its faces, within reach more): how far along it from a and
    // across it (uphill +), and which
    bool by_ledge(float x, float z, float reach, float *along = nullptr, float *across = nullptr, int *which = nullptr) const;
    float break_ease(const Break &b, float along, float x, float z) const;  // its depth's share there: its ends, notches, a river
    // The way by trail from a point to every place (m, along the trails; -1 none): for a job's pay.
    void road_from(V3 a, float *to_sites) const;
    V3 gate(int k) const  // the pass from region k to k + 1
    {
        return {gate_x_[k], 0, BAND * float(k + 1)};
    }
    const V3 *trail_points() const
    {
        return trail_;
    }
    int trail_count() const
    {
        return n_trail_;
    }
    int trail_next(int i) const  // the next point on the same trail, or -1
    {
        return trail_link_[i];
    }
    int trail_joints(int i, const int16_t **to) const  // the points of other trails joined to point i (*to), how many
    {
        if (i < 0 || size_t(i + 1) >= joint_a_.size()) {
            return 0;
        }
        *to = joint_b_.data() + joint_a_[size_t(i)];
        return joint_a_[size_t(i + 1)] - joint_a_[size_t(i)];
    }
    // set by the game: where mud lands, what the gates let through
    Splats *splats = nullptr;
    Ripples *ripples = nullptr;
    float *clock = nullptr;
    int open_regions = 1;  // regions 0 .. open_regions-1 are open

    mutable Heightfield hf;

    // The far land (the vistas past the near land): an 8 m grid over the whole world, worked out a 64 m block
    // at a time as it first comes into view: each corner's height (the woods' canopy on top, the water's
    // surface over a river) and each cell's colour.
    static constexpr float FAR_CELL = 8;
    static constexpr int FAR_NX = int(2 * HALF_W / FAR_CELL), FAR_NZ = int(WORLD_Z / FAR_CELL), FAR_B = 8;
    // Whether the block holding cell (i, j) is worked out (working it out if this frame's budget allows: one a
    // frame, so new land coming into view never stalls a frame).
    bool far_ready(int i, int j) const
    {
        const int b = (j / FAR_B) * FAR_BX + i / FAR_B;
        if (!far_done_[size_t(b)]) {
            if (far_budget <= 0) {
                return false;
            }
            --far_budget;
            far_block(i / FAR_B, j / FAR_B);
        }
        return true;
    }
    mutable int far_budget = 0;  // blocks that may still be worked out this frame (the draw sets it)
    bool far_known(int i, int j) const  // (whether it is worked out: no work)
    {
        return far_done_[size_t((j / FAR_B) * FAR_BX + i / FAR_B)] != 0;
    }
    // The land's height every 16 m (worked out with the world), for the skyline's far ridges: bilinear.
    static constexpr float COARSE = 16;
    static constexpr int COARSE_NX = int(2 * HALF_W / COARSE) + 1, COARSE_NZ = int(WORLD_Z / COARSE) + 1;
    float coarse_h(float x, float z) const
    {
        const float u = clampf((x + HALF_W) / COARSE, 0, float(COARSE_NX - 1) - 0.001f), v = clampf(z / COARSE, 0, float(COARSE_NZ - 1) - 0.001f);
        const int i = int(u), j = int(v);
        const float fu = u - float(i), fv = v - float(j);
        const int16_t *r0 = coarse_.data() + j * COARSE_NX + i, *r1 = r0 + COARSE_NX;
        return 0.1f * mixf(mixf(float(r0[0]), float(r0[1]), fu), mixf(float(r1[0]), float(r1[1]), fu), fv);
    }
    float coarse_at(int i, int j) const  // the 16 m grid's own point (i, j), clamped to the grid
    {
        return 0.1f * float(coarse_[size_t(std::clamp(j, 0, COARSE_NZ - 1) * COARSE_NX + std::clamp(i, 0, COARSE_NX - 1))]);
    }
    float far_h(int i, int j) const  // corner (i, j): 0..FAR_NX, 0..FAR_NZ
    {
        return float(far_h_[size_t(j * (FAR_NX + 1) + i)]) * 0.1f;
    }
    uint32_t far_col(int i, int j) const  // cell (i, j)
    {
        return far_col_[size_t(j * FAR_NX + i)];
    }

private:
    static constexpr int FAR_BX = (FAR_NX + FAR_B - 1) / FAR_B, FAR_BZ = (FAR_NZ + FAR_B - 1) / FAR_B;
    mutable std::vector<int16_t> far_h_;    // decimetres
    mutable std::vector<uint32_t> far_col_;
    mutable std::vector<uint8_t> far_done_;
    mutable std::vector<uint32_t> outer_col_;  // (0: not worked out yet)
    std::vector<int16_t> coarse_;  // decimetres
    mutable float far_raw_[(FAR_B + 1) * (FAR_B + 1)];  // a block's bare corner heights (far_block's scratch)
    void far_block(int bi, int bj) const;
    uint32_t ground_colour(float x, float z, V3 n, float y, float hv, Mat m) const;  // the land's own colour there (as a cell has it)
    uint32_t seed_ = 1;
    uint32_t salt_ = 0;
    float rough_ = 0;
    bool mixed_ = false;
    bool built_ = false;
    Landform landforms_[MAX_LANDFORMS];
    // which landforms reach into each band of the land along z (32 m deep), for landform_h: worked out again whenever
    // a landform is added (lf_bands_n_ then differs from n_landforms_)
    static constexpr float LF_BAND = 32;
    static constexpr int LF_BANDS = int(WORLD_Z / LF_BAND) + 1;
    mutable uint16_t lf_bands_[LF_BANDS] = {};
    static_assert(MAX_LANDFORMS <= 16, "a band's landforms are bits of a uint16_t");
    mutable int lf_bands_n_ = -1;
    static float landform_reach(const Landform &f)  // past this (m from its middle) it adds nothing
    {
        return f.kind == 1 ? std::max(2.6f * f.len, 5.2f * f.h) + 4 : std::max(f.r, f.len) * 2.4f;
    }
    V3 path_[64];  // a summit track being laid (make_landforms' scratch)
    int n_landforms_ = 0;
    void make_landforms();
    void make_posts();  // the land's own noise (its ground, mud, rock fields and woods); the first land's is 0
    Site sites_[MAX_SITES];
    int n_sites_ = 0;
    Stream streams_[MAX_STREAMS];
    int n_streams_ = 0;
    void make_streams();
    float pool_h(float x, float z, float h) const;
    static constexpr int MAX_KNOLLS = 4;  // a region's lookouts and overlooks, on knolls
    float knoll_x_[NREGIONS][MAX_KNOLLS] = {}, knoll_z_[NREGIONS][MAX_KNOLLS] = {}, knoll_h_[NREGIONS][MAX_KNOLLS] = {};
    int n_knolls_[NREGIONS] = {};
    V3 trail_[MAX_TRAIL];
    int16_t trail_link_[MAX_TRAIL];
    uint8_t trail_graded_[MAX_TRAIL] = {};  // 1: a summit's track (laid at its grade: its bed is not smoothed)
    int n_trail_ = 0;
    float gate_x_[NREGIONS] = {};
    float water_[NREGIONS] = {};
    // trail points by coarse cell (32 m), for distance queries
    static constexpr float BUCKET = 32;
    static constexpr int BX = int(2 * HALF_W / BUCKET) + 2, BZ = int(WORLD_Z / BUCKET) + 2;
    uint16_t bucket_first_[BX * BZ + 1];
    std::vector<uint16_t> bucket_items_;  // (as many as the trails need: a segment lies in several buckets)
    mutable CellCache<CellInfo> cells_;  // (filled in as they are asked for)
    mutable CellCache<TreeSlot, 32> trees_;
    void add_trail(V3 a, V3 b, uint32_t seed, bool wiggle = true);
    void add_path(const V3 *pts, int n);  // a trail through these points, as they are
    Challenge challenges_[MAX_CHALLENGES];
    Challenge scratch_;  // a trail being tried (World::make_challenges)
    // The ridge crawls (the expert trails, one a region): up a landform's end or flank, straight for its top, through
    // rock laid on purpose: steps across the line, boulders under one wheel then the other, a squeeze between two tall
    // ones, a scatter. Each rock in a cell of its own (sorted by cell, for rock_in); no other rock or tree near the line.
    struct CrawlRock {
        int32_t key;  // its cell: j * 65536 + (i + 32768)
        float x, z, r, ry, sink;  // its middle, its size, how far its middle sits below the ground
    };
    static constexpr int MAX_CRAWL_ROCKS = 400;  // (the crawls', the ledges' and the boulder fields')
    CrawlRock crawl_rocks_[MAX_CRAWL_ROCKS];
    int n_crawl_rocks_ = 0, n_crawls_ = 0;
    V3 crawl_a_[NREGIONS], crawl_b_[NREGIONS];  // each crawl's line: its foot, its end below the top
    void make_crawls(Rng &r);
    Ledge ledges_[NREGIONS];
    int n_ledges_ = 0;
    void make_ledges();
    float ledge_h(float x, float z, float h) const;  // the land as a ledge cuts it
    bool crawl_rock(int i, int j, Rock *out) const;
    float crawl_distance(float x, float z) const;
    static constexpr int RIVER_N = int(2 * HALF_W / 2) + 2;
    float river_lv_[NREGIONS][RIVER_N];  // each region's river level every 2 m across
    V3 crates_[CRATES] = {};
    V3 posts_[256] = {};  // trail markers: on the ground beside the trails, every ~30 m (World::post)
    int n_posts_ = 0;
    uint8_t crate_up_[CRATES] = {};  // up a climb: 2 a real one, 1 a lesser one (a pennant over either)
    static constexpr int MAX_BREAKS = 20, MAX_CROSSINGS = 48;
    Break breaks_[MAX_BREAKS];
    int n_breaks_ = 0;
    Crossing crossings_[MAX_CROSSINGS];
    int n_crossings_ = 0;
    void make_breaks();
    bool break_clear(V3 p, int region, float reach) const;  // room for a break's line there
    // the trails as a graph, for road_from: each line's ends joined to the trail they meet
    std::vector<int16_t> joint_a_, joint_b_;
    void make_joints();
    int n_challenges_ = 0;
    void make_challenges(Rng &r);
    void index_trails();
};

// ---- the truck ----------------------------------------------------------------------------------
struct Livery {
    uint32_t shadow, mid, light;
    const char *name;
};
const Livery &livery(int i);
constexpr int NLIVERIES = 10, SHOP_LIVERIES = 6;  // the last four come only from crates
// One more: a colour the camera saw (each truck its own), its shades made from it; livery(CUSTOM_LIVERY) is the one
// set last (the truck driven).
constexpr int CUSTOM_LIVERY = NLIVERIES;
void set_custom_livery(uint32_t rgb);

// What the truck is fitted with (the garage's parts that show).
// The trucks: the pickup, a short-wheelbase crawler, a canopied wagon, a low desert runner with a tube cage over its
// bed, an upright old flatbed crawler.
enum Body { PICKUP, BURRO, BISON, JACKAL, OX, NBODIES };
struct Kit {
    int livery = 0;
    int body = PICKUP;
    // the parts' tiers that show (0: none or stock): a bigger winch bumper; a taller snorkel; the light bar, wider, then
    // spot lamps; the rack, a crate on it, a spare too; a skid plate, rock sliders, then a bull bar; a hood scoop
    int winch = 1, snorkel = 0, lights = 0, rack = 0, armour = 0, engine = 0, lockers = 0, tank = 0, suspension = 0;
    int cans = 1;           // jerry cans in the bed (0..2)
    float tyre_r = 0.52f;  // the tyres' radius
    // the wheel arches (the flares and the wells): their middle's height and their radius, fitted round the tyres as the
    // truck stands (Ridgeback::apply_parts); a wheel is drawn no higher than fits under its arch (TruckModel::draw)
    float arch_y = -0.08f, arch_r = 0.66f;
    bool operator==(const Kit &o) const
    {
        return livery == o.livery && body == o.body && winch == o.winch && snorkel == o.snorkel && lights == o.lights && rack == o.rack && armour == o.armour &&
               engine == o.engine && lockers == o.lockers && tank == o.tank && suspension == o.suspension &&
               cans == o.cans && tyre_r == o.tyre_r && arch_y == o.arch_y && arch_r == o.arch_r;
    }
};

using Spot = BodySpot;

// How the truck looks this frame: what it wears, its lamps, its load.
struct TruckLook {
    static constexpr int MAX_SPOTS = VehicleFx::MAX_SPOTS;
    float dirt = 0, dust = 0, snow = 0, wet = 0, tide = 0;  // tide: how high it waded (model y)
    C3 dirt_col{90, 70, 50}, dust_col{200, 170, 120};
    float dusk = 0;  // lamps on above 0.3
    bool braking = false, reversing = false;
    int cargo = 0;               // crates in the bed (0..4)
    float ant_x = 0, ant_z = 0;  // the antenna tip's whip, model space
    float time = 0;
    Spot spots[MAX_SPOTS];
    int n_spots = 0;
    float cut_y = -1e9f;  // wading (or sunk in snow): the surface's height, world
    bool cut_snow = false;
    float wear = 0;  // the knocks it has taken (1 - its condition): dents from 0.25, a cracked lamp from 0.5, the bumper hanging from 0.7
    uint32_t pennant = 0xFF6A2B;  // the aerial's little flag
};

class TruckModel {
public:
    void build(const Kit &kit);
    const Kit &kit() const
    {
        return kit_;
    }
    // Where this body's rear axle and its back end are (model z): the Burro is shorter.
    float rear_axle() const
    {
        return rear_z_;
    }
    float back() const
    {
        return back_z_;
    }
    // The truck: its shadow, lamp pool, suspension, body and wheels, glows.
    void draw(uint16_t *fb, const Camera &cam, const Light &light, const Vehicle &v, const TruckLook &look, World &world, uint16_t *mask);
    void hanging_bumper(uint16_t *fb, const Camera &cam, const Light &light, const Vehicle &v, bool front_seen) const;
    Model model;
    int64_t us[3] = {};  // with a clock: shadow and pool, suspension, this frame's parts (added up)

private:
    ModelFrame frame_;
    Kit kit_;
    int side_up_[2] = {-1, -1}, side_low_[2] = {-1, -1}, back_face_ = -1, screen_face_ = -1;
    V3 screen_[4] = {};                                 // the windscreen's corners: bottom left, right, top left, right
    float lbar_y_ = 1.5f, lbar_z_ = 0.52f;              // the light bar's lamps (they glow at dusk)
    float rear_z_ = -1.3f, back_z_ = -1.92f, antenna_z_ = -1.86f;
    // set while drawing, for the antenna
    const Vehicle *v_ = nullptr;
    const TruckLook *look_ = nullptr;
    const Light *light_ = nullptr;
    static void special(void *ctx, int id, uint16_t *fb, const Camera &cam);
    void side_extra(int s, const P2 *zy, int n, uint32_t col, float gloss);
    V3 drawn_centre(const Vehicle &v, int k) const;
    // Each mud spot's outline on the body, worked out once (model space; a spot never moves): its key, and
    // up to two pieces (the side's upper and lower faces, or the back) with their faces.
    struct SpotShape {
        float key[4] = {-1, -1, -1, -1};
        uint8_t side = 255;
        int face[2] = {-1, -1}, n[2] = {0, 0};
        V3 q[2][16];
    };
    SpotShape spot_shape_[TruckLook::MAX_SPOTS];
    void frame_box(const Xf &xf, V3 lo, V3 hi, uint32_t color, uint32_t slats);
};

// ---- drawing the world --------------------------------------------------------------------------
struct Weather {
    float rain = 0, snow = 0, dust = 0, cloud = 0;  // 0..1 each
    float storm = 0;  // a storm's strength (0..1: building, raging, clearing)
    float flash = 0;  // lightning now (1 at the strike, gone in a fifth of a second)
    float front = 0;      // a storm coming: its front on the skyline upwind (0..1 over its last two minutes; gone as it breaks)
    float far_flash = 0;  // lightning in that front, far off (1 at the strike, gone in a quarter second)
};
// What a frame shows, set by the game.
// A meteorite: a fallen star, glowing, to be winched out of the ground.
struct Meteorite {
    V3 p;
    float size;  // 1..3: how heavy (the winch it needs), how much it pays
    float pull;  // 0..1 out of the ground
    bool on;
};
constexpr int MAX_METEORS = 3;
// Wildlife: a few animals about the truck, grazing and wandering, bolting when it comes close (the game
// moves them; the drawing shows them). The last three the rarer ones, each at its time or weather.
enum Species : uint8_t { DEER, FOX, BOAR, JACKRABBIT, COYOTE, GOAT, HARE, ELK, LYNX, TORTOISE, NSPECIES };
// (each kind's body: its middle above the ground, as drawn; where a sight of it looks)
constexpr float ANIMAL_HIP[NSPECIES] = {0.98f, 0.36f, 0.48f, 0.19f, 0.50f, 0.76f, 0.16f, 1.22f, 0.50f, 0.13f};
struct Animal {
    V3 p{0, 0, 0};
    float yaw = 0, speed = 0, phase = 0, flee = 0, turn_wait = 0;
    float call = 0;  // till it calls again (s)
    uint8_t kind = 0;
    bool on = false, hinted = false;  // (hinted: the player told it can be photographed)
};
constexpr int MAX_ANIMALS = 6;
const char *species_name(int k);  // "a red deer"

struct View {
    Light light;
    SkyStyle sky;
    float time = 0, dusk = 0;
    V3 wind{1, 0, 0.3f};
    Weather weather;
    MoteKind mote = MOTE_LEAF;
    int motes = 0;  // how many motes are in the air
    Fx *fx = nullptr;
    Tracks *tracks = nullptr;
    Splats *splats = nullptr;
    Ripples *ripples = nullptr;
    Motes *air = nullptr;
    const Vehicle *truck = nullptr;
    TruckModel *truck_model = nullptr;
    const TruckLook *look = nullptr;
    bool timing = false;  // time each kind of item (DrawStats::us; a clock call per item, so now and then)
    uint64_t found = 0;   // the places found (by site)
    uint64_t restored = 0;  // the cabins put back in use (by site): lit, smoking
    uint64_t salvaged = 0;  // the wrecks hauled away (by site): not drawn where they lay
    int tow = -1;           // a wreck on the winch or the strap: drawn at tow_p, turned to tow_yaw (not where it lay)
    V3 tow_p{0, 0, 0}, tow_hitch{0, 0, 0};
    float tow_yaw = 0;
    bool tow_strap = false;  // on the strap: a line from the truck's hitch to it
    bool fallen_on = false;  // a gale's fallen trunk: its ends on the ground (its root plate's, its crown's), its kind
    V3 fallen_root{0, 0, 0}, fallen_top{0, 0, 0};
    uint8_t fallen_kind = 0;  // (0 a pine, 1 a birch)
    bool beacon_on = false;  // where the job leads: a beam of light over it
    V3 beacon_at{0, 0, 0};
    bool ghost_on = false;  // the trail board's leader, where they were this far into their run
    V3 ghost{0, 0, 0};
    float ghost_yaw = 0;
    bool stranded_on = false;  // a truck stuck in the mud (a recovery job)
    V3 stranded{0, 0, 0};
    float stranded_yaw = 0;
    int trail = -1, trail_next = 0;  // the challenge trail under way and its next flag
    float far = 0;  // how far the far land goes (the vistas, m; 0: none, the haze hides the near land's edge)
    int far_trees = 0;  // how many of its trees the far land shows, in outline (Scenery::FAR_TREES at most)
    uint16_t summits_done = 0;  // the summits reached (by landform)
    const Animal *animals = nullptr;  // MAX_ANIMALS of them
    const Meteorite *meteors = nullptr;  // MAX_METEORS of them
    uint32_t crates_found = 0;           // (by crate: World::CRATES)
    float streak = -1;                   // a falling star: 0..1 across the sky (-1: none)
    V3 streak_from{0, 0, 0}, streak_to{0, 0, 0};
    uint32_t trails_done = 0;        // (by challenge)
    uint16_t *mask = nullptr;
};
struct DrawStats {
    int cells = 0, big = 0, items = 0;
    int outlines = 0;  // the far land's trees drawn in outline (not counting those under trees coming in)
    int64_t us[11] = {};  // with a clock: time by item kind (0..9), then the sky (10)
};

class Scenery {
public:
    void build(World &world);
    void draw(uint16_t *fb, const Camera &cam, World &world, const View &v, DrawStats *st = nullptr);
    const int64_t *sky_us() const
    {
        return sky_.us;
    }
    void clear_sky_us()
    {
        sky_.us[0] = sky_.us[1] = 0;
    }
    static constexpr float DRAW = 38, NEAR = 17;  // how far the land goes; full detail within NEAR
    static constexpr int FAR_TREES = 64;  // the far land's trees in outline, at most (while the frames have time)
    static constexpr float OUTER_EXTRA = 200, OUTER_MAX = 330;  // the outer ring's reach past the far land, and at most
    // A place's own look, by its name (site_look): 0 its kind's model. This land's looks are built, the others hold nothing.
    static constexpr int NLOOKS = 26;
    int look(int s) const
    {
        return site_look_[s];
    }
    size_t look_bytes() const;  // what this land's looks hold
    // An animal's place in the order the scenery draws (its key), as the last frame had the land under it.
    float animal_key(const Camera &cam, const World &w, const Animal &a) const;

private:
    Sky sky_;
    Scene scene_;
    float cover_[W / 2];  // where the land will cover the sky (Sky::set_cover)
    // The ridge lines by azimuth: the regions' own outline (worked out when they change) under the real land's
    // skyline from the camera (112-330 m near, 330-680 m far; worked out a slice a frame as the camera moves)
    static constexpr int RIDGE_N = 512, MAX_SKY_LANDFORMS = 20;
    // the skyline by azimuth: [0] far, [1] near, [2] far landmarks (below 0: none there), [3] that landmark's snowline (9: none)
    float ridge_[4][RIDGE_N + 1], ridge_noise_[2][RIDGE_N + 1], sky_real_[4][RIDGE_N + 1], sky_work_[4][RIDGE_N + 1];
    struct SkyLandform {  // a landform past the land drawn, as the skyline sees it: its azimuth and half width, its top and foot
        float az, half, top, base;  // (rad; elevations as the sky measures them)
        uint8_t kind;               // 0 a ridge, 1 a mesa, 2 a peak, 3 a mesa's butte
        bool snow;                  // its top white
        bool mark;                  // a region's mark (kept clear of the far outline and of a nearer mark in front)
        float d;                    // how far off (m)
    } sky_lf_[MAX_SKY_LANDFORMS];
    int sky_next_ = -1;
    bool sky_have_ = false, ridge_dirty_ = true;
    V3 sky_at_{1e9f, 0, 1e9f};
    int ridge_a_ = -1, ridge_b_ = -1, ridge_k_ = -1;
    static float ridge_profile(void *ctx, float az, int layer);
    static void ridge_profile4(void *ctx, float az, bool landmarks, float out[4]);
    static constexpr int BIG_R = 12;                       // big cells either side of the camera's
    uint8_t small_[(2 * BIG_R + 1) * (2 * BIG_R + 1)];     // which big cells are drawn as their four cells
    int small_ci_ = 0, small_cj_ = 0, small_r_ = -1;       // (round which big cell, how far out)
    // rocks by 16 m block (8 x 8 cells): which cells hold one
    struct RockBlock {
        uint8_t n;
        uint8_t cell[14];  // x + 8 * z within the block
    };
    CellCache<RockBlock, 16> rock_blocks_;
    // the light version: cells keep their triangles lit until the light changes enough, by the sun and sky alone (the
    // headlamps and glows go on each frame: lit into the cells, a patch they lit stayed lit after the truck had gone)
    uint16_t light_v_ = 1;
    Light sky_light_;
    V3 lit_sun_{0, 0, 0};
    C3 lit_sun_col_{0, 0, 0}, lit_amb_col_{0, 0, 0};
    float lit_k_ = 0, lit_wet_ = -1, lit_cover_ = -1;  // (lit_cover_: the drifted sand and fresh snow the land was lit with)
    // The clouds' shadows: soft shade drifting over the land on the wind, by day under a broken sky (draw() sets them
    // for the frame): how dark at most, where the shade begins, the drift so far, the time it was set at.
    float cs_k_ = 0, cs_thr_ = 1, cs_ox_ = 0, cs_oz_ = 0, cs_t_ = -1;
    float flash_was_ = 0;     // the lightning's flash last frame (a new strike: it jumps)
    uint32_t bolt_seed_ = 0;  // this strike's bolt (its shape held for the flash)
    void draw_bolt(uint16_t *fb, const Camera &cam, const View &v);
    float cloud_shadow(float x, float z) const;  // how much shade lies on the land here (0 .. cs_k_)
    static uint16_t shaded(uint16_t c, float k)  // a colour in that shade
    {
        return k > 0.02f ? mix565(c, 0x10C5, int(k * 32 + 0.5f)) : c;
    }
    Model props_[NKINDS];
    Model gate_open_, gate_shut_;
    ModelFrame frame_;  // the props' scratch
    struct F3 {
        V3 v[4];
        int n;
        V3 nrm, c;
        uint32_t col;
        float d;
    };
    static constexpr int MAX_F3 = 72;
    F3 f3_[MAX_F3];
    int nf3_ = 0;
    void f3(std::initializer_list<V3> pts, V3 inside, uint32_t col);
    // Draws the faces made since the last call (far first), fogged as one thing dist away.
    void solid(uint16_t *fb, const Camera &cam, const Light &l, float gloss = 0, float glow = 0, float dist = -1);
    void prism(V3 base, float r, float h, int n, uint32_t col, float r_top = -1, V3 lean = {0, 0, 0});
    void ball(V3 c, float rx, float ry, uint32_t col, uint32_t seed, bool coarse = false);
    void blob(V3 c, float rx, float ry, uint32_t col, uint32_t seed, V3 sway);
    void draw_cell(uint16_t *fb, const Camera &cam, World &w, const View &v, int i, int j, float dist);
    // fan: which sides (bit 0 -z, 1 +x, 2 +z, 3 -x) face full-detail cells: those get their middle corner (no cracks)
    void draw_big(uint16_t *fb, const Camera &cam, World &w, const View &v, int bi, int bj, float dist, int fan);
    const uint16_t *lit_cell(World &w, const View &v, const Camera &cam, int i, int j);  // its two triangles lit (cached)
    void draw_rock(uint16_t *fb, const Camera &cam, const Light &l, const Rock &r, float dist);
    // A soft shadow on the ground under something standing at base: round (rr), stretched away from the sun by its
    // height, as dark as a tree's at most.
    void blob_shadow(uint16_t *fb, const Camera &cam, World &w, const Light &l, V3 base, float rr, float height);
    void draw_tree(uint16_t *fb, const Camera &cam, World &w, const View &v, const Tree &t, float dist);
    void draw_outline(uint16_t *fb, const Camera &cam, const Light &l, const Tree &t, float dist);  // a tree out on the far land
    void draw_site(uint16_t *fb, const Camera &cam, World &w, const View &v, int s);
    void draw_plume(uint16_t *fb, const Camera &cam, const View &v, V3 at, float dist, float k);
    void draw_gate(uint16_t *fb, const Camera &cam, World &w, const View &v, int k);
    void draw_beacon(uint16_t *fb, const Camera &cam, World &w, const View &v, V3 at);
    void draw_stranded(uint16_t *fb, const Camera &cam, World &w, const View &v);
    void draw_ghost(uint16_t *fb, const Camera &cam, World &w, const View &v);
    void draw_flag(uint16_t *fb, const Camera &cam, World &w, const View &v, int trail, int flag, float dist);
    void draw_meteor(uint16_t *fb, const Camera &cam, World &w, const View &v, int i, float dist);
    void draw_crate(uint16_t *fb, const Camera &cam, World &w, const View &v, int i, float dist);
    void draw_pennant(uint16_t *fb, const Camera &cam, World &w, const View &v, int i, float dist);
    void draw_summit(uint16_t *fb, const Camera &cam, World &w, const View &v, int i, float dist);  // its cairn and flag
    void draw_post(uint16_t *fb, const Camera &cam, World &w, const View &v, int i, float dist);    // a trail's marker
    void draw_bridge(uint16_t *fb, const Camera &cam, World &w, const View &v, int i, float dist);  // a trail's rails over a ravine
    void draw_tow(uint16_t *fb, const Camera &cam, World &w, const View &v);                       // a wreck being salvaged
    void draw_fallen(uint16_t *fb, const Camera &cam, World &w, const View &v);                    // a gale's fallen trunk
    void draw_animal(uint16_t *fb, const Camera &cam, World &w, const View &v, const Animal &a, float dist);
    // The far land from r0 to r1 (m), far first, over the sky and under the near land.
    void draw_far(uint16_t *fb, const Camera &cam, World &w, const View &v, float r0, float r1);
    // Past the far land, out to r1: 32 m blocks from the coarse heights, coloured by the region's ground (the
    // land the haze would otherwise hide in one flat band). Far first, drawn before the far land.
    void draw_outer(uint16_t *fb, const Camera &cam, const World &w, const View &v, float r0, float r1);
    struct FarItem {
        float d;
        int16_t i, j;
    };
    static constexpr int MAX_FAR = 900;
    FarItem far_[MAX_FAR];
    struct FarTree {  // a tree drawn on the far land, in outline: where among its cells (depth), how strong (0..32)
        float key, d, dxz;
        int16_t i, j;  // (its 6 m block)
        int fade;
    };
    FarTree far_trees_[FAR_TREES];
    int n_far_trees_ = 0;
    struct OutlineLook {  // what the outlines share in a frame: the camera's across and up (its own frame), the light
        V3 side, up;
        C3 lit[5];  // on a pine's left half, its right half, a crown, a column, snow
        float k = 0;  // how strong (while they come in; none, none drawn)
    } outline_;
    Model trailhead_;
    Model cabin_open_;  // a cabin put back in use
    Model stranded_;    // an old work truck stuck in the mud
    Model fallen_[2];   // a gale's fallen trunk, a pine's and a birch's: its root plate at the origin, lying along +z
    Model fallen_far_[2];  // (each plainer, for past 15 m)
    Model looks_[NLOOKS];                // the named places' own looks (0: none)
    uint8_t site_look_[MAX_SITES] = {};  // each place's
};

// ---- the game's facts, shared by the files ------------------------------------------------------
enum Part { P_ENGINE, P_TYRES, P_SUSPENSION, P_LOCKERS, P_WINCH, P_SNORKEL, P_TANK, P_LIGHTS, P_ARMOUR, P_RACK, NPARTS };
struct PartInfo {
    const char *name;
    int tiers;
    int price[4];
    const char *what[4];
};
const PartInfo &part_info(int p);
const char *site_kind_name(int k);
const char *site_name(int i);  // by Site::name
const char *site_lore(int i);  // a line of its story
int site_look(int i);          // its own look (Scenery's), if its name says more than its kind: 0 its kind's model
float site_yaw(int s);  // where a site's trail ends (a truck's spot) and how its buildings stand: a falls' World::place_yaw

}  // namespace rb
}  // namespace games
