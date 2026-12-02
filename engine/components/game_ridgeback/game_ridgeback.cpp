// SPDX-License-Identifier: Apache-2.0
// Ridgeback: an off-road expedition across four regions, an original game
// inspired by the gameplay of slow, careful off-road driving games.
// - Drive a 4x4 pickup (games_vehicle.h) on trails and across country:
//   low range, lockers and aired-down tyres for the hard parts, a winch to a
//   tree or a rock when stuck, a tap to right it when it rolls.
// - Camps have a job board (deliver cargo, scout a place, a timed trial), fuel,
//   repairs, a garage of ten parts in four tiers and paint.
// - Places to find (cairns, lookouts, cabins, wrecks, arches, falls, giant
//   trees, hot springs, overlooks) pay and fill a logbook; the map fills in
//   where the truck has been.
// - Reputation from jobs opens the pass to the next region: Pine Ridge, Birch
//   Hollow, Red Mesa, Frost Pass; each harder, each paying more.
// - Fuel and the truck's condition matter; nothing ends the run. A tow back
//   to a base is priced by the way out and how bad the spot is (steep, soft,
//   dug in, deep water, on its roof, at night, in a storm), at the region's
//   rates; short of Marks: the slate, a part handed over, or (for nothing)
//   hours waiting for someone passing. Mending goes by the truck's worth, its
//   parts included. Day turns to night; rain, dust and snow come and go.
// Progress is saved (save()/load()): Marks, reputation, parts, places found,
// the map, the job in hand.
#include <stdarg.h>
#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "ridgeback.h"

namespace games {
namespace rb {

namespace {
const PartInfo PARTS[NPARTS] = {
    {"Engine", 4, {0, 400, 1100, 2600}, {"Stock 2.4 four", "Ported 2.4 four", "4.0 V6", "4.0 V6 turbo"}},  // (the pickup's: ENGINES)
    {"Tyres", 4, {0, 300, 900, 2200}, {"All-terrain 31", "Mud-terrain 32", "Mud 33", "Competition 35"}},
    {"Suspension", 4, {0, 350, 1000, 2400}, {"Stock", "Lift kit", "Long travel", "Remote reservoir"}},
    {"Lockers", 4, {0, 300, 1200, 2500}, {"Open diffs", "Lockers", "Low gears", "Crawl gears"}},
    {"Winch", 4, {0, 400, 1000, 2200}, {"Hand winch, 12 m", "9 kN, 18 m", "13 kN, 25 m", "18 kN, 34 m"}},
    {"Snorkel", 4, {0, 250, 700, 1600}, {"Wades 0.5 m", "Wades 0.8 m", "Wades 1.0 m", "Wades 1.2 m"}},
    {"Fuel tank", 4, {0, 200, 600, 1400}, {"50 L, 1 can", "65 L, 1 can", "80 L, 2 cans", "100 L, 2 cans"}},
    {"Lights", 4, {0, 200, 550, 1300}, {"Headlamps", "Light bar", "Bright bar", "Spot lamps"}},
    {"Armour", 4, {0, 300, 850, 2000}, {"None", "Skid plate", "Sliders", "Full armour"}},
    {"Rack", 4, {0, 250, 700, 1600}, {"1 crate", "Rack, 2 crates", "3 crates", "4 crates"}},
};
// what each part does, and its picture (the garage's rows)
const char *const PART_FOR[NPARTS] = {
    "Power up climbs and through deep mud", "Grip on mud, rock and snow", "Lift: clears rocks, wheels stay down",
    "Both wheels pull; then lower gears", "Pulls the truck free from farther off", "Wades deeper water",
    "Farther between camps; a second can", "Sees farther down the trail at night", "Rocks and knocks do less harm",
    "Carries more crates on a job",
};
const uint8_t PART_ICON[NPARTS] = {ICON_ENGINE, ICON_TYRE, ICON_SPRING, ICON_LOCK, ICON_HOOK, ICON_WATER, ICON_CAN, ICON_LAMP, ICON_SHIELD, ICON_CRATE};
const int REP_GATE[NREGIONS] = {0, 120, 400, 750};  // reputation that opens each region (with a deed in the one before: region_done)
const float REGION_PAY[NREGIONS] = {1, 1.3f, 1.6f, 1.95f};
const int LIVERY_PRICE = 150, SCAN_PRICE = 150;  // a colour from the shop; one taken with the camera
const char *const SURFACE_NAMES[NMATS][NREGIONS] = {
    {"Grass", "Meadow", "Sand", "Snow"},       {"Trail", "Trail", "Trail", "Snow trail"}, {"Mud", "Mud", "Soft sand", "Deep snow"},
    {"Rock", "Rock", "Slickrock", "Rock"},     {"Bank", "Bank", "Wash", "Bank"},          {"Ice", "Ice", "Ice", "Ice"},
};

constexpr float STEP = 1.f / 120;  // physics
constexpr float DAY = 1440;        // seconds a day takes: a minute an hour
constexpr int EXX = 46, EXZ = 72;  // the explored map: 20 m cells
constexpr float EXC = 20;
constexpr int EXPLORED_BYTES = (EXX * EXZ + 7) / 8;
constexpr uint32_t SAVE_MAGIC = 0x52444742;  // "RDGB"
constexpr uint16_t SAVE_VERSION = 14;  // 2: trails, crates, tools, vehicles; 3: cabins; 4: jacks, roll, fuel; 5: summits; 6: parts per truck; 7: five trucks; 8: world gen; 9: lands crossed; 10: wrecks salvaged; 11: the next storm; 12: each truck's paint, achievements, progress; 13: notes for the title; 14: each truck's own colour (the camera's)
constexpr uint16_t PROGRESS_TAG = 0x2550;  // "P%": a save's last two bytes, after its progress (per mille)
constexpr int NOTES = 3, NOTE_LEN = 64;    // the title's message board: what is next, from the save's end
// How the lands are laid out (World::build's rules): a save from other rules keeps its progress, but not where the
// truck was left or the pin (the ground there may be a hill now): it starts at its camp.
constexpr uint16_t WORLD_GEN = 20;  // (19: the ridge crawls' rock; 20: ravines and rock walls)
constexpr int CABIN_LOADS = 3;        // loads of supplies that put a cabin back in use
constexpr int DEBT_MAX = 600;         // the most the camps will put on the slate (more as the passes open: slate_max)
constexpr float NEAR_TRAIL = 150;     // m: near enough a trail for someone passing to stop (farther: a search party)
constexpr int SEARCH_REP = 8;         // what a search party costs in the camps' trust
constexpr int COMPASS_Y = 78;  // the compass's row (a tap on it turns the view back behind the truck)
constexpr int MINI_R = 27, MINI_CX = 4 + MINI_R, MINI_CY = 206 - MINI_R;  // the minimap's disc (a tap on it opens the map)

// The hull: points of the body that touch the ground.
const V3 HULL[] = {
    {-0.78f, 0.06f, 2.05f}, {0.78f, 0.06f, 2.05f}, {-0.78f, 0.06f, -2.09f}, {0.78f, 0.06f, -2.09f}, {-0.78f, 0.54f, 1.9f},
    {0.78f, 0.54f, 1.9f},   {-0.78f, 0.8f, -1.92f}, {0.78f, 0.8f, -1.92f},  {-0.68f, 1.4f, 0.5f},   {0.68f, 1.4f, 0.5f},
    {-0.68f, 1.42f, -0.78f}, {0.68f, 1.42f, -0.78f}, {0, 0.05f, 0},         {-0.78f, 0.3f, 0},      {0.78f, 0.3f, 0},
};

// The trucks: what they are like, and how many challenge trails unlock each.
constexpr int NTRUCKS = 5;  // (each on one of the bodies, NTRUCKS)
struct TruckInfo {
    const char *name, *what;
    int trails, price;  // challenge trails that unlock it, or Marks that buy it
    float mass, power, drive, top, steer, inertia;
    int crates;  // carried without the rack
    uint8_t body;
    float tyre;   // its tyres' size, times the garage's
    float winch;  // its winch's pull, times the garage's
    float bias;   // its open diffs' bias (VehicleSpec::diff_bias): the Burro's limited slips pass most
    float grip;   // its tyres' grip, times the garage's (the Burro's soft, light-loaded ones bite)
    float low;    // its low range's pull, times the garage's (the Ox's crawler gears)
    float com;    // its weight's height, added (m: the Burro's low, the Jackal's high on its tall tyres)
    float tough;  // what knocks cost it, times the armour's (the Bison's heavy frame shrugs off more)
};
const TruckInfo TRUCKS[NTRUCKS] = {
    {"Ridgeback", "The pickup: a bit of everything", 0, 0, 1650, 1, 1, 1, 0.6f, 1, 1, PICKUP, 1, 1, 0.22f, 1, 1, 0, 1},
    {"Burro", "Short, light and low, soft tyres and limited slips: climbs well for its price, carries little", 2, 8000, 1350, 0.9f, 1.f, 0.95f, 0.7f, 0.75f, 1, BURRO, 1, 0.9f, 0.55f, 1.14f, 1.12f, -0.07f, 1},
    {"Bison", "A big wagon: strong, steady and tough, knocks cost it less, three crates under its canopy", 5, 18000, 2050, 1.25f, 1.25f, 0.9f, 0.52f, 1.35f, 3, BISON, 1, 1.15f, 0.15f, 1.02f, 1.05f, -0.06f, 0.7f},
    {"Jackal", "A low desert runner on tall tyres, a cage over its bed: the quickest, with the clearance to roll over rock", 7, 24000, 1480, 1.08f, 1.02f, 1.08f, 0.66f, 0.9f, 1, JACKAL, 1.12f, 1, 0.2f, 1.04f, 1, 0.03f, 1},
    {"Ox", "An old flatbed crawler on low gears and limited slips: climbs what stops others; hardy, a winch half again as strong", 9, 32000, 2300, 1.4f, 1.5f, 0.78f, 0.5f, 1.5f, 3, OX, 1.08f, 1.5f, 0.65f, 1.06f, 1.3f, -0.02f, 0.9f},
};

// Each truck's engines by the garage's tier: its own, ported, a bigger one, that one with a turbo (as they sound:
// games_audio's layouts, Ridgeback::hud's engine_kind).
const char *const ENGINES[NTRUCKS][4] = {
    {"Stock 2.4 four", "Ported 2.4 four", "4.0 V6", "4.0 V6 turbo"},  // the Ridgeback
    {"Stock 2.4 four", "Ported 2.4 four", "4.0 V6", "4.0 V6 turbo"},  // the Burro (the pickup's)
    {"5.0 V8", "Ported 5.0 V8", "5.7 V8", "5.7 V8 turbo"},
    {"2.0 turbo four", "Ported 2.0 turbo", "2.5 turbo four", "2.5, bigger turbo"},
    {"4.2 diesel six", "Ported 4.2 diesel", "4.5 diesel six", "4.5 turbodiesel"},
};

const char *const SPECIES_SHORT[NSPECIES] = {"Red deer", "Fox", "Wild boar", "Jackrabbit", "Coyote", "Mountain goat", "Snow hare"};

// Each truck's paint as it comes from the dealer (the paint shop repaints the one driven).
const uint8_t FACTORY_PAINT[5] = {0, 3, 5, 1, 6};  // Ember, Olive, Slate, Crimson, Moss

// Achievements: kept with the driver's progress (a new expedition keeps them), each said once as it is earned.
enum Feat {
    F_FIRST_FIND, F_LOGBOOK, F_MAPPER, F_PASS2, F_PASS3, F_PASS4, F_TRAIL, F_CLEAN, F_TRAILS, F_SUMMITS, F_JOBS10, F_JOBS50, F_SALVAGE,
    F_CABIN, F_FLEET, F_KITTED, F_ALBUM, F_FAR, F_SELF, F_NIGHT, F_WINCH, F_RIGHTED, F_STAR, F_CRATES, F_RICH, NFEATS
};
const struct {
    const char *name, *what;
    uint8_t icon;
} FEATS[NFEATS] = {
    {"First find", "Find a place out in the wild", ICON_PIN},
    {"Every corner", "Find every place in a region", ICON_BOOK},
    {"Mapmaker", "Drive over a quarter of the map", ICON_PIN},
    {"Over the pass", "Open the way to Birch Hollow", ICON_SIGN},
    {"Red dust", "Open the way to Red Mesa", ICON_SIGN},
    {"Top of the world", "Open the way to Frost Pass", ICON_SIGN},
    {"Trailblazer", "Finish a challenge trail", ICON_FLAG},
    {"Clean run", "Finish a trail with no help at all", ICON_FLAG},
    {"Every trail", "Finish every challenge trail", ICON_FLAG},
    {"Summiteer", "Stand on five summits", ICON_PEAK},
    {"Hired hand", "Finish 10 jobs", ICON_JOB},
    {"Old hand", "Finish 50 jobs", ICON_JOB},
    {"Salvage crew", "Haul a wreck back to a camp", ICON_HOOK},
    {"Home again", "Put a cabin back in use", ICON_HOUSE},
    {"The whole fleet", "Own all five trucks", ICON_TRUCK},
    {"Fully kitted", "Fit the best of every part to a truck", ICON_COG},
    {"Wildlife album", "Photograph every kind of animal", ICON_CAMERA},
    {"Long haul", "Drive 100 km", ICON_TRUCK},
    {"Self-reliant", "Drive 30 km with no tow", ICON_STAKE},
    {"Night owl", "Drive 5 km by night", ICON_MOON},
    {"Winch hand", "Winch the truck 10 times", ICON_HOOK},
    {"Back on its wheels", "Right a truck that rolled", ICON_WRENCH},
    {"Stargazer", "Find a fallen star", ICON_MOON},
    {"Crate digger", "Find 10 crates", ICON_CRATE},
    {"Well off", "Earn 20,000 Marks in all", ICON_COIN},
};

const float WFORCE[4] = {5500, 9000, 13000, 18000};  // the garage's winches' pull, N (a truck's own winch times it)

enum JobKind : uint8_t { J_NONE, J_DELIVER, J_SCOUT, J_OLD_TRIAL, J_RECOVER };  // (a trial in an old save is dropped)
struct Job {
    uint8_t kind = J_NONE, from = 0, to = 0, crates = 0;
    bool fragile = false;
    int pay = 0, rep = 0;
    float par = 0, time = 0, value = 1;  // trial: par and the clock; deliver: what the cargo is still worth
};
enum MenuKind { M_NONE, M_CAMP, M_JOBS, M_GARAGE, M_GARAGE2, M_PAINT, M_LOG, M_FIELD, M_CONFIRM, M_TRAVEL, M_PAINT2, M_FOUND, M_LOGR, M_HUB, M_TRUCKS, M_ALBUM, M_DONE, M_TOW, M_RECORDS, M_FEATS, M_PAINT3 };

float sq(float x)
{
    return x * x;
}
float flat_dist(V3 a, V3 b)
{
    return sqrtf(sq(a.x - b.x) + sq(a.z - b.z));
}

// The saved progress, written field by field.
struct Writer {
    uint8_t *p;
    int cap, n = 0;
    template <class T>
    void put(const T &v)
    {
        if (n + int(sizeof(T)) <= cap) {
            memcpy(p + n, &v, sizeof(T));
        }
        n += int(sizeof(T));
    }
    void bytes(const uint8_t *b, int len)
    {
        if (n + len <= cap) {
            memcpy(p + n, b, size_t(len));
        }
        n += len;
    }
};
struct Reader {
    const uint8_t *p;
    int size, n = 0;
    bool ok = true;
    template <class T>
    T get()
    {
        T v{};
        if (n + int(sizeof(T)) <= size) {
            memcpy(&v, p + n, sizeof(T));
        } else {
            ok = false;
        }
        n += int(sizeof(T));
        return v;
    }
    void bytes(uint8_t *b, int len)
    {
        if (n + len <= size) {
            memcpy(b, p + n, size_t(len));
        } else {
            ok = false;
        }
        n += len;
    }
    const uint8_t *skip(int len)  // a block read in place (no copy on the stack)
    {
        const uint8_t *at = n + len <= size ? p + n : nullptr;
        ok = ok && at;
        n += len;
        return at;
    }
};
}  // namespace

const PartInfo &part_info(int p)
{
    return PARTS[std::clamp(p, 0, NPARTS - 1)];
}

class Ridgeback : public Game {
public:
    Ridgeback()
    {
        world_.splats = &splats_;
        world_.ripples = &ripples_;
        world_.clock = &time_;
        truck_.spec.hull = hull_;
        cam_.focal = 150;
    }

    // A new run: played, on the first land; the title's, on the land there (the one last driven: no new one made
    // to go to the title), or the first.
    void reset(uint32_t seed, bool demo) override
    {
        (void)seed;
        start(demo, demo);
    }

    // On from a save: the land there kept until the load makes the save's (if it is another), so it is made once.
    bool resume(uint32_t seed, const uint8_t *d, int size) override
    {
        start(false, true);
        if (load(d, size)) {
            return true;
        }
        reset(seed, false);
        return false;
    }

    void start(bool demo, bool keep_land)
    {
        demo_ = demo, over_ = false, events_ = 0;
        feats_ = feats_due_ = 0, night_m_ = 0, hooks_ = flips_ = 0, feat_wait_ = 2, feat_page_ = 0;  // (a new driver: nothing earned yet)
        const bool keep = keep_land && world_.built();
        new_expedition(keep ? world_.seed() : FIRST_LAND, keep ? world_.rough() : 0);
        if (demo) {  // the title screen: a kitted truck exploring at a gentle pace
            tiers_[P_TYRES] = tiers_[P_SUSPENSION] = 1;
            livery_ = 0;
            tod_ = 0.36f;
            apply_parts();
        }
    }

    bool load(const uint8_t *d, int size) override
    {
        last_top_ = -1;  // (a load: no summit just topped, no crest under way)
        crest_wait_ = crest_t_ = crest_ = 0;
        if (demo_ || !d || size < 12) {
            return false;
        }
        Reader r{d, size};
        if (r.get<uint32_t>() != SAVE_MAGIC) {
            return false;
        }
        const uint16_t version = r.get<uint16_t>();
        if (version < 1 || version > SAVE_VERSION) {
            return false;
        }
        r.get<uint16_t>();
        const uint32_t seed = r.get<uint32_t>();
        const int32_t marks = r.get<int32_t>(), lifetime = r.get<int32_t>(), rep = r.get<int32_t>();
        uint8_t tiers[NPARTS];
        r.bytes(tiers, NPARTS);
        const uint8_t livery = r.get<uint8_t>(), owned = r.get<uint8_t>(), cans = r.get<uint8_t>(), camp = r.get<uint8_t>();
        const uint64_t found = r.get<uint64_t>();
        const uint8_t *explored = r.skip(EXPLORED_BYTES);
        const float fuel = r.get<float>(), cond = r.get<float>(), tod = r.get<float>(), dist = r.get<float>();
        const uint32_t jobs = r.get<uint32_t>();
        Job j;
        j.kind = r.get<uint8_t>(), j.from = r.get<uint8_t>(), j.to = r.get<uint8_t>(), j.crates = r.get<uint8_t>();
        j.fragile = r.get<uint8_t>() != 0;
        j.pay = r.get<int32_t>(), j.rep = r.get<int32_t>();
        j.par = r.get<float>(), j.time = r.get<float>(), j.value = r.get<float>();
        uint16_t ch_found = 0, ch_done = 0, crates = 0;
        uint8_t anchors = 2, vehicle = 0, vehicles = 1, opened = 1, owned_hi = 0, meteors_got = 0;
        int32_t owed = 0;
        bool have_spot = false;
        float spot_x = 0, spot_z = 0, spot_yaw = 0;
        if (version >= 2) {
            ch_found = r.get<uint16_t>(), ch_done = r.get<uint16_t>(), crates = r.get<uint16_t>();
            anchors = r.get<uint8_t>(), vehicle = r.get<uint8_t>(), vehicles = r.get<uint8_t>();
            meteors_got = r.get<uint8_t>();
            opened = r.get<uint8_t>();
            owned_hi = r.get<uint8_t>();
            owed = r.get<int32_t>();
            have_spot = r.get<uint8_t>() != 0;
            spot_x = r.get<float>(), spot_z = r.get<float>(), spot_yaw = r.get<float>();
        }
        uint64_t restored = 0;
        const uint8_t *supplies = nullptr;
        if (version >= 3) {
            restored = r.get<uint64_t>();
            supplies = r.skip(MAX_SITES);
        }
        uint8_t jacks = 2, rolled = 0;
        if (version >= 4) {
            jacks = r.get<uint8_t>(), rolled = r.get<uint8_t>();
        }
        uint16_t summits = 0;
        if (version >= 5) {
            summits = r.get<uint16_t>();
        }
        uint8_t stash[NTRUCKS][NPARTS];
        for (int t = 0; t < NTRUCKS; ++t) {  // (before 6, parts fitted every truck: each keeps what it had; the newer trucks stock)
            if (t < 3) {
                memcpy(stash[t], tiers, NPARTS);
            } else {
                memset(stash[t], 0, NPARTS);
            }
        }
        uint8_t species = 0;
        uint16_t gen = 0;
        if (version >= 6) {
            for (int t = 0; t < (version >= 7 ? NTRUCKS : 3); ++t) {  // (6: three trucks)
                r.bytes(stash[t], NPARTS);
            }
            species = r.get<uint8_t>();
            boards_ = std::min<int>(r.get<uint8_t>(), 2), kits_ = std::min<int>(r.get<uint8_t>(), 2);
            if (version >= 7) {
                photos_ = r.get<uint8_t>();
                pin_on_ = r.get<uint8_t>() != 0;
                pin_.x = r.get<float>(), pin_.z = r.get<float>();
            }
            gen = version >= 8 ? r.get<uint16_t>() : 0;
        }
        const uint8_t lands = version >= 9 ? r.get<uint8_t>() : 0;  // (before 9: as the first, the way it was built)
        const uint64_t salvaged = version >= 10 ? r.get<uint64_t>() : 0;
        const float storm_in = version >= 11 ? r.get<float>() : -1;  // (seconds to the next storm; before 11 as a new game's)
        uint8_t paint[NTRUCKS];
        memcpy(paint, FACTORY_PAINT, NTRUCKS);
        uint32_t feats = 0;
        float night_m = 0;
        uint16_t hooks = 0, flips = 0, tows = 0;
        if (version >= 12) {
            r.bytes(paint, NTRUCKS);
            feats = r.get<uint32_t>(), night_m = r.get<float>();
            hooks = r.get<uint16_t>(), flips = r.get<uint16_t>(), tows = r.get<uint16_t>();
        }
        uint32_t custom[NTRUCKS] = {};
        for (int t = 0; version >= 14 && t < NTRUCKS; ++t) {
            custom[t] = r.get<uint32_t>();
        }
        if (gen != WORLD_GEN) {  // (laid out by other rules: from its camp, no pin)
            have_spot = false, pin_on_ = false;
        }
        if (!r.ok) {
            return false;
        }
        ch_found_ = uint16_t(ch_found & 0xFFFF), ch_done_ = uint16_t(ch_done & 0xFFFF), crates_ = uint16_t(crates), anchors_ = std::min<int>(anchors, 9), meteors_got_ = meteors_got;
        vehicles_ = uint8_t((vehicles | 1) & ((1 << NTRUCKS) - 1));
        vehicle_ = vehicle < NTRUCKS && (vehicles_ >> vehicle & 1) ? vehicle : 0;
        lands_ = lands;
        if (storm_in > 0) {
            storm_wait_ = clampf(storm_in, 60, 3 * DAY);
        }
        salvaged_ = salvaged, tow_ = -1, tow_free_ = false;  // (a tow under way when it was kept: the wreck back where it lay)
        feats_ = feats, night_m_ = std::max(0.f, night_m), hooks_ = hooks, flips_ = flips, tows_ = tows, feat_wait_ = 3;
        if (world_.build(seed, land_rough())) {  // (another land than the one there)
            scenery_.build(world_);
            index_lines();
        }
        marks_ = marks, lifetime_ = lifetime, rep_ = rep;
        for (int i = 0; i < NPARTS; ++i) {
            tiers_[i] = std::min<uint8_t>(tiers[i], 3);
        }
        owned_ = (owned | owned_hi << 8) | 1, cans_ = std::min<int>(cans, 6);
        for (int t = 0; t < NTRUCKS; ++t) {  // (before 12 one paint for all: the one driven keeps it, the others as they came)
            custom_[t] = custom[t] >> 24 ? custom[t] : 0;
            paint_[t] = uint8_t(paint[t] == CUSTOM_LIVERY && custom_[t] ? CUSTOM_LIVERY : std::min<int>(paint[t], NLIVERIES - 1));
        }
        livery_ = livery == CUSTOM_LIVERY && vehicle < NTRUCKS && custom_[vehicle] ? CUSTOM_LIVERY : std::min<int>(livery, NLIVERIES - 1);
        paint_[vehicle < NTRUCKS ? vehicle : 0] = uint8_t(livery_);
        opened_ = std::clamp<int>(opened, 1, NREGIONS), owed_ = std::max<int>(0, owed);
        found_ = found;
        memcpy(explored_, explored, sizeof(explored_));
        restored_ = restored;
        memset(supplies_, 0, sizeof(supplies_));
        if (supplies) {
            memcpy(supplies_, supplies, sizeof(supplies_));
        }
        jobs_done_ = int(jobs), distance_ = dist;
        job_ = (j.kind == J_DELIVER || j.kind == J_SCOUT || j.kind == J_RECOVER) && j.to < world_.site_count() ? j : Job{};
        place_stranded();
        camp_ = camp < world_.site_count() && is_base(camp) ? camp : 0;
        world_.open_regions = open_regions();
        if (world_.site(camp_).region >= world_.open_regions || !is_base(camp_)) {  // never a camp past a closed pass
            camp_ = nearest_base(world_.site(camp_).p);
        }
        apply_parts();
        // the fuel as it was (older saves: enough to reach a camp), the jacks as they were
        fuel_ = version >= 4 ? clampf(fuel, 0, tank()) : std::max(clampf(fuel, 0, tank()), 0.25f * tank());
        condition_ = clampf(cond, 0, 1), tod_ = fmodf(std::max(0.f, tod), 1);
        spawn_at_camp(camp_);
        jacks_ = std::min<int>(jacks, 2);
        summits_ = summits;
        for (int t = 0; t < NTRUCKS; ++t) {
            for (int i = 0; i < NPARTS; ++i) {
                stash_[t][i] = std::min<uint8_t>(stash[t][i], 3);
            }
        }
        memcpy(stash_[vehicle_], tiers_, NPARTS);
        species_ = species;
        float level;
        float spot_level = 0;
        const bool drowned = have_spot && world_.water(spot_x, spot_z, &spot_level) && spot_level - world_.ground(spot_x, spot_z) > wade();
        if ((rolled || drowned) && have_spot) {  // left on its roof or in deep water: the tow it would have needed, then the camp
            const TowQuote q = tow_quote({spot_x, 0, spot_z}, rolled, 0);
            char part[32];
            settle(q.cost, true, part, sizeof(part));  // (Marks, the slate, then a part: the tow firm is paid somehow)
            if (q.camp >= 0) {
                camp_ = q.camp;
                spawn_at_camp(camp_);
            }
            fuel_ = std::max(fuel_, 5.f), condition_ = std::max(condition_, 0.1f);
            if (part[0]) {
                toast("%s: towed to %s for %d Marks; they kept your %s", rolled ? "Left on its roof" : "Left in deep water", site_name(world_.site(camp_).name),
                      q.cost, part);
            } else {
                toast("%s: towed to %s, -%d Marks", rolled ? "Left on its roof" : "Left in deep water", site_name(world_.site(camp_).name), q.cost);
            }
        } else if (have_spot && region_at(spot_z) < world_.open_regions && fabsf(spot_x) < HALF_W - 40 && !world_.water(spot_x, spot_z, &level)) {
            // where it was left, on its wheels
            truck_.place({spot_x, world_.ground(spot_x, spot_z) + 1.2f, spot_z}, spot_yaw);
            for (int k = 0; k < 90; ++k) {
                truck_.step(STEP, world_);
            }
            truck_.v = truck_.w = {0, 0, 0};
            for (VehicleWheel &wh : truck_.wheel) {  // (left in a bog: still dug in)
                wh.sink = wh.contact ? 0.8f * world_.sink_at(wh.cp.x, wh.cp.z, wh.surface) : 0.f;
            }
            eye_set_ = false;
            region_ = last_region_ = region_at(truck_.p.z);
            chase(1, Input{});
            toast("Back where you left off in %s", region_name(region_));
        } else {
            toast("Back at %s", site_name(world_.site(camp_).name));
        }
        if (version < 12) {
            feats_ = feats_met();  // (a save from before achievements: what it had already done, earned quietly)
        }
        score_ = marks_;
        refresh_hud_line();
        return true;
    }

