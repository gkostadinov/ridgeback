// SPDX-License-Identifier: Apache-2.0
// Ridgeback's game (game_ridgeback.cpp says what it is): its tables and the class, which keeps the state and
// declares the steps; the steps are in the files by what they do:
// - game_ridgeback.cpp: the Game's calls (a run, a save, a step, a frame, the HUD), setting up a land and a truck;
// - ridgeback_drive.cpp: light and weather, driving, what happens as it drives;
// - ridgeback_jobs.cpp: achievements, tows, jobs;
// - ridgeback_menus.cpp: the player's taps, the menus;
// - ridgeback_map.cpp: the truck's look, the pilot (the title screen, tests), the minimap, compass and map.
#pragma once

#include <stdarg.h>
#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "ridgeback.h"

namespace games {
namespace rb {

constexpr PartInfo PARTS[NPARTS] = {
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
constexpr const char *PART_FOR[NPARTS] = {
    "Power up climbs and through deep mud", "Grip on mud, rock and snow", "Lift: clears rocks, wheels stay down",
    "Both wheels pull; then lower gears", "Pulls the truck free from farther off", "Wades deeper water",
    "Farther between camps; a second can", "Sees farther down the trail at night", "Rocks and knocks do less harm",
    "Carries more crates on a job",
};
constexpr uint8_t PART_ICON[NPARTS] = {ICON_ENGINE, ICON_TYRE, ICON_SPRING, ICON_LOCK, ICON_HOOK, ICON_WATER, ICON_CAN, ICON_LAMP, ICON_SHIELD, ICON_CRATE};
constexpr int REP_GATE[NREGIONS] = {0, 120, 400, 750};  // reputation that opens each region (with a deed in the one before: region_done)
constexpr float REGION_PAY[NREGIONS] = {1, 1.3f, 1.6f, 1.95f};
constexpr int LIVERY_PRICE = 150, SCAN_PRICE = 150;  // a colour from the shop; one taken with the camera
// The aerial's pennant: orange as every truck comes, the others for a driver well known (750 reputation), each bought once
constexpr int NPENNANTS = 5, PENNANT_PRICE = 120;
constexpr const char *PENNANT_NAMES[NPENNANTS] = {"Orange", "Red", "Yellow", "Green", "Blue"};
constexpr uint32_t PENNANT_RGB[NPENNANTS] = {0xFF6A2B, 0xD8282E, 0xF2C230, 0x3FA34D, 0x2F6FD0};
constexpr const char *SURFACE_NAMES[NMATS][NREGIONS] = {
    {"Grass", "Meadow", "Sand", "Snow"},       {"Trail", "Trail", "Trail", "Snow trail"}, {"Mud", "Mud", "Soft sand", "Deep snow"},
    {"Rock", "Rock", "Slickrock", "Rock"},     {"Bank", "Bank", "Wash", "Bank"},          {"Ice", "Ice", "Ice", "Ice"},
};

constexpr float STEP = 1.f / 120;  // physics
constexpr float DAY = 1440;        // seconds a day takes: a minute an hour
constexpr int EXX = 46, EXZ = 72;  // the explored map: 20 m cells
constexpr float EXC = 20;
constexpr int EXPLORED_BYTES = (EXX * EXZ + 7) / 8;
constexpr uint32_t SAVE_MAGIC = 0x52444742;  // "RDGB"
constexpr uint16_t SAVE_VERSION = 15;  // 2: trails, crates, tools, vehicles; 3: cabins; 4: jacks, roll, fuel; 5: summits; 6: parts per truck; 7: five trucks; 8: world gen; 9: lands crossed; 10: wrecks salvaged; 11: the next storm; 12: each truck's paint, achievements, progress; 13: notes for the title; 14: each truck's own colour (the camera's); 15: the trail of the day
constexpr uint16_t PROGRESS_TAG = 0x2550;  // "P%": a save's last two bytes, after its progress (per mille)
constexpr int NOTES = 3, NOTE_LEN = 64;    // the title's message board: what is next, from the save's end
// How the lands are laid out (World::build's rules): a save from other rules keeps its progress, but not where the
// truck was left or the pin (the ground there may be a hill now): it starts at its camp. (19: the ridge crawls' rock;
// 20: ravines and rock walls; 21: no ledge flags past the end, each land built afresh, every leg of a trail checked for
// tilt.)
constexpr uint16_t WORLD_GEN = 21;
constexpr int CABIN_LOADS = 3;        // loads of supplies that put a cabin back in use
constexpr int DEBT_MAX = 600;         // the most the camps will put on the slate (more as the passes open: slate_max)
constexpr float NEAR_TRAIL = 150;     // m: near enough a trail for someone passing to stop (farther: a search party)
constexpr int SEARCH_REP = 8;         // what a search party costs in the camps' trust
constexpr int COMPASS_Y = 78;  // the compass's row (a tap on it turns the view back behind the truck)
constexpr int MINI_R = 27, MINI_CX = 4 + MINI_R, MINI_CY = 206 - MINI_R;  // the minimap's disc (a tap on it opens the map)
// the grip dots' tab: above where the tilt gauge comes beside the minimap (from 18 degrees of lean), right of the speed
constexpr int GRIP_X = MINI_CX + MINI_R + 6, GRIP_Y = MINI_CY - MINI_R - 12;

// The hull: points of the body that touch the ground.
constexpr V3 HULL[] = {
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
constexpr TruckInfo TRUCKS[NTRUCKS] = {
    {"Ridgeback", "The pickup: a bit of everything", 0, 0, 1650, 1, 1, 1, 0.6f, 1, 1, PICKUP, 1, 1, 0.22f, 1, 1, 0, 1},
    {"Burro", "Short, light and low, soft tyres and limited slips: climbs well for its price, carries little", 2, 8000, 1350, 0.9f, 1.f, 0.95f, 0.7f, 0.75f, 1, BURRO, 1, 0.9f, 0.55f, 1.14f, 1.12f, -0.07f, 1},
    {"Bison", "A big wagon: strong, steady and tough, knocks cost it less, three crates under its canopy", 5, 18000, 2050, 1.25f, 1.25f, 0.9f, 0.52f, 1.35f, 3, BISON, 1, 1.15f, 0.15f, 1.02f, 1.05f, -0.06f, 0.7f},
    {"Jackal", "A low desert runner on tall tyres that float on sand: the quickest, with the clearance to roll over rock", 7, 24000, 1480, 1.08f, 1.02f, 1.08f, 0.66f, 0.9f, 1, JACKAL, 1.12f, 1, 0.2f, 1.04f, 1, 0.03f, 1},
    {"Ox", "An old flatbed crawler on low gears and limited slips: climbs what stops others; hardy, a winch half again as strong", 9, 32000, 2300, 1.4f, 1.5f, 0.78f, 0.5f, 1.5f, 3, OX, 1.08f, 1.5f, 0.65f, 1.06f, 1.3f, -0.02f, 0.9f},
};
// Each in a line, for its row on the trucks card (47 letters at most: tapped, the card's words say the rest, what).
constexpr const char *TRUCK_ROW[NTRUCKS] = {
    "The pickup: a bit of everything", "Light and low: climbs well, carries little", "A big wagon: strong, steady and tough",
    "The quickest: a desert runner on tall tyres", "A flatbed crawler: climbs what stops others",
};
// Each truck's own part, fitted at the second tier when it comes (the Ridgeback, the first truck: none); and how deep
// its tyres sink in the desert's soft sand, times (World::sand_k: the Jackal's tall desert tyres float).
constexpr int8_t TRUCK_PART[NTRUCKS] = {-1, P_TYRES, P_ARMOUR, P_SUSPENSION, P_LOCKERS};
constexpr float TRUCK_SAND[NTRUCKS] = {1, 1, 1, 0.55f, 1};

// Each truck's engines by the garage's tier: its own, ported, a bigger one, that one with a turbo (as they sound:
// games_audio's layouts, Ridgeback::hud's engine_kind).
constexpr const char *ENGINES[NTRUCKS][4] = {
    {"Stock 2.4 four", "Ported 2.4 four", "4.0 V6", "4.0 V6 turbo"},  // the Ridgeback
    {"Stock 2.4 four", "Ported 2.4 four", "4.0 V6", "4.0 V6 turbo"},  // the Burro (the pickup's)
    {"5.0 V8", "Ported 5.0 V8", "5.7 V8", "5.7 V8 turbo"},
    {"2.0 turbo four", "Ported 2.0 turbo", "2.5 turbo four", "2.5, bigger turbo"},
    {"4.2 diesel six", "Ported 4.2 diesel", "4.5 diesel six", "4.5 turbodiesel"},
};
// What a part goes back to when its tier is handed over for a tow, as said ("your winch, back to the hand winch"): by
// the tier it goes back to (the engines are each truck's own: ENGINES).
constexpr const char *PART_BACK[NPARTS][3] = {
    {"", "", ""},
    {"all-terrain 31s", "mud-terrain 32s", "mud 33s"},
    {"stock", "the lift kit", "long travel"},
    {"open diffs", "lockers", "low gears"},
    {"the hand winch", "the 9 kN winch", "the 13 kN winch"},
    {"none", "the 0.8 m snorkel", "the 1.0 m snorkel"},
    {"the 50 L tank", "the 65 L tank", "the 80 L tank"},
    {"headlamps", "the light bar", "the bright bar"},
    {"none", "the skid plate", "sliders"},
    {"none", "the 2-crate rack", "the 3-crate rack"},
};

constexpr const char *SPECIES_SHORT[NSPECIES] = {"Red deer", "Fox", "Wild boar", "Jackrabbit", "Coyote", "Mountain goat", "Snow hare", "Elk", "Lynx", "Tortoise"};

// Each truck's paint as it comes from the dealer (the paint shop repaints the one driven).
constexpr uint8_t FACTORY_PAINT[5] = {0, 3, 5, 1, 6};  // Ember, Olive, Slate, Crimson, Moss

// Achievements: kept with the driver's progress (a new expedition keeps them), each said once as it is earned.
enum Feat {
    F_FIRST_FIND, F_LOGBOOK, F_MAPPER, F_PASS2, F_PASS3, F_PASS4, F_TRAIL, F_CLEAN, F_TRAILS, F_SUMMITS, F_JOBS10, F_JOBS50, F_SALVAGE,
    F_CABIN, F_FLEET, F_KITTED, F_ALBUM, F_FAR, F_SELF, F_NIGHT, F_WINCH, F_RIGHTED, F_STAR, F_CRATES, F_RICH, F_DAILY, NFEATS
};
struct FeatInfo {
    const char *name, *what;
    uint8_t icon;
};
constexpr FeatInfo FEATS[NFEATS] = {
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
    {"Self-reliant", "Drive 30 km since your last tow", ICON_STAKE},
    {"Night owl", "Drive 5 km by night", ICON_MOON},
    {"Winch hand", "Winch the truck 10 times", ICON_HOOK},
    {"Back on its wheels", "Right a truck that rolled", ICON_WRENCH},
    {"Stargazer", "Find a fallen star", ICON_MOON},
    {"Crate digger", "Find 10 crates", ICON_CRATE},
    {"Well off", "Earn 20,000 Marks in all", ICON_COIN},
    {"Daily driver", "Run the trail of the day on 5 days", ICON_FLAG},
};

constexpr float WFORCE[4] = {5500, 9000, 13000, 18000};  // the garage's winches' pull, N (a truck's own winch times it)

enum JobKind : uint8_t { J_NONE, J_DELIVER, J_SCOUT, J_OLD_TRIAL, J_RECOVER };  // (a trial in an old save is dropped)
struct Job {
    uint8_t kind = J_NONE, from = 0, to = 0, crates = 0;
    bool fragile = false;
    int pay = 0, rep = 0;
    float par = 0, time = 0, value = 1;  // trial: par and the clock; deliver: what the cargo is still worth
};
// (M_END on: the land's end, its card and its best times; the passport; the postcards)
enum MenuKind { M_NONE, M_CAMP, M_JOBS, M_GARAGE, M_GARAGE2, M_PAINT, M_LOG, M_FIELD, M_CONFIRM, M_TRAVEL, M_PAINT2, M_FOUND, M_LOGR, M_HUB, M_TRUCKS, M_ALBUM, M_DONE, M_TOW, M_RECORDS, M_FEATS, M_PAINT3, M_CALL, M_END, M_TIMES, M_PASSPORT, M_POSTCARDS };

inline float sq(float x)
{
    return x * x;
}
inline float flat_dist(V3 a, V3 b)
{
    return sqrtf(sq(a.x - b.x) + sq(a.z - b.z));
}
// A counted noun's ending: "1 tow", "2 tows" (and "1 Mark").
inline const char *plural(int n)
{
    return n == 1 ? "" : "s";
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
    // a number kept as a float, or none if it is no number within lim of nought (a damaged save's NaN, infinity or
    // huge one: never let into the game, where it is made an int). Told by its bits as read, before they are a float:
    // fast-math takes every float to be finite, so neither isfinite() nor a compare can be trusted to tell a NaN
    float num(float lim, float none)
    {
        const uint32_t b = get<uint32_t>();
        uint32_t l;
        memcpy(&l, &lim, sizeof(l));
        float v = none;
        if ((b & 0x7FFFFFFFu) <= l) {  // (floats of a sign order as their bits do; an infinity's and a NaN's past all)
            memcpy(&v, &b, sizeof(v));
        }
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

// The save's records: what was added after SAVE_VERSION 15's fields, between them and the title's notes at the end.
// Each is a tag, its length and its bytes; an older build stops reading at the fields it knows and never sees them,
// so the version stays 15 and a save goes back and forth between builds. A build skips a tag it doesn't know, and
// reads a record's fields as far as it knows them (a later build may add more at its end).
enum SaveTag : uint8_t {
    TAG_END = 0,
    // the land and its trails (10-19)
    TAG_TRAILS = 10,  // the land's trails' names, in their order (the trail bits by name: a later build may order them otherwise)
    TAG_LAND = 11,    // how the land was made: 1 its places mixed (World::build; none: a land from before, made as then)
    // driving (20-29)
    // jobs, tows and rewards (30-39)
    TAG_SINCE_TOW = 30,  // the distance driven since the last tow (m, float)
    TAG_TRAIL_PAY = 31,  // what finished trails have paid: beaten_, clean_paid_ (u16 each), best_day_ (u32)
    TAG_PENNANT = 32,    // the aerial's pennant: pennant_, pennants_ (u8 each)
    // the save itself (40-49)
    // a driver's first steps, the family's lands (50-59)
    TAG_DAILY = 50,  // the trail of the day told: daily_pick_ (int8), its day (daily_pick_key_, uint32)
    // drawing (60-69)
    // how it looks (70-79)
    // the world's places and weather (80-89)
    TAG_FALLEN = 80,  // a gale's fallen trunk: on (u8; 0: none, nothing more), its root's and top's x, z (floats), its day (u32), how far swung off (u8), its kind (u8)
    // sound (90-99)
    // the app's settings (100-109)
    TAG_BUILD = 100,  // the build that wrote it (SAVE_BUILD, u16; none: one before it): another's is kept aside by the app
    // albums and the expedition's end (110-119)
    TAG_ALBUM = 110,  // the album: every kind seen and photographed, this land's the same (u16 each: the fields hold the first seven)
    TAG_LAND_END = 111,  // the land's end: its seed, the days, metres and tows as it began, how far its ending has come
    TAG_PASSPORT = 112,  // the passport: the lands stamped and gold (u16 each), the stamps kept (a count, then each)
    TAG_POSTCARDS = 113,  // the postcards: this land's by place (u64), all taken (u16)
};
template <class F>
void put_record(Writer &w, SaveTag tag, F fill)  // a record: its tag, its length (filled in after) and what fill(w) writes
{
    w.put(uint8_t(tag));
    const int at = w.n;
    w.put(uint16_t(0));
    fill(w);
    const uint16_t len = uint16_t(std::min(w.n - at - 2, 0xFFFF));
    if (at + 2 <= w.cap) {
        memcpy(w.p + at, &len, 2);
    }
}

// A later land's weather, from the fourth new land on (the first no rougher than the land before): by its seed, so
// nothing is saved. How often its storms come and its showers (rain, or snow in the snow) against the lands before
// (1: as often), and its name (on arrival, and on the new-land card).
struct Temper {
    const char *name;
    float storms, showers;
};
const Temper *land_temper(uint32_t seed, int lands);  // (nullptr: a land before the fourth new one, its weather as ever)

class Ridgeback : public Game {
public:
    Ridgeback();

    // A new run: played, on the first land; the title's, on the land there (the one last driven: no new one made
    // to go to the title), or the first.
    // The trail board (the app's copy, whose runs these are, the drivers' names): given; and taken back when changed.
    uint32_t set_board(const uint8_t *board, int len, int driver, const char *const *names)
    {
        board_read(board, len);
        board_land();  // (this land's runs checked against its trails)
        driver_ = std::clamp(driver, 0, BOARD_DRIVERS - 1);
        for (int d = 0; d < BOARD_DRIVERS && names; ++d) {
            snprintf(driver_names_[d], sizeof(driver_names_[d]), "%s", names[d] ? names[d] : "");
        }
        return board_seq_;
    }
    // The lines for the drivers whose time another just beat, taken (each driver's bit in the result: theirs new).
    int take_beaten(char lines[][48])
    {
        const int m = beaten_mask_;
        for (int d = 0; d < BOARD_DRIVERS; ++d) {
            if (m >> d & 1) {
                memcpy(lines[d], beaten_lines_[d], sizeof(beaten_lines_[d]));
            }
        }
        beaten_mask_ = 0;
        return m;
    }
    int get_board(uint8_t *out, int cap, uint32_t *seq) const
    {
        if (board_seq_ == *seq) {
            return 0;
        }
        *seq = board_seq_;
        return board_write(out, cap);
    }
    // The save the last resume() or load() took was written by another build (ridgeback_other_build()).
    bool other_build() const
    {
        return other_build_;
    }
    // An expedition ended by the player since the last call (ridgeback_ended()).
    bool take_ended()
    {
        const bool e = ended_;
        ended_ = false;
        return e;
    }
    // The driver's level, before their save is loaded (ridgeback_level()): a tow made as it loads goes by it.
    void set_level(int level)
    {
        level_ = uint8_t(std::clamp(level, 0, 2));
    }
    void reset(uint32_t seed, bool demo) override
    {
        (void)seed;
        start(demo, demo);
    }

    bool resume(uint32_t seed, const uint8_t *d, int size) override;

    void start(bool demo, bool keep_land);

    bool load(const uint8_t *d, int size) override;

    void scanned(int32_t rgb) override;

    int progress() const override;

    void board(char out[NOTES][NOTE_LEN], char *next = nullptr, int next_cap = 0) const;  // next: the nearest achievement, as goal()
    void goal(char *out, int cap) const;  // the nearest goal, for the pause card

    int save(uint8_t *out, int cap) const override;
    void save_records(Writer &w) const;                       // the save's records (SaveTag), ended by TAG_END
    void load_record(SaveTag tag, const uint8_t *d, int len);  // one of them, as load() finds it (after the rest)
    void reset_records();                                      // what the records keep, as a save without them has it

    void step(float dt, const Input &input_in) override;

    void render(uint16_t *fb) override;

    bool still() const override;

    void hud(Hud *out) const override;

    const Menu *menu() const override
    {
        return &menu_;
    }

    bool debug(int op, int arg) override;

    uint32_t wants() const override
    {
        return WANT_PEDALS | WANT_DRAG_LOOK | WANT_TWO_THUMBS | WANT_NO_SHAKE;
    }

    const char *ending() const override
    {
        return "Parked for the night";
    }

    void profile(char *out, int capacity) override;

private:
    World world_;
    Scenery scenery_;
    TruckModel model_;
    V3 body_lo_{}, body_hi_{};  // the box round its body's parts (model space): in_sight's first test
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
    // counts what may change the picture (the world moving; while it waits, a tap, a choice, a card's words, the
    // map's view), now and as last drawn: the same under a card or the map, the app keeps the frame
    uint32_t scene_seq_ = 0, drawn_seq_ = ~0u;
    static constexpr bool prof_detail = true;
    // progress
    int marks_ = 0, lifetime_ = 0, rep_ = 0, livery_ = 0, owned_ = 1, cans_ = 1, camp_ = 0, jobs_done_ = 0;
    int lands_ = 0;  // new lands crossed to with this garage: each rougher than the last (up to the fourth)
    uint8_t tiers_[NPARTS] = {};           // the parts on the truck driven
    uint8_t stash_[NTRUCKS][NPARTS] = {};  // each truck's own (tiers_ is copied back when it is parked)
    uint64_t found_ = 0;
    uint8_t explored_[EXPLORED_BYTES] = {};
    float distance_ = 0;
    int tows_ = 0;       // tows called
    float tow_at_ = 0;  // the distance driven when the last one came (Self-reliant counts 30 km from it)
    uint8_t paint_[NTRUCKS] = {0, 3, 5, 1, 6};  // each truck's paint (livery_ is the one driven)
    uint32_t custom_[NTRUCKS] = {};             // and its own colour, from the camera (0xFFRRGGBB; 0: none taken)
    uint8_t pennant_ = 0, pennants_ = 1;        // the aerial's pennant (PENNANT_NAMES), on every truck; those bought (a bit each)
    bool camera_ = false, scan_ = false;         // the app has a camera; the paint shop waits for a colour from it
    // the save: one it couldn't take (a newer build's, or damaged) is never written over by the run played in its
    // place; an expedition the player ended for a new one (the app keeps the last one aside)
    bool refused_ = false, ended_ = false;
    // the build that wrote the save last loaded (TAG_BUILD), and whether that was another build than this one (an
    // older one, or a newer one): the app keeps that save aside before this build first writes over it
    uint16_t save_build_ = 0;
    bool other_build_ = false;
    bool show_speed_ = false;                    // the speed over the minimap (Input::show_speed), in km/h as shown
    int kmh_ = 0;
    // achievements, and what some of them count (kept across expeditions)
    uint32_t feats_ = 0, feats_due_ = 0;
    float night_m_ = 0, feat_wait_ = 0;
    int hooks_ = 0, flips_ = 0, feat_page_ = 0;
    // the trail of the day: one of the trails found, a new one each day (the date's, else the game's days), paying extra
    uint32_t day_in_ = 0, days_ = 0, daily_done_ = 0, daily_told_ = 0;  // the date given; the game's days; the day it was run, said
    int dailies_ = 0;                                                   // days it was run on
    int daily_pick_ = -1;                                               // the one told today (held till the day turns)
    uint32_t daily_pick_key_ = 0;
    float daily_wait_ = 8;
    // a new driver's first steps: the camp's card once, as the run starts, saying where to start (a save gone on with:
    // none)
    bool welcome_ = false;
    // Easy's compass along the trails: the way to what it points at by the trail points (A*, WAY_STEPS points a
    // frame, afresh every 2.5 s or at once for another target), and the point on it 25 m on that the arrow shows
    static constexpr int WAY_OPEN = 256, WAY_KEEP = 40, WAY_STEPS = 100;
    struct WayItem {
        float f, g;  // (the way so far and on to the target as the crow flies; the way so far)
        int16_t i;
    };
    static bool way_later(const WayItem &a, const WayItem &b)  // (the open points as a heap: the shortest on top)
    {
        return a.f > b.f;
    }
    float way_g_[MAX_TRAIL];
    int16_t way_from_[MAX_TRAIL];
    uint16_t way_seen_[MAX_TRAIL] = {};  // (a point's way_g_ and way_from_ are this search's when it is way_gen_)
    uint16_t way_gen_ = 0;
    WayItem way_open_[WAY_OPEN];
    int way_n_open_ = 0, way_dst_ = -1;  // the search's open points (0: none under way), the point it looks for
    uint32_t way_land_ = 0;              // the land (seed) and the target the way is for
    float way_rough_ = -1;
    V3 way_for_{};
    int16_t way_[WAY_KEEP];  // the way found, from the truck's end (its first WAY_KEEP points)
    int way_n_ = 0, way_at_ = 0;
    bool way_whole_ = false;  // it reaches the target's trail point
    float way_wait_ = 0;
    V3 way_aim_{};
    // a call on the radio now and then: another driver stuck near by, a recovery job (paid what a tow would cost them)
    float call_wait_ = 360;
    Job call_;
    int call_dist_ = 0, call_way_ = 0, call_more_ = 0;  // (more: what standing adds to the pay, %)
    Job job_, offers_[3];
    // the run
    float time_ = 0, tod_ = 0.3f, fuel_ = 40, condition_ = 1;
    // The driver's level (the app keeps it, one for each driver; never in the save): 0 Easy (tows at half price, no
    // damage, low range by itself when stuck), 1 Normal, 2 Hard (fuel dearer, half the slate, mending dearer, and
    // knocks cost more).
    uint8_t level_ = 1;
    bool auto_low_ = false;  // low range put in by itself (Easy): taken out again by itself
    bool auto_air_ = false;  // the tyres let down with it (they were up): pumped up with it, unless the driver has touched Air since
    float auto_low_t_ = 0;
    void wear(float d)  // the truck worn by d of its condition, as the level has it
    {
        static const float K[3] = {0, 1, 1.3f};
        condition_ = std::max(0.f, condition_ - d * K[level_]);
    }
    bool low_ = false, lock_ = false, aired_ = false, map_open_ = false;
    bool air_down_ = false;   // the tyres being let down (true) or pumped up: aired_ follows when tyre_air_ crosses half way
    float tyre_air_ = 0;      // 0 pumped up .. 1 aired down (down in ~3 s, up in ~7 s with the compressor; slower on the move)
    float bind_t_ = 0, heat_t_ = 0, wear_tip_t_ = 0;  // locked axles fighting a turn, tyres aired down at speed: how long; a tip's clock
    float engine_heat_ = 0.35f;                       // the engine: 0 stone cold, 1 at its working heat, past 1.12 boiling over
    bool boil_told_ = false;
    bool bind_tip_ = false, heat_tip_ = false;
    float map_zoom_ = 2, map_cx_ = 0, map_cz_ = 0, map_drag_x_ = 0, map_drag_z_ = 0;  // the map's view; where a drag began
    bool map_dragging_ = false, map_neutral_ = false;
    float map_x0_ = 0, map_y0_ = 0;  // the tilt as the map opened
    int map_hints_ = 0;
    uint16_t relief_[EXX * EXZ] = {};  // the map's cells (ground, cover, relief), made the first time it opens on a land
    uint32_t relief_seed_ = 0;         // (the land they were made for: its seed and roughness)
    float relief_rough_ = -1;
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
    uint16_t species_ = 0, photos_ = 0;  // the kinds of animal seen in this land, and photographed (by Species)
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
    float animal_reach_ = Scenery::DRAW - 2;  // how deep the last frame drew an animal to be made out (in_sight's)
    int hit_tip_ = 0;                     // "hit hard" said (twice a session at most)
    float power_base_ = 0;                // the engine's power as fitted (damage takes some of it)
    static constexpr int LOCKER_PRICE = 300;  // (the garage's first lockers: PARTS)
    static constexpr float STRIKE = 4.4f, STRIKE_K = 0.7f; // a wheel's travel closing faster than this (m/s): a strike
    float air_t_ = 0;  // how long all four wheels have been off the ground
    float thud_ = 0;   // this step's landing, how hard (0..1)
    uint8_t heard_ = 0;        // this step's animal heard (games::Call), how near (0: none)
    float heard_level_ = 0;
    float heard_wait_ = 0;     // (till another may call: a call now and then, not a chorus)
    float cam_speed_k_ = 0, cam_kick_ = 0;  // the camera: how far speed has pulled it back (0..1); its dip on a landing (m)
    Weather weather_, weather_goal_;
    float weather_wait_ = 60;
    // a storm, every one to three days, as the land it is over makes it (a thunderstorm in the pines, a gale in the
    // autumn woods, a sandstorm on the mesas, a blizzard in the snow): building for a minute, raging for two to four,
    // clearing for one. Driven through while it rages, it pays.
    float storm_wait_ = DAY, storm_t_ = -1, storm_len_ = 0, storm_run_ = 0, flash_wait_ = 0, thunder_in_ = -1;
    bool thunder_far_ = false;  // (the last flash's thunder: far off, a rumble)
    bool storm_told_ = false;   // (the storm coming said: as its front showed)
    // A gale's fallen trunk: down across a woodland trail near the truck as the gale ends, its root plate off one side,
    // its crown off the other; winched round on its root to lie along the trail's side, for a little pay; gone the
    // morning after (cleared away, once the truck is away from it). One at a time.
    struct Fallen {
        V3 root{0, 0, 0}, top{0, 0, 0};  // its ends on the ground: the root plate's, the crown's
        uint32_t day = 0;                 // the day it came down
        float swung = 0;                  // how far round it has been swung (0..1: 1 off the trail, paid)
        uint8_t kind = 0;                 // the tree it was: 0 a pine, 1 a birch
        bool on = false, hooked = false, blocked = false;  // (blocked: the truck in its way as it swings, said)
    };
    Fallen fallen_;
    float gust_ = 0, gust_to_ = 0, gust_wait_ = 0;  // the wind's gusts (0..1), eased
    uint8_t ground_told_ = 0;                       // the ground's changes said (bits: soaked, drifted, snowed in)
    float sheet_due_ = 0;                           // a sandstorm's or a blizzard's next sheet of sand or snow
    MoteKind mote_ = MOTE_LEAF;
    int motes_ = 0;
    char line_[64] = "";
    char toast_[96] = "", queued_[4][96] = {};
    uint32_t toast_seq_ = 0;
    int n_queued_ = 0, toast_rest_ = 0;  // (toast_rest_: the rest of a card's answer, first in the queue)
    float toast_left_ = 0;
    Menu menu_;
    MenuKind menu_kind_ = M_NONE;
    int travel_[MENU_ROWS] = {}, n_travel_ = 0, found_site_ = 0, found_pay_ = 0, log_region_ = 0;
    // challenge trails: found, done, the one under way and its next flag
    uint16_t ch_found_ = 0, ch_done_ = 0, crates_ = 0;
    int ch_ = -1, ch_next_ = 0;
    bool ch_clean_ = true;  // no righting, no going back to a flag, no tow on this run
    // what finished trails have paid: this land's trails where another driver's lead was beaten (a bonus once a trail)
    // and the clean bonus came (on the first clean finish); the day a best of your own last paid (once a day)
    uint16_t beaten_ = 0, clean_paid_ = 0;
    uint32_t best_day_ = 0;
    // the trail bits kept by name (TAG_TRAILS, read with the other records; then the bits, theirs too, moved): each
    // put on its trail here by the save's own names; a save from before them by the rules its land was laid out by
    uint8_t trail_names_[MAX_CHALLENGES] = {};
    int trail_names_n_ = -1;  // (-1: none in the save)
    int trail_by_name(int name) const;  // the trail of that name here, or -1
    void trails_by_name(const uint8_t *names, int n);
    void trails_unnamed(int gen);
    // ---- the trail board: every driver's best time on each trail of a land, and the leader's ghost (the run that set
    // the best of all, a sample a second). The app keeps it (one for all the drivers) and gives it back at the start.
    static constexpr int BOARD_ENTRIES = 16, GHOST_MAX = 240, BOARD_DRIVERS = 4;
    struct BoardEntry {  // a trail's leading run, kept as its ghost
        uint32_t seed = 0, used = 0;  // the land; when it was last run (the least used goes, for a new one)
        uint8_t trail = 0, leader = 0xFF, ghost_n = 0;
        uint8_t shift = 0;  // the ghost's samples are 1 << shift seconds apart (kept in the leader byte's high bits)
        uint8_t stamp = 0;  // its trail's shape when run (trail_stamp; 0: from before stamps), in the trail byte's high bits
        int8_t start[2] = {};               // where the leader's run began, off the trailhead (0.5 m)
        int8_t ghost[GHOST_MAX][2] = {};    // and each second's way from the last (0.5 m)
    };
    BoardEntry board_[BOARD_ENTRIES];
    // The best times, kept apart from the ghosts: each trail run, the latest first. A new one in front pushes the
    // oldest out once there are BOARD_TIMES, never one of the first land's (every driver's: the family's records).
    static constexpr int BOARD_TIMES = 96;
    struct BoardTimes {
        uint32_t seed = 0;                  // the land
        uint8_t trail = 0, stamp = 0;       // (and its shape when run, as a ghost's)
        uint16_t best[BOARD_DRIVERS] = {};  // tenths of a second (0: none yet)
    };
    BoardTimes times_[BOARD_TIMES];
    int times_n_ = 0;
    int times_find(uint32_t seed, int trail, int stamp) const;
    BoardTimes &times_take(uint32_t seed, int trail, int stamp);
    uint32_t board_seq_ = 0;  // changed (the app saves it)
    int driver_ = 0;          // the app's driver: whose runs these are
    char driver_names_[BOARD_DRIVERS][12] = {"Fox", "Hawk", "Bear", "Elk"};
    char beaten_lines_[BOARD_DRIVERS][48] = {};  // a driver's time just beaten by another ("Hawk beat your time on Red Steps"), for their title
    uint8_t beaten_mask_ = 0;                    // whose lines are new (the app takes them: ridgeback_beaten)
    float ch_time_ = 0, run_sample_t_ = 0;  // this run's clock; to its next sample
    int8_t run_[GHOST_MAX][2] = {}, run_start_[2] = {};
    int run_n_ = 0, run_shift_ = 0;  // (this run's samples: 1 << run_shift_ s apart, doubled as the run fills)
    V3 run_last_{0, 0, 0};
    int ghost_e_ = -1;           // the entry raced: its ghost shown on this run
    int ghost_shift_ = 0;
    int ghost_seg_ = 0;          // (its sample by the last flag passed)
    V3 ghost_pts_[GHOST_MAX + 1];  // its run as points (the trailhead's ground under them)
    int board_find(uint32_t seed, int trail) const;
    uint8_t trail_stamp(int t) const;              // a trail's shape, 1..15 (its flags to the metre)
    bool ghost_fits(const BoardEntry &b) const;    // its ghost runs this land's trail as it lies, by every flag
    void board_land();                             // this land's runs checked against its trails: the stale dropped
    void run_begin();
    void run_sample(float dt);
    void run_end();
    bool ghost_at(V3 *p, float *yaw) const;
    uint32_t ghost_flag(const V3 &flag, float ring);  // a flag passed racing a ghost: EV_AHEAD or EV_BEHIND of it (0: no ghost)
    int board_write(uint8_t *out, int cap) const;
    void board_read(const uint8_t *d, int len);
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
    // its trees in outline (0..1 of them): the first of its detail to go while frames run slow (they cost about as much
    // as 30 m of its reach), all in ten frames; then off until the view or the place changes, as the reach's cap. The
    // reach steps back only once they are gone and the frames' average has had a second to show it (outline_wait_,
    // begun again with the view or the place), unless a view's frames run far over: then at once, as they go
    float outline_k_ = 1;
    bool outline_off_ = false;
    int outline_wait_ = 0;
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
    // the engine running (as the world last stepped: it starts again, EV_CRANK, when it can), and stalling (s left of
    // stall_len_: out of fuel it coughs and dies over a second, wrecked over half of one)
    bool engine_on_ = true;
    float stall_t_ = 0, stall_len_ = 1;
    V3 accel_mean_{0, 0, 0};  // the body's acceleration, its running mean (a jolt is off it), and the jolt, 0..1
    float jolt_ = 0;
    float side_load_ = 0;  // the weight shifted off one side's wheels, 0 even .. 1 all on the other's (a roll coming), over ~0.2 s
    static constexpr float TIP_LOAD = 0.75f;  // from this shift the tilt warning shows (Hud::tip)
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
    int anchor_what_ = 0;    // what the cable is on (find_anchor's what), and a tree's trunk there
    float anchor_trunk_ = 0;
    V3 aim_{0, 0, 0}, stake_{0, -1000, 0};
    // the pilot
    int pilot_i_ = -1, pilot_dir_ = 1;
    float pilot_stuck_ = 0, pilot_back_ = 0, pilot_watch_ = 0;
    V3 pilot_from_{0, 0, 0};  // where it was when the watch began (no headway: on along the trail)
    int16_t line_of_[MAX_TRAIL] = {};
    Rng rng_{5};

    // ---- set-up ------------------------------------------------------------------------------------
    void new_expedition(uint32_t land = FIRST_LAND, float rough = 0, bool mixed = false);

    void new_land(bool own = false);
    uint32_t next_land(bool own = false) const;  // the seed new_land(own) makes the next land from (the card names its weather)
    float storms() const  // how often storms come in this land (its temperament's)
    {
        const Temper *t = land_temper(world_.seed(), lands_);
        return t ? t->storms : 1.f;
    }

    // How rough this land is: the first 0, then rougher by the land crossed to, the fourth on as rough as it gets.
    float land_rough() const
    {
        return std::min(1.f, float(lands_) * 0.34f);
    }

    void index_lines();

    void apply_parts();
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
    int open_regions();
    void rep_text(char *out, size_t n);
    bool region_done(int r) const;

    void spawn_at_camp(int c);

    void place_stranded();

    // Where the job leads: its place, or the truck to recover.
    V3 job_spot() const
    {
        return job_.kind == J_RECOVER ? stranded_ : world_.site(job_.to).p;
    }

    bool pulling() const  // the winch on something to drag out (a meteorite, a stuck truck, a fallen trunk)
    {
        return hooked_ >= 0 || stranded_hooked_ || fallen_.hooked;
    }

    // A base: a camp, or a cabin put back in use (fuel, repairs, rest and travel; the garage is at camps).
    bool is_base(int s) const
    {
        const Site &site = world_.site(s);
        return site.kind == CAMP || (site.kind == CABIN && (restored_ >> s & 1));
    }

    int nearest_base(V3 p) const;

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
        return wind_in(gust_, sinf(time_ * 0.31f), sinf(time_ * 0.17f));
    }
    // The wind at a gust of g (0..1), its slow swings of strength and bearing at s1 and s2 (-1..1).
    V3 wind_in(float g, float s1, float s2) const
    {
        // (a storm's wind, in gusts: a gale's the hardest)
        const float storm = weather_.storm * (region_ == AUTUMN ? 3.5f : 2.2f) * (0.5f + 0.8f * g);
        const float k = (1 + weather_.rain * 0.8f + weather_.dust * 1.6f + weather_.snow * 0.6f) * (1 + storm);
        return V3{1.1f + 0.6f * s1, 0, 0.35f + 0.2f * s2} * k;
    }
    // A storm's gusts on the truck's side (N, world), in that wind at a gust of g: felt at the wheel, a gale's the
    // hardest, never enough to roll it.
    V3 storm_push(V3 wind, float g) const
    {
        const float gale = weather_.storm * (region_ == AUTUMN ? 1.f : region_ == DESERT ? 0.6f : 0.45f);
        return demo_ ? V3{0, 0, 0} : V3{wind.x, 0, wind.z} * (gale * 220.f * (0.4f + g));
    }

    // A storm's name, as said when it comes and when it goes.
    const char *storm_name() const
    {
        return region_ == DESERT ? "sandstorm" : region_ == SNOW ? "blizzard" : region_ == AUTUMN ? "gale" : "thunderstorm";
    }
    void storm_step(float dt);
    void forecast(char *out, int n) const;  // the camps' weather report: the storm now, the next one's when, or fair

    void weather_step(float dt);
    bool fell_trunk(uint32_t salt);  // a gale's trunk down across a woodland trail near the truck (false: none near, or one hooked)
    void fallen_step(float dt);      // a fallen trunk on the winch, swung round; gone the morning after
    V3 fallen_hook() const           // where a fallen trunk takes the winch's chain: toward its crown, up its side
    {
        return fallen_.root + (fallen_.top - fallen_.root) * 0.72f + V3{0, 0.4f, 0};
    }
    float fallen_turn(V3 pull) const;  // the turn a fallen trunk has still to go (radians, signed) pulled that way
    bool fallen_hits(V3 top, float room) const;  // a fallen trunk lying out to there: within room of the truck where it stands

    void set_light(View *v) const;

    // ---- driving -----------------------------------------------------------------------------------
    void drive(float dt, const Input &in);

    void drivetrain(float dt, float v);
    void engine_heat(float dt);
    float air_temp() const;

    void collide();

    void chase(float dt, const Input &in);

    float building_cut(V3 a, V3 b) const;

    bool pennant_seen();
    bool line_clear(V3 eye, V3 at);

    // ---- what happens as it drives -----------------------------------------------------------------
    void progress(float dt);

    void recover(float dt);

    void meteorites(float dt);

    bool in_sight(const Animal &a, float ahead) const;
    void log_species(const Animal &a, bool photo);
    const Animal *photo_subject() const;
    bool photo();

    void wildlife(float dt);

    // ---- albums and the expedition's end -------------------------------------------------------------
    // the album, kept from land to land (a new driver's afresh): every kind seen and photographed (by Species)
    uint16_t album_seen_ = 0, album_photos_ = 0;
    // a later build's kinds in its save (the album's seen and photographed, the land's seen and photographed): never
    // shown here, written back as they came, so its album goes through this build whole
    uint16_t album_later_[4] = {};
    // a shower over the desert now and then (its own: the woods' rain stops at its edge), and how long since rain fell
    // on the desert (s): its tortoises come out after rain
    bool desert_shower_ = false;
    float dry_t_ = 1e6f;
    // the land's end: Frost Pass open and its summit reached. The land these are for, its days, metres and tows as it
    // began (its own told from them), and how far its ending has come (END_*)
    static constexpr uint8_t END_STAMPED = 1, END_SHOWN = 2, END_GOLD = 4;
    uint32_t end_land_ = 0, end_days0_ = 0;
    float end_m0_ = 0, end_wait_ = 0;
    int end_tows0_ = 0;
    uint8_t end_state_ = 0;
    // the passport, kept from land to land (a new driver's afresh): a stamp for each land crossed, the latest few kept
    // (the latest first), all of them counted, and those gold (everything in the land found)
    struct Stamp {
        uint32_t seed = 0;
        uint16_t days = 0, km10 = 0;  // (km10: tenths of a km)
        uint8_t lands = 0, tows = 0, trails = 0, gold = 0;
    };
    static constexpr int STAMPS = 5;
    Stamp stamps_[STAMPS];
    int stamps_n_ = 0, stamped_ = 0, golds_ = 0, times_page_ = 0;
    MenuKind end_back_ = M_NONE;  // where the land's card goes back to when closed (the passport, opened from it)
    int frost_top() const;  // Frost Pass's summit: its mark on the skyline (-1: none)
    bool land_crossed() const;
    void expedition_end(float dt);
    Stamp land_so_far() const;  // the land's numbers since it began, as its stamp keeps them
    void land_label(char *out, int n, const Stamp &s) const;
    // postcards: a place found, taken again at its moment (the time of day or the weather its kind has: dusk at an arch,
    // the rain over the falls, fresh snow on a cairn), this land's by place, and the places told of this visit; all
    // taken (kept from land to land); the page shown; when next to look
    enum Moment : uint8_t { MO_DAWN, MO_DUSK, MO_NIGHT, MO_WEATHER, MO_FRESH };
    uint64_t cards_ = 0, card_told_ = 0;
    int postcards_ = 0, cards_page_ = 0;
    float card_wait_ = 0;
    Moment moment(int s) const;
    bool moment_now(int s) const;
    const char *moment_name(int s) const;
    void moment_said(int s, char *out, int n) const;  // its moment as it is now: in a storm, the storm by its name
    // whether its postcard is taken from at (a falls from before its face, where its water runs, not from behind its
    // lip; any other place from all round), and how that is said (before: from where it is taken; a falls seen from
    // behind, the way round to its foot, which faces its river: half the falls' trails end behind them)
    bool card_here(int s, V3 at) const;
    const char *card_how(int s, bool before = true) const
    {
        return world_.site(s).kind != FALLS ? "stop facing it" : before ? "stop at its foot" : "go round to the river side";
    }
    int card_in_view(float far) const;  // a place found, its postcard not taken, in the middle of the view and at its moment
    // A place in the land's set of postcards: any but a camp, and but a wreck hauled away whose postcard was not taken
    // (nothing left where it lay to take; one taken before stays)
    bool card_in_set(int s) const
    {
        const Site &site = world_.site(s);
        return site.kind != CAMP && !(site.kind == WRECK && (salvaged_ >> s & 1) && !(cards_ >> s & 1));
    }
    bool postcard();
    void postcards(float dt);

    void challenges(float dt);
    uint32_t daily_key() const  // today: the date's day, else the game's (marked apart, so the date coming in starts afresh)
    {
        return day_in_ ? day_in_ : 0x80000000u | days_;
    }
    int daily_trail() const;      // today's trail (one in a region open, found or not), or -1
    int daily_pay(int t) const;   // what it pays on top, run today
    void daily_tell(float dt);    // said once a session, a while after setting off
    void radio_call(float dt);    // the next call, when the truck is free to answer it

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
    // A new truck comes with the first tier of each part fitted to the one driven (not bare stock), and its own part
    // (TRUCK_PART: the Burro's tyres, the Bison's armour, the Jackal's suspension, the Ox's low gears) at the second.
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
        if (TRUCK_PART[t] >= 0) {
            stash_[t][TRUCK_PART[t]] = std::max<uint8_t>(stash_[t][TRUCK_PART[t]], 2);
        }
    }
    // ---- achievements --------------------------------------------------------------------------------
    uint32_t feats_met() const;  // those the progress so far has earned (a clean trail is told as it is run: feats_due_)
    void check_feats(float dt);  // once a second: one new achievement at a time, told and kept

    void unlock_trucks();

    void mark_explored(float x, float z);
    bool explored(float x, float z) const;

    static int popcount(uint32_t v)
    {
        int n = 0;
        for (; v; v &= v - 1) {
            ++n;
        }
        return n;
    }

    void reveal(V3 c, float radius);

    // Fuel by the litre where the camp is: dearer the farther out (it comes up the passes by truck).
    float fuel_price() const
    {
        static const float PRICE[NREGIONS] = {1.5f, 2.f, 2.6f, 3.2f};
        return PRICE[std::clamp<int>(world_.site(camp_).region, 0, NREGIONS - 1)] * (level_ == 2 ? 1.4f : 1.f);
    }
    int truck_worth() const;
    // Mending it from nothing to as new: a twentieth of its worth (a stock pickup 300, a kitted crawler over 3,000).
    float repair_rate() const
    {
        return 0.05f * float(truck_worth()) * (level_ == 2 ? 1.25f : 1.f);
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
        return int(std::max(0.f, tank() - fuel_) * fuel_price() + 0.5f) + std::max(0, cans_max() - cans_) * 15;
    }
    int service_cost() const
    {
        return fuel_cost() + repair_cost() + kits_due() * kit_price();
    }
    int kits_due() const  // the spare repair kits a camp would sell (two in the truck at most; Easy: nothing breaks, none)
    {
        return level_ == 0 ? 0 : std::max(0, 2 - kits_);
    }
    // The most the camps put on the slate: more as the passes open (the tows out there cost more).
    int slate_max() const
    {
        return (DEBT_MAX + 400 * (opened_ - 1)) / (level_ == 2 ? 2 : 1);
    }

    // A tow to the nearest base from p: a call-out and the way out there (the trails' winding, then crawling off them),
    // times how hard the spot is to work in (steep, soft, dug in, deep water, on its roof, far off the trails, at night,
    // in a storm), at the region's rates. Never cheap: about a job's pay from near a camp, several from deep in the hills.
    struct TowQuote {
        int camp = -1, cost = 0;
        float way = 0, hard = 1, off = 0, deep = 0;  // m out; 1 an easy verge, 3 and more a bad spot; m off the trails; water, m
        char why[48] = "";                           // what makes it hard, for the card
    };
    TowQuote tow_quote(V3 p, bool roof, float sink) const;
    float off_trails(V3 p, V3 *on = nullptr) const;
    float deepest_sink() const;
    // What a part fitted now fetches handed over in place of Marks (half what its tier cost), and the part to give up for
    // a bill: the least that covers it, else the most there is (-1: nothing above stock).
    int part_trade(int p) const
    {
        return tiers_[p] > 0 ? PARTS[p].price[tiers_[p]] / 2 : 0;
    }
    int part_for(int bill) const;
    // A part handed over, as it is said (the tow card, a tow's message): what goes ("winch"; the lockers by their tier:
    // "low gears") and what it goes back to ("the hand winch", "the 4.0 V6"), each 24 bytes.
    void traded(int p, char *what, char *back) const
    {
        const int t = std::clamp(int(tiers_[p]), 1, 3);
        snprintf(what, 24, "%s", p == P_LOCKERS ? PARTS[p].what[t] : PARTS[p].name);
        snprintf(back, 24, p == P_ENGINE ? "the %s" : "%s", p == P_ENGINE ? ENGINES[vehicle_][t - 1] : PART_BACK[p][t - 1]);
        what[0] = char(tolower(what[0]));
        if (p == P_ENGINE) {
            back[4] = char(tolower(back[4]));  // ("the stock 2.4 four")
        }
    }
    int settle(int bill, bool parts, char *how, int how_n);
    // Change for a part handed over that was worth more than its bill: off the slate first, the rest in Marks.
    void give_back(int change)
    {
        const int off = std::min(owed_, std::max(0, change));
        owed_ -= off, marks_ += std::max(0, change) - off;
    }

    // (left: why a tow came as the save was loaded, said before what it cost)
    void towed(const TowQuote &q, int paid, int slated, const char *part, const char *left = nullptr);
    void passer_by(const TowQuote &q);

    void service();

    void earn(int m);
    // What a camp does for a broke driver it adds to the slate.
    // What is paid now, the rest on the slate (help when broke), never more than slate_max() owed.
    void spend(int cost)
    {
        const int paid = std::min(marks_, cost);
        marks_ -= paid;
        owed_ = std::min(slate_max(), owed_ + cost - paid);
    }

    void region_complete(int reg);

    // ---- jobs --------------------------------------------------------------------------------------
    // Standing: reputation past what opens the last pass, 0 at 750 to 1 at 1,500 (no more past it). Known that well,
    // radio calls come oftener, from farther, for more; fragile loads are offered more and pay more; the trail of the
    // day pays more.
    float standing() const
    {
        return std::clamp(float(rep_ - REP_GATE[NREGIONS - 1]) / 750.f, 0.f, 1.f);
    }
    static constexpr int FRAGILE_PAY = 30;  // what a fragile load pays anyone over a plain one (%)
    int fragile_pay() const  // what it pays you (%)
    {
        return FRAGILE_PAY + int(40 * standing());
    }
    void make_offers(int camp);

    void describe(const Job &j, char *out, int cap, char *note, int ncap) const;

    void take_job(const Job &j);

    void finish_job();

    void knock_cargo(float k);

    void salvage(float dt);

    // ---- the player's taps -------------------------------------------------------------------------
    void action();
    void right_with_jack();  // (a jack used: righted near where it lies)
    // Where the truck can be set down near p (ridgeback_menus.cpp): within reach, facing yaw0 (or across it), or toward
    // *to when given and keep_off from it, and not by the spots it slid from; level false: nowhere near level enough
    // (at p, the ground's height there); holds false: the best of spots all too steep for it to stay put on, braked.
    struct SetDown {
        V3 at;
        float yaw, top;  // facing; the highest ground under it
        bool level, holds;
    };
    SetDown set_down_spot(V3 p, float yaw0, float reach, bool across, const V3 *to, float keep_off, const V3 *slid, int n_slid);  // (not const: the world caches trees)
    bool set_down(const SetDown &s, float *slide = nullptr);  // (placed there and settled: whether it stands still)
    void set_down_near(V3 p, float yaw0, float reach, bool across, const V3 *to = nullptr, float keep_off = 0);
    void back_to_flag();  // (on a trail: set down by the last flag passed, to try the stretch again)

    void button(int b);

    // What the winch would hook: its point; what it is (a tree's kind + 1, or -1 a rock, 0 anything else) and, for a
    // tree, its trunk's radius there (for the strap round it).
    bool find_anchor(V3 *out, int *what = nullptr, float *trunk = nullptr) const;

    void hook_to(V3 anchor);

    void winch();

    // ---- menus -------------------------------------------------------------------------------------
    void row(int i, bool enabled, const char *note, const char *fmt, ...) __attribute__((format(printf, 5, 6)));
    // A row's picture, and a second line saying what it is for (and its tiers, as pips).
    void deco(int i, uint8_t icon, const char *sub = "", int have = -1, int of = 0)
    {
        menu_.icon[i] = icon;
        snprintf(menu_.sub[i], sizeof(menu_.sub[i]), "%s", sub);
        menu_.pips[i] = have >= 0 ? uint8_t(std::min(have, 15) | std::min(of, 15) << 4) : 0;
    }

    void open_menu(MenuKind k);

    void choose(int c);

    bool confirmed(int menu, int row, int price, const char *what);

    void toast(const char *fmt, ...) __attribute__((format(printf, 2, 3)));
    void in_sight_toast(float yaw);

    void show_toast(const char *text)
    {
        toast_frame_ = steps_, toast_rest_ = 0;
        snprintf(toast_, sizeof(toast_), "%s", text);
        ++toast_seq_;
        toast_left_ = toast_full_ = 2.f + 0.035f * float(strlen(text));  // (as long as it takes to read: 2.5 s to 5 s)
    }
    void toasts(float dt);

    void refresh_hud_line();

    // ---- the truck's look this frame ---------------------------------------------------------------
    void fill_look();

    // ---- the pilot (the title screen, tests) ------------------------------------------------------
    int trail_step(int i, int dir) const
    {
        if (dir > 0) {
            return world_.trail_next(i);
        }
        return i > 0 && world_.trail_next(i - 1) == i ? i - 1 : -1;
    }

    void junction();

    Input autopilot(float dt);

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

    void mark(uint16_t *fb, float x, float y, int s, bool big) const;

    void draw_minimap(uint16_t *fb) const;

    bool target(V3 *t) const;
    bool guide(V3 *t) const;  // with no target: what the compass suggests (dimmed)
    void way_step(float dt);  // Easy's compass along the trails
    void way_begin(V3 t);
    void way_push(int i, float g, int from);
    void way_expand();
    void way_found();
    int trail_point_near(V3 p) const;

    void draw_tilt(uint16_t *fb) const;

    void draw_speed(uint16_t *fb) const;

    void reveal_view(int part);

    void draw_spot(uint16_t *fb) const;

    void draw_compass(uint16_t *fb) const;

    void open_map();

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
    void map_move(float dt, const Input &in);

    bool map_tap(int tx, int ty);

    bool base_of(int s) const  // (a camp or a cabin opened again: placed first, named always)
    {
        return world_.site(s).kind == CAMP || is_base(s);
    }

    void map_marks(Hud *out) const;

    template <class ToPx>
    void draw_breaks(uint16_t *fb, ToPx to_px, bool mini) const;

    void draw_map(uint16_t *fb) const;
};

}  // namespace rb
}  // namespace games