    // How much of the land is done, per mille: its places, trails, passes, summits, crates and animals, the trucks and
    // the achievements (those last kept across lands).
    // The camera's colour for the paint shop's scan (or -1: put away): the truck painted it, its own from now.
    void scanned(int32_t rgb) override
    {
        if (!scan_) {
            return;
        }
        scan_ = false;
        if (rgb < 0 || marks_ < SCAN_PRICE) {
            return;
        }
        marks_ -= SCAN_PRICE;
        custom_[vehicle_] = 0xFF000000u | uint32_t(rgb & 0xFFFFFF);
        livery_ = CUSTOM_LIVERY, paint_[vehicle_] = uint8_t(CUSTOM_LIVERY);
        apply_parts();
        toast("Painted in your colour");
        events_ |= EV_POWER | EV_SAVE;
        open_menu(M_PAINT3);
    }

    int progress() const override
    {
        int places = 0, all = 0;
        for (int s = 0; s < world_.site_count(); ++s) {
            if (world_.site(s).kind != CAMP) {
                ++all, places += int(found_ >> s & 1);
            }
        }
        auto part = [](int have, int of, float weight) {
            return of > 0 ? weight * float(std::min(have, of)) / float(of) : 0.f;
        };
        const float p = part(places, all, 300) + part(popcount(ch_done_), world_.challenge_count(), 200) + part(world_.open_regions - 1, NREGIONS - 1, 100) +
                        part(popcount(summits_), world_.landform_count(), 100) + part(popcount(feats_), NFEATS, 150) + part(popcount(vehicles_), NTRUCKS, 50) +
                        part(popcount(crates_), World::CRATES, 50) + part(popcount(photos_), NSPECIES, 50);
        return std::clamp(int(p), 0, 1000);
    }

    // The title's message board: the achievement nearest to earned, the next truck or pass, where the expedition
    // was left (a line each, empty when there is nothing to say).
    void board(char out[NOTES][NOTE_LEN]) const
    {
        for (int i = 0; i < NOTES; ++i) {
            out[i][0] = 0;
        }
        int explored = 0;
        for (int i = 0; i < EXPLORED_BYTES; ++i) {
            explored += popcount(explored_[i]);
        }
        const struct {
            int feat, have, need;
            const char *what;
        } COUNTS[] = {
            {F_JOBS10, jobs_done_, 10, "jobs"},
            {F_JOBS50, jobs_done_, 50, "jobs"},
            {F_SUMMITS, popcount(summits_), 5, "summits"},
            {F_CRATES, popcount(crates_), 10, "crates"},
            {F_WINCH, hooks_, 10, "winch pulls"},
            {F_NIGHT, int(night_m_ / 1000), 5, "km by night"},
            {F_FAR, int(distance_ / 1000), 100, "km driven"},
            {F_SELF, tows_ == 0 ? int(distance_ / 1000) : -1, 30, "km with no tow"},
            {F_RICH, lifetime_, 20000, "Marks earned"},
            {F_FLEET, popcount(vehicles_), NTRUCKS, "trucks"},
            {F_ALBUM, popcount(photos_), NSPECIES, "animals photographed"},
            {F_TRAILS, popcount(ch_done_), world_.challenge_count(), "trails"},
            {F_MAPPER, explored * 100 / (EXX * EXZ), 25, "% of the map"},
        };
        struct Num {  // a count as said: thousands marked off
            char s[16];
            explicit Num(int v)
            {
                if (v >= 1000) {
                    snprintf(s, sizeof(s), "%d,%03d", v / 1000, v % 1000);
                } else {
                    snprintf(s, sizeof(s), "%d", v);
                }
            }
        };
        float best = -1;
        for (const auto &c : COUNTS) {
            const float k = c.have >= 0 && c.need > 0 ? float(c.have) / float(c.need) : -1;
            if (!(feats_ >> c.feat & 1) && k < 1 && k > best) {
                best = k;
                snprintf(out[0], NOTE_LEN, "Next achievement, %s: %s of %s %s", FEATS[c.feat].name, Num(c.have).s, Num(c.need).s, c.what);
            }
        }
        for (int t = 1; t < NTRUCKS && !out[1][0]; ++t) {  // the next truck, else the next pass
            if (!(vehicles_ >> t & 1)) {
                snprintf(out[1], NOTE_LEN, "The %s: %d of %d trails run, or %s Marks", TRUCKS[t].name, std::min(popcount(ch_done_), TRUCKS[t].trails),
                         TRUCKS[t].trails, Num(TRUCKS[t].price).s);
            }
        }
        if (world_.open_regions < NREGIONS) {
            const int r = world_.open_regions;
            char *line = out[out[1][0] ? 2 : 1];
            if (rep_ < REP_GATE[r]) {
                snprintf(line, NOTE_LEN, "The way to %s: %d of %d reputation", region_name(r), rep_, REP_GATE[r]);
            } else {
                snprintf(line, NOTE_LEN, "The way to %s: a deed in %s opens it", region_name(r), region_name(r - 1));
            }
        }
        if (!out[2][0]) {
            snprintf(out[2], NOTE_LEN, "Left in %s with %s Marks%s", region_name(region_at(truck_.p.z)), Num(marks_).s, job_.kind != J_NONE ? ", a job under way" : "");
        }
    }

    int save(uint8_t *out, int cap) const override
    {
        if (demo_) {
            return 0;
        }
        Writer w{out, cap};
        w.put(SAVE_MAGIC);
        w.put(SAVE_VERSION);
        w.put(uint16_t(0));
        w.put(world_.seed());
        w.put(int32_t(marks_));
        w.put(int32_t(lifetime_));
        w.put(int32_t(rep_));
        w.bytes(tiers_, NPARTS);
        w.put(uint8_t(livery_));
        w.put(uint8_t(owned_));
        w.put(uint8_t(cans_));
        w.put(uint8_t(camp_));
        w.put(found_);
        w.bytes(explored_, EXPLORED_BYTES);
        w.put(fuel_);
        w.put(condition_);
        w.put(tod_);
        w.put(distance_);
        w.put(uint32_t(jobs_done_));
        w.put(job_.kind);
        w.put(job_.from);
        w.put(job_.to);
        w.put(job_.crates);
        w.put(uint8_t(job_.fragile));
        w.put(int32_t(job_.pay));
        w.put(int32_t(job_.rep));
        w.put(job_.par);
        w.put(job_.time);
        w.put(job_.value);
        w.put(ch_found_);
        w.put(ch_done_);
        w.put(crates_);
        w.put(uint8_t(anchors_));
        w.put(uint8_t(vehicle_));
        w.put(uint8_t(vehicles_));
        w.put(uint8_t(std::min(meteors_got_, 255)));
        w.put(uint8_t(opened_));
        w.put(uint8_t(owned_ >> 8));
        w.put(int32_t(owed_));
        w.put(uint8_t(1));  // where the truck is: the next run goes on from there (on its roof: a tow)
        w.put(truck_.p.x);
        w.put(truck_.p.z);
        w.put(atan2f(truck_.bz.x, truck_.bz.z));
        w.put(restored_);
        w.bytes(supplies_, MAX_SITES);
        w.put(uint8_t(jacks_));
        w.put(uint8_t(rolled_ || truck_.by.y < 0.25f));  // (a steep moment is not a roll)
        w.put(summits_);
        for (int t = 0; t < NTRUCKS; ++t) {
            w.bytes(t == vehicle_ ? tiers_ : stash_[t], NPARTS);
        }
        w.put(species_);
        w.put(uint8_t(boards_));
        w.put(uint8_t(kits_));
        w.put(photos_);
        w.put(uint8_t(pin_on_));
        w.put(pin_.x);
        w.put(pin_.z);
        w.put(WORLD_GEN);
        w.put(uint8_t(lands_));
        w.put(salvaged_);
        w.put(float(storm_t_ >= 0 ? 90.f : storm_wait_));  // (one raging when saved: it comes back soon after)
        for (int t = 0; t < NTRUCKS; ++t) {
            w.put(uint8_t(t == vehicle_ ? livery_ : paint_[t]));
        }
        w.put(feats_);
        w.put(night_m_);
        w.put(uint16_t(std::min(hooks_, 65535)));
        w.put(uint16_t(std::min(flips_, 65535)));
        w.put(uint16_t(std::min(tows_, 65535)));
        for (const uint32_t c : custom_) {
            w.put(c);
        }
        // (last: what the title shows of it without loading it: its notes, their length, the progress)
        char notes[NOTES][NOTE_LEN];
        board(notes);
        int total = 0;
        for (const char *line : notes) {
            const int n = int(strlen(line)) + 1;
            w.bytes(reinterpret_cast<const uint8_t *>(line), n);
            total += n;
        }
        w.put(uint8_t(total));
        w.put(uint16_t(progress()));
        w.put(PROGRESS_TAG);
        return w.n <= cap ? w.n : 0;
    }

    void step(float dt, const Input &input_in) override
    {
        ++steps_;
        camera_ = input_in.camera;  // (whatever else the input is set aside for: a reveal, a swallowed tap)
        dt_avg_ += (std::min(dt, 0.2f) - dt_avg_) * 0.05f;  // the frames' pace (for the vistas)
        dt = std::min(dt, 0.1f);
        toasts(dt);
        // a part just fitted: the card set aside, the view swung round to the truck's front to see it on, then the
        // garage again (a tap brings it back sooner); the controls rest meanwhile
        bool swallow = false;  // (the tap that ends it ends it, and does nothing else)
        if (reveal_t_ > 0) {
            reveal_t_ -= dt;
            look_yaw_goal_ = reveal_yaw_, look_pitch_goal_ = reveal_pitch_, view_off_ = true;
            const bool asked = input_in.action || input_in.tap_x >= 0 || input_in.button >= 0 || input_in.choice != -1;
            if (reveal_t_ <= 0 || (reveal_t_ < 2.0f && asked)) {
                reveal_t_ = 0, look_yaw_goal_ = look_pitch_goal_ = 0, swallow = true;
                open_menu(MenuKind(reveal_menu_));
            }
        }
        static const Input RESTING{};
        const Input &input = reveal_t_ > 0 || swallow ? RESTING : input_in;
        // the player's buttons and menu, first
        if (!demo_) {
            if (input.choice != -1 && menu_.open) {
                choose(input.choice);
            }
            if (input.button >= 0) {
                button(input.button);
            }
            const bool tapped = input.tap_x >= 0;
            tilt_ = input.absolute, pad_ = input.pad;
            const float mx = float(input.tap_x - MINI_CX), my = float(input.tap_y - MINI_CY);
            if (vista_cam_ > 0.4f && !map_open_ && !menu_.open && (tapped || input.action)) {
                view_off_ = true, summit_view_ = 0;  // the view: a tap ends it (the HUD comes back)
            } else if (map_open_ && tapped && map_tap(input.tap_x, input.tap_y)) {
                // a place on the map: its name said, the map stays
            } else if (map_open_ && (input.action || tapped)) {
                // (a tap on the map's open ground: nothing. It closes by its own button, so a finger that pans it, or
                // misses a place by a little, never shuts it; a controller's or the module's action button still does)
                if (input.action && !tapped) {
                    map_open_ = false;
                }
            } else if (tapped && !menu_.open && mx * mx + my * my < float((MINI_R + 6) * (MINI_R + 6)) && (tilt_ || pad_ || fabsf(truck_.speed()) < 1.5f)) {
                open_map();  // a tap on the minimap: the whole map (with two thumbs only when stopped: the steering thumb rests there)
            } else if (tapped && !menu_.open && abs(input.tap_x - W / 2) < 24 && abs(input.tap_y - COMPASS_Y) < 13 && (look_yaw_goal_ != 0 || look_pitch_goal_ != 0)) {
                look_yaw_goal_ = look_pitch_goal_ = 0;  // a tap on the compass: the view back behind the truck
            } else if (input.action) {
                action();
            }
        }
        if (map_open_ && !menu_.open) {
            map_move(dt, input);
        }
        if (menu_.open || map_open_) {  // the world waits while a card or the map is up
            refresh_hud_line();
            return;
        }
        time_ += dt;
        // the clock: a minute an hour, nights as long as days
        tod_ = fmodf(tod_ + dt / DAY, 1.f);
        weather_step(dt);
        Input in = input;
        if (demo_ || bot_) {
            in = autopilot(dt);
        }
        if (demo_) {
            for (VehicleWheel &wh : truck_.wheel) {
                wh.hit = 0;  // (the title's pilot: nothing saved up for the first frame played)
            }
        }
        prof_step_.start();
        drive(dt, in);
        {
            // the engine's revs, for its voice: the driven wheels' speed through an automatic box (four gears, two in low
            // range), changing up later the harder it is pushed (the revs falling back as it does, a breath off the
            // throttle), down as the truck slows or for a kick; at a standstill the converter lets it rev against the load
            float spin = 0;
            for (const VehicleWheel &wh : truck_.wheel) {
                spin += wh.spin;
            }
            const float rate = fabsf((spin - spin_prev_) / (4 * std::max(dt, 1e-3f)) * truck_.spec.radius);
            spin_prev_ = spin;
            static const float HIGH_GEARS[4] = {0.3f, 0.5f, 0.74f, 1.f}, LOW_GEARS[2] = {0.55f, 1.f};  // (each gear's top, of the range's)
            const float *gears = low_ ? LOW_GEARS : HIGH_GEARS;
            const int ngears = low_ ? 2 : 4;
            const float top = std::max(4.f, truck_.spec.top_speed * (low_ ? 0.5f : 1)), push = fabsf(truck_.ctl.throttle);
            auto revs_in = [&](int g) {
                return 0.14f + 0.86f * rate / (top * gears[g]);
            };
            gear_ = truck_.speed() < -0.3f ? 0 : std::min(gear_, ngears - 1);  // (reversing: the one gear)
            shift_wait_ -= dt, shift_t_ = std::max(0.f, shift_t_ - dt);
            if (shift_wait_ <= 0 && gear_ < ngears - 1 && truck_.speed() > 0.3f && revs_in(gear_) > 0.55f + 0.33f * push) {
                ++gear_, shift_t_ = 0.2f, shift_wait_ = 0.7f;
            } else if (shift_wait_ <= 0 && gear_ > 0 && revs_in(gear_) < 0.27f + 0.12f * push) {
                --gear_, shift_wait_ = 0.5f;
            }
            const float want = std::max(std::min(1.02f, revs_in(gear_)), 0.14f + 0.35f * push);
            revs_ += (std::min(1.f, want) - revs_) * std::min(1.f, dt * (shift_t_ > 0 ? 12 : 6));
        }
        prof_step_.mark(0);
        // the world round the truck
        const V3 wind = wind_now();
        fx_.step(dt, wind, world_);
        splats_.step(dt, time_);
        ripples_.step(time_);
        prof_step_.mark(1);
        wear_.step(dt, truck_, world_, fx_, tracks_, splats_, time_, weather_.snow > 0.3f && region_ == SNOW);
        if (weather_.rain > 0.2f) {
            wear_.wet = std::max(wear_.wet, weather_.rain * 0.85f);
        }
        if (region_ != DESERT && region_ != SNOW) {
            wear_.wet = std::max(wear_.wet, world_.wet * 0.8f);  // (soaked ground: wet tyres, no dust)
        }
        for (int k = 0; k < 4; ++k) {
            const VehicleWheel &w = truck_.wheel[k];
            float level;
            if (w.water && fabsf(truck_.speed()) > 0.5f && fx_.rng.f() < dt * 2.5f && world_.water(w.cp.x, w.cp.z, &level)) {
                ripples_.add({w.cp.x, level + 0.02f, w.cp.z}, time_);
            }
        }
        prof_step_.mark(2);
        air_.step(dt, cam_.pos, mote_ == MOTE_RAIN ? 9.f : mote_ == MOTE_SNOW ? 1.1f : 0.5f, wind * (mote_ == MOTE_RAIN ? 0.4f : 1.f), time_, motes_);
        prof_step_.mark(3);
        if (!demo_) {
            progress(dt);
        }
        chase(dt, input);
        winch_aim_wait_ -= dt;
        if (winch_aim_wait_ <= 0) {  // where the winch would go now (shown while slow)
            winch_aim_wait_ = 0.12f;
            aim_ok_ = !demo_ && !truck_.winch_on && fabsf(truck_.speed()) < 2.5f && find_anchor(&aim_);
        }
        refresh_hud_line();
        prof_step_.mark(4);
    }

    void render(uint16_t *fb) override
    {
        prof_.start();
        const int64_t render_t0 = clock_us ? clock_us() : 0;
        View v;
        set_light(&v);
        v.far = far_;
        v.time = time_;
        v.dusk = dusk();
        v.wind = wind_now();
        v.weather = weather_;
        v.mote = mote_;
        v.motes = motes_;
        v.fx = &fx_;
        v.tracks = &tracks_;
        v.splats = &splats_;
        v.ripples = &ripples_;
        v.air = &air_;
        v.truck = &truck_;
        v.truck_model = &model_;
        fill_look();
        v.look = &look_;
        v.found = found_;
        v.restored = restored_;
        v.salvaged = salvaged_;
        v.tow = tow_, v.tow_p = tow_p_, v.tow_yaw = tow_yaw_, v.tow_strap = tow_ >= 0 && tow_free_;
        v.tow_hitch = truck_.at({0, 0.4f, -2.3f});
        v.beacon_on = pin_on_ || (job_.kind != J_NONE && !(job_.kind == J_RECOVER && flat_dist(stranded_, truck_.p) < 30));
        v.beacon_at = pin_on_ ? pin_ : job_spot();
        v.stranded_on = job_.kind == J_RECOVER || stranded_leave_ > 0, v.stranded = stranded_, v.stranded_yaw = stranded_yaw_;
        v.trail = ch_, v.trail_next = ch_next_, v.trails_done = ch_done_;
        v.meteors = meteors_;
        v.crates_found = crates_;
        v.summits_done = summits_;
        v.animals = animals_;
        v.streak = streak_, v.streak_from = streak_from_, v.streak_to = streak_to_;
        v.mask = mask_;
        v.timing = (++frame_ & 7) == 0;  // the scene timed by kind every eighth frame
        if (map_open_) {  // the map alone (the world waits under it)
            draw_map(fb);
            prof_.mark(0);
            prof_.mark(1);
            return;
        }
        scenery_.draw(fb, cam_, world_, v, &stats_);
        if (v.timing) {
            for (int k = 0; k < 11; ++k) {
                detail_[k] += stats_.us[k];
            }
            ++detail_frames_;
        }
        ++sky_frames_;
        if (truck_.winch_on) {  // the cable: pale when slack, red as it strains; a stake if it is on one
            const V3 hook = truck_.at(truck_.winch_mount);
            const float strain = clampf(truck_.tension / std::max(1.f, truck_.winch_force), 0, 1);
            const C3 col = mixc(C3{215, 212, 200}, C3{230, 60, 40}, strain);
            const uint16_t c = to565(mixc(col, c3(v.light.haze), v.light.fog(length(hook - cam_.pos))));
            cam_.edge_world(fb, hook, truck_.anchor, c);
            cam_.edge_world(fb, hook + V3{0, 0.02f, 0}, truck_.anchor + V3{0, 0.02f, 0}, c);
            if (length(truck_.anchor - stake_) < 0.1f) {
                const V3 g{stake_.x, stake_.y - 0.35f, stake_.z};
                for (float dx = -0.03f; dx <= 0.031f; dx += 0.03f) {
                    cam_.edge_world(fb, g + V3{dx, 0, 0}, stake_ + V3{dx, 0.1f, 0}, rgb(110, 80, 50));
                }
            }
        }
        if (hooked_ >= 0 && !map_open_) {  // a meteorite on the winch: a ring round it fills as it comes out
            P2 s;
            float d;
            if (cam_.screen(meteors_[hooked_].p + V3{0, 0.4f, 0}, &s, &d) && d > 1) {
                const float r = clampf(90 / d, 6, 14);
                const int lit = int(meteors_[hooked_].pull * 24);
                for (int k = 0; k < 24; ++k) {
                    const float a0 = -PI / 2 + float(k) * TAU / 24, a1 = a0 + TAU / 24 * 0.7f;
                    line(fb, s.x + r * cosf(a0), s.y + r * sinf(a0), s.x + r * cosf(a1), s.y + r * sinf(a1), k < lit ? rgb(215, 200, 255) : rgb(70, 60, 110));
                }
            }
        }
        if (aim_ok_ && !map_open_ && !pulling() && vista_cam_ < 0.4f) {  // where the winch would hook on: a ring round it
            P2 s;
            float d;
            if (cam_.screen(aim_, &s, &d) && d > 1) {
                const float r = clampf(60 / d, 4, 9), pulse = 0.5f + 0.5f * sinf(time_ * 6);
                const uint16_t c = mix565(rgb(255, 255, 255), rgb(255, 170, 70), int(pulse * 32));
                for (int k = 0; k < 16; ++k) {
                    const float a0 = float(k) * TAU / 16, a1 = float(k + 1) * TAU / 16;
                    if (k % 4 != 3) {  // a ring in four arcs
                        line(fb, s.x + r * cosf(a0), s.y + r * sinf(a0), s.x + r * cosf(a1), s.y + r * sinf(a1), c);
                    }
                }
            }
        }
        const float bare = smoothstep(0.4f, 0.9f, vista_cam_);  // the view: bars top and bottom, no HUD
        for (int k = 0; k < n_marks_ && bare > 0.5f; ++k) {  // what the view named: a pennant over each, far off
            P2 sp;
            float dist;
            const V3 at = marks_at_[k] + V3{0, world_.ground(marks_at_[k].x, marks_at_[k].z) - marks_at_[k].y + 6, 0};
            if (cam_.screen(at, &sp, &dist) && dist > 20 && sp.x > 4 && sp.x < W - 8 && sp.y > 28 && sp.y < H - 30) {
                const float bob = 1.5f * sinf(time_ * 2 + float(k));
                const uint16_t pole = rgb(240, 236, 220), flag = marks_kind_[k] == 1 ? rgb(70, 140, 255) : marks_kind_[k] == 2 ? rgb(255, 244, 214) : rgb(255, 176, 64);
                line(fb, sp.x, sp.y + 10, sp.x, sp.y - 6 + bob, pole);
                for (int r = 0; r < 4; ++r) {
                    line(fb, sp.x + 1, sp.y - 6 + bob + float(r), sp.x + 6 - float(r) * 1.5f, sp.y - 6 + bob + float(r), flag);
                }
            }
        }
        if (bare > 0) {
            const int bar = int(24 * bare + 0.5f);
            for (int y = 0; y < bar; ++y) {
                const int k = y < bar - 2 ? 32 : 20;  // (a soft edge)
                for (uint16_t *p = fb + y * W, *q = fb + (H - 1 - y) * W, *e = p + W; p < e; ++p, ++q) {
                    *p = mix565(*p, 0, k), *q = mix565(*q, 0, k);
                }
            }
        }
        for (int y = 0; y < 50 && bare < 0.5f && !demo_; ++y) {  // a darker band under the HUD's words (to the status line), fading out below
            const int k = y < 40 ? 14 : int(14 * (1 - float(y - 40) / 10));
            for (uint16_t *p = fb + y * W, *e = p + W; p < e; ++p) {
                *p = mix565(*p, 0, k);
            }
        }
        prof_.mark(0);
        if (map_open_) {
            draw_map(fb);
        } else if (bare < 0.5f && !demo_ && reveal_t_ <= 0) {  // (the title's demo: no minimap under the title's toggles; a part's reveal: the truck alone)
            draw_minimap(fb);
            draw_compass(fb);
            draw_spot(fb);
            draw_tilt(fb);
        }
        prof_.mark(1);
        if (clock_us) {  // the vistas as far as the frames allow, steadily
            // (the drawing's own time, and the frames' pace: a frame that misses the panel's beat halves it)
            render_avg_ += (float(clock_us() - render_t0) * 1e-3f - render_avg_) * 0.1f;
            far_wait_ = std::max(0, far_wait_ - 1);
            // The far land's reach. Its edge is where the far land hands over to the coarser outer ring, which shows
            // the same land differently (no small rises, woods or water), so a reach that wavers makes the land on
            // the horizon come and go. So it never goes off and never see-saws: outside a view it is the driving
            // reach, the same parked as moving (FAR_MIN; farther only where frames are quick even while driving,
            // grown slowly); in a view (a summit, an overlook, a tower's cab) it grows out towards FAR_VIEW while the
            // frames allow, and goes back to the driving reach quickly as the camera swings back. Too slow, it steps
            // back and stays under where it got slow until the view (or the place) changes: it settles, and does
            // not grow into the same slowness again.
            const bool view = vista_cam_ > 0.5f;
            if (view != far_in_view_ || flat_dist(cam_.pos, far_cap_at_) > 60) {
                far_in_view_ = view, far_cap_ = FAR_VIEW, far_cap_at_ = cam_.pos;
            }
            const bool slow = view ? render_avg_ > FAR_SLOW_MS + 7 : render_avg_ > FAR_SLOW_MS + 2 || dt_avg_ > 1.f / 27.f;
            const bool quick = view ? render_avg_ < FAR_SLOW_MS + 4 : render_avg_ < FAR_SLOW_MS - 3 && dt_avg_ < 1.f / 29.f;
            if (!view && far_ > far_drive_) {
                far_ = std::max(far_drive_, far_ - 4.f);  // (the view over: back to the driving reach as the camera swings back)
            } else {
                if (!view) {
                    far_drive_ = std::min(far_drive_, far_);  // (a view that settled nearer: on from there, no jump out)
                }
                // (back 12 m at most at a time, then a second for the frames' average to catch up: it lags, and
                // would otherwise take far more back than the slowness asked for)
                float &reach = view ? far_ : far_drive_;
                if (slow && reach > FAR_MIN && far_back_ > 0) {
                    reach = std::max(FAR_MIN, reach - 0.6f);
                    far_back_ -= 0.6f;
                    far_cap_ = std::min(far_cap_, reach), far_wait_ = 30;
                } else if (far_wait_ == 0) {
                    far_back_ = 12;
                    if (quick) {
                        reach = std::min(std::min(view ? FAR_VIEW : FAR_MAX, far_cap_), std::max(reach, FAR_MIN) + (view ? 0.6f : 0.25f));
                    }
                }
                far_ = reach;
            }
            if (far_ != far_seen_) {  // (how often it turns between growing and stepping back: the log's check that it holds steady)
                const int dir = far_ > far_seen_ ? 1 : -1;
                far_turns_ += far_dir_ != 0 && dir != far_dir_;
                far_dir_ = dir, far_seen_ = far_;
            }
            fog_far_ += (far_ - fog_far_) * 0.04f;  // (the haze follows it smoothly: no frame-to-frame shimmer in the land's colours)
            // and the spray, dust and grit thin out (to 60%) while frames run long even without it
            const float keep = render_avg_ > FAR_SLOW_MS + 5 ? 0.6f : render_avg_ < FAR_SLOW_MS + 1 ? 1.f : fx_.density;
            fx_.density += (keep - fx_.density) * 0.03f;
        }
    }

    void hud(Hud *out) const override
    {
        out->score = marks_;
        out->lifetime = lifetime_;
        out->meter = clampf(fuel_ / tank(), 0, 1);
        out->meter_color = fuel_ / tank() < 0.2f ? 0xFF6A3A : 0xFFC04A;
        out->meter_name = "Fuel";
        out->meter2 = condition_;
        out->meter2_color = condition_ < 0.3f ? 0xFF5040 : condition_ < 0.6f ? 0xF0C040 : 0x7ED060;
        out->meter2_name = "Truck";
        out->stage = world_.open_regions;
        out->scan = scan_ && menu_.open;
        snprintf(out->line, sizeof(out->line), "%s", map_open_ ? "" : line_);
        const bool airing = air_down_ ? tyre_air_ < 0.98f : tyre_air_ > 0.02f;
        const char *labels[HUD_BUTTONS] = {"Low", lock_ && truck_.bind > 0.35f ? "Bind!" : "Lock", airing ? (air_down_ ? "Air out" : "Pumping") : "Air",
                                           !truck_.winch_on ? "Winch" : pulling() ? "Pull" : truck_.reeling ? "Reel" : "Hold"
                                          };
        static const char *const MAP_LABELS[HUD_BUTTONS] = {"Zoom in", "Zoom out", "Truck", "Close"};  // (over the map: its own)
        const bool on[HUD_BUTTONS] = {low_, lock_, air_down_, truck_.winch_on};
        out->map = map_open_;
        static const uint8_t ICONS[HUD_BUTTONS] = {ICON_COG, ICON_LOCK, ICON_TYRE, ICON_HOOK}, MAP_ICONS[HUD_BUTTONS] = {ICON_ZOOM_IN, ICON_ZOOM_OUT, ICON_TRUCK, ICON_CLOSE};
        for (int i = 0; i < HUD_BUTTONS; ++i) {
            snprintf(out->button[i].label, sizeof(out->button[i].label), "%s", map_open_ ? MAP_LABELS[i] : labels[i]);
            out->button[i].on = !map_open_ && on[i];
            out->button[i].icon = map_open_ ? MAP_ICONS[i] : ICONS[i];
        }
        snprintf(out->toast, sizeof(out->toast), "%s", toast_);
        out->night = demo_ ? 0 : dusk();
        out->map_marks = 0;
        if (map_open_) {
            map_marks(out);
        }
        out->quiet = reveal_t_ > 0;
        out->cargo = job_.kind == J_DELIVER ? job_.value : -1;
        const bool waits = map_open_ || menu_.open;  // (the air only changes with the world going: no sound while it waits)
        out->hiss = !waits && air_down_ && tyre_air_ < 0.98f ? 0.55f : 0;
        out->pump = !waits && !air_down_ && tyre_air_ > 0.02f ? 0.6f : 0;
        out->toast_seq = toast_seq_;
        out->engine = demo_ || fuel_ <= 0 || condition_ <= 0 ? -1.f : map_open_ ? std::min(revs_, 0.12f) : revs_;  // (the map up: idling)
        out->engine_load = map_open_ ? 0.f : fabsf(truck_.ctl.throttle) * (shift_t_ > 0 ? 0.3f : 1.f);  // (a gear change eases it off)
        // (as ENGINES reads: the Ridgeback and the Burro a four, from the 4.0 a V6; the Bison a V8, the Jackal a turbo
        // four, the Ox a diesel six; the garage's engine tier on top, << 3)
        static const uint8_t VOICE[NTRUCKS] = {1, 1, 2, 3, 4};
        const int voice = vehicle_ <= 1 && tiers_[P_ENGINE] >= 2 ? 5 : VOICE[std::clamp(vehicle_, 0, NTRUCKS - 1)];
        out->engine_kind = uint8_t(voice | (tiers_[P_ENGINE] & 3) << 3);
        const float lean = std::max(fabsf(atan2f(truck_.bx.y, truck_.by.y)), fabsf(atan2f(truck_.bz.y, truck_.by.y))) * (180 / PI);
        out->tip = demo_ || map_open_ ? 0.f : truck_.by.y < 0.25f ? 1.f : clampf((lean - 24) / 14, 0, 1);
        out->reversing = !demo_ && truck_.ctl.throttle < -0.05f;
        out->jolt = demo_ || map_open_ ? 0.f : jolt_;
        out->engine_whine = truck_.winch_on && truck_.reeling ? clampf(0.35f + 0.65f * truck_.tension / std::max(1.f, truck_.winch_force), 0, 1) : 0.f;
        float slip = 0;
        for (const VehicleWheel &wh : truck_.wheel) {  // tyres spinning under power: grit in the hum
            slip += wh.contact && truck_.ctl.throttle != 0 ? clampf(wh.slip - 1, 0, 1) : 0;
        }
        out->engine_slip = map_open_ ? 0.f : slip / 4;
        // the sound bed: wind (stronger on the heights, in dust and snow), rain, birds by day in the woods, crickets at night
        // (the map up: the world waits, still heard; nothing rolls)
        out->crunch = out->wade = out->reel = out->strain = 0;
        out->ground = 0;
        if (!demo_) {
            const int reg = region_at(truck_.p.z);
            const float night = dusk(), height = clampf((truck_.p.y - 6) / 30, 0, 1);
            out->ambient_wind = clampf(0.36f + 0.35f * height + 0.6f * weather_.dust + 0.15f * weather_.snow + 0.3f * weather_.rain + 0.55f * weather_.storm * (0.6f + 0.6f * gust_), 0, 1);
            out->ambient_rain = weather_.rain;
            out->ambient_birds = (reg == PINE || reg == AUTUMN) && night < 0.3f && weather_.rain < 0.3f ? 0.7f : 0.f;
            out->ambient_crickets = night > 0.6f && reg != SNOW && weather_.rain < 0.3f ? 0.6f : 0.f;
            // round the truck: the tyres on what they roll on (the most wheels' ground), water, the winch
            int kinds[8] = {}, best = 0, on = 0;
            for (const VehicleWheel &wh : truck_.wheel) {
                if (wh.contact && !wh.water) {
                    static const uint8_t GROUND[7] = {1, 2, 3, 4, 5, 6, 7};  // SurfaceKind: hard, dust, mud, sand, powder, ice, turf
                    const int k = GROUND[std::min<int>(world_.surface_look(wh.surface).kind, 6)];
                    best = ++kinds[k] > kinds[best] ? k : best;
                    ++on;
                }
            }
            if (!map_open_) {
                const float roll = clampf(fabsf(truck_.speed()) / 9, 0, 1), spin = out->engine_slip;
                out->crunch = clampf((roll * 0.85f + spin * 0.6f) * float(on) / 4, 0, 1);
                out->ground = uint8_t(on ? best : 0);
                float level;
                const float depth = world_.water(truck_.p.x, truck_.p.z, &level) ? level - world_.ground(truck_.p.x, truck_.p.z) : 0;
                out->wade = depth > 0.05f ? clampf(depth / 0.8f, 0.2f, 1) * clampf(fabsf(truck_.speed()) / 3, 0.25f, 1) : 0;
                out->reel = truck_.winch_on && truck_.reeling ? clampf(1 - 0.6f * truck_.tension / std::max(1.f, truck_.winch_force), 0.2f, 1) : 0;
                out->strain = truck_.winch_on ? clampf(truck_.tension / std::max(1.f, truck_.winch_force), 0, 1) : 0;
            }
            const int base = nearest_base(truck_.p);
            out->music = uint8_t(vista_cam_ > 0.5f || moment_t_ > 0 ? 4 : swell_t_ > 0 ? 5 : night > 0.6f ? 3 : base >= 0 && flat_dist(world_.site(base).p, truck_.p) < 30 ? 2 : 1);
            out->key = uint8_t(reg);
        }
        out->cinematic = map_open_ || menu_.open ? 0.f : smoothstep(0.4f, 0.9f, vista_cam_);
        snprintf(out->title, sizeof(out->title), "%s", view_title_);
        snprintf(out->subtitle, sizeof(out->subtitle), "%s", view_sub_);
    }

    const Menu *menu() const override
    {
        return &menu_;
    }

    bool debug(int op, int arg) override
    {
        if (op == 2) {  // what the view waits on, as a message
            show_toast("");
            snprintf(toast_, sizeof(toast_), "v%.2f r%.1f s%.2f y%.2f h%.0f in %.2f %.2f %d off%d w%d st%.1f", double(vista_cam_), double(rest_t_), double(truck_.speed()),
                     double(truck_.by.y), double(high_), double(last_x_), double(last_y_), int(last_look_), int(view_off_), int(truck_.winch_on), double(stuck_t_));
            return true;
        }
        if (op == 3) {  // the time of day, in hundredths (25 sunrise, 50 noon, 75 sunset, 0 midnight)
            tod_ = float(std::clamp(arg, 0, 99)) / 100;
            return true;
        }
        if (op == 4) {  // a finished job's card, as one would come up (arg: 1 a delivery, 2 a scouting, 4 a recovery), nothing paid
            done_ = Job{};
            done_.kind = uint8_t(arg == 2 || arg == 4 ? arg : 1), done_.to = uint8_t(camp_), done_.crates = 2, done_.value = 0.93f, done_.pay = 383;
            done_pay_ = 356, done_rep_ = 14;
            menu_ = Menu{}, map_open_ = false;
            open_menu(M_DONE);
            return true;
        }
        if (op == 6) {  // the paint shop's scan, as its card asks for it (paid for only if a colour comes back)
            menu_ = Menu{}, map_open_ = false;
            open_menu(M_PAINT3);
            scan_ = camera_;
            return true;
        }
        if (op == 7 && arg > M_NONE && arg <= M_PAINT3) {  // a card by its kind (MenuKind), to look at
            menu_ = Menu{}, map_open_ = false;
            open_menu(MenuKind(arg));
            return true;
        }
        if (op == 5) {  // a storm now (arg: how long it rages, in tens of seconds; 0 as it would)
            storm_wait_ = 0, storm_t_ = -1;
            storm_step(0);
            if (arg > 0) {
                storm_len_ = 120 + 10 * float(std::min(arg, 60));
            }
            return true;
        }
        if (op != 1 || world_.landform_count() == 0) {
            return false;
        }
        int open[16], n = 0;  // (the summits in the regions open: one beyond a closed pass can't be reached)
        for (int i = 0; i < world_.landform_count() && n < 16; ++i) {
            if (world_.landform(i).region < world_.open_regions) {
                open[n++] = i;
            }
        }
        if (n == 0) {
            return false;
        }
        const V3 top = world_.summit(open[arg % n]);  // 4 m short of the top, stopped
        const float yaw = float(arg) * 1.3f;
        const V3 p = top - V3{sinf(yaw), 0, cosf(yaw)} * 4;
        menu_ = Menu{}, map_open_ = false, truck_.winch_on = false;
        stuck_t_ = summit_view_ = 0, view_off_ = false;
        truck_.ctl = VehicleControls{};
        truck_.place({p.x, world_.ground(p.x, p.z) + 1.2f, p.z}, yaw);
        truck_.v = truck_.w = V3{0, 0, 0};
        eye_set_ = false, vista_cam_ = 0, rest_t_ = 0;
        return true;
    }

    uint32_t wants() const override
    {
        return WANT_PEDALS | WANT_DRAG_LOOK | WANT_TWO_THUMBS | WANT_NO_SHAKE;
    }

    const char *ending() const override
    {
        return "Parked for the night";
    }

    void profile(char *out, int capacity) override
    {
        prof_.report(out, capacity);
        int n = int(strlen(out));
        snprintf(out + n, size_t(std::max(0, capacity - n)), "; step: ");
        n = int(strlen(out));
        prof_step_.report(out + n, capacity - n);
        n = int(strlen(out));
        snprintf(out + n, size_t(std::max(0, capacity - n)), "; %d+%d cells, %d items; far %.0f m, %d turns", stats_.cells, stats_.big, stats_.items, double(far_), far_turns_);
        far_turns_ = 0;
        if (prof_detail) {
            static const char *const K[11] = {"cell", "big", "rock", "tree", "site", "gate", "beam", "fx", "mote", "truck", "sky"};
            for (int k = 0; k < 11; ++k) {
                const int m = int(strlen(out));
                snprintf(out + m, size_t(std::max(0, capacity - m)), " %s %.2f", K[k], double(detail_[k]) / 1000.0 / std::max(1, detail_frames_));
                detail_[k] = 0;
            }
            detail_frames_ = 0;
            const int64_t *sk = scenery_.sky_us(), f = std::max<int64_t>(1, sky_frames_);
            const int m = int(strlen(out));
            snprintf(out + m, size_t(std::max(0, capacity - m)), " | sky grad %.1f clouds %.1f | truck shadow %.1f struts %.1f parts %.1f order %.1f paint %.1f line %.1f",
                     double(sk[0]) / 1000.0 / double(f), double(sk[1]) / 1000.0 / double(f), double(model_.us[0]) / 1000.0 / double(f),
                     double(model_.us[1]) / 1000.0 / double(f), double(model_.us[2]) / 1000.0 / double(f), double(model_us[0]) / 1000.0 / double(f),
                     double(model_us[1]) / 1000.0 / double(f), double(model_us[2]) / 1000.0 / double(f));
            scenery_.clear_sky_us();
            model_.us[0] = model_.us[1] = model_.us[2] = 0;
            model_us[0] = model_us[1] = model_us[2] = 0;
            sky_frames_ = 0;
        }
    }

private:
    World world_;
    Scenery scenery_;
    TruckModel model_;
    Vehicle truck_;
    VehicleFx wear_;
    TruckLook look_;
    Fx fx_;
    Tracks tracks_;
    Splats splats_;
    Ripples ripples_;
    Motes air_;
    Camera cam_;
    V3 eye_{0, 0, 0};
    bool eye_set_ = false;
    uint16_t mask_[W * H];
    Profile prof_{{"scene", "overlay"}};
    Profile prof_step_{{"phys", "fx", "wear", "air", "misc"}};
    DrawStats stats_;
    int64_t detail_[11] = {};
    int detail_frames_ = 0, sky_frames_ = 0;
    uint32_t frame_ = 0;
    static constexpr bool prof_detail = true;
    // progress
    int marks_ = 0, lifetime_ = 0, rep_ = 0, livery_ = 0, owned_ = 1, cans_ = 1, camp_ = 0, jobs_done_ = 0;
    int lands_ = 0;  // new lands crossed to with this garage: each rougher than the last (up to the fourth)
    uint8_t tiers_[NPARTS] = {};           // the parts on the truck driven
    uint8_t stash_[NTRUCKS][NPARTS] = {};  // each truck's own (tiers_ is copied back when it is parked)
    uint64_t found_ = 0;
    uint8_t explored_[EXPLORED_BYTES] = {};
    float distance_ = 0;
    int tows_ = 0;  // tows called (an achievement's: never once)
    uint8_t paint_[NTRUCKS] = {0, 3, 5, 1, 6};  // each truck's paint (livery_ is the one driven)
    uint32_t custom_[NTRUCKS] = {};             // and its own colour, from the camera (0xFFRRGGBB; 0: none taken)
    bool camera_ = false, scan_ = false;         // the app has a camera; the paint shop waits for a colour from it
    // achievements, and what some of them count (kept across expeditions)
    uint32_t feats_ = 0, feats_due_ = 0;
    float night_m_ = 0, feat_wait_ = 0;
    int hooks_ = 0, flips_ = 0, feat_page_ = 0;
    Job job_, offers_[3];
    // the run
    float time_ = 0, tod_ = 0.3f, fuel_ = 40, condition_ = 1;
    bool low_ = false, lock_ = false, aired_ = false, map_open_ = false;
    bool air_down_ = false;   // the tyres being let down (true) or pumped up: aired_ follows when tyre_air_ crosses half way
    float tyre_air_ = 0;      // 0 pumped up .. 1 aired down (down in ~3 s, up in ~7 s with the compressor; slower on the move)
    float bind_t_ = 0, heat_t_ = 0, wear_tip_t_ = 0;  // locked axles fighting a turn, tyres aired down at speed: how long; a tip's clock
    bool bind_tip_ = false, heat_tip_ = false;
    float map_zoom_ = 2, map_cx_ = 0, map_cz_ = 0, map_drag_x_ = 0, map_drag_z_ = 0;  // the map's view; where a drag began
    bool map_dragging_ = false, map_neutral_ = false;
    float map_x0_ = 0, map_y0_ = 0;  // the tilt as the map opened
    int map_hints_ = 0;
    uint16_t relief_[EXX * EXZ] = {};  // the map's cells, shaded when it opens
    int region_ = 0, last_region_ = 0;
    float knock_wait_ = 0, flipped_for_ = 0, explore_wait_ = 0, low_fuel_warned_ = 0, gate_wait_ = 0, deep_wait_ = 0, save_wait_ = 0;
    int fuel_stage_ = 0;  // the fuel warnings given (1 low, 2 very low, 3 empty)
    bool rolled_ = false, in_hit_ = false, in_thud_ = false;
    uint16_t summits_ = 0;  // the summits reached (by landform)
    bool pin_on_ = false;   // a place pinned on the map: the compass and the beam point at it till it is reached
    int hint_ = 0;           // the first session's tips given so far
    int truck_peek_ = -1;     // the truck whose row was tapped once (told of; a second tap buys or drives it)
    int confirm_menu_ = -1, confirm_row_ = -1;  // a dear purchase waiting for its second tap, and when the first was
    float confirm_at_ = -100, wall_ = 0;  // (wall_: seconds since start, menus and maps included)
    V3 pin_{0, 0, 0};
    Animal animals_[MAX_ANIMALS];
    uint8_t species_ = 0, photos_ = 0;  // the kinds of animal seen in this land, and photographed (by Species)
    float animal_wait_ = 2;
    int boards_ = 2, kits_ = 1;           // traction boards (back in the truck at a base) and repair kits (bought at camps)
    float boards_t_ = 0, stuck_t_ = 0;    // the boards under the wheels (s left); how long it has been stuck
    float off_pedal_t_ = 0;               // how long since the pedal was last down
    float strike_wait_[4] = {};  // until each wheel can strike again
    int drive_dir_ = 1;          // which way the pedal last drove it (1 forward, -1 back)
    int rattle_tip_ = 0;         // how often the rocks' warning was given (a few times, then the jolt alone)
    float rattle_wait_ = 0, rattle_t_[4] = {};  // until the warning, and each wheel's rattle, may come again
    bool locker_hint_ = false;   // the garage's lockers pointed out, once there are Marks for them
    uint8_t break_told_ = 0;     // the breaks said (a bit by region and kind, this session): what one is the first time one is ahead
    float break_wait_ = 0;
    bool pennant_hint_ = false;  // what a red pennant means, said the first time one is in sight (none climbed to yet)
    float pennant_wait_ = 0;     // until the next look for one
    float pennant_seen_t_ = 0;   // how long one has stayed in sight (a second: then said)
    Job done_{};                 // the job just finished (its card: what was done, what it paid)
    int done_pay_ = 0, done_rep_ = 0;
    bool done_card_ = false;     // its card waits for any other card to go
    float reveal_t_ = 0;         // a part just fitted: the view on the truck for a moment, then the garage (reveal_menu_)
    int reveal_menu_ = 0;
    float reveal_yaw_ = 2.5f, reveal_pitch_ = -0.15f;  // where the view looks from: at that part, from a side clear of walls
    int spot_ = -1;              // an animal just told of: a viewfinder's corners round it
    float spot_t_ = 0;
    int hit_tip_ = 0;                     // "hit hard" said (twice a session at most)
    float power_base_ = 0;                // the engine's power as fitted (damage takes some of it)
    static constexpr int LOCKER_PRICE = 300;  // (the garage's first lockers: PARTS)
    static constexpr float STRIKE = 4.4f, STRIKE_K = 0.7f; // a wheel's travel closing faster than this (m/s): a strike
    float air_t_ = 0;  // how long all four wheels have been off the ground
    Weather weather_, weather_goal_;
    float weather_wait_ = 60;
    // a storm, every one to three days, as the land it is over makes it (a thunderstorm in the pines, a gale in the
    // autumn woods, a sandstorm on the mesas, a blizzard in the snow): building for a minute, raging for two to four,
    // clearing for one. Driven through while it rages, it pays.
    float storm_wait_ = DAY, storm_t_ = -1, storm_len_ = 0, storm_run_ = 0, flash_wait_ = 0, thunder_in_ = -1;
    float gust_ = 0, gust_to_ = 0, gust_wait_ = 0;  // the wind's gusts (0..1), eased
    uint8_t ground_told_ = 0;                       // the ground's changes said (bits: soaked, drifted, snowed in)
    float sheet_due_ = 0;                           // a sandstorm's or a blizzard's next sheet of sand or snow
    MoteKind mote_ = MOTE_LEAF;
    int motes_ = 0;
    char line_[64] = "";
    char toast_[96] = "", queued_[4][96] = {};
    uint32_t toast_seq_ = 0;
    int n_queued_ = 0;
    float toast_left_ = 0;
    Menu menu_;
    MenuKind menu_kind_ = M_NONE;
    int travel_[MENU_ROWS] = {}, n_travel_ = 0, found_site_ = 0, found_pay_ = 0, log_region_ = 0;
    // challenge trails: found, done, the one under way and its next flag
    uint16_t ch_found_ = 0, ch_done_ = 0, crates_ = 0;
    int ch_ = -1, ch_next_ = 0;
    bool ch_clean_ = true;  // no righting, no going back to a flag, no tow on this run
    int sign_hint_ = -1;    // the trail sign last told about
    int jacks_ = 2;         // rights after a roll left on this trip (the camps refill them)
    bool pedals_used_ = false;  // the module's pedals drive: the tilt no longer does
    bool tilt_ = true;          // steering by tilt (a tap anywhere acts), else two thumbs (only the top band acts)
    bool pad_ = false;          // a game controller (its R1 acts)
    const char *act(bool cap) const  // what to do to act, for the prompts
    {
        return pad_ ? (cap ? "Press R1" : "press R1") : tilt_ ? (cap ? "Tap" : "tap") : (cap ? "Tap up top" : "tap up top");
    }
    // the vistas: the far land's reach (m), grown while the frames have time to spare (with a clock), and
    // the frame time it follows (a running average, ms)
    static constexpr float FAR_MAX = 112, FAR_VIEW = 224, FAR_MIN = 64, FAR_SLOW_MS = 26;
    float far_ = clock_us ? FAR_MIN : FAR_MAX, render_avg_ = 0, dt_avg_ = 1.f / 30;
    float fog_far_ = 0;  // the far reach as the haze follows it (smoothed)
    float far_drive_ = FAR_MIN;  // the reach outside a view (what the frames sustain while driving)
    float far_cap_ = FAR_VIEW;   // where it got too slow (no growing past it again until the view or the place changes)
    V3 far_cap_at_{0, 0, 0};     // (where that was)
    float far_back_ = 12;        // how much more it may step back before it waits for the frames to show the change
    bool far_in_view_ = false;
    float far_seen_ = 0;  // (the log's count of its turns since the last report)
    int far_dir_ = 0, far_turns_ = 0;
    float vista_cam_ = 0, rest_t_ = 0, high_ = 0, drop_ = 0, high_wait_ = 0, summit_view_ = 0;  // the view camera: how far in, how long still, how high above the land round it
    float view_yaw_ = 0, view_pan_ = 0;  // the way the land falls away most (as the view began), and its slow pan
    float view_rim_ = 0;                 // how far out toward the edge the camera floats (a mesa's broad top: out to its rim)
    float view_tower_ = 0;               // 1: the view is from a fire lookout's cab
    float crest_ = 0, crest_t_ = 0, crest_wait_ = 0;  // a crest's camera (0..1), how long it lasts, until another may come
    uint8_t seen_ago_[2] = {};  // how much of the land ahead was in sight a second and half a second ago (0..15)
    int last_top_ = -1;         // the summit whose top's moment came last (again only once 80 m off it)
    V3 seen_at_{1e9f, 0, 1e9f};  // where the truck was at the last look ahead
    float insight_wait_ = 0;             // until the view says what is in sight
    V3 marks_at_[4];                     // what it named, marked in the frame while the view lasts
    uint8_t marks_kind_[4] = {};         // (0 a place to find, 1 a summit, 2 a camp: the pennant's colour)
    int n_marks_ = 0;
    float last_x_ = 0, last_y_ = 0;      // the last input (for debug's report)
    bool last_look_ = false;
    bool view_off_ = false;  // a tap ended the view: none again until it moves
    float moment_t_ = 0;     // a moment's music still to play (a cabin reopened)
    float swell_t_ = 0;  // a lesser opening's swell of the music (music 5)
    float spin_tip_t_ = 0;   // until a stuck tip may come again (one clock for all of them)
    int spin_tips_ = 0;      // the open-axle advice given (three at most a session)
    int coach_tips_ = 0;     // "try low range, let the air down" given (three at most a session)
    uint32_t steps_ = 0, toast_frame_ = 0;  // steps taken; the step the last message was shown in
    float toast_full_ = 0;                  // how long the message showing was given (a card replays it only if barely read)
    uint8_t hints_[NSPECIES] = {};  // "an animal ahead" said, by kind (this session)
    float hint_wait_ = 0;           // until the next may be said
    char view_title_[32] = "", view_sub_[48] = "";  // what the view is of (a summit's name, an overlook's)
    int far_wait_ = 0;
    float ch_lost_wait_ = 0;
    int anchors_ = 2, vehicle_ = 0, vehicles_ = 1, meteors_got_ = 0, opened_ = 1, owed_ = 0;
    // meteorites: falling at night, glowing where they land, winched out for Marks
    Meteorite meteors_[MAX_METEORS] = {};
    float meteor_wait_ = 20, streak_ = -1;
    V3 streak_from_{0, 1, 0}, streak_to_{0, 1, 0};
    int hooked_ = -1;  // the meteorite on the winch
    float revs_ = 0.14f, spin_prev_ = 0, base_mass_ = 1650;
    V3 accel_mean_{0, 0, 0};  // the body's acceleration, its running mean (a jolt is off it), and the jolt, 0..1
    float jolt_ = 0;
    static constexpr float JOLT_FROM = 1.2f, JOLT_SPAN = 10;  // m/s/s off the mean: from nothing to a full shake
    int gear_ = 0;                            // the automatic box's gear (for the engine's voice)
    float shift_t_ = 0, shift_wait_ = 0;      // a change under way, and the pause before the next
    bool was_wading_ = false;  // the engine's revs (0..1) and the wheels' turn last step
    uint64_t restored_ = 0;              // the cabins put back in use (by site)
    uint64_t salvaged_ = 0;              // the wrecks hauled to a camp (by site): gone from where they lay
    int tow_ = -1;                       // a wreck on the winch (being dragged free) or on the strap (being towed): its site
    bool tow_free_ = false;              // dragged free: now on the strap behind the truck
    float tow_pull_ = 0, tow_yaw_ = 0, tow_leave_at_ = -100;  // how far out of the ground it is; its heading; a tap to leave it
    V3 tow_p_{0, 0, 0}, tow_from_{0, 0, 0};  // where it is now; where it lay
    bool salvage_hint_ = false;
    float tow_cam_ = 0;                  // the camera stood back and up for a tow (0..1)
    float cargo_lost_ = 0, cargo_wait_ = 0;  // the load's worth lost since last told; until it may be told again
    char done_prize_[48] = "";           // a salvage's find (a paint, a part), for its card
    char done_news_[40] = "", done_news_sub_[48] = "";  // what a job opened (a pass, a cabin, supplies in), for its card
    uint8_t done_news_icon_ = 0;
    V3 stranded_{0, 0, 0};               // a recovery job's truck in the mud, and how it lies
    float stranded_yaw_ = 0, stranded_pull_ = 0;
    bool stranded_hooked_ = false, stranded_seen_ = false;
    V3 stranded_start_{0, 0, 0};
    float stranded_firm_ = 0, stranded_warn_ = 0, stranded_leave_ = 0;  // on firm ground for, a "won't budge" wait, driving off
    uint8_t supplies_[MAX_SITES] = {};  // the loads each cabin has had
    // the controls: the module's pedal (eased), the camera turned by a drag, the winch's aim
    float crawl_ = 0, pedal_ = 0, look_yaw_ = 0, look_pitch_ = 0, look_yaw_goal_ = 0, look_pitch_goal_ = 0, look_hold_ = 0;
    float look_base_yaw_ = 0, look_base_pitch_ = 0;  // the view when the drag began
    bool looking_ = false;
    float winch_aim_wait_ = 0;
    bool aim_ok_ = false;
    V3 aim_{0, 0, 0}, stake_{0, -1000, 0};
    // the pilot
    int pilot_i_ = -1, pilot_dir_ = 1;
    float pilot_stuck_ = 0, pilot_back_ = 0, pilot_watch_ = 0;
    V3 pilot_from_{0, 0, 0};  // where it was when the watch began (no headway: on along the trail)
    int16_t line_of_[MAX_TRAIL] = {};
    Rng rng_{5};

    // ---- set-up ------------------------------------------------------------------------------------
    // A new expedition: the first land (or another, by its seed and roughness), everything from the start.
    void new_expedition(uint32_t land = FIRST_LAND, float rough = 0)
    {
        lands_ = 0;
        if (world_.build(land, rough)) {  // (the land there already: its scenery stands too)
            scenery_.build(world_);
        }
        index_lines();
        marks_ = 150, lifetime_ = 0, rep_ = 0, livery_ = 0, owned_ = 1, cans_ = 1, jobs_done_ = 0;
        memcpy(paint_, FACTORY_PAINT, NTRUCKS);
        memset(custom_, 0, sizeof(custom_));
        scan_ = false;
        memset(tiers_, 0, sizeof(tiers_));
        memset(stash_, 0, sizeof(stash_));
        // the truck as it comes: an electric winch, a snorkel, a light bar and a rack (the rest is the garage's)
        static const int KIT[4] = {P_WINCH, P_SNORKEL, P_LIGHTS, P_RACK};
        for (int p : KIT) {
            tiers_[p] = 1;
            for (int t = 0; t < NTRUCKS; ++t) {
                stash_[t][p] = 1;
            }
        }
        found_ = 0;
        memset(explored_, 0, sizeof(explored_));
        distance_ = 0, tows_ = 0;
        salvaged_ = 0, tow_ = -1, tow_free_ = false;
        job_ = Job{};
        pin_on_ = false;
        ch_found_ = ch_done_ = crates_ = summits_ = species_ = photos_ = 0, ch_ = -1, ch_next_ = 0, anchors_ = 2, vehicle_ = 0, vehicles_ = 1, meteors_got_ = 0, opened_ = 1, owed_ = 0;
        restored_ = 0;
        memset(supplies_, 0, sizeof(supplies_));
        jacks_ = 2, pedals_used_ = false, sign_hint_ = -1, boards_ = 2, kits_ = 1, boards_t_ = stuck_t_ = 0;
        for (Meteorite &m : meteors_) {
            m.on = false;
        }
        hooked_ = -1;
        time_ = 0, tod_ = 0.3f, condition_ = 1;
        low_ = lock_ = aired_ = map_open_ = air_down_ = false;
        tyre_air_ = 0;
        weather_ = weather_goal_ = Weather{};
        weather_wait_ = 90;
        world_.wet = world_.drift = world_.fresh = 0, ground_told_ = 0;
        {
            // (the first a little sooner: within half a day to a day, at a time of its own each time the game starts)
            const float k = clock_us ? float(uint32_t(clock_us()) % 997) / 997.f : rng_.f();
            storm_t_ = -1, storm_wait_ = (0.5f + 0.7f * k) * DAY;
        }
        menu_ = Menu{};
        menu_kind_ = M_NONE;
        toast_[0] = 0;
        apply_parts();
        fuel_ = tank();
        world_.open_regions = 1;
        camp_ = world_.nearest_camp({0, 0, 30}, 0);
        spawn_at_camp(camp_);
        score_ = marks_;
        refresh_hud_line();
    }

    // A new land with the same garage: the trucks, parts, paint, Marks and slate go along; places, the map,
    // trails, crates, cabins and reputation (so the passes) start over.
    void new_land()
    {
        lands_ = std::min(lands_ + 1, 200);
        // (the count mixed in too: two new lands in a row with no job or distance between would cancel back to the first)
        const uint32_t land = world_.seed() ^ (uint32_t(jobs_done_ + 7) * 2654435761u) ^ uint32_t(distance_) ^ (uint32_t(lands_) * 0x9E3779B9u);
        if (world_.build(land, land_rough())) {
            scenery_.build(world_);
        }
        index_lines();
        found_ = 0;
        memset(explored_, 0, sizeof(explored_));
        job_ = Job{};
        pin_on_ = false;
        salvaged_ = 0, tow_ = -1, tow_free_ = false;
        ch_found_ = ch_done_ = crates_ = summits_ = species_ = photos_ = 0, ch_ = -1, ch_next_ = 0, opened_ = 1, rep_ = 0;
        restored_ = 0;
        memset(supplies_, 0, sizeof(supplies_));
        for (Meteorite &m : meteors_) {
            m.on = false;
        }
        hooked_ = -1, jacks_ = 2;
        world_.open_regions = 1;
        camp_ = world_.nearest_camp({0, 0, 30}, 0);
        fuel_ = tank(), condition_ = 1;
        spawn_at_camp(camp_);
        if (lands_ <= 3) {
            toast(lands_ == 1 ? "A new land, rougher going: %s awaits" : "A rougher land yet: %s awaits", region_name(0));
        } else {
            toast("A new land: %s awaits", region_name(0));
        }
        events_ |= EV_SAVE | EV_LEVEL;
        refresh_hud_line();
    }

    // How rough this land is: the first 0, then rougher by the land crossed to, the fourth on as rough as it gets.
    float land_rough() const
    {
        return std::min(1.f, float(lands_) * 0.34f);
    }

    void index_lines()
    {
        int line = 0;
        for (int i = 0; i < world_.trail_count(); ++i) {
            line_of_[i] = int16_t(line);
            if (world_.trail_next(i) < 0) {
                ++line;
            }
        }
    }

    void apply_parts()
    {
        VehicleSpec &s = truck_.spec;
        static const float POWER[4] = {26000, 30000, 35000, 41000}, DRIVE[4] = {2300, 2500, 2750, 3000}, TOP[4] = {12, 13.5f, 15, 16.5f};
        // (tyres: grip that tells on a climb; suspension: travel and softer anti-roll bars, so a wheel stays down and an open
        // axle's light wheel keeps some load)
        static const float RADIUS[4] = {0.5f, 0.54f, 0.58f, 0.62f}, GRIP[4] = {1, 1.12f, 1.24f, 1.36f};  // (31 to 35 inch: you see them grow)
        // (the bars soften less than the travel grows: a lifted truck that still stands on a side slope)
        // (more travel is more droop: the wheels reach down into holes; the body sits only a little higher)
        static const float EXT[4] = {0.5f, 0.62f, 0.72f, 0.8f}, SPRING[4] = {19000, 17500, 16500, 15500}, ARB[4] = {8000, 7200, 6600, 6000};
        // (low range pulls hard enough that the tyres' grip is the limit on a climb, so better tyres show)
        static const float LOW[4] = {2.4f, 2.4f, 2.7f, 3.1f}, LOWV[4] = {0.42f, 0.42f, 0.36f, 0.3f};
        const TruckInfo &T = TRUCKS[vehicle_];
        s.power = POWER[tiers_[P_ENGINE]] * T.power, s.drive = DRIVE[tiers_[P_ENGINE]] * T.drive, s.top_speed = TOP[tiers_[P_ENGINE]] * T.top;
        top_base_ = s.top_speed, power_base_ = s.power;
        s.mass = T.mass, s.steer_max = T.steer;
        s.steer_rate = 1.4f, s.steer_return = 2.4f;  // a crawler's steering: in gently, back quickly
        s.diff_bias = T.bias;                         // (its open diffs: a little of the better wheel's grip gets through)
        s.low_bias = 0.45f;                           // (in low range the brakes check a spinning wheel: a stock truck climbs on)
        base_mass_ = T.mass;
        s.inertia = V3{3500, 2970, 760} * (T.mass / 1650 * T.inertia);  // (pitch: a long, heavy truck is slow to rear up)
        s.com = V3{0, 0.2f + 0.3f * (RADIUS[tiers_[P_TYRES]] * T.tyre - 0.5f) + T.com, -0.05f};  // (low: the axles, the engine; big tyres lift it)
        s.radius = RADIUS[tiers_[P_TYRES]] * TRUCKS[vehicle_].tyre;
        static const float LIFT[4] = {0, 0.07f, 0.11f, 0.15f};  // (a lift kit's lift, then long travel's: the body stands higher, clears more)
        s.ext_max = EXT[tiers_[P_SUSPENSION]], s.free_len = 0.54f + LIFT[tiers_[P_SUSPENSION]], s.spring = SPRING[tiers_[P_SUSPENSION]], s.arb = ARB[tiers_[P_SUSPENSION]];
        s.low_pull = LOW[tiers_[P_LOCKERS]] * T.low, s.low_speed = LOWV[tiers_[P_LOCKERS]] / sqrtf(T.low);  // (lower gears: more pull, slower)
        truck_.winch_force = WFORCE[tiers_[P_WINCH]] * T.winch;
        grip_base_ = GRIP[tiers_[P_TYRES]] * T.grip;
        if (tiers_[P_LOCKERS] == 0) {
            lock_ = false;
        }
        Kit kit;
        if (livery_ == CUSTOM_LIVERY && !custom_[vehicle_]) {
            livery_ = FACTORY_PAINT[vehicle_];
        }
        if (livery_ == CUSTOM_LIVERY) {
            set_custom_livery(custom_[vehicle_] & 0xFFFFFF);
        }
        kit.livery = livery_;
        kit.body = TRUCKS[vehicle_].body;
        kit.winch = 1 + tiers_[P_WINCH];  // a hand winch at least
        kit.snorkel = tiers_[P_SNORKEL];
        kit.lights = tiers_[P_LIGHTS];
        kit.rack = tiers_[P_RACK];
        kit.armour = tiers_[P_ARMOUR];
        kit.engine = tiers_[P_ENGINE];
        kit.lockers = tiers_[P_LOCKERS];
        kit.tank = tiers_[P_TANK];
        kit.suspension = tiers_[P_SUSPENSION];
        kit.cans = std::min(2, cans_max());
        kit.tyre_r = s.radius;
        {
            // the arches round the tyres as the truck stands on its springs: their middle a little above the wheels', 17 cm
            // bigger than the tyres (a gap over them at rest; a wheel stuffed up 13 cm still fits under)
            const float rest = clampf(s.free_len - T.mass * 9.81f / 4 / s.spring, s.ext_min, s.ext_max);
            kit.arch_y = roundf((s.mounts[0].y - rest - 0.01f) * 100) / 100, kit.arch_r = roundf((s.radius + 0.17f) * 100) / 100;
        }
        if (!(kit == model_.kit()) || model_.model.parts.empty()) {
            model_.build(kit);
        }
        // the axles, and the body's points that touch the ground (the Burro's back pulled in, the Bison's canopy)
        s.mounts[2].z = s.mounts[3].z = model_.rear_axle();
        hull_n_ = 0;
        const int body = TRUCKS[vehicle_].body;
        for (const V3 &h : HULL) {
            V3 p{h.x, h.y, h.z < -0.6f ? -0.6f + (h.z + 0.6f) * (body == BURRO ? 0.6f : 1.f) : h.z};
            if (h.y > 1.3f && (body == JACKAL || body == OX)) {  // (the roof's corners: the Jackal's low and short, the Ox's tall)
                p.y = body == JACKAL ? 1.26f : 1.58f;
                p.z = body == JACKAL ? (h.z > 0 ? 0.36f : -0.36f) : (h.z > 0 ? 0.8f : -0.32f);
            }
            hull_[hull_n_++] = p;
        }
        if (TRUCKS[vehicle_].body == BISON) {
            hull_[hull_n_++] = {-0.69f, 1.31f, -1.8f};
            hull_[hull_n_++] = {0.69f, 1.31f, -1.8f};
        }
        if (TRUCKS[vehicle_].body == BURRO) {  // (its tilt's top, at the back)
            hull_[hull_n_++] = {-0.6f, 1.36f, model_.back() + 0.1f};
            hull_[hull_n_++] = {0.6f, 1.36f, model_.back() + 0.1f};
        }
        s.hull_n = hull_n_;
        wear_.half_w = 0.76f, wear_.back_z = model_.back(), wear_.track_w = 0.4f;
    }
    float grip_base_ = 1, top_base_ = 20;
    V3 hull_[20] = {};
    int hull_n_ = 0;

    float tank() const
    {
        static const float T[4] = {50, 65, 80, 100};
        return T[tiers_[P_TANK]];
    }
    int cans_max() const
    {
        return tiers_[P_TANK] >= 2 ? 2 : 1;
    }
    float wade() const
    {
        static const float D[4] = {0.5f, 0.8f, 1.0f, 1.2f};
        return D[tiers_[P_SNORKEL]];
    }
    float winch_reach() const
    {
        static const float R[4] = {12, 18, 25, 34};
        return R[tiers_[P_WINCH]];
    }
    float armour() const
    {
        static const float A[4] = {1, 0.75f, 0.55f, 0.4f};
        return A[tiers_[P_ARMOUR]] * TRUCKS[vehicle_].tough;
    }
    int crates_max() const
    {
        return std::min(TRUCKS[vehicle_].body == BURRO ? 2 : 4, TRUCKS[vehicle_].crates + tiers_[P_RACK]);
    }
    // Regions open: by reputation, and a deed done in the region before (a cabin open again, or one of its
    // challenge trails run); never closing again once open.
    int open_regions()
    {
        int n = 1;
        while (n < NREGIONS && rep_ >= REP_GATE[n] && region_done(n - 1)) {
            ++n;
        }
        opened_ = std::max(opened_, n);
        return opened_;
    }
    // Reputation as the cards show it: what it is, and what the next pass wants ("34/120" or, all open, "34").
    void rep_text(char *out, size_t n)
    {
        const int next = open_regions();
        if (next < NREGIONS) {
            snprintf(out, n, "%d/%d", rep_, REP_GATE[next]);
        } else {
            snprintf(out, n, "%d", rep_);
        }
    }
    bool region_done(int r) const
    {
        for (int s = 0; s < world_.site_count(); ++s) {
            if (world_.site(s).region == r && world_.site(s).kind == CABIN && (restored_ >> s & 1)) {
                return true;
            }
        }
        for (int t = 0; t < world_.challenge_count(); ++t) {
            if (world_.challenge(t).region == r && (ch_done_ >> t & 1)) {
                return true;
            }
        }
        return false;
    }

    // Where a camp's spot to park is: in front of its workshop, facing out.
    void spawn_at_camp(int c)
    {
        if (tow_ >= 0) {  // (set down somewhere else, a wreck on the strap stays behind: back where it lay)
            if (tow_free_) {
                toast("The wreck stays behind: it is back where it lay");
            }
            tow_ = -1, tow_free_ = false;
        }
        last_top_ = -1;  // (somewhere new: no summit just topped, no crest under way)
        crest_wait_ = crest_t_ = crest_ = 0;
        for (Animal &a : animals_) {
            a.on = false;
        }
        const Site &s = world_.site(c);
        const float yaw = site_yaw(c);
        const V3 x{cosf(yaw), 0, -sinf(yaw)}, z{sinf(yaw), 0, cosf(yaw)};
        const V3 p = s.p + x * -1.5f + z * 9.f;
        truck_.place({p.x, world_.ground(p.x, p.z) + 1.15f, p.z}, yaw);
        for (int k = 0; k < 90; ++k) {  // settle on its springs
            truck_.step(STEP, world_);
        }
        truck_.v = truck_.w = {0, 0, 0};
        wear_.clear();
        fx_.clear();
        tracks_.clear();
        splats_.clear();
        ripples_.clear();
        air_.reset(truck_.p, 17);
        eye_set_ = false;
        region_ = last_region_ = region_at(truck_.p.z);
        pilot_i_ = -1;
        look_yaw_ = look_pitch_ = look_yaw_goal_ = look_pitch_goal_ = look_hold_ = 0;
        looking_ = false;
        ch_ = -1;
        chase(1, Input{});
        world_.open_regions = open_regions();
    }

    // A recovery job's truck: stuck in the softest ground 45-110 m from the place named in the job, off the
    // trails, out of the water (the same spot whenever it is worked out).
    void place_stranded()
    {
        stranded_pull_ = 0, stranded_hooked_ = false, stranded_seen_ = false;
        if (job_.kind != J_RECOVER) {
            return;
        }
        const Site &near = world_.site(job_.to);
        Rng r(world_.seed() ^ uint32_t(job_.from * 131 + job_.to * 977 + 0x5157));
        r.next();
        V3 best = near.p + V3{30, 0, 30};
        float score = -1e9f;
        for (int k = 0; k < 40; ++k) {
            const float a = r.range(0, TAU), d = r.range(45, 110);
            const V3 q{near.p.x + sinf(a) * d, 0, near.p.z + cosf(a) * d};
            float level;
            if (fabsf(q.x) > HALF_W - 70 || region_at(q.z) != near.region || q.z < float(near.region) * BAND + 25 || q.z > float(near.region + 1) * BAND - 25 ||
                    world_.water(q.x, q.z, &level) || world_.terrain(q.x, q.z).n.y < 0.82f || world_.trail_distance(q.x, q.z) < 10) {
                continue;
            }
            const float sc = world_.softness(q.x, q.z) + 0.3f * r.f();
            if (sc > score) {
                score = sc, best = q;
            }
        }
        stranded_ = {best.x, world_.ground(best.x, best.z), best.z};
        stranded_yaw_ = r.range(0, TAU);
        stranded_start_ = stranded_, stranded_firm_ = 0;
    }

    // Where the job leads: its place, or the truck to recover.
    V3 job_spot() const
    {
        return job_.kind == J_RECOVER ? stranded_ : world_.site(job_.to).p;
    }

    bool pulling() const  // the winch on something to drag out (a meteorite, a stuck truck)
    {
        return hooked_ >= 0 || stranded_hooked_;
    }

    // A base: a camp, or a cabin put back in use (fuel, repairs, rest and travel; the garage is at camps).
    bool is_base(int s) const
    {
        const Site &site = world_.site(s);
        return site.kind == CAMP || (site.kind == CABIN && (restored_ >> s & 1));
    }

    int nearest_base(V3 p) const
    {
        int best = -1;
        float bd = 1e18f;
        for (int s = 0; s < world_.site_count(); ++s) {
            if (is_base(s) && world_.site(s).region < world_.open_regions && flat_dist(world_.site(s).p, p) < bd) {
                bd = flat_dist(world_.site(s).p, p), best = s;
            }
        }
        return best;
    }

    // ---- light, weather ------------------------------------------------------------------------------
    float sun_elevation() const
    {
        return sinf((tod_ - 0.25f) * TAU);
    }
    float dusk() const
    {
        return smoothstep(0.22f, -0.1f, sun_elevation());
    }
    V3 wind_now() const
    {
        // (a storm's wind, in gusts: a gale's the hardest)
        const float storm = weather_.storm * (region_ == AUTUMN ? 3.5f : 2.2f) * (0.5f + 0.8f * gust_);
        const float k = (1 + weather_.rain * 0.8f + weather_.dust * 1.6f + weather_.snow * 0.6f) * (1 + storm);
        return V3{1.1f + 0.6f * sinf(time_ * 0.31f), 0, 0.35f + 0.2f * sinf(time_ * 0.17f)} * k;
    }

    // A storm's name, as said when it comes and when it goes.
    const char *storm_name() const
    {
        return region_ == DESERT ? "sandstorm" : region_ == SNOW ? "blizzard" : region_ == AUTUMN ? "gale" : "thunderstorm";
    }
    void storm_step(float dt)
    {
        if (storm_t_ < 0) {
            if (demo_ || (storm_wait_ -= dt) > 0) {
                weather_.storm = std::max(0.f, weather_.storm - dt / 20);
                return;
            }
            storm_t_ = 0, storm_len_ = rng_.range(240, 360), storm_run_ = 0, flash_wait_ = rng_.range(2, 6);
            static const char *const COMING[NREGIONS] = {
                "A thunderstorm is coming in. Ride it out for a bonus, or wait at a camp",
                "A gale is rising: the gusts will shove the truck. Ride it out for a bonus",
                "A sandstorm is coming: the land will vanish. Keep to the trail lamps",
                "A blizzard is coming: a white-out. Keep to the trail lamps",
            };
            toast("%s", COMING[std::clamp(region_, 0, NREGIONS - 1)]);
            events_ |= EV_WARN;
        }
        storm_t_ += dt;
        // building a minute, raging, clearing a minute
        const float s = std::min(smoothstep(0, 60, storm_t_), smoothstep(storm_len_, storm_len_ - 60, storm_t_));
        weather_.storm = s;
        if (s > 0.6f && !menu_.open && !map_open_) {
            storm_run_ += fabsf(truck_.speed()) * dt;  // (driven while it raged)
        }
        // lightning in a thunderstorm and a gale's rain: a flash now and then, its thunder after (later, further off)
        if (s > 0.5f && (region_ == PINE || region_ == AUTUMN) && (flash_wait_ -= dt) <= 0) {
            flash_wait_ = rng_.range(5, 14);
            weather_.flash = 1;
            thunder_in_ = rng_.range(0.3f, 3.f);
        }
        if (storm_t_ >= storm_len_) {
            storm_t_ = -1, storm_wait_ = rng_.range(1.f, 3.f) * DAY;
            weather_goal_ = Weather{}, weather_wait_ = rng_.range(120, 240);  // (it clears)
            if (storm_run_ >= 300) {
                const int pay = std::min(260, 60 + int(storm_run_ / 10));
                marks_ += pay, lifetime_ += pay, rep_ += 8;
                toast("Weathered the %s: +%d Marks, +8 reputation", storm_name(), pay);
                events_ |= EV_LEVEL | EV_SAVE;
            } else {
                toast("The %s has passed", storm_name());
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

    void weather_step(float dt)
    {
        storm_step(dt);
        weather_.flash = std::max(0.f, weather_.flash - dt * 5);
        if (thunder_in_ >= 0 && (thunder_in_ -= dt) < 0) {
            events_ |= EV_THUNDER;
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
        {
            // a storm's gusts on the truck's side (a gale's hardest): felt at the wheel, never enough to roll it
            const V3 wn = wind_now();
            const float gale = weather_.storm * (region_ == AUTUMN ? 1.f : region_ == DESERT ? 0.6f : 0.45f);
            truck_.push = demo_ ? V3{0, 0, 0} : V3{wn.x, 0, wn.z} * (gale * 220.f * (0.4f + gust_));
        }
        weather_wait_ -= dt;
        if (weather_wait_ <= 0) {
            weather_wait_ = rng_.range(120, 240);
            weather_goal_ = Weather{};
            const float r = rng_.f();
            switch (region_) {
            case DESERT:
                weather_goal_.dust = r < 0.3f ? 1.f : 0;
                break;
            case SNOW:
                weather_goal_.cloud = r < 0.7f ? 1.f : 0;
                weather_goal_.snow = r < 0.42f ? 1.f : 0;
                break;
            default:
                weather_goal_.cloud = r < 0.5f ? 1.f : 0;
                weather_goal_.rain = r < 0.25f ? 1.f : 0;
            }
        }
        auto ease = [&](float & v, float goal) {
            v += clampf(goal - v, -dt / 20, dt / 20);
        };
        ease(weather_.rain, region_ == DESERT || region_ == SNOW ? 0 : weather_goal_.rain);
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

    void set_light(View *v) const
    {
        const Blend B = blend_at(truck_.p.z);
        const Palette &a = palette(B.a), &b = palette(B.b);
        auto mixp = [&](uint32_t pa, uint32_t pb) {
            return B.k <= 0 ? pa : mixhex(pa, pb, B.k);
        };
        const float e = sun_elevation(), night = dusk(), golden = smoothstep(0.45f, 0.08f, e) * (1 - night);
        const float storm = weather_.storm, flash = weather_.flash > 0.6f ? 1.f : weather_.flash * 0.8f;  // (a strike, a flicker after)
        const float overcast = std::min(0.95f, weather_.cloud * 0.65f + weather_.rain * 0.2f + storm * 0.3f);
        const V3 pal_sun = norm(V3{mixf(a.sun.x, b.sun.x, B.k), 0, mixf(a.sun.z, b.sun.z, B.k)});
        const float az = atan2f(pal_sun.x, pal_sun.z) + (tod_ - 0.5f) * 1.4f;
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
    void drive(float dt, const Input &in)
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
        } else if (fabsf(v) < 1.5f) {
            brk = std::max(brk, fabsf(v) < 0.6f ? 1.f : 0.6f);  // holds it on a slope (stopped: the full brake, past 35 degrees)
        } else {  // off the pedal: the engine holds it back, hard in low range (a crawl down a slope)
            brk = std::max(brk, low_ ? clampf((fabsf(v) - 1.2f) * 0.8f, 0, 1) : clampf((fabsf(v) - 5.f) * 0.2f, 0, 0.5f));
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
        for (int k = 0; k < n; ++k) {
            truck_.step(dt / float(n), world_);
            if (truck_.winch_on && truck_.reeling && truck_.cable <= 2.4f && !pulling()) {
                truck_.reeling = false;
            }
            shake = std::max(shake, length(truck_.accel - accel_mean_));
            accel_mean_ = accel_mean_ + (truck_.accel - accel_mean_) * 0.1f;
        }
        jolt_ = std::max(jolt_ * expf(-dt * 9), clampf((shake - JOLT_FROM) / JOLT_SPAN, 0, 1));
        collide();
        // fuel: more in low range, more on soft tyres (they drag), more with the lockers in (and more again when they bind)
        fuel_ = std::max(0.f, fuel_ - dt * (0.004f + 0.05f * fabsf(c.throttle) * (low_ ? 1.15f : 1) * (aired_ ? 1.25f : 1) *
                                            (lock_ ? 1.15f + 0.35f * truck_.bind : 1) * (tow_ >= 0 && tow_free_ ? 1.4f : 1) * sqrtf(truck_.spec.power / 26000)));
        drivetrain(dt, v);
        distance_ += fabsf(v) * dt;
        night_m_ += dusk() > 0.6f ? fabsf(v) * dt : 0.f;
    }

    // What the lockers and soft tyres cost beyond fuel. Locked axles bound up in a turn on ground that grips wind up and
    // let go with a clunk, and wear the drivetrain; soft tyres driven fast on hard ground heat and wear. Each said once.
    void drivetrain(float dt, float v)
    {
        wear_tip_t_ = std::max(0.f, wear_tip_t_ - dt);
        const float bind = lock_ ? truck_.bind : 0;
        bind_t_ = bind > 0.5f ? bind_t_ + dt : std::max(0.f, bind_t_ - dt * 2);
        if (bind > 0.35f) {
            condition_ = std::max(0.f, condition_ - dt * 0.0035f * bind);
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
            condition_ = std::max(0.f, condition_ - dt * 0.0011f * (0.3f + 0.7f * over));
            if (!heat_tip_ && !demo_ && !bot_ && wear_tip_t_ <= 0) {
                heat_tip_ = true, wear_tip_t_ = 20;
                toast("Soft tyres heat up fast on hard ground: pump them up on the trail");
                events_ |= EV_WARN;
            }
        }
    }

    // Trees, buildings and closed passes are solid: the body (two circles) is pushed out of them.
    void collide()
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
            const float yaw = site_yaw(s);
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
            case FALLS:
                push(at(0, -2.0f), 3.0f);
                break;
            case GIANT:
                push(at(0, 0), 1.4f);
                break;
            default:
                break;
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
    void chase(float dt, const Input &in)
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
                if (up >= 6 && tower) {
                    snprintf(view_sub_, sizeof(view_sub_), "From the cab  ·  %d m up", std::min(up, 999));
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
        const float back = 6.4f - 1.4f * std::max(0.f, look_pitch_) - 1.3f * crawl_ + 3.f * v + 3.5f * c + 8.f * tow_cam_,
              up = 2.7f + 2.6f * look_pitch_ + 0.9f * crawl_ + (5.f + 7.f * view_tower_) * v + 2.4f * c + 4.5f * tow_cam_;  // (from a tower: up at its cab)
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
        const V3 near = truck_.p + vd * (2.4f + 0.8f * crawl_ - 1.6f * std::max(0.f, look_pitch_)) + V3{0, 0.8f - 0.4f * crawl_, 0};
        const float aim = yaw - 0.22f * v;  // (a little toward the truck: it sits in the frame's left third)
        const V3 far = eye_ + V3{sinf(aim), 0, cosf(aim)} * 80 + V3{0, -80 * 0.23f, 0};  // (the view: out over the fall, 13 degrees down)
        cam_.look_at(eye_, near + (far - near) * std::max(v, 0.35f * c));
    }

    // Where along a to b (0..1, flat) the line first meets a building's footprint (a camp's, a cabin's, a wreck, an
    // arch's pillars, falls, a giant tree), a margin round each; 1 when it meets none.
    float building_cut(V3 a, V3 b) const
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
            const float yaw = site_yaw(s);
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
                circle(at(0, -2.0f), 3.6f);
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
    bool pennant_seen()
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
    bool line_clear(V3 eye, V3 at)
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
    void progress(float dt)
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
                rattle_t_[k] = 0.3f;
                knock_cargo(0.003f);  // (a load rattled about: a little worse each time)
                if (wh.rock && rattle_tip_ < 3 && rattle_wait_ <= 0) {  // (the words only for rock: any jolt thuds)
                    toast("Easy: the rocks are rattling the truck. Slower, or it breaks");
                    ++rattle_tip_, rattle_wait_ = 60;
                }
            }
            if (wh.contact && closing > strike && strike_wait_[k] <= 0 && !demo_ && length(truck_.v) > 2.f) {  // (moving: not set down)
                const float dmg = std::min(0.06f, (closing - strike) * 0.012f * (wh.rock ? (aired_ ? 2.1f : 1.6f) : 1.f) * armour());  // (a soft tyre's rim nearer the rock)
                condition_ = std::max(0.f, condition_ - dmg);
                strike_wait_[k] = 0.3f;
                events_ |= EV_HIT;  // (every knock that costs: heard and felt)
                knock_cargo(0.012f + dmg);
                if (dmg > 0.03f && wear_.n_spots < VehicleFx::MAX_SPOTS) {  // a scrape low on that side
                    wear_.spots[wear_.n_spots++] = {uint8_t(k & 1), fx_.rng.range(-1.6f, 1.4f), fx_.rng.range(0.2f, 0.35f), 0.05f + dmg * 0.6f, fx_.rng.range(0, TAU), 0x4A4642};
                }
                if (dmg > 0.025f && hit_tip_ < 2 && knock_wait_ <= 0) {
                    toast(condition_ < 0.5f ? "That hurt: the truck is at %d%%. Slower over rock, or a repair kit" : "Hit hard: %d%%", int(condition_ * 100 + 0.5f));
                    ++hit_tip_, knock_wait_ = 20;
                }
            }
        }
        // knocks and rolls
        if (truck_.impact > 3.2f && !in_hit_ && length(truck_.v) > 2.2f) {  // a knock (the body against the ground, moving): charged once, as it lands
            in_hit_ = true;
            const float dmg = std::min(0.15f, (truck_.impact - 3.2f) * 0.032f * armour());
            condition_ = std::max(0.f, condition_ - dmg);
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
                toast("Stuck? %s to lay traction boards (%d left)", act(false), boards_);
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
            in_thud_ = true;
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
            condition_ = std::max(0.f, condition_ - 0.06f * armour());
            events_ |= EV_HIT;
            knock_cargo(0.35f);  // (over on its roof: the load went everywhere)
        }
        flipped_for_ = upside && fabsf(truck_.speed()) < 1.5f ? flipped_for_ + dt : 0;
        if (flipped_for_ > 1.2f && flipped_for_ - dt <= 1.2f) {
            toast("Rolled! %s to right the truck", act(true));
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
                condition_ = std::max(0.f, condition_ - dt * 0.05f);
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
        const bool again = stage == 3 && fuel_stage_ == 3 && low_fuel_warned_ <= 0 && fabsf(truck_.ctl.throttle) > 0.3f;
        if ((stage > fuel_stage_ || again) && vista_cam_ < 0.3f) {
            toast(stage == 3 ? "Out of fuel: %s for a jerry can or a tow" : stage == 2 ? "Fuel very low: a camp or a jerry can soon" : "Fuel low", act(false));
            fuel_stage_ = stage, low_fuel_warned_ = 60;
            events_ |= EV_WARN;
        }
        low_fuel_warned_ = std::max(0.f, low_fuel_warned_ - dt);
        // regions
        region_ = region_at(truck_.p.z);
        if (region_ != last_region_) {
            toast("%s", region_name(region_));
            last_region_ = region_;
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
        check_feats(dt);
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
    void recover(float dt)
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
    void meteorites(float dt)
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
                events_ |= EV_POWER;
                break;
            }
        }
        salvage(dt);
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

    // An animal in front of the camera (dot past `ahead`), nothing of the land between.
    bool in_sight(const Animal &a, float ahead) const
    {
        const V3 eye = a.p + V3{0, 0.5f, 0};
        if (dot(norm(eye - cam_.pos), cam_.fwd) < ahead) {
            return false;
        }
        for (int k = 1; k < 6; ++k) {
            const V3 q = cam_.pos + (eye - cam_.pos) * (float(k) / 6);
            if (world_.ground(q.x, q.z) > q.y - 0.15f) {
                return false;
            }
        }
        return true;
    }
    // A kind seen (or photographed) for the first time in this land: the logbook, a reward.
    void log_species(const Animal &a, bool photo)
    {
        const bool first_seen = !(species_ >> a.kind & 1);  // (a photo of one never seen: both rewards)
        species_ = uint8_t(species_ | 1 << a.kind);
        if (photo) {
            photos_ = uint8_t(photos_ | 1 << a.kind);
            spot_t_ = 0;
        }
        const int pay = int(((photo ? 120 : 90) + (photo && first_seen ? 90 : 0)) * REGION_PAY[region_at(a.p.z)]);
        earn(pay);
        rep_ += 3;
        int seen = 0;
        for (int k = 0; k < NSPECIES; ++k) {
            seen += species_ >> k & 1;
        }
        int shot = 0;
        for (int k = 0; k < NSPECIES; ++k) {
            shot += photos_ >> k & 1;
        }
        if (photo) {
            toast("A photo of %s! +%d Marks (%d of %d in the album)", species_name(a.kind), pay, shot, int(NSPECIES));
        } else {
            toast("You saw %s! +%d Marks (%d of %d kinds; centre one and tap for its photo)", species_name(a.kind), pay, seen, int(NSPECIES));
        }
        events_ |= EV_PICKUP | EV_DISCOVER | EV_SAVE;
    }
    // The action's photo: an animal in the middle of the view, within 40 m (a new kind goes in the logbook).
    bool photo()
    {
        const Animal *best = nullptr;  // (only a kind not yet in the album: the tap is otherwise the usual tap)
        float bd = 40;
        for (const Animal &a : animals_) {
            const float d = flat_dist(a.p, truck_.p);
            if (a.on && !(photos_ >> a.kind & 1) && d < bd && in_sight(a, 0.95f)) {
                bd = d, best = &a;
            }
        }
        if (!best) {
            return false;
        }
        log_species(*best, true);
        return true;
    }

    // Wildlife: up to four animals out of sight about the truck, a region's kinds (deer and foxes in the
    // pines, boar among the birches, jackrabbits and coyotes on the mesas, goats and hares in the snow; at
    // night only the foxes, coyotes and hares). They graze and wander; close to the truck they bolt away.
    // The first of each kind seen in a land goes in the logbook.
    void wildlife(float dt)
    {
        const int reg = region_at(truck_.p.z);
        const bool night = dusk() > 0.6f;
        int n = 0;
        hint_wait_ = std::max(0.f, hint_wait_ - dt);
        spot_t_ = std::max(0.f, spot_t_ - dt);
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
            static const float SCARE[NSPECIES] = {16, 10, 13, 7, 12, 15, 6};  // (the small ones sit tight longer)
            const float scare = SCARE[a.kind] * (fabsf(truck_.speed()) > 5 ? 1.6f : 1.f);
            if (d < scare) {
                a.flee = 4;
            }
            static const float RUN[NSPECIES] = {8.5f, 6.5f, 5.5f, 9.f, 7.5f, 5.5f, 8.f};
            float want_speed, want_yaw = a.yaw;
            if (a.flee > 0) {
                a.flee -= dt;
                want_speed = RUN[a.kind];
                want_yaw = atan2f(away.x, away.z) + ((a.kind == JACKRABBIT || a.kind == HARE) ? 0.6f * sinf(a.phase * 0.4f) : 0);  // (the hares zigzag)
            } else {
                if ((a.turn_wait -= dt) <= 0) {  // graze, then amble a few steps
                    a.turn_wait = rng_.range(2, 6);
                    a.yaw += rng_.range(-1.2f, 1.2f);
                    a.speed = rng_.f() < 0.45f ? 0 : rng_.range(0.5f, 1.2f);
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
            static const float SEE[NSPECIES] = {26, 18, 20, 14, 18, 20, 13};
            if (!(species_ >> a.kind & 1) && !demo_ && d < SEE[a.kind] && in_sight(a, 0.75f)) {
                log_species(a, false);
            } else if (!(photos_ >> a.kind & 1) && !demo_ && !a.hinted && d < 38 && in_sight(a, 0.88f) && hints_[a.kind] < 2 && hint_wait_ <= 0 &&
                       vista_cam_ < 0.2f) {  // one not in the album ahead: say so (twice a kind at most, a minute apart; not in a view)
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
        const float ang = atan2f(cam_.fwd.x, cam_.fwd.z) + rng_.range(-1.1f, 1.1f), d = rng_.range(42, 70);  // ahead, out where it will be met
        const V3 at{truck_.p.x + sinf(ang) * d, 0, truck_.p.z + cosf(ang) * d};
        float level;
        if (fabsf(at.x) > HALF_W - 60 || region_at(at.z) != reg || world_.water(at.x, at.z, &level) || world_.terrain(at.x, at.z).n.y < 0.85f ||
                world_.trail_distance(at.x, at.z) < 4) {
            return;
        }
        const int herd = (kind == DEER || kind == GOAT || kind == BOAR) ? 1 + rng_.below(3) : 1;
        for (int h = 0; h < herd; ++h) {
            for (Animal &a : animals_) {
                if (!a.on) {
                    a = Animal{};
                    a.on = true, a.kind = kind;
                    a.p = at + V3{rng_.range(-4, 4), 0, rng_.range(-4, 4)};
                    a.p.y = world_.ground(a.p.x, a.p.z);
                    a.yaw = rng_.range(0, TAU), a.turn_wait = rng_.range(0.5f, 3);
                    break;
                }
            }
        }
    }

    // Challenge trails: a trailhead found stays on the map; driving through it
    // starts the trail; each flag in turn; the last one pays (well the first time).
    void challenges(float dt)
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
                toast("Trail found: %s (%s). Stop at its sign to start", trail_name(t), level_name(c.level));
                events_ |= EV_PICKUP | EV_SAVE;
            }
            if (sign_hint_ == t && d > 15) {
                sign_hint_ = -1;
            }
            if (ch_ < 0 && d < 7 && sp < 1.5f && !menu_.open && sign_hint_ != t) {  // stopped at its sign: say how to start
                sign_hint_ = t;
                toast("%s, %d m: %s to start%s", trail_name(t), int(trail_length(c)), act(false), ch_done_ >> t & 1 ? " again" : "");
                events_ |= EV_POWER;
            }
        }
        if (ch_ < 0) {
            return;
        }
        const Challenge &c = world_.challenge(ch_);
        const float d = flat_dist(c.flag[ch_next_], truck_.p);
        // (the last flag, at a place: a wider ring; a crawl's in its rock: a narrow one, the rock driven, not gone round)
        const bool last = ch_next_ + 1 >= c.n;
        if (d < (c.level >= 4 ? (last ? 4.5f : 3.f) : last ? 7.5f : 5.5f)) {
            if (++ch_next_ >= c.n) {
                const bool first = !(ch_done_ >> ch_ & 1);
                const int pay = first ? int(120 * float(c.level) * REGION_PAY[c.region] * (ch_clean_ ? 1.5f : 1.f)) : 25, rep = first ? 12 * c.level : 1;
                earn(pay);
                rep_ += rep;
                ch_done_ = uint16_t(ch_done_ | 1 << ch_);
                feats_due_ |= ch_clean_ ? 1u << F_CLEAN : 0u;
                toast("%s done%s +%d Marks, +%d rep", trail_name(ch_), first && ch_clean_ ? ", clean!" : "!", pay, rep);
                unlock_trucks();
                events_ |= EV_LEVEL | EV_FANFARE | EV_SAVE;
                ch_ = -1;  // (a pass it opened: said as the next frame finds it open)
                return;
            }
            events_ |= EV_PICKUP;  // (the flag's count is on the status line: a chime, no message)
        } else if (d > 70 && ch_lost_wait_ <= 0) {
            toast("Off the trail: flag %d is %d m away", ch_next_, int(d));
            ch_lost_wait_ = 10;
        }
    }

    const char *trail_name(int t) const  // a challenge trail's name (its own: the regions' crawls keep theirs)
    {
        return challenge_name(world_.challenge(std::clamp(t, 0, std::max(0, world_.challenge_count() - 1))).name);
    }
    static const char *level_name(int level)  // a challenge trail's grade, as said
    {
        return level <= 1 ? "easy" : level == 2 ? "hard" : level == 3 ? "brutal" : "expert ridge crawl";
    }
    static float trail_length(const Challenge &c)
    {
        float l = 0;
        for (int f = 1; f < c.n; ++f) {
            l += flat_dist(c.flag[f], c.flag[f - 1]);
        }
        return l;
    }

    // Trucks open up as challenge trails are done.
    // A new truck comes with the first tier of each part fitted to the one driven (not bare stock).
    const char *part_what(int p, int t) const  // a part's tier as the garage names it (the engines are each truck's own)
    {
        return p == P_ENGINE ? ENGINES[vehicle_][std::clamp(t, 0, 3)] : PARTS[p].what[std::clamp(t, 0, 3)];
    }
    void kit_out(int t)
    {
        owned_ |= 1 << FACTORY_PAINT[t];  // (its own colour is yours to wear on any truck)
        for (int p = 0; p < NPARTS; ++p) {
            stash_[t][p] = std::max<uint8_t>(stash_[t][p], std::min<uint8_t>(tiers_[p], 1));
        }
    }
    // ---- achievements --------------------------------------------------------------------------------
    uint32_t feats_met() const  // those the progress so far has earned (a clean trail is told as it is run: feats_due_)
    {
        int places = 0, explored = 0, regions = 0;
        for (int s = 0; s < world_.site_count(); ++s) {
            places += int(world_.site(s).kind != CAMP && (found_ >> s & 1));
        }
        for (int r = 0; r < world_.open_regions; ++r) {
            int have = 0, all = 0;
            for (int s = 0; s < world_.site_count(); ++s) {
                if (world_.site(s).region == r && world_.site(s).kind != CAMP) {
                    ++all, have += int(found_ >> s & 1);
                }
            }
            regions += int(all > 0 && have == all);
        }
        for (int i = 0; i < EXPLORED_BYTES; ++i) {
            explored += popcount(explored_[i]);
        }
        bool kitted = true;
        for (int p = 0; p < NPARTS; ++p) {
            kitted = kitted && tiers_[p] + 1 >= PARTS[p].tiers;
        }
        const int trails = popcount(ch_done_), n = world_.challenge_count();
        const bool met[NFEATS] = {
            places > 0, regions > 0, explored * 4 >= EXX * EXZ, world_.open_regions >= 2, world_.open_regions >= 3, world_.open_regions >= 4,
            trails > 0, false, n > 0 && trails >= n, popcount(summits_) >= 5, jobs_done_ >= 10, jobs_done_ >= 50, salvaged_ != 0,
            restored_ != 0, popcount(vehicles_) >= NTRUCKS, kitted, popcount(photos_) >= NSPECIES, distance_ >= 100000, distance_ >= 30000 && tows_ == 0,
            night_m_ >= 5000, hooks_ >= 10, flips_ > 0, meteors_got_ > 0, popcount(crates_) >= 10, lifetime_ >= 20000,
        };
        uint32_t m = 0;
        for (int f = 0; f < NFEATS; ++f) {
            m |= met[f] ? 1u << f : 0u;
        }
        return m;
    }
    void check_feats(float dt)  // once a second: one new achievement at a time, told and kept
    {
        if (demo_ || (feat_wait_ -= dt) > 0) {
            return;
        }
        feat_wait_ = 1;
        const uint32_t fresh = (feats_met() | feats_due_) & ~feats_;
        if (fresh) {
            const int f = __builtin_ctz(fresh);
            feats_ |= 1u << f;
            toast("Achievement: %s", FEATS[f].name);
            events_ |= EV_FANFARE | EV_SAVE;
        }
        feats_due_ &= ~feats_;
    }

    void unlock_trucks()
    {
        const int done = popcount(ch_done_);
        for (int t = 1; t < NTRUCKS; ++t) {
            if (!(vehicles_ >> t & 1) && done >= TRUCKS[t].trails) {
                vehicles_ |= 1 << t;
                kit_out(t);
                toast("A new truck in the garage: the %s", TRUCKS[t].name);
                events_ |= EV_FANFARE;
                events_ |= EV_LEVEL;
            }
        }
    }

    void mark_explored(float x, float z)
    {
        const int cx = int((x + HALF_W) / EXC), cz = int(z / EXC);
        if (cx >= 0 && cx < EXX && cz >= 0 && cz < EXZ) {
            const int b = cz * EXX + cx;
            explored_[b >> 3] |= uint8_t(1 << (b & 7));
        }
    }
    bool explored(float x, float z) const
    {
        const int cx = int((x + HALF_W) / EXC), cz = int(z / EXC);
        if (cx < 0 || cx >= EXX || cz < 0 || cz >= EXZ) {
            return false;
        }
        const int b = cz * EXX + cx;
        return explored_[b >> 3] >> (b & 7) & 1;
    }

    static int popcount(uint32_t v)
    {
        int n = 0;
        for (; v; v &= v - 1) {
            ++n;
        }
        return n;
    }

    // A camp's map board: the land round it, and the places in it (as yet unvisited: "?")
    void reveal(V3 c, float radius)
    {
        const int r = int(radius / EXC) + 1;
        for (int dz = -r; dz <= r; ++dz) {
            for (int dx = -r; dx <= r; ++dx) {
                if (float(dx * dx + dz * dz) * EXC * EXC <= radius * radius) {
                    mark_explored(c.x + float(dx) * EXC, c.z + float(dz) * EXC);
                }
            }
        }
    }

    // Fuel by the litre where the camp is: dearer the farther out (it comes up the passes by truck).
    float fuel_price() const
    {
        static const float PRICE[NREGIONS] = {1.5f, 2.f, 2.6f, 3.2f};
        return PRICE[std::clamp<int>(world_.site(camp_).region, 0, NREGIONS - 1)];
    }
    // The truck's worth: what it cost (the Ridgeback, given at the start, as a Burro less a little) and the parts on it.
    // Mending goes by it: a dear truck and its kit cost more to put right.
    int truck_worth() const
    {
        int w = TRUCKS[vehicle_].price > 0 ? TRUCKS[vehicle_].price : 6000;
        for (int i = 0; i < NPARTS; ++i) {
            for (int t = 1; t <= tiers_[i]; ++t) {
                w += PARTS[i].price[t];
            }
        }
        return w;
    }
    // Mending it from nothing to as new: a twentieth of its worth (a stock pickup 300, a kitted crawler over 3,000).
    float repair_rate() const
    {
        return 0.05f * float(truck_worth());
    }
    int repair_cost() const
    {
        return int((1 - condition_) * repair_rate() + 0.5f);
    }
    int kit_price() const  // (a kit mends a quarter in the field: a little less than the camp would charge for it)
    {
        return std::max(40, int(0.25f * 0.7f * repair_rate() + 0.5f));
    }
    int fuel_cost() const
    {
        return int((tank() - fuel_) * fuel_price() + 0.5f) + (cans_max() - cans_) * 15;
    }
    int service_cost() const
    {
        return fuel_cost() + repair_cost() + (2 - kits_) * kit_price();
    }
    // The most the camps put on the slate: more as the passes open (the tows out there cost more).
    int slate_max() const
    {
        return DEBT_MAX + 400 * (opened_ - 1);
    }

    // A tow to the nearest base from p: a call-out and the way out there (the trails' winding, then crawling off them),
    // times how hard the spot is to work in (steep, soft, dug in, deep water, on its roof, far off the trails, at night,
    // in a storm), at the region's rates. Never cheap: about a job's pay from near a camp, several from deep in the hills.
    struct TowQuote {
        int camp = -1, cost = 0;
        float way = 0, hard = 1, off = 0, deep = 0;  // m out; 1 an easy verge, 3 and more a bad spot; m off the trails; water, m
        char why[48] = "";                           // what makes it hard, for the card
    };
    TowQuote tow_quote(V3 p, bool roof, float sink) const
    {
        TowQuote q;
        q.camp = nearest_base(p);
        if (q.camp < 0) {
            return q;
        }
        const int reg = std::clamp(region_at(p.z), 0, NREGIONS - 1);
        q.off = off_trails(p);
        q.way = flat_dist(world_.site(q.camp).p, p) * 1.25f + q.off * 1.5f;
        const float hx = world_.ground(p.x + 3, p.z) - world_.ground(p.x - 3, p.z), hz = world_.ground(p.x, p.z + 3) - world_.ground(p.x, p.z - 3);
        const float slope = atanf(sqrtf(hx * hx + hz * hz) / 6) * (180 / PI);
        float level = 0;
        q.deep = world_.water(p.x, p.z, &level) ? std::max(0.f, level - world_.ground(p.x, p.z)) : 0;
        const bool soft = world_.softness(p.x, p.z) > 0.7f || sink > 0.12f;
        static const char *const SOFT_NAME[NREGIONS] = {"mud", "mud", "soft sand", "deep snow"};
        struct {
            float k;
            const char *name;
        } f[] = {
            {clampf((slope - 8) / 30, 0, 1) * 0.8f, "a steep slope"},
            {soft ? 0.35f + 1.2f * std::min(sink, 0.6f) : 0, sink > 0.25f ? (reg == SNOW ? "dug into deep snow" : reg == 2 ? "dug into sand" : "a bog") : SOFT_NAME[reg]},
            {q.deep > 0.3f ? 0.3f + 0.6f * std::min(q.deep, 1.5f) : 0, "deep water"},
            {roof ? 0.35f : 0, "on its roof"},
            {std::min(q.off, 120.f) / 120 * 0.5f, "off the trails"},
            {dusk() > 0.3f ? 0.2f : 0, "at night"},
            {storm_t_ >= 0 ? 0.25f : 0, "in a storm"},
        };
        int a = -1, b = -1;  // the two worst
        for (int i = 0; i < int(sizeof(f) / sizeof(f[0])); ++i) {
            q.hard += f[i].k;
            if (f[i].k >= 0.15f && (a < 0 || f[i].k > f[a].k)) {
                b = a, a = i;
            } else if (f[i].k >= 0.15f && (b < 0 || f[i].k > f[b].k)) {
                b = i;
            }
        }
        if (a >= 0) {
            snprintf(q.why, sizeof(q.why), b >= 0 ? "%s, %s" : "%s", f[a].name, b >= 0 ? f[b].name : "");
        }
        q.cost = int((150 + 0.4f * q.way) * q.hard * REGION_PAY[reg] / 5 + 0.5f) * 5;
        return q;
    }
    // How far p is from the trails (out to 400 m), and the nearest spot on one: its own patch's trails, else rings
    // searched outward (a patch may hold none though one runs just past its edge).
    float off_trails(V3 p, V3 *on = nullptr) const
    {
        float best = 1e9f;
        V3 bp = p;
        auto look = [&](V3 s) {
            V3 way{0, 0, 1};
            float side = 0;
            if (world_.trail_distance(s.x, s.z, &way, &side) > 1e8f) {
                return;
            }
            const V3 t = s - V3{way.z, 0, -way.x} * side;  // (the trail's line, beside the spot)
            if (flat_dist(t, p) < best) {
                best = flat_dist(t, p), bp = t;
            }
        };
        look(p);
        for (float r = 32; r <= 400 && best > r; r += 32) {
            for (int k = 0; k < 8; ++k) {
                look(p + V3{cosf(float(k) * TAU / 8) * r, 0, sinf(float(k) * TAU / 8) * r});
            }
        }
        if (on) {
            *on = bp;
        }
        return std::min(best, 400.f);
    }
    float deepest_sink() const
    {
        float s = 0;
        for (const VehicleWheel &w : truck_.wheel) {
            s = std::max(s, w.contact ? w.sink : 0.f);
        }
        return s;
    }
    // What a part fitted now fetches handed over in place of Marks (half what its tier cost), and the part to give up for
    // a bill: the least that covers it, else the most there is (-1: nothing above stock).
    int part_trade(int p) const
    {
        return tiers_[p] > 0 ? PARTS[p].price[tiers_[p]] / 2 : 0;
    }
    int part_for(int bill) const
    {
        int best = -1;
        for (int p = 0; p < NPARTS; ++p) {
            const int v = part_trade(p);
            if (v <= 0) {
                continue;
            }
            const int bv = best >= 0 ? part_trade(best) : 0;
            if (best < 0 || (v >= bill ? bv < bill || v < bv : bv < bill && v > bv)) {
                best = p;
            }
        }
        return best;
    }
    const char *tier_name(int p, int t) const
    {
        return p == P_ENGINE ? ENGINES[vehicle_][t] : PARTS[p].what[t];
    }
    // A bill paid as far as it goes: Marks, then the slate, then a part handed over (parts: allowed to). Returns what
    // was left unpaid (let go), and says how in how (a part's name, when one went).
    int settle(int bill, bool parts, char *how, int how_n)
    {
        how[0] = 0;
        const int paid = std::min(marks_, bill);
        marks_ -= paid, bill -= paid;
        const int slate = std::min(bill, std::max(0, slate_max() - owed_));
        owed_ += slate, bill -= slate;
        if (bill > 0 && parts) {
            const int p = part_for(bill);
            if (p >= 0) {
                snprintf(how, how_n, "%s", tier_name(p, tiers_[p]));
                bill -= std::min(bill, part_trade(p));
                --tiers_[p];
                memcpy(stash_[vehicle_], tiers_, NPARTS);
                apply_parts();
            }
        }
        return bill;
    }

    // Towed to the quote's base: paid (Marks, slate) and maybe a part handed over.
    void towed(const TowQuote &q, int paid, int slated, const char *part)
    {
        if (job_.kind == J_DELIVER && job_.value > 0.5f) {
            job_.value *= 0.5f;  // (the cargo rode on the tow truck: half pay, if it is delivered that way)
        }
        camp_ = q.camp;
        fuel_ = std::max(fuel_, 5.f), condition_ = std::max(condition_, 0.1f);
        spawn_at_camp(q.camp);
        ++tows_;
        const char *to = site_name(world_.site(q.camp).name);
        if (part[0]) {
            toast("Towed to %s: they took your %s%s", to, part, paid > 0 ? " and some Marks" : "");
        } else if (slated > 0) {
            toast("Towed to %s: -%d Marks, %d on your slate", to, paid, slated);
        } else {
            toast("Towed to %s: -%d Marks", to, paid);
        }
        events_ |= EV_SAVE;
    }
    // Waited for help that costs no Marks: near a trail someone passing, an hour or few; far out a search party, most of
    // a day and some of the camps' trust. Either pulls the truck back onto the trail, righted and dug out, and leaves it
    // a few litres (never a dead end: no Marks, a full slate and nothing to trade still get the truck going again).
    void passer_by(const TowQuote &q)
    {
        static const char *const WHO[NREGIONS] = {"forester", "shepherd", "prospector", "ranger"};
        const bool near = q.off < NEAR_TRAIL;
        const float hours = near ? 2 + 2 * q.off / NEAR_TRAIL + 2 * rng_.f() : 6 + 4 * rng_.f();
        tod_ = fmodf(tod_ + hours / 24, 1);
        V3 at;
        off_trails(truck_.p, &at);
        V3 way{0, 0, 1};
        world_.trail_distance(at.x, at.z, &way);
        float level;
        for (int k = 1; k < 24 && world_.water(at.x, at.z, &level) && level - world_.ground(at.x, at.z) > 0.3f; ++k) {  // (not in a ford)
            at = at + way * (3.f * float(k) * ((k & 1) ? 1.f : -1.f));
        }
        if (!near) {
            rep_ = std::max(0, rep_ - SEARCH_REP);
        }
        truck_.place({at.x, world_.ground(at.x, at.z) + 1.2f, at.z}, atan2f(way.x, way.z));
        truck_.winch_on = false;
        for (VehicleWheel &w : truck_.wheel) {
            w.sink = 0;
        }
        eye_set_ = false;
        last_top_ = -1, crest_wait_ = crest_t_ = crest_ = 0;
        fuel_ = std::max(fuel_, 3.f);
        const int h = std::max(1, int(hours + 0.5f));
        if (near) {
            toast("A %s comes by after %d hour%s and pulls you back onto the trail", WHO[std::clamp(region_at(at.z), 0, NREGIONS - 1)], h, h == 1 ? "" : "s");
        } else {
            toast("The search party finds you after %d hours and brings you to the trail (-%d rep)", h, SEARCH_REP);
        }
        events_ |= EV_CLUNK | EV_SAVE;
    }

    // Fuel, cans and repairs, as far as the Marks go (the camp helps a broke driver out).
    void service()
    {
        const int before = marks_, owed_before = owed_;
        if (marks_ < 15 && fuel_ < 10) {  // broke: enough to get going, on the slate
            owed_ = std::min(slate_max(), owed_ + int((10 - fuel_) * fuel_price() + 0.5f));
            fuel_ = 10;
        }
        if (marks_ < 40 && condition_ < 0.25f) {
            owed_ = std::min(slate_max(), owed_ + int((0.25f - condition_) * repair_rate() + 0.5f));
            condition_ = 0.25f;
        }
        const int fuel_paid = std::min(marks_, fuel_cost());
        fuel_ = std::min(tank(), fuel_ + float(fuel_paid) / fuel_price());
        if (fuel_ >= tank() - 0.5f) {
            fuel_ = tank(), cans_ = cans_max();
        }
        marks_ -= fuel_paid;
        const int fix = std::min(marks_, repair_cost());  // (by the truck's worth: its parts are mended too)
        condition_ = std::min(1.f, condition_ + float(fix) / repair_rate());
        marks_ -= fix;
        const int kits = std::min(marks_ / kit_price(), 2 - kits_);  // repair kits, two at most (after fuel and repairs)
        kits_ += kits, marks_ -= kits * kit_price();
        anchors_ = std::max(anchors_, 2);  // the stakes put back in the truck, and the jacks
        jacks_ = 2;
        if (owed_ > owed_before) {
            toast("The camp helps out: %d Marks on your slate", owed_ - owed_before);
        } else if (before == marks_) {
            toast("The camp sorts you out");
        } else {
            toast("Filled up and fixed: -%d Marks", before - marks_);
        }
        events_ |= EV_POWER;
    }

    // Marks earned: half goes to what is owed to the camps first.
    void earn(int m)
    {
        lifetime_ += m;
        if (owed_ > 0) {
            const int pay = std::min(owed_, owed_ >= slate_max() ? m : m / 2);  // at the limit, all of it
            owed_ -= pay, m -= pay;
        }
        marks_ += m;
    }
    // What a camp does for a broke driver it adds to the slate.
    // What is paid now, the rest on the slate (help when broke), never more than slate_max() owed.
    void spend(int cost)
    {
        const int paid = std::min(marks_, cost);
        marks_ -= paid;
        owed_ = std::min(slate_max(), owed_ + cost - paid);
    }

    void region_complete(int reg)
    {
        int have = 0, all = 0;
        for (int s = 0; s < world_.site_count(); ++s) {
            if (world_.site(s).region == reg && world_.site(s).kind != CAMP) {
                ++all;
                have += int(found_ >> s & 1);
            }
        }
        if (have == all) {
            const int bonus = int(400 * REGION_PAY[reg]);
            earn(bonus);
            rep_ += 40;
            toast("%s logbook complete: +%d Marks", region_name(reg), bonus);
            events_ |= EV_LEVEL;
        }
    }

    // ---- jobs --------------------------------------------------------------------------------------
    void make_offers(int camp)
    {
        const int open = open_regions();
        float road[MAX_SITES];  // (the way by trail from here: a job round a ravine pays for the long way)
        world_.road_from(world_.site(camp).p, road);
        for (int k = 0; k < 3; ++k) {
            Rng r(world_.seed() ^ uint32_t(camp * 7919) ^ uint32_t(jobs_done_ * 104729) ^ uint32_t(k * 31 + 1));
            r.next();
            Job j;
            j.from = uint8_t(camp);
            const int type = k == 0 ? J_DELIVER : k == 1 ? (r.f() < 0.6f ? J_SCOUT : J_DELIVER) : (r.f() < 0.55f ? J_RECOVER : r.f() < 0.5f ? J_SCOUT : J_DELIVER);
            const Site &from = world_.site(camp);
            // a target in an open region (the same one, mostly); first, a cabin that wants supplies
            int best = -1;
            if (k == 0) {
                float cd = 1e9f;
                for (int s = 0; s < world_.site_count(); ++s) {
                    const Site &c = world_.site(s);
                    const float d = flat_dist(c.p, from.p) + (c.region == from.region ? 0.f : 500.f);
                    if (c.kind == CABIN && !(restored_ >> s & 1) && c.region < open && s != camp && d < cd) {
                        cd = d, best = s;
                    }
                }
            }
            for (int tries = 0; tries < 40 && best < 0; ++tries) {
                const int t = r.below(world_.site_count());
                const Site &to = world_.site(t);
                if (t == camp || to.region >= open || (r.f() < 0.7f && to.region != from.region && tries < 20)) {
                    continue;
                }
                const float d = flat_dist(to.p, from.p);
                if (type == J_DELIVER && to.kind != CAMP && to.kind != CABIN && to.kind != TOWER) {
                    continue;
                }
                if (type == J_SCOUT && (to.kind == CAMP || (found_ >> t & 1))) {
                    continue;
                }
                if (type == J_RECOVER && (to.kind == CAMP || d < 50)) {
                    continue;
                }
                bool taken = false;  // one offer a place
                for (int o = 0; o < k; ++o) {
                    taken = taken || (offers_[o].kind != J_NONE && offers_[o].to == t);
                }
                if (taken) {
                    continue;
                }
                best = t;
            }
            if (best < 0) {
                offers_[k] = Job{};
                continue;
            }
            const Site &to = world_.site(best);
            // (by the trail's way when that is longer: round a ravine, a wall; a trip over a pass pays as a long one, no more)
            const float d = std::min(std::max(flat_dist(to.p, from.p) * 1.3f, 0.85f * road[best]), 560.f);
            const float mult = REGION_PAY[std::max<int>(to.region, from.region)];
            j.kind = uint8_t(type), j.to = uint8_t(best);
            switch (type) {
            case J_DELIVER:
                j.crates = uint8_t(1 + r.below(std::min(4, crates_max())));
                j.fragile = r.f() < 0.3f;
                j.pay = int((50 + 0.78f * d) * (1 + 0.3f * float(j.crates - 1)) * mult * (j.fragile ? 1.3f : 1));
                j.rep = int(6 + d / 40 + float(j.crates) * 2);
                break;
            case J_RECOVER:
                j.pay = int((95 + 0.85f * d) * mult);
                j.rep = int(9 + d / 40);
                break;
            default:  // scout
                j.pay = int((50 + 0.72f * d) * mult);
                j.rep = int(7 + d / 45);
            }
            offers_[k] = j;
        }
    }

    void describe(const Job &j, char *out, int cap, char *note, int ncap) const
    {
        const char *to = site_name(world_.site(j.to).name);
        const float d = flat_dist(world_.site(j.to).p, truck_.p);
        switch (j.kind) {
        case J_DELIVER:
            if (world_.site(j.to).kind == CABIN && !(restored_ >> j.to & 1)) {
                snprintf(out, size_t(cap), "Supplies %d/%d: %s", supplies_[j.to] + 1, CABIN_LOADS, to);  // (short: a row shows ~30 letters)
            } else {
                snprintf(out, size_t(cap), "%s%d crate%s: %s", j.fragile ? "Fragile " : "", j.crates, j.crates > 1 ? "s" : "", to);
            }
            break;
        case J_SCOUT:
            snprintf(out, size_t(cap), "Scout %s", to);
            break;
        case J_RECOVER:
            snprintf(out, size_t(cap), "Stuck truck: %s", to);
            break;
        default:
            snprintf(out, size_t(cap), "No job");
        }
        snprintf(note, size_t(ncap), "+%d · %d m", j.pay, int(d));
    }

    void take_job(const Job &j)
    {
        job_ = j;
        job_.time = 0, job_.value = 1;
        place_stranded();
        char d[48], n[24];
        describe(job_, d, sizeof(d), n, sizeof(n));
        toast(job_.kind == J_RECOVER ? "%s: follow the compass, paid once it's pulled free" : "%s: follow the compass, paid on arrival", d);
        events_ |= EV_POWER | EV_SAVE;
    }

    void finish_job()
    {
        int pay = job_.pay;
        if (job_.kind == J_DELIVER) {
            pay = int(float(pay) * job_.value);
        }
        earn(pay);
        const int rep = int(float(job_.rep) * REGION_PAY[world_.site(job_.to).region] + 0.5f);
        rep_ += rep;
        ++jobs_done_;
        const int before = world_.open_regions;
        done_ = job_, done_pay_ = pay, done_rep_ = rep;
        // what it opened, said on its card (a message posted as a card comes up is lost behind it)
        done_news_[0] = 0, done_news_icon_ = ICON_NONE;
        const int to = job_.to;
        const Site &dest = world_.site(to);
        if (job_.kind == J_DELIVER && dest.kind == CABIN && !(restored_ >> to & 1)) {  // a cabin's supplies: three loads open it again
            supplies_[to] = uint8_t(std::min(CABIN_LOADS, supplies_[to] + 1));
            if (supplies_[to] >= CABIN_LOADS) {
                restored_ |= uint64_t(1) << to;
                camp_ = to;
                rep_ += 15;
                reveal(dest.p, 220);
                snprintf(done_news_, sizeof(done_news_), "Open again: %s", site_name(dest.name));
                snprintf(done_news_sub_, sizeof(done_news_sub_), "A base now: fuel, repairs, travel, rest");
                done_news_icon_ = ICON_HOUSE;
                events_ |= EV_LEVEL | EV_FANFARE;
                moment_t_ = 12;
            } else {
                snprintf(done_news_, sizeof(done_news_), "Supplies in: %d of %d loads", supplies_[to], CABIN_LOADS);
                snprintf(done_news_sub_, sizeof(done_news_sub_), "Bring the rest, and %s opens again", dest.kind == CABIN ? "the cabin" : "it");
                done_news_icon_ = ICON_CRATE;
            }
        }
        job_ = Job{};
        world_.open_regions = open_regions();
        if (world_.open_regions > before) {  // (the bigger news wins the card's line; the other is said after it)
            if (done_news_[0]) {
                toast("%s", done_news_);
            }
            snprintf(done_news_, sizeof(done_news_), "The pass to %s is open!", region_name(world_.open_regions - 1));
            snprintf(done_news_sub_, sizeof(done_news_sub_), "New land to cross: the map shows the way");
            done_news_icon_ = ICON_PEAK;
            events_ |= EV_FANFARE;
        }
        if (bot_ || demo_) {
            toast("%s: +%d Marks, +%d rep", done_.kind == J_DELIVER ? "Delivered" : done_.kind == J_RECOVER ? "Pulled free" : "Scouted", pay, rep);
            if (done_news_[0]) {
                toast("%s", done_news_);
            }
        } else {  // (done: a card says so, with a fanfare and the music's moment; after any card already up)
            done_card_ = true;
            moment_t_ = std::max(moment_t_, 7.f);
            events_ |= EV_FANFARE;
            if (!menu_.open && !map_open_) {
                done_card_ = false;
                open_menu(M_DONE);
            }
        }
        events_ |= EV_LEVEL | EV_SAVE;
    }

    // A delivery's load knocked about: its worth (the pay's share) down by k, twice for a fragile one, never below 30%;
    // told now and then (the gauge shows it the rest of the time).
    void knock_cargo(float k)
    {
        if (job_.kind != J_DELIVER || demo_) {
            return;
        }
        const float before = job_.value;
        job_.value = std::max(0.3f, job_.value - k * (job_.fragile ? 1.8f : 1.f));
        cargo_lost_ += before - job_.value;
        if (cargo_lost_ >= 0.05f && cargo_wait_ <= 0) {
            toast(job_.value < 0.6f ? "The load is in a bad way: %d%% of the pay left. Drive gently" : "The load took a knock: %d%% of the pay", int(job_.value * 100 + 0.5f));
            cargo_lost_ = 0, cargo_wait_ = 6;
        }
    }

    // Salvage: an old wreck hooked on the winch is dragged out of where it settled (about four seconds of the cable
    // straining), then rides on a strap 6 m behind the truck, heavy (the truck slower, thirstier) to any camp, where it
    // is sold for scrap and what was left in it: a paint not in the shop, or a part.
    void salvage(float dt)
    {
        if (tow_ < 0) {
            if (!salvage_hint_ && !bot_ && !demo_) {  // (once: what a wreck is good for)
                for (int s = 0; s < world_.site_count(); ++s) {
                    if (world_.site(s).kind == WRECK && !(salvaged_ >> s & 1) && flat_dist(world_.site(s).p, truck_.p) < 14 && fabsf(truck_.speed()) < 3) {
                        salvage_hint_ = true;
                        toast("An old wreck: hook the winch on, drag it free, and tow it to a camp to salvage it");
                        break;
                    }
                }
            }
            return;
        }
        if (!tow_free_) {
            if (!truck_.winch_on) {
                tow_ = -1;
                return;
            }
            const V3 hook = truck_.at(truck_.winch_mount);
            if (truck_.tension > 0.3f * truck_.winch_force || (truck_.reeling && flat_dist(tow_p_, hook) < 3.f)) {
                tow_pull_ += dt / 4.f;
                const V3 to{hook.x - tow_p_.x, 0, hook.z - tow_p_.z};
                const float l = length(to);
                if (l > 3.f) {
                    tow_p_ = tow_p_ + to * (0.35f * dt / l);
                    tow_p_.y = world_.ground(tow_p_.x, tow_p_.z);
                }
                truck_.anchor = tow_p_ + V3{0, 0.6f, 0};
                if (fx_.rng.f() < dt * 8) {
                    fx_.emit(FX_GRIT, tow_p_ + V3{0, 0.2f, 0}, V3{fx_.rng.range(-1, 1), fx_.rng.range(1, 3), fx_.rng.range(-1, 1)}, 0.04f, 0.8f,
                             world_.surface_look(uint8_t(GROUND + NMATS * region_at(tow_p_.z))).soil);
                }
            }
            if (tow_pull_ >= 1) {
                tow_free_ = true;
                truck_.winch_on = truck_.reeling = false;
                const int c = world_.nearest_camp(tow_p_);
                toast("It's free! Tow it to a camp%s%s: the compass shows the way", c >= 0 ? ": " : "", c >= 0 ? site_name(world_.site(c).name) : "");
                events_ |= EV_POWER | EV_CLUNK;
            }
            return;
        }
        // on the strap: it follows 6 m behind the hitch, turned to the truck, sliding over the ground
        const V3 hitch = truck_.at({0, 0.4f, -2.3f});
        V3 d{tow_p_.x - hitch.x, 0, tow_p_.z - hitch.z};
        const float l = length(d);
        if (l > 6) {
            tow_p_ = hitch + d * (6 / l);
        }
        tow_p_.y = world_.ground(tow_p_.x, tow_p_.z);
        tow_yaw_ = atan2f(hitch.x - tow_p_.x, hitch.z - tow_p_.z);
        if (fabsf(truck_.speed()) > 1.5f && fx_.rng.f() < dt * 6) {  // (dust from it dragging)
            fx_.emit(FX_DUST, tow_p_ + V3{0, 0.2f, 0}, V3{fx_.rng.range(-0.5f, 0.5f), 0.6f, fx_.rng.range(-0.5f, 0.5f)}, 0.3f, 1.4f,
                     world_.surface_look(uint8_t(GROUND + NMATS * region_at(tow_p_.z))).soil, 1, 0.5f);
        }
        const int c = world_.nearest_camp(tow_p_);
        if (c >= 0 && flat_dist(world_.site(c).p, tow_p_) < 20 && fabsf(truck_.speed()) < 3) {  // hauled in
            const Site &camp = world_.site(c);
            const float hauled = flat_dist(tow_from_, camp.p);
            int pay = int((180 + 0.7f * std::min(hauled, 600.f)) * REGION_PAY[std::max<int>(region_at(tow_from_.z), camp.region)]);
            done_prize_[0] = 0;
            int got = 0;
            for (int k = SHOP_LIVERIES; k < NLIVERIES; ++k) {
                got += int(owned_ >> k & 1);
            }
            if (got < NLIVERIES - SHOP_LIVERIES) {  // a paint not in the shop, found in its cab
                const int lv = SHOP_LIVERIES + got;
                owned_ |= 1 << lv;
                snprintf(done_prize_, sizeof(done_prize_), "%s paint (in the paint shop)", livery(lv).name);
            } else {
                int part = -1;  // or a part off it: the next tier of whichever costs least (to the second tier)
                for (int k = 0; k < NPARTS; ++k) {
                    if (tiers_[k] < 2 && (part < 0 || PARTS[k].price[tiers_[k] + 1] < PARTS[part].price[tiers_[part] + 1])) {
                        part = k;
                    }
                }
                if (part >= 0) {
                    ++tiers_[part];
                    apply_parts();
                    snprintf(done_prize_, sizeof(done_prize_), "%s fitted", part_what(part, tiers_[part]));
                } else {
                    pay = pay * 3 / 2;
                }
            }
            earn(pay);
            rep_ += 6;
            salvaged_ |= uint64_t(1) << tow_;
            done_ = Job{};
            done_.kind = 5, done_.to = uint8_t(c), done_.from = uint8_t(tow_), done_pay_ = pay, done_rep_ = 6;
            tow_ = -1, tow_free_ = false;
            camp_ = c;
            moment_t_ = std::max(moment_t_, 7.f);
            events_ |= EV_FANFARE | EV_SAVE;
            if (!menu_.open && !map_open_) {
                open_menu(M_DONE);
            } else {
                done_card_ = true;
            }
        }
    }

    // ---- the player's taps -------------------------------------------------------------------------
    void action()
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
                toast("No jack left: a tow, or the winch to a tree");
                open_menu(M_FIELD);
                return;
            }
            --jacks_;
            flips_ = std::min(flips_ + 1, 9999);
            // where it can stand: a spot within 16 m (facing as it lay or across) whose ground under all of the
            // truck, rocks included, is level enough and dry, the nearest and most level, about as high as where it
            // lies (never up a bank, a free climb, nor down a cliff) and clear of trunks; set down above the highest
            // of it and settled (never into a bank or a rock: the body would be thrown out of it)
            const float yaw0 = atan2f(truck_.bz.x, truck_.bz.z);
            V3 at = truck_.p;
            float yaw = yaw0, top = world_.ground(at.x, at.z), best = 1e9f;
            const float g0 = top;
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
                for (float r = (a < 0 ? 0.f : 1.5f); r <= (a < 0 ? 0.f : 16.f); r += 1.5f) {
                    const float x = truck_.p.x + (a < 0 ? 0 : sinf(float(a) * TAU / 16) * r), z = truck_.p.z + (a < 0 ? 0 : cosf(float(a) * TAU / 16) * r);
                    float lv;
                    if (r >= best || world_.water(x, z, &lv)) {
                        continue;
                    }
                    const float near = r + (trunk(x, z) ? 12.f : 0.f);
                    for (int turn = 0; turn < 2; ++turn) {
                        const float y = yaw0 + float(turn) * PI / 2, cy = cosf(y), sy = sinf(y);
                        float lo = 1e9f, hi = -1e9f;
                        for (int k = 0; k < 8; ++k) {  // its four wheels and the four corners of its body
                            const float fx = (k & 1) ? 1.f : -1.f, fz = k < 4 ? ((k & 2) ? 1.45f : -1.45f) : ((k & 2) ? 2.3f : -2.3f);
                            const float h = world_.touch(x + fx * cy + fz * sy, z + fz * cy - fx * sy).h;
                            lo = std::min(lo, h), hi = std::max(hi, h);
                        }
                        const float cost = near + (hi - lo > 0.85f ? 6.f : 0.f) + 10 * std::max(0.f, hi - g0 - 1) + 1.5f * std::max(0.f, g0 - hi - 2);
                        if (hi - lo < 1.3f && cost < best) {
                            best = cost, at = {x, 0, z}, yaw = y, top = hi;
                        }
                    }
                }
            }
            if (best > 1e8f) {  // (nowhere near level enough: where it lies, set down high and let it settle)
                top = world_.ground(at.x, at.z) + 0.6f;
            }
            truck_.place({at.x, top + 1.1f, at.z}, yaw);
            truck_.v = truck_.w = V3{0, 0, 0};
            for (int k = 0; k < 90; ++k) {
                truck_.step(STEP, world_);
            }
            truck_.v = truck_.w = V3{0, 0, 0};
            condition_ = std::max(0.f, condition_ - 0.05f * armour());
            rolled_ = false;
            ch_clean_ = false;
            toast("Back on its wheels: %d jack%s left", jacks_, jacks_ == 1 ? "" : "s");
            return;
        }
        const int base = nearest_base(truck_.p);
        const float base_d = base >= 0 ? flat_dist(world_.site(base).p, truck_.p) : 1e9f;
        if (photo()) {  // an animal in the middle of the view: its photo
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
                    toast("%s: %d flags. No righting, no going back: a clean run pays half again", trail_name(t), ch.n - 1);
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

    void button(int b)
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
            low_ = !low_;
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
            air_down_ = !air_down_;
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
    bool find_anchor(V3 *out) const
    {
        const V3 hook = truck_.p;
        const float reach = winch_reach();
        float best = 1e9f;
        auto consider = [&](V3 p, float closest = 3) {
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
                best = score, *out = p;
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
                if (t && t->kind != 3) {
                    consider(t->base + V3{0, 0.8f, 0});
                }
            }
        }
        const int RC = int(reach / CELL) + 1;
        const int ci = int(floorf(truck_.p.x / CELL)), cj = int(floorf(truck_.p.z / CELL));
        for (int j = cj - RC; j <= cj + RC; j += 1) {
            for (int i = ci - RC; i <= ci + RC; i += 1) {
                const CellInfo &c = const_cast<World &>(world_).cell(i, j);
                if (c.rock && c.rk.r > 0.6f) {
                    consider(c.rk.c + V3{0, c.rk.ry * 0.8f, 0});
                }
            }
        }
        return best < 1e8f;
    }

    // The cable on: the front winch, or the rear hook for an anchor behind; reeling in.
    void hook_to(V3 anchor)
    {
        truck_.winch_mount = dot(anchor - truck_.p, truck_.bz) < -0.5f ? V3{0, 0.25f, -2.2f} : V3{0, 0.2f, 2.15f};
        truck_.anchor = anchor;
        truck_.cable = length(anchor - truck_.at(truck_.winch_mount));
        truck_.winch_on = truck_.reeling = true;
        events_ |= EV_CLUNK;
    }

    // Tap: hook and reel in; tap: hold (it takes up slack, and lets cable out as
    // you drive away from the anchor: a belay down a slope); tap: unhook.
    void winch()
    {
        if (truck_.winch_on && truck_.reeling && !pulling()) {
            truck_.reeling = false;
            events_ |= EV_CLUNK;
            toast("Holding: drive away to let cable out");
            return;
        }
        if (truck_.winch_on) {
            truck_.winch_on = truck_.reeling = false;
            hooked_ = -1, stranded_hooked_ = false;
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
        if (!find_anchor(&anchor)) {
            toast("Nothing to winch to within %d m: look round, or drive a stake in", int(reach));
            return;
        }
        hook_to(anchor);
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
        toast("%s", hooked_ >= 0 ? "Hooked the meteorite: hold still while it winches out" : "Winching: drive gently with it");
    }

    // ---- menus -------------------------------------------------------------------------------------
    void row(int i, bool enabled, const char *note, const char *fmt, ...) __attribute__((format(printf, 5, 6)))
    {
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(menu_.row[i], sizeof(menu_.row[i]), fmt, ap);
        va_end(ap);
        snprintf(menu_.note[i], sizeof(menu_.note[i]), "%s", note);
        menu_.enabled[i] = enabled;
        menu_.rows = std::max(menu_.rows, i + 1);
    }
    // A row's picture, and a second line saying what it is for (and its tiers, as pips).
    void deco(int i, uint8_t icon, const char *sub = "", int have = -1, int of = 0)
    {
        menu_.icon[i] = icon;
        snprintf(menu_.sub[i], sizeof(menu_.sub[i]), "%s", sub);
        menu_.pips[i] = have >= 0 ? uint8_t(std::min(have, 15) | std::min(of, 15) << 4) : 0;
    }

    void open_menu(MenuKind k)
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
                snprintf(menu_.body, sizeof(menu_.body), "%s  ·  %d Marks (owing %d)  ·  %s rep\nFuel %d of %d L  ·  Truck %d%%", region_name(c.region), marks_,
                         owed_, rp, int(fuel_), int(tank()), int(condition_ * 100 + 0.5f));
            } else {
                snprintf(menu_.body, sizeof(menu_.body), "%s  ·  %d Marks  ·  %s rep\nFuel %d of %d L  ·  Truck %d%%", region_name(c.region), marks_, rp,
                         int(fuel_), int(tank()), int(condition_ * 100 + 0.5f));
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
                    snprintf(note, sizeof(note), "%d Marks", cost);
                }
                row(1, cost > 0 && (marks_ > 0 || help), note, "Refuel and repair");
                char sub[48];  // (what it comes to: the litres it takes, mending by the truck's worth, the kits)
                if (cost > 0) {
                    snprintf(sub, sizeof(sub), "Fuel %d  ·  mending %d  ·  kits %d", fuel_cost(), repair_cost(), (2 - kits_) * kit_price());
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
                deco(4, ICON_MOON, night ? "Sleep through the dark" : "Wait for the lamps and stars");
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
            }
            for (int i = 0; i < 3; ++i) {
                char d[40], n[20];
                if (offers_[i].kind == J_NONE) {
                    row(i, false, "", "No work here");
                    deco(i, ICON_JOB);
                    continue;
                }
                describe(offers_[i], d, sizeof(d), n, sizeof(n));
                row(i, job_.kind == J_NONE, n, "%s", d);
                {
                    static const uint8_t JOB_ICON[5] = {ICON_JOB, ICON_CRATE, ICON_PIN, ICON_FLAG, ICON_HOOK};
                    static const char *const JOB_FOR[5] = {"", "Crates to carry there: drive gently", "Find the place: paid when you get there",
                                                           "", "A truck stuck out there: winch it free"
                                                          };
                    deco(i, JOB_ICON[offers_[i].kind % 5], JOB_FOR[offers_[i].kind % 5]);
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
            snprintf(menu_.title, sizeof(menu_.title), "Garage  ·  %d Marks", marks_);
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
            snprintf(menu_.title, sizeof(menu_.title), "Paint shop  ·  %d Marks", marks_);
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
            deco(5, ICON_NEXT, k == M_PAINT ? "" : "Your own, from the camera");
            snprintf(menu_.close, sizeof(menu_.close), "Back");
            break;
        }
        case M_PAINT3: {  // a colour of your own: held up to the camera module, the truck painted it
            snprintf(menu_.title, sizeof(menu_.title), "Paint shop  ·  %d Marks", marks_);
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
            snprintf(menu_.body, sizeof(menu_.body), "%d of %d trails  ·  %d of %d summits  ·  %d of %d crates  ·  %d meteorites  ·  %d jobs  ·  %.1f km  ·  %d rep",
                     trails, world_.challenge_count(), popcount(summits_), world_.landform_count(), popcount(crates_), World::CRATES, meteors_got_, jobs_done_,
                     double(distance_ / 1000), rep_);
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
            deco(5, ICON_FLAG, "A new land, rougher: or all from scratch");
            snprintf(menu_.close, sizeof(menu_.close), "Back");
            break;
        }
        case M_RECORDS: {  // how far along: the achievements, the album, the numbers
            snprintf(menu_.title, sizeof(menu_.title), "Records \xC2\xB7 %d%% done", progress() / 10);
            menu_.title_icon = ICON_BOOK;
            snprintf(menu_.body, sizeof(menu_.body), "%.1f km driven, %.1f by night  \xC2\xB7  %d jobs  \xC2\xB7  %d Marks earned  \xC2\xB7  %d winched  \xC2\xB7  %d tows",
                     double(distance_ / 1000), double(night_m_ / 1000), jobs_done_, lifetime_, hooks_, tows_);
            snprintf(note, sizeof(note), "%d of %d", popcount(feats_), int(NFEATS));
            row(0, true, note, "Achievements");
            deco(0, ICON_FLAG, "Kept with you from land to land");
            snprintf(note, sizeof(note), "%d of %d", popcount(photos_), int(NSPECIES));
            row(1, true, note, "Album: the animals");
            deco(1, ICON_CAMERA, "Seen and photographed");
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
        case M_ALBUM: {  // the animals by name, two a row: seen, photographed, or not yet
            snprintf(menu_.title, sizeof(menu_.title), "Album");
            menu_.title_icon = ICON_CAMERA;
            snprintf(menu_.body, sizeof(menu_.body), "%d of %d seen, %d photographed. Centre one in the view and tap for its photo. Tap a row: where they live",
                     popcount(species_), int(NSPECIES), popcount(photos_));
            for (int r = 0; r < (NSPECIES + 1) / 2; ++r) {
                const int a = 2 * r, b = 2 * r + 1;
                auto state = [&](int k) {
                    return photos_ >> k & 1 ? "photo" : species_ >> k & 1 ? "seen" : "-";
                };
                auto name = [&](int k) {
                    return species_ >> k & 1 ? SPECIES_SHORT[k] : "???";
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
            for (int k = 0; k + 1 < n && k / 2 < 4; k += 2) {
                const bool a = found_ >> places[k] & 1, b = found_ >> places[k + 1] & 1;
                snprintf(note, sizeof(note), "%d of 2", int(a) + int(b));
                row(k / 2, false, note, "%s  ·  %s", a ? site_name(world_.site(places[k]).name) : "???", b ? site_name(world_.site(places[k + 1]).name) : "???");
                deco(k / 2, ICON_PIN);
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
            snprintf(menu_.title, sizeof(menu_.title), "Garage  ·  %d Marks", marks_);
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
            snprintf(menu_.title, sizeof(menu_.title), "Trucks \xC2\xB7 %d Marks", marks_);
            menu_.title_icon = ICON_TRUCK;
            if (truck_peek_ >= 0 && truck_peek_ < NTRUCKS && truck_peek_ != vehicle_) {  // (a row tapped once: that truck, before it is bought or driven)
                const TruckInfo &T = TRUCKS[truck_peek_];
                const int len = snprintf(menu_.body, sizeof(menu_.body), "The %s: %s.", T.name, T.what);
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
                // (the one driven: what is on the card above; its row says how parts go between trucks)
                deco(t, ICON_TRUCK, t == vehicle_ ? "Keeps its parts; new ones get the first tier" : TRUCKS[t].what);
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
            row(1, q.camp >= 0 && short_by > 0 && short_by <= room, short_by > 0 ? note : "", "Pay what you have, owe the rest");
            deco(1, ICON_JOB, short_by > room ? "More than the camps will put on the slate" : "Half of all you earn pays it off");
            const int p = short_by > 0 ? part_for(short_by) : -1;
            if (p >= 0) {
                snprintf(note, sizeof(note), "worth %d", part_trade(p));
                row(2, q.camp >= 0 && marks_ + part_trade(p) + room >= q.cost, note, "Hand over the %s", tier_name(p, tiers_[p]));
                char sub[48];
                snprintf(sub, sizeof(sub), "%s back to %s", PARTS[p].name, tier_name(p, tiers_[p] - 1));
                deco(2, PART_ICON[p], sub);
            } else {
                row(2, false, "", "Hand over a part");
                deco(2, ICON_WRENCH, short_by > 0 ? "Nothing fitted worth taking" : "Only when the Marks don't cover it");
            }
            // (help for nothing only when the Marks don't cover the tow: else the tow truck, or the winch and the stakes)
            if (q.off < NEAR_TRAIL) {
                row(3, short_by > 0, short_by > 0 ? "free" : "", "Wait for someone passing");
                deco(3, ICON_MOON, short_by > 0 ? "Hours go by; pulled back onto the trail" : "When the Marks don't cover a tow");
            } else {
                snprintf(note, sizeof(note), "-%d rep", SEARCH_REP);
                row(3, short_by > 0, short_by > 0 ? note : "", "Radio for a search party");
                deco(3, ICON_MOON, short_by > 0 ? "Most of a day; they bring you to the trail" : "When the Marks don't cover a tow");
            }
            snprintf(menu_.close, sizeof(menu_.close), "Back");
            break;
        }
        case M_CONFIRM:
            snprintf(menu_.title, sizeof(menu_.title), "A new expedition?");
            snprintf(menu_.body, sizeof(menu_.body), "A new land to cross: new places, trails, crates and cabins, the passes closed again.");
            menu_.title_icon = ICON_FLAG;
            row(0, true, "", "A new land, same trucks");
            deco(0, ICON_PEAK, "Rougher: more mud, rock and ravines");
            row(1, true, "", "Start over from scratch");
            deco(1, ICON_CLOSE, "The trucks and Marks go too");
            snprintf(menu_.close, sizeof(menu_.close), "Not now");  // (short: the band's button holds ~10 letters)
            break;
        default:
            break;
        }
        if (confirm_menu_ == k && confirm_row_ >= 0 && confirm_row_ < MENU_ROWS && wall_ - confirm_at_ < 5) {  // a dear purchase waiting: the row says so
            snprintf(menu_.note[confirm_row_], sizeof(menu_.note[0]), "Tap again: buy");
        }
    }

    void choose(int c)
    {
        const MenuKind k = menu_kind_;
        if (c == -2) {  // closed: back a level
            open_menu(k == M_JOBS || k == M_HUB || k == M_LOG || k == M_TRAVEL ? M_CAMP
                      : k == M_GARAGE || k == M_GARAGE2 || k == M_PAINT || k == M_PAINT2 || k == M_PAINT3 || k == M_TRUCKS ? M_HUB
                      : k == M_CONFIRM || k == M_LOGR || k == M_RECORDS   ? M_LOG
                      : k == M_ALBUM || k == M_FEATS                       ? M_RECORDS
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
                tod_ = night ? 0.27f : 0.73f;
                weather_wait_ = 0;  // the weather may have turned
                if (storm_t_ >= 0) {  // (sat out at the camp: the storm has blown over)
                    storm_t_ = -1, storm_wait_ = rng_.range(1.f, 3.f) * DAY, weather_.storm = 0, weather_goal_ = Weather{};
                    toast("You wait out the %s at the camp: it has blown over", storm_name());
                    break;
                }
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
            open_menu(c == 0 ? M_FEATS : c == 1 ? M_ALBUM : M_RECORDS);
            return;
        case M_FEATS:
            feat_page_ = c == 5 ? (feat_page_ + 1) % ((NFEATS + 4) / 5) : feat_page_;
            open_menu(M_FEATS);
            return;
        case M_ALBUM:
            if (c >= 0 && c < (NSPECIES + 1) / 2) {  // where a row's animals live (the one not yet photographed first)
                const int k = 2 * c + 1 < NSPECIES && (photos_ >> (2 * c) & 1) ? 2 * c + 1 : 2 * c;
                static const int8_t HOME[NSPECIES][2] = {{PINE, AUTUMN}, {PINE, AUTUMN}, {AUTUMN, -1}, {DESERT, -1}, {DESERT, -1}, {SNOW, -1}, {SNOW, -1}};
                const bool nights = k == FOX || k == COYOTE || k == HARE;
                char where[48];
                snprintf(where, sizeof(where), "%s%s%s", region_name(HOME[k][0]), HOME[k][1] >= 0 ? " and " : "", HOME[k][1] >= 0 ? region_name(HOME[k][1]) : "");
                toast("%s lives in %s%s", species_ >> k & 1 ? SPECIES_SHORT[k] : "Something not yet seen", where, nights ? ", out by day and night" : ", out by day");
            }
            open_menu(M_ALBUM);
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
                tod_ = fmodf(tod_ + 0.08f, 1.f);
                spawn_at_camp(camp_);
                toast("Travelled to %s", site_name(world_.site(camp_).name));
                events_ |= EV_SAVE;
                open_menu(M_NONE);
                return;
            }
            open_menu(M_TRAVEL);
            return;
        case M_CONFIRM:
            if (c == 0) {
                new_land();
            } else if (c == 1) {
                new_expedition(FIRST_LAND ^ (uint32_t(jobs_done_ + 1) * 2654435761u) ^ uint32_t(lifetime_));
                toast("A new expedition: a new land awaits");
                events_ |= EV_SAVE;
            }
            open_menu(M_NONE);
            return;
        case M_TOW: {
            const TowQuote q = tow_quote(truck_.p, truck_.by.y < 0.4f, deepest_sink());
            const int room = std::max(0, slate_max() - owed_), short_by = q.cost - marks_, before = marks_, owed_before = owed_;
            if (q.camp < 0) {
                break;
            }
            if (c == 3) {
                if (short_by > 0) {
                    passer_by(q);
                    open_menu(M_NONE);
                    return;
                }
                break;
            }
            char part[32] = "";
            if (c == 0 && short_by <= 0) {
                marks_ -= q.cost;
            } else if (c == 1 && short_by > 0 && short_by <= room) {
                marks_ = 0, owed_ += short_by;
            } else if (c == 2 && short_by > 0) {
                const int p = part_for(short_by);
                if (p < 0 || marks_ + part_trade(p) + room < q.cost) {
                    break;
                }
                snprintf(part, sizeof(part), "%s", tier_name(p, tiers_[p]));
                const int bill = q.cost - std::min(q.cost, part_trade(p)), paid = std::min(marks_, bill);  // (the part first: the Marks kept)
                marks_ -= paid, owed_ += bill - paid;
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
                    const Challenge &ch = world_.challenge(ch_);
                    const V3 a = ch.flag[ch_next_ - 1], b = ch.flag[ch_next_];
                    truck_.place({a.x, world_.ground(a.x, a.z) + 1.2f, a.z}, atan2f(b.x - a.x, b.z - a.z));
                    truck_.winch_on = false;
                    eye_set_ = false;
                    ch_clean_ = false;
                    last_top_ = -1, crest_wait_ = crest_t_ = crest_ = 0;  // (set down again: no crest held off)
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
    bool confirmed(int menu, int row, int price, const char *what)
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
    void toast(const char *fmt, ...) __attribute__((format(printf, 2, 3)))
    {
        char text[96];
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(text, sizeof(text), fmt, ap);
        va_end(ap);
        if ((toast_left_ <= 0 && n_queued_ == 0) || menu_.open) {  // (a card's answer is shown at once: it answers a tap)
            show_toast(text);
        } else if (n_queued_ < 4) {
            snprintf(queued_[n_queued_++], sizeof(queued_[0]), "%s", text);
        } else {
            snprintf(queued_[3], sizeof(queued_[0]), "%s", text);  // a flood: the newest wins the last place
        }
    }
    // From a summit or a lookout: what can be seen from up here, out the way the view looks: the nearest two named
    // (summits not yet climbed, camps), then how many places not yet found, and which ways.
    void in_sight_toast(float yaw)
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

    void show_toast(const char *text)
    {
        toast_frame_ = steps_;
        snprintf(toast_, sizeof(toast_), "%s", text);
        ++toast_seq_;
        toast_left_ = toast_full_ = 2.f + 0.035f * float(strlen(text));  // (as long as it takes to read: 2.5 s to 5 s)
    }
    void toasts(float dt)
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

    void refresh_hud_line()
    {
        if (ch_ >= 0) {
            const Challenge &c = world_.challenge(ch_);
            snprintf(line_, sizeof(line_), "%s · flag %d of %d · %d m", trail_name(ch_), ch_next_, c.n - 1, int(flat_dist(c.flag[ch_next_], truck_.p)));
            return;
        }
        if (tow_ >= 0) {
            const int c = world_.nearest_camp(tow_p_);
            if (tow_free_ && c >= 0) {
                snprintf(line_, sizeof(line_), "Towing %s to %s · %d m", site_name(world_.site(tow_).name), site_name(world_.site(c).name),
                         int(flat_dist(world_.site(c).p, tow_p_)));
            } else {
                snprintf(line_, sizeof(line_), "Dragging %s free · %d%%", site_name(world_.site(tow_).name), int(tow_pull_ * 100));
            }
            return;
        }
        if (job_.kind != J_NONE) {
            const Site &to = world_.site(job_.to);
            const int d = int(flat_dist(to.p, truck_.p));
            if (job_.kind == J_RECOVER) {
                snprintf(line_, sizeof(line_), "Stuck truck near %s · %d m", site_name(to.name), int(flat_dist(stranded_, truck_.p)));
            } else {
                snprintf(line_, sizeof(line_), "%s to %s · %d m", job_.kind == J_DELIVER ? "Deliver" : "Scout", site_name(to.name), d);
            }
            return;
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
            {"Deep mud", "Deep mud", "Loose sand", "Deep fresh snow"},  {"Rock", "Rock", "Slickrock", "Rock"},
            {"Mud bank", "Mud bank", "Sanded wash", "Snowed bank"},     {"Ice", "Ice", "Ice", "Ice"},
        };
        const bool changed = world_.condition(m, region_) > 0.45f;
        snprintf(line_, sizeof(line_), "%s · %s · %s", region_name(region_), water ? "Water" : changed ? CHANGED[m][region_] : SURFACE_NAMES[m][region_],
                 pad_ ? "R1 for the menu" : tilt_ ? "tap for the menu" : "tap up top: menu");
    }

    // ---- the truck's look this frame ---------------------------------------------------------------
    void fill_look()
    {
        TruckLook &l = look_;
        l.dirt = wear_.dirt, l.dust = wear_.dust, l.snow = wear_.snow, l.wet = wear_.wet, l.tide = wear_.tide;
        l.dirt_col = wear_.dirt_col, l.dust_col = wear_.dust_col;
        l.dusk = dusk();
        l.braking = truck_.ctl.brake > 0.2f && fabsf(truck_.speed()) > 0.5f;
        l.reversing = truck_.ctl.throttle < -0.05f;
        l.cargo = job_.kind == J_DELIVER ? job_.crates : demo_ ? 2 : 0;
        l.ant_x = wear_.ant_x, l.ant_z = wear_.ant_z;
        l.time = time_;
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
    int trail_step(int i, int dir) const
    {
        if (dir > 0) {
            return world_.trail_next(i);
        }
        return i > 0 && world_.trail_next(i - 1) == i ? i - 1 : -1;
    }

    // At a trail's end: another trail from about here, not into a closed region.
    void junction()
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

    Input autopilot(float dt)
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
    static void px(uint16_t *fb, int x, int y, uint16_t c)
    {
        if (x >= 0 && y >= 0 && x < W && y < H) {
            fb[y * W + x] = c;
        }
    }
    static void tint_px(uint16_t *fb, int x, int y, uint16_t c, int k)
    {
        if (x >= 0 && y >= 0 && x < W && y < H) {
            fb[y * W + x] = mix565(fb[y * W + x], c, k);
        }
    }

    // A site's mark: a camp a square, a place a dot (rumoured: dim).
    void mark(uint16_t *fb, float x, float y, int s, bool big) const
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

    void draw_minimap(uint16_t *fb) const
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
        // grip: a dot a wheel, green holding, amber near the limit, red slipping (in the air: grey)
        for (int k = 0; k < 4; ++k) {
            const VehicleWheel &w = truck_.wheel[k];
            const uint16_t c = !w.contact ? rgb(90, 90, 90) : w.slip < 0.75f ? rgb(90, 210, 90) : w.slip < 1.f ? rgb(240, 190, 60) : rgb(240, 70, 50);
            const int gx = CX + R + 6 + (k & 1) * 6, gy = CY - R + 4 + (k >> 1) * 8;
            for (int e = 0; e < 4; ++e) {
                for (int q = 0; q < 4; ++q) {
                    px(fb, gx + e, gy + q, c);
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
    bool target(V3 *t) const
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

    // The tilt gauge, beside the minimap when the truck leans: the truck from behind (roll) and from the
    // side (pitch), amber past 30 degrees, red (blinking) past 38: a rollover warned before it comes.
    void draw_tilt(uint16_t *fb) const
    {
        const float roll = -atan2f(truck_.bx.y, truck_.by.y), pitch = -atan2f(truck_.bz.y, truck_.by.y);
        const float worst = std::max(fabsf(roll), fabsf(pitch)) * (180 / PI);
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

    // Where the view looks from to show a part just fitted: at the front for the engine, winch, lights, armour and
    // snorkel, low at the side for the tyres, suspension and lockers, from above behind for the rack and tank; of the
    // two sides, the one whose camera spot stands clear (no rise of the land, no building, no tree trunk in the way).
    void reveal_view(int part)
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
    void draw_spot(uint16_t *fb) const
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

    void draw_compass(uint16_t *fb) const
    {
        V3 t;
        if (!target(&t)) {
            return;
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
        fill_poly(fb, back, 3, rgb(30, 20, 10));
        fill_poly(fb, tri, 3, rgb(255, 170, 70));
    }

    // The map opens: each 20 m cell's colour worked out once (the world waits while it is up): the land's
    // shape everywhere (hill shade, water), bright where the truck has been, dim where not yet.
    void open_map()
    {
        for (int cz = 0; cz < EXZ; ++cz) {
            for (int cx = 0; cx < EXX; ++cx) {
                const int b = cz * EXX + cx;
                const int reg = region_at((float(cz) + 0.5f) * EXC);
                const bool seen = explored_[b >> 3] >> (b & 7) & 1;
                const float x = (float(cx) + 0.5f) * EXC - HALF_W, z = (float(cz) + 0.5f) * EXC, e = EXC;
                const float shade = clampf(1 + (world_.ground(x - e, z) - world_.ground(x + e, z) + world_.ground(x, z + e) - world_.ground(x, z - e)) * 0.03f,
                                           0.6f, 1.4f);
                float level;
                const bool wet = world_.water(x, z, &level) && level > world_.ground(x, z) + 0.15f;
                const C3 tone = c3(wet ? palette(reg).water : palette(reg).ground[1]);
                relief_[b] = to565(tone * ((seen ? 0.62f : reg < world_.open_regions ? 0.2f : 0.09f) * (wet ? 1.f : shade)));
            }
        }
        map_open_ = true;
        map_zoom_ = 2, map_cx_ = truck_.p.x, map_cz_ = truck_.p.z;  // (opened zoomed in on the truck)
        map_neutral_ = false;  // (the tilt as the map opens is its rest: only a lean from it zooms or moves it)
        map_clamp();
        if (map_hints_ < 2) {
            ++map_hints_;
            toast("Zoom: the buttons%s. Drag to move it; tap a place: its name", pad_ ? " or the stick" : tilt_ ? " or a lean" : "");
        }
    }

    // The map's view: zoomed in (1: the whole world under the HUD, 5: a stretch of trail) about a point.
    float map_scale() const
    {
        return WORLD_Z / 190 / map_zoom_;  // metres a pixel
    }
    void map_to_px(float x, float z, float *sx, float *sy) const
    {
        *sx = W / 2.f + (x - map_cx_) / map_scale();
        *sy = H * 0.56f - (z - map_cz_) / map_scale();
    }
    void map_clamp()  // (the view kept on the world)
    {
        // (a margin round it; at the bottom, past the buttons' bar, so a truck at the world's south end stays above them)
        const float sc = map_scale(), hx = W / 2.f * sc, below = (H * 0.44f - 46) * sc, above = (H * 0.56f - 14) * sc;
        map_cx_ = hx >= HALF_W ? 0.f : clampf(map_cx_, -HALF_W + hx, HALF_W - hx);
        map_cz_ = below + above >= WORLD_Z ? WORLD_Z / 2 : clampf(map_cz_, below, WORLD_Z - above);
    }
    // Zoom and pan while the map is up: forward (tilt, pedal, stick) zooms in, back zooms out; a drag pans it
    // (the land follows the finger), and steering pans it across.
    void map_move(float dt, const Input &in)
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
    bool map_tap(int tx, int ty)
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

    bool base_of(int s) const  // (a camp or a cabin opened again: placed first, named always)
    {
        return world_.site(s).kind == CAMP || is_base(s);
    }

    // The map's marks for the app to draw sharp over it: the pin and the job first, then camps, places found or
    // seen, summits, trailheads; names for the camps, the pin and the job, and for the rest zoomed in.
    void map_marks(Hud *out) const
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
            if (ch_found_ >> c & 1) {
                add(world_.challenge(c).flag[0], ICON_FLAG, ch_done_ >> c & 1 ? 1 : 7, near ? trail_name(c) : "");
            }
        }
    }

    // The breaks seen (on the map, the minimap): a ravine a dark gash, a wall a pale line, each where it is deep or
    // high (a notch, its ends, where a trail crosses: a gap in it), every 4 m.
    template <class ToPx>
    void draw_breaks(uint16_t *fb, ToPx to_px, bool mini) const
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

    void draw_map(uint16_t *fb) const
    {
        auto to_px = [&](float x, float z, float * sx, float * sy) {
            map_to_px(x, z, sx, sy);
        };
        for (int i = 0; i < W * H; ++i) {
            fb[i] = rgb(8, 10, 14);
        }
        for (int cz = 0; cz < EXZ; ++cz) {  // the land (open_map() shaded it)
            for (int cx = 0; cx < EXX; ++cx) {
                float x0, y0, x1, y1;
                to_px(float(cx) * EXC - HALF_W, float(cz) * EXC, &x0, &y0);
                to_px(float(cx + 1) * EXC - HALF_W, float(cz + 1) * EXC, &x1, &y1);
                const uint16_t col = relief_[cz * EXX + cx];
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
};

}  // namespace rb

std::unique_ptr<Game> make_ridgeback()
{
    return std::make_unique<rb::Ridgeback>();
}

int ridgeback_progress(const uint8_t *save, int len)
{
    uint32_t magic = 0;
    uint16_t version = 0, tag = 0, done = 0;
    if (!save || len < 12) {
        return -1;
    }
    memcpy(&magic, save, 4), memcpy(&version, save + 4, 2), memcpy(&tag, save + len - 2, 2), memcpy(&done, save + len - 4, 2);
    return magic == rb::SAVE_MAGIC && version >= 12 && tag == rb::PROGRESS_TAG && done <= 1000 ? done : -1;
}

int ridgeback_notes(const uint8_t *save, int len, char lines[][64], int max)
{
    uint16_t version = 0;
    if (ridgeback_progress(save, len) < 0 || max <= 0) {
        return 0;
    }
    memcpy(&version, save + 4, 2);
    const int total = len > 5 ? save[len - 5] : 0, at = len - 5 - total;
    if (version < 13 || total <= 0 || at < 8) {
        return 0;
    }
    int n = 0;
    for (int i = at; i < len - 5 && n < max;) {
        const int k = int(strnlen(reinterpret_cast<const char *>(save + i), size_t(len - 5 - i)));
        if (k > 0) {
            snprintf(lines[n++], 64, "%.*s", k, reinterpret_cast<const char *>(save + i));
        }
        i += k + 1;
    }
    return n;
}

}  // namespace games
