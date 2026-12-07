// SPDX-License-Identifier: Apache-2.0
// Ridgeback's world: four regions in bands along z, ridges between them
// crossed at a gate, mountains at the sides. Each region has camps and
// places worth finding, trails between them, a river (water, a dry wash in
// the desert, ice in the snow), mud, rock fields and forests; ravines and
// rock walls across the open country, more of them the further on.
#include <string.h>
#include <stdio.h>

#include <algorithm>
#include <vector>

#include "ridgeback.h"
#include "ridgeback_land.h"

namespace games {
namespace rb {
using land::hills;
using land::nearest_on;
using land::vnoise;

namespace {
const char *const REGION_NAMES[NREGIONS] = {"Pine Ridge", "Birch Hollow", "Red Mesa", "Frost Pass"};

const Palette PALS[NREGIONS] = {
    // Pine Ridge
    {
        0x5A8FD6, 0xE4DCC6, 0xAFC0D2, 0x8FA6BE, 0xFFFFFF, 0xFFF1DC, 0xC4D6EE, 0.62f, 0.58f, 16, 46,
        {0x7FA34A, 0x8CAD4F, 0x76994A}, {0xB3AA62, 0xA5A25E}, 0x9CC05A, 0xF6EEF8, {0xD4B27C, 0xC8A670}, {0x725238, 0x7E5C40},
        {0x8D8A80, 0x7F7D75}, 0x8D8A80, {0xC2AE84, 0xB7A27A}, 0x3F86B8, {0x908A7E, 0x7E7A72}, 0x3A2A1C
    },
    // Birch Hollow
    {
        0x6C8FCB, 0xF1D2A6, 0xC9B6A6, 0xA98F80, 0xFFF4E4, 0xFFD9A8, 0xD8C8C0, 0.72f, 0.58f, 18, 46,
        {0xB59A45, 0xC4A24A, 0xA88E40}, {0xC9A85A, 0xBE9C50}, 0xD9B250, 0xC8502E, {0x7A5638, 0x6E4E32}, {0x6C4E34, 0x78583A},
        {0x8A857A, 0x7A766C}, 0x8A857A, {0xB59E78, 0xA8916C}, 0x46708E, {0x8C8676, 0x7A7566}, 0x3A2A1C
    },
    // Red Mesa
    {
        0x2D3F7A, 0xF09A62, 0xB0708A, 0x8A4E5E, 0xF6A88A, 0xFFB070, 0xB8A0C8, 0.8f, 0.62f, 20, 48,
        {0xD49A5E, 0xCC9058, 0xDDA466}, {0xE0AE70, 0xD8A468}, 0xC7B06A, 0xE8D6A0, {0xF2DCAE, 0xE8CF9C}, {0xF0C890, 0xE8BE84},
        {0xB4563A, 0x9E4A34}, 0xCC7048, {0xD0A070, 0xC89466}, 0xC89466, {0xB05A3E, 0x984A34}, 0x8A5A36
    },
    // Frost Pass
    {
        0x7F9AC0, 0xD0DAE6, 0xB4C2D4, 0x96A8C0, 0xE6ECF2, 0xFFF6EC, 0xB8C8E0, 0.58f, 0.62f, 14, 44,
        {0xEEF2F7, 0xE2E9F2, 0xF6F9FC}, {0xFFFFFF, 0xF4F8FC}, 0x6A6458, 0xFFFFFF, {0xB2ACA4, 0xA6A098}, {0xFFFFFF, 0xF2F6FA},
        {0x5C6068, 0x50545C}, 0x666A72, {0xE4EAF0, 0xDCE3EA}, 0xA8D4E8, {0x5E626A, 0x54575E}, 0x8A96A4
    },
};

struct PlaceName {
    const char *name, *lore;
};
// Every camp and place: its name and a line of its story (by region: 2 camps, then 8 places; three sets of 40).
constexpr int NAME_SETS = 3, NAMES_PER_SET = NREGIONS * 10;
const PlaceName NAMES[] = {
    {"Larch Camp", "A ranger's camp under the larches: fuel, a workbench and a board of jobs."},
    {"Fern Hollow Camp", "A camp in a fern-filled hollow. The stove is always warm."},
    {"Hatchet Cairn", "Surveyors stacked it in 1958 to mark the hatchet line. Somebody keeps adding stones."},
    {"Bear Hill Lookout", "The fire watch left in '79. The logbook's last line: quiet season, saw the elk again."},
    {"Trapper Pete's Cabin", "A stove, a cot and a calendar stuck on March. The door still latches."},
    {"The Green Hauler", "A logging truck that missed the bend. Ferns grow through the cab now."},
    {"Whisper Falls", "You hear it long before you see it. The pool below is cold enough to hurt."},
    {"Old Grandfather", "A pine older than the maps. Three people can't reach round it."},
    {"Mossback Cairn", "So mossy it looks grown, not built."},
    {"Ridge Mast", "The rangers' radio mast, its ladder rusted to the third rung."},
    {"Aspen Camp", "A camp among the aspens, leaves always in the coffee."},
    {"Copper Leaf Camp", "An old mill yard turned camp, the best workshop in the valley."},
    {"Hollow Mill", "A saw mill's office. The wheel outside turned until the creek moved away."},
    {"Copper Arch", "A stone bridge the river cut, then left behind."},
    {"The Lantern Birch", "Its leaves turn first every autumn: the valley's clock."},
    {"Kestrel Tower", "Birdwatchers built it. The view is worth the climb."},
    {"The Orchard Tractor", "Left where it last ploughed. Apples still fall on its seat."},
    {"Leafdrop Falls", "Every autumn the pool below fills with gold."},
    {"Shepherd's Cairn", "Built to find the way home in the fog."},
    {"Twin Birches", "Two trunks, one root. Travellers tie ribbons to them."},
    {"Saguaro Camp", "A camp in the shade of giant cactus. Water is worth more than fuel here."},
    {"Cinder Flats Camp", "A camp on black cinder, far out on the flats."},
    {"Sunset Arch", "At dusk the sun sits right in it. People drive for days to see that."},
    {"Eagle Rim", "The mesa ends in a sheer drop. On a clear day you can see the pass."},
    {"The Prospector's Cart", "Its owner went looking for copper and never came back for it."},
    {"Dry Wash Cairn", "It marks the only safe way down when the flash floods come."},
    {"Old Windpump", "It still turns, pumping water nobody comes for."},
    {"The Needle's Eye", "A hole in the rock you can just fit a truck through. Can you?"},
    {"Painted Steps", "Red, orange, white: the mesa's layers like a stairway."},
    {"Adobe Station", "A mail stop for riders, a century gone."},
    {"Frostbite Camp", "A hut and a fuel drum below the pass. Mind the ice on the step."},
    {"High Col Camp", "The highest camp of all, wind-scoured, the stars close."},
    {"Steam Pool", "Hot water in the snow. Drivers stop here to thaw their hands."},
    {"Summit Cairn", "The highest stones in the pass. Add one and make a wish."},
    {"Avalanche Hut", "A shelter dug into the slope, its door on the downhill side."},
    {"Cloud Ledge", "Above the clouds most mornings. Below, nothing but white."},
    {"Weather Station", "Its instruments still log the wind, for no one."},
    {"Bubbling Spring", "Warm enough that ice never forms round it."},
    {"The Snowcat", "Lost in a whiteout. Its tracks point at the hut it never reached."},
    {"Lost Climber's Cairn", "No name, just stones. Everyone who passes adds one."},
    // ---- a second and third name for every place (another land draws from all three) ----
    {"Spruce Gap Camp", "A camp in the gap between two spruce stands. The kettle never cools."},
    {"Tamarack Camp", "Built round an old fire tower's footings: fuel, tools and the day's work."},
    {"Survey Peg Cairn", "Stacked over a brass survey peg. The date on it is worn to a smudge."},
    {"Owl Point Lookout", "Owls nest under the cab now. The watcher's chair still faces west."},
    {"Widow Hale's Cabin", "Swept and tidy, as if she just stepped out. Her tea tin is still full."},
    {"The Rusty Skidder", "A log skidder that slid off the ridge. Moss has its tyres now."},
    {"Ribbon Falls", "A thin white thread down a black cliff. It freezes solid in winter."},
    {"The Lightning Pine", "Split by a strike and still growing, both halves green."},
    {"Fog Line Cairn", "It stands where the morning fog stops. Above it, always sun."},
    {"Pine Mast Relay", "A relay mast for the logging radios. It still hums in the wind."},
    {"Hazel Camp", "A camp among the hazels, nuts underfoot all autumn."},
    {"Millpond Camp", "Built by the old millpond. The ducks have opinions about trucks."},
    {"Cider Press House", "Barrels stacked to the rafters, all empty. It still smells sweet."},
    {"Fox Gate", "A rock arch just wide enough for a fox, or a careful truck."},
    {"The Council Oak", "The valley's elders met under it. The bench round it is carved with names."},
    {"Bell Tower Ruin", "The chapel is gone, the tower stayed. The bell rings in a gale."},
    {"The Milk Lorry", "Its last round ended in the ditch. The churns still stand in a row behind."},
    {"Amber Steps", "A staircase of little falls, brown as tea from the peat."},
    {"Harvest Cairn", "One stone added every harvest. It is taller than you now."},
    {"The Weeping Beech", "Its branches reach the ground all round: a room made of leaves."},
    {"Mesquite Camp", "A camp in a mesquite thicket: shade, fuel, and a radio for the weather."},
    {"Rimrock Camp", "Up on the rimrock, where the wind keeps the dust off."},
    {"Keyhole Arch", "Shaped like a keyhole. They say the right truck unlocks the mesa."},
    {"Long View Point", "Three canyons meet below. Count the hawks."},
    {"The Ore Hopper", "An ore car that rolled off the old rails, still half full of copper rock."},
    {"Coyote Cairn", "Coyotes mark it every night. Drivers mark it every day."},
    {"Signal Butte Mast", "A heliograph post from the survey days, its mirrors long gone."},
    {"The Twin Spans", "Two arches side by side, like spectacles on the rock's nose."},
    {"Vulture's Perch", "A ledge over a drop so deep the river below looks like string."},
    {"Stage Stop Ruin", "Coaches changed horses here. The trough still catches rain."},
    {"Icefall Camp", "A hut and a heater under the icefall. Listen to it creak at night."},
    {"Ptarmigan Camp", "The last camp before the col, named for the white birds round it."},
    {"Kettle Spring", "It bubbles like a kettle about to boil. Drivers warm their soup in it."},
    {"Windward Cairn", "Built on the windward side, so it never drifts under."},
    {"Ranger's Bothy", "Four walls, a bunk and a logbook full of thank-yous."},
    {"Glacier Window", "A gap in the ridge with the whole glacier framed in it."},
    {"Avalanche Mast", "Its sensors warn the valley. Its light blinks green: all quiet."},
    {"Mist Pool", "Steam hangs over it day and night, glowing at dusk."},
    {"The Plough Truck", "A snowplough that met a bigger drift. Its blade points at the sky."},
    {"Pennant Cairn", "A pole of faded pennants on top, snapping in the wind."},
    {"Cold Creek Camp", "A camp where the creek runs clear and cold. Fill your bottles."},
    {"Hemlock Camp", "Deep in the hemlocks: dark at noon, warm inside."},
    {"Elk Horn Cairn", "Topped with an antler someone found nearby. It points north."},
    {"Smoke Ridge Lookout", "The tallest tower on the ridge. The map on its table still shows the old burn."},
    {"Snowshoe Cabin", "Snowshoes hang by the door, ready for a winter that comes early up here."},
    {"The Lost Bus", "A school bus, painted over twice. Nobody knows how it got up here."},
    {"Thunder Chute", "Not tall, but loud: the whole river squeezed through one crack."},
    {"The Twisted Fir", "Grown in a spiral, as if it turned to watch the sun go round."},
    {"Lookout Path Cairn", "It marks where the old path to the lookout leaves the road."},
    {"Weather Vane Mast", "A copper fox on top, turning to face whatever weather comes."},
    {"Rowan Camp", "Red rowan berries over the gate. The birds eat well here."},
    {"Goose Meadow Camp", "Geese stop on the meadow every autumn. So do drivers."},
    {"The Beekeeper's Hut", "Hives behind, honey jars inside, labelled in neat old handwriting."},
    {"Ivy Bridge", "A stone arch swallowed by ivy. You can just make out the date carved on it."},
    {"The Old Walnut", "Its nuts are the size of fists. The squirrels guard it fiercely."},
    {"Pigeon Loft Tower", "Racing pigeons were raised here. A few still come home."},
    {"The Hay Wain", "A hay cart left mid-field, its wheels sunk to the hubs."},
    {"Mill Race Falls", "Where the mill's channel spills back into the river, foaming."},
    {"Boundary Cairn", "Two farms argued over it for fifty years. It hasn't moved."},
    {"The Hollow Elm", "Hollow enough to stand inside. Children carved it a door."},
    {"Yucca Camp", "Yuccas round a water tank. Fuel is cheap out here, water is not."},
    {"Dust Devil Camp", "Out where the dust devils dance. Shut the door behind you."},
    {"Window Rock", "A square hole high in the cliff, blue sky through it."},
    {"Canyon Lip", "Step to the edge and look down: the canyon goes on for ever."},
    {"The Tin Lizzie", "A very old car, sand-blasted down to bare metal and pride."},
    {"Lizard Cairn", "Lizards sun on it all day. Drive slowly."},
    {"Fire Tank Tower", "A water tank on legs. The ladder is warm to the touch at noon."},
    {"Hourglass Arch", "Wide at the top and bottom, thin in the middle. It won't stand for ever."},
    {"Sundown Shelf", "Flat rock facing west: the best seat for the sunset."},
    {"Assay Office", "Where miners weighed their luck. The scales still balance."},
    {"Crampon Camp", "Spikes, ropes and fuel: everything for the climb."},
    {"Starfield Camp", "So high and clear the stars come down to the snow."},
    {"Blue Pool", "Hot water, bright blue, in a ring of ice."},
    {"Whiteout Cairn", "Tall and painted red, so you can find it in a whiteout."},
    {"Signal Hut", "The old relay hut. The radio still crackles if you switch it on."},
    {"Eagle's Saddle", "A notch in the ridge, a valley on each side."},
    {"Ice Watch Tower", "It watched the glacier for a hundred years. The glacier won."},
    {"Smoking Rock", "Steam rises from a crack in the stone. Snow never settles on it."},
    {"The Lost Snowmobile", "Half buried, its headlight staring out of the drift."},
    {"Last Step Cairn", "The last cairn before the top. Most turn back here."},
};
const char *const KIND_NAMES[NKINDS] = {"Camp", "Cairn", "Lookout", "Cabin", "Wreck", "Arch", "Falls", "Giant tree", "Hot spring", "Overlook"};

float sq(float x)
{
    return x * x;
}
}  // namespace

const char *region_name(int r)
{
    return REGION_NAMES[std::clamp(r, 0, NREGIONS - 1)];
}
const Palette &palette(int r)
{
    return PALS[std::clamp(r, 0, NREGIONS - 1)];
}
const char *species_name(int k)
{
    static const char *const N[NSPECIES] = {"a red deer", "a fox", "a wild boar", "a jackrabbit", "a coyote", "a mountain goat", "a snow hare",
                                            "an elk", "a lynx", "a desert tortoise"
                                           };
    return N[std::clamp(k, 0, NSPECIES - 1)];
}

const char *site_kind_name(int k)
{
    return KIND_NAMES[std::clamp(k, 0, NKINDS - 1)];
}
const char *challenge_name(int i)
{
    static const char *const N[MAX_CHALLENGES] = {"Boulder Run",     "Fern Gully", "Lookout Climb", "Copper Creek", "Leaf Ledge",   "Hollow Climb",
                                                  "Red Steps",       "Wash Out",   "Slickrock Stair", "Ice Ledge",  "White Wall",   "Cornice Crawl",
                                                  "Granite Spine",   "Saddle Stair", "Devil's Backbone", "Knife Ridge"
                                                 };
    return N[std::clamp(i, 0, MAX_CHALLENGES - 1)];
}

const char *site_name(int i)
{
    return NAMES[std::clamp(i, 0, int(sizeof(NAMES) / sizeof(NAMES[0])) - 1)].name;
}
const char *site_lore(int i)
{
    return NAMES[std::clamp(i, 0, int(sizeof(NAMES) / sizeof(NAMES[0])) - 1)].lore;
}

float site_yaw(int s)
{
    return hash2(s, 7, 3) * TAU;
}

float World::place_yaw(int s) const
{
    for (int k = 0; k < n_streams_; ++k) {
        if (streams_[k].site == s) {
            return streams_[k].yaw;
        }
    }
    return site_yaw(s);
}

// Each falls turned to face its river where the river's line passes nearest (looked for a metre at a time, 24 m
// either way), its stream from the pool at its foot (2 m out) down to the water's edge (where the ground first dips
// under the surface) and 1.5 m on into it, bent a little to one side; where the river runs dry (its water held low
// by a low bank), down to the bed's lowest by its line, a pool there. Never over ground more than 0.6 m above the
// foot: a falls in a hollow, only its pool (sunk level at its foot: World::pool_h).
void World::make_streams()
{
    n_streams_ = 0;
    for (int s = 0; s < n_sites_ && n_streams_ < MAX_STREAMS; ++s) {
        const Site &site = sites_[s];
        if (site.kind != FALLS) {
            continue;
        }
        float best = 1e18f, bx = site.p.x, bz = site.p.z;
        for (int k = -24; k <= 24; ++k) {
            const float x = site.p.x + float(k), z = river_z(site.region, x), d = sq(x - site.p.x) + sq(z - site.p.z);
            if (d < best) {
                best = d, bx = x, bz = z;
            }
        }
        const float len = std::max(sqrtf(best), 6.f);
        const V3 f{(bx - site.p.x) / len, 0, (bz - site.p.z) / len}, side{f.z, 0, -f.x};
        float end = -1, low = 1e9f, at_low = len, high = -1e9f, climb = 0;
        for (float t = 3; t < len + 6 && end < 0 && high < site.p.y + 0.6f; t += 0.5f) {
            const float x = site.p.x + f.x * t, z = site.p.z + f.z * t, h = height_fn(x, z);
            high = std::max(high, h);
            if (h < river_top(site.region, x)) {
                end = t + 1.5f;
            } else if (h < low) {
                low = h, at_low = t, climb = high;
            }
        }
        Stream &m = streams_[n_streams_++];
        m.site = s, m.yaw = atan2f(f.x, f.z), m.dry = end < 0;
        if (end < 0 && (at_low < len - 4 || low > site.p.y + 0.1f || climb > site.p.y + 0.6f)) {  // (a hollow)
            at_low = 2.5f;
        }
        end = end < 0 ? at_low : end;
        m.x0 = m.z0 = 1e9f, m.x1 = m.z1 = -1e9f;
        // (a long bend to one side, a wiggle in it)
        const float bend = (hash2(s, 9, 4) - 0.5f) * 1.6f, wiggle = (hash2(s, 9, 5) - 0.5f) * 1.2f, wide = (m.dry ? 1.7f : Stream::HALF * 1.34f) + 0.1f;
        for (int k = 0; k < Stream::N; ++k) {
            const float u = float(k) / float(Stream::N - 1), t = 2 + (end - 2) * u;
            m.p[k] = V3{site.p.x, 0, site.p.z} + f * t + side * (bend * sinf(u * PI) + wiggle * sinf(u * 3 * PI));
            m.x0 = std::min(m.x0, m.p[k].x - wide), m.x1 = std::max(m.x1, m.p[k].x + wide);
            m.z0 = std::min(m.z0, m.p[k].z - wide), m.z1 = std::max(m.z1, m.p[k].z + wide);
        }
        m.x0 = std::min(m.x0, site.p.x - 3), m.x1 = std::max(m.x1, site.p.x + 3);  // (and the pool at its foot)
        m.z0 = std::min(m.z0, site.p.z - 3), m.z1 = std::max(m.z1, site.p.z + 3);
    }
}

// The ground at a falls' pool (h as it was): sunk level 0.2 m under the falls' foot, its rim eased into the land over
// about a metre (none at the rock's face).
float World::pool_h(float x, float z, float h) const
{
    for (int k = 0; k < n_streams_; ++k) {
        const Site &site = sites_[streams_[k].site];
        const float dx = x - site.p.x, dz = z - site.p.z;
        if (dx * dx + dz * dz < 25) {
            const float fx = sinf(streams_[k].yaw), fz = cosf(streams_[k].yaw);
            const float r = sqrtf(sq((dx * fz - dz * fx) / 2.6f) + sq((dx * fx + dz * fz - 1.2f) / 1.6f));  // (1 at its edge)
            h = std::min(h, mixf(site.p.y - 0.2f, h, smoothstep(1, 1.5f, r)));
        }
    }
    return h;
}

// A falls' water at x, z (World::cell's triangles): its pool (an oval at its foot, as wide as the lip's notch and its
// shoulders' feet), a pool where its stream comes to a dry river bed, the stream between (a third wider by the river);
// the stream's index, -1 for none.
int World::stream_at(float x, float z) const
{
    for (int k = 0; k < n_streams_; ++k) {
        const Stream &m = streams_[k];
        if (x < m.x0 || x > m.x1 || z < m.z0 || z > m.z1) {
            continue;
        }
        const float fx = sinf(m.yaw), fz = cosf(m.yaw);
        auto oval = [&](V3 c, float ra, float rb) {  // (ra across, rb along)
            const float dx = x - c.x, dz = z - c.z, u = dx * fx + dz * fz, a = dx * fz - dz * fx;
            return sq(a / ra) + sq(u / rb) < 1;
        };
        const Site &site = sites_[m.site];
        if (oval(V3{site.p.x + fx * 0.9f, 0, site.p.z + fz * 0.9f}, 2.6f, 1.7f) || (m.dry && oval(m.p[Stream::N - 1], 1.6f, 1.2f))) {
            return k;
        }
        for (int e = 0; e + 1 < Stream::N; ++e) {
            const V3 a = m.p[e], b = m.p[e + 1];
            const float dx = b.x - a.x, dz = b.z - a.z, t = clampf(((x - a.x) * dx + (z - a.z) * dz) / std::max(1e-4f, dx * dx + dz * dz), 0, 1);
            const float half = Stream::HALF * (1 + 0.34f * (float(e) + t) / float(Stream::N - 1));
            if (sq(x - a.x - dx * t) + sq(z - a.z - dz * t) < half * half) {
                return k;
            }
        }
    }
    return -1;
}

// ---- building ----------------------------------------------------------------------------------
void World::add_trail(V3 a, V3 b, uint32_t seed, bool wiggle)
{
    const float len = length(V3{b.x - a.x, 0, b.z - a.z});
    const int n = std::max(2, int(len / 10));
    const V3 d = norm(V3{b.x - a.x, 0, b.z - a.z}), side{d.z, 0, -d.x};
    const float wig = wiggle ? std::min(16.f, len * 0.08f) : 0, ph = hash2(int(seed), 3, 9) * TAU, waves = 1 + float(int(len / 90));
    for (int k = 0; k <= n && n_trail_ < MAX_TRAIL; ++k) {
        const float t = float(k) / float(n);
        const float off = wig * sinf(t * PI * waves + ph) * sinf(t * PI);
        trail_[n_trail_] = a + (b - a) * t + side * off;
        trail_[n_trail_].y = 0;
        trail_link_[n_trail_] = k < n ? int16_t(n_trail_ + 1) : int16_t(-1);
        ++n_trail_;
    }
}

void World::add_path(const V3 *pts, int n)
{
    for (int k = 0; k < n && n_trail_ < MAX_TRAIL; ++k) {
        trail_[n_trail_] = {pts[k].x, 0, pts[k].z};
        trail_link_[n_trail_] = k + 1 < n ? int16_t(n_trail_ + 1) : int16_t(-1);
        ++n_trail_;
    }
}

void World::index_trails()
{
    std::vector<uint16_t> counts(size_t(BX * BZ), 0);
    auto each = [&](int i, auto &&fn) {
        const int j = trail_link_[i];
        if (j < 0) {
            return;
        }
        const float x0 = std::min(trail_[i].x, trail_[j].x) - 14, x1 = std::max(trail_[i].x, trail_[j].x) + 14;
        const float z0 = std::min(trail_[i].z, trail_[j].z) - 14, z1 = std::max(trail_[i].z, trail_[j].z) + 14;
        for (int bz = std::max(0, int((z0) / BUCKET)); bz <= std::min(BZ - 1, int(z1 / BUCKET)); ++bz) {
            for (int bx = std::max(0, int((x0 + HALF_W) / BUCKET)); bx <= std::min(BX - 1, int((x1 + HALF_W) / BUCKET)); ++bx) {
                fn(bz * BX + bx);
            }
        }
    };
    for (int i = 0; i < n_trail_; ++i) {
        each(i, [&](int b) {
            ++counts[size_t(b)];
        });
    }
    int sum = 0;
    for (int b = 0; b < BX * BZ; ++b) {
        bucket_first_[b] = uint16_t(sum);
        sum += counts[size_t(b)];
    }
    bucket_first_[BX * BZ] = uint16_t(sum);
    bucket_items_.assign(size_t(sum), 0);
    std::vector<uint16_t> fill(bucket_first_, bucket_first_ + BX * BZ);
    for (int i = 0; i < n_trail_; ++i) {
        each(i, [&](int b) {
            if (fill[size_t(b)] < bucket_first_[b + 1]) {
                bucket_items_[fill[size_t(b)]++] = uint16_t(i);
            }
        });
    }
}

namespace {
// FNV-1a, 64 bits, fed a value at a time (World::digest)
struct Fnv {
    uint64_t h = 14695981039346656037ull;
    void bytes(const void *p, size_t n)
    {
        for (size_t i = 0; i < n; ++i) {
            h = (h ^ static_cast<const uint8_t *>(p)[i]) * 1099511628211ull;
        }
    }
    void i(int32_t v)
    {
        bytes(&v, 4);
    }
    void f(float v)
    {
        bytes(&v, 4);
    }
    void v3(V3 v)
    {
        f(v.x), f(v.y), f(v.z);
    }
};
}  // namespace

// The land in one number: its places and the falls' streams, trails, trail flags, landforms, breaks and their
// crossings, ledges, crawls and their rocks, crates, posts, rivers and its height every 16 m, and what the caches
// answer: the ground, its cells and trees every 66 m (33 cells, 11 tree blocks: no two of those share a cache slot, so
// an answer left from the land before is read back here as the game would read it) and a few blocks of the far land.
// A seed makes the same land fresh or after any other (ridgeback-lands, ridgeback-check).
uint64_t World::digest()
{
    Fnv d;
    d.i(int32_t(seed_)), d.f(rough_), d.i(int32_t(salt_));
    for (int k = 0; k < NREGIONS; ++k) {
        d.f(gate_x_[k]), d.f(water_[k]), d.i(n_knolls_[k]);
        for (int i = 0; i < n_knolls_[k]; ++i) {
            d.f(knoll_x_[k][i]), d.f(knoll_z_[k][i]), d.f(knoll_h_[k][i]);
        }
        d.bytes(river_lv_[k], sizeof(river_lv_[k]));
    }
    d.i(n_sites_);
    for (int i = 0; i < n_sites_; ++i) {
        d.v3(sites_[i].p), d.i(sites_[i].kind << 16 | sites_[i].region << 8 | sites_[i].name);
    }
    d.i(n_streams_);
    for (int i = 0; i < n_streams_; ++i) {
        for (const V3 &p : streams_[i].p) {
            d.v3(p);
        }
        d.f(streams_[i].yaw), d.i(streams_[i].site * 2 + streams_[i].dry);
    }
    d.i(n_trail_);
    for (int i = 0; i < n_trail_; ++i) {
        d.v3(trail_[i]), d.i(trail_link_[i] * 2 + trail_graded_[i]);
    }
    d.bytes(joint_a_.data(), joint_a_.size() * 2), d.bytes(joint_b_.data(), joint_b_.size() * 2);
    d.i(n_landforms_);
    for (int i = 0; i < n_landforms_; ++i) {
        const Landform &f = landforms_[i];
        d.f(f.x), d.f(f.z), d.f(f.h), d.f(f.r), d.f(f.len), d.f(f.ca), d.f(f.sa), d.f(f.top);
        for (const V3 &w : f.way) {
            d.v3(w);
        }
        d.i(f.track), d.i(f.kind << 16 | f.region << 8 | f.landmark << 1 | f.marked);
    }
    d.i(n_breaks_);
    for (int i = 0; i < n_breaks_; ++i) {
        const Break &b = breaks_[i];
        d.i(b.n), d.f(b.len), d.f(b.depth), d.f(b.half), d.i(b.n_notch), d.f(b.x0), d.f(b.z0), d.f(b.x1), d.f(b.z1), d.i(b.kind << 8 | b.region);
        for (int k = 0; k < b.n; ++k) {
            d.v3(b.p[k]), d.f(b.s[k]);
        }
        d.bytes(b.notch, size_t(b.n_notch) * 4), d.bytes(b.shown, sizeof(b.shown));
    }
    d.i(n_crossings_);
    for (int i = 0; i < n_crossings_; ++i) {
        const Crossing &c = crossings_[i];
        d.v3(c.p), d.f(c.dx), d.f(c.dz), d.f(c.span), d.i(c.brk);
    }
    d.i(n_ledges_);
    for (int i = 0; i < n_ledges_; ++i) {
        const Ledge &l = ledges_[i];
        d.i(l.n), d.f(l.len), d.f(l.in), d.f(l.out), d.f(l.x0), d.f(l.z0), d.f(l.x1), d.f(l.z1), d.i(l.region);
        for (int k = 0; k < l.n; ++k) {
            d.v3(l.p[k]), d.v3(l.up[k]), d.f(l.s[k]);
        }
    }
    d.i(n_crawls_);
    for (int i = 0; i < n_crawls_; ++i) {
        d.v3(crawl_a_[i]), d.v3(crawl_b_[i]);
    }
    d.i(n_crawl_rocks_);
    for (int i = 0; i < n_crawl_rocks_; ++i) {
        const CrawlRock &c = crawl_rocks_[i];
        d.i(c.key), d.f(c.x), d.f(c.z), d.f(c.r), d.f(c.ry), d.f(c.sink);
    }
    d.i(n_challenges_);
    for (int i = 0; i < n_challenges_; ++i) {
        const Challenge &c = challenges_[i];
        d.i(c.n), d.i(c.region << 16 | c.level << 8 | c.name);
        for (int k = 0; k < c.n; ++k) {
            d.v3(c.flag[k]);
        }
    }
    for (int i = 0; i < CRATES; ++i) {
        d.v3(crates_[i]), d.i(crate_up_[i]);
    }
    d.i(n_posts_);
    for (int i = 0; i < n_posts_; ++i) {
        d.v3(posts_[i]);
    }
    d.bytes(coarse_.data(), coarse_.size() * 2);
    for (float z = 33; z < WORLD_Z; z += 66) {
        for (float x = 31 - HALF_W; x < HALF_W - 30; x += 66) {
            const CellInfo &c = cell(int(floorf(x / CELL)), int(floorf(z / CELL)));
            d.f(c.trail), d.f(c.water), d.bytes(c.col, sizeof(c.col)), d.v3(c.n[0]), d.v3(c.n[1]), d.f(c.tdx), d.f(c.tdz), d.f(c.toff);
            d.i(c.mat[0] << 24 | c.mat[1] << 16 | c.wet << 8 | c.rock);
            if (c.rock) {
                d.v3(c.rk.c), d.f(c.rk.r), d.f(c.rk.ry), d.i(int32_t(c.rk.seed)), d.i(c.rk.region);
            }
            const Contact t = touch(x, z);
            d.f(ground(x, z)), d.f(t.h), d.v3(t.n), d.i(t.surface << 2 | t.rock << 1 | t.ice);
            const Tree *tr = tree(int(floorf(x / (CELL * 3))), int(floorf(z / (CELL * 3))));
            d.i(tr != nullptr);
            if (tr) {
                d.v3(tr->base), d.f(tr->h), d.i(tr->kind), d.i(int32_t(tr->tone)), d.i(int32_t(tr->seed));
            }
        }
    }
    const int budget = far_budget;
    far_budget = 8;
    for (int b = 0; b < 8; ++b) {
        const int i0 = (2 + 5 * b % 11) * FAR_B, j0 = (1 + 3 * b) * FAR_B, j1 = std::min(FAR_NZ, j0 + FAR_B);
        far_ready(i0, j0);
        for (int j = j0; j <= j1; ++j) {
            for (int i = i0; i <= i0 + FAR_B; ++i) {
                d.f(far_h(i, j)), d.i(i < i0 + FAR_B && j < j1 ? int32_t(far_col(i, j)) : 0);
            }
        }
    }
    far_budget = budget;
    for (int k = 0; k < 24; ++k) {
        d.i(int32_t(outer_block_colour(1 + 5 * k % 26, 1 + k * 43 / 24)));
    }
    return d.h;
}

bool World::build(uint32_t seed, float rough, bool mixed)
{
    mixed = mixed && seed != FIRST_LAND;  // (the first land: always as it was)
    if (built_ && seed == seed_ && clampf(rough, 0, 1) == rough_ && mixed == mixed_) {
        return false;  // (this land: it stands as it is, its caches too)
    }
    built_ = true;
    seed_ = seed;
    rough_ = clampf(rough, 0, 1);
    mixed_ = mixed;
    salt_ = seed == FIRST_LAND ? 0 : (seed * 2654435761u) >> 4 | 1;
    n_breaks_ = n_crossings_ = 0;
    n_ledges_ = 0;
    n_crawls_ = n_crawl_rocks_ = 0;
    n_streams_ = 0;  // (none till make_streams: the land's heights without the last land's pools)
    far_h_.assign(size_t((FAR_NX + 1) * (FAR_NZ + 1)), 0);
    far_col_.assign(size_t(FAR_NX * FAR_NZ), 0);
    far_done_.assign(size_t(FAR_BX * FAR_BZ), 0);
    outer_col_.assign(size_t(OUTER_NX * OUTER_NZ), 0);
    Rng r(seed), nr(seed ^ 0x5EEDu);  // (the names and the places' order from their own stream: the layout's stays as it was)
    Rng mr(seed ^ 0x313Du);           // (and a mixed land's mix from one of its own)
    n_sites_ = n_trail_ = 0;
    memset(trail_graded_, 0, sizeof(trail_graded_));
    for (int k = 0; k < NREGIONS; ++k) {
        n_knolls_[k] = 0;
    }
    for (int k = 0; k < NREGIONS; ++k) {
        gate_x_[k] = r.range(-110, 110);
    }
    static const uint8_t KINDS[NREGIONS][8] = {
        {CAIRN, TOWER, CABIN, WRECK, FALLS, GIANT, CAIRN, TOWER},
        {CABIN, ARCH, GIANT, TOWER, WRECK, FALLS, CAIRN, GIANT},
        {ARCH, OVERLOOK, WRECK, CAIRN, TOWER, ARCH, OVERLOOK, CABIN},
        {SPRING, CAIRN, CABIN, OVERLOOK, TOWER, SPRING, WRECK, CAIRN},
    };
    for (int reg = 0; reg < NREGIONS; ++reg) {
        const float z0 = float(reg) * BAND;
        const int first = n_sites_;
        // camps: one by the way in, one far in
        const float in_x = reg == 0 ? 0 : gate_x_[reg - 1];
        // each place's name from one of the three sets (the first land: the first set), and the places shuffled
        auto name_of = [&](int slot) {
            const int set = salt_ == 0 ? 0 : int(nr.f() * NAME_SETS) % NAME_SETS;
            return uint8_t(set * NAMES_PER_SET + reg * 10 + slot);
        };
        int order[8] = {0, 1, 2, 3, 4, 5, 6, 7};
        if (salt_ != 0) {
            for (int k = 7; k > 0; --k) {
                std::swap(order[k], order[int(nr.f() * float(k + 1)) % (k + 1)]);
            }
        }
        // a mixed land's eight places: any of the region's three names for each slot (mix: slot + 8 x set), no more
        // than three of a kind nor more lookouts than knolls, and a cabin among them (its supplies open a base)
        int mix[8] = {0, 1, 2, 3, 4, 5, 6, 7};
        if (mixed_) {
            int pool[24], count[NKINDS] = {}, n = 0;
            for (int c = 0; c < 24; ++c) {
                pool[c] = c;
            }
            for (int c = 23; c > 0; --c) {
                std::swap(pool[c], pool[int(mr.f() * float(c + 1)) % (c + 1)]);
            }
            for (int c = 0; c < 24 && n < 8; ++c) {
                const int kind = KINDS[reg][pool[c] % 8];
                if (count[kind] < 3 && ((kind != OVERLOOK && kind != TOWER) || count[OVERLOOK] + count[TOWER] < MAX_KNOLLS)) {
                    ++count[kind], mix[n++] = pool[c];
                }
            }
            for (int c = 0; c < 24 && count[CABIN] == 0; ++c) {
                if (KINDS[reg][pool[c] % 8] == CABIN) {
                    ++count[CABIN], mix[7] = pool[c];
                }
            }
        }
        sites_[n_sites_++] = {{in_x + r.range(-20, 20), 0, z0 + 34}, CAMP, uint8_t(reg), name_of(0)};
        sites_[n_sites_++] = {{r.range(-220, 220), 0, z0 + 300 + r.range(-12, 12)}, CAMP, uint8_t(reg), name_of(1)};
        // places worth finding: a jittered 4 x 2 grid, away from the river and the camps
        for (int k = 0; k < 8 && n_sites_ < MAX_SITES; ++k) {
            const float gx = -330 + 220 * float(k % 4) + r.range(-60, 60);
            float gz = z0 + (k < 4 ? 95 : 250) + r.range(-30, 30);
            const int slot = mixed_ ? mix[k] % 8 : order[k];  // which of the region's places stands in this spot
            const uint8_t kind = KINDS[reg][slot];
            if (kind == FALLS || kind == SPRING) {
                gz = river_z(reg, gx) + (r.f() < 0.5f ? -16.f : 16.f);  // by the water
            } else if (fabsf(gz - river_z(reg, gx)) < 22) {
                gz += gz < river_z(reg, gx) ? -24.f : 24.f;
            }
            if ((kind == OVERLOOK || kind == TOWER) && n_knolls_[reg] < MAX_KNOLLS) {  // a lookout: on a knoll of its own, to look out from
                // (an overlook's higher: it is there for the view; a tower has its own height)
                knoll_x_[reg][n_knolls_[reg]] = gx, knoll_z_[reg][n_knolls_[reg]] = gz, knoll_h_[reg][n_knolls_[reg]] = kind == OVERLOOK ? 14.f : 8.f;
                ++n_knolls_[reg];
            }
            sites_[n_sites_++] = {{gx, 0, gz}, kind, uint8_t(reg), mixed_ ? uint8_t(mix[k] / 8 * NAMES_PER_SET + reg * 10 + 2 + slot) : name_of(2 + slot)};
        }
        // trails: a tree joining the region's places and gates (Prim), and two loops
        std::vector<V3> nodes;
        for (int s = first; s < n_sites_; ++s) {  // (each place's trail ends in front of it, where a truck parks, not through its buildings)
            const float yaw = site_yaw(s);
            nodes.push_back(sites_[s].p + V3{sinf(yaw), 0, cosf(yaw)} * 13.f);
        }
        if (reg > 0) {
            nodes.push_back({gate_x_[reg - 1], 0, z0 + 2});
        }
        if (reg < NREGIONS - 1) {
            nodes.push_back({gate_x_[reg], 0, z0 + BAND - 2});
        }
        const int n = int(nodes.size());
        std::vector<bool> in(size_t(n), false);
        std::vector<std::pair<int, int>> edges;
        in[0] = true;
        for (int added = 1; added < n; ++added) {
            float best = 1e18f;
            int bi = -1, bj = -1;
            for (int i = 0; i < n; ++i) {
                for (int j = 0; j < n; ++j) {
                    if (in[size_t(i)] && !in[size_t(j)]) {
                        const float d = sq(nodes[size_t(i)].x - nodes[size_t(j)].x) + sq(nodes[size_t(i)].z - nodes[size_t(j)].z);
                        if (d < best) {
                            best = d, bi = i, bj = j;
                        }
                    }
                }
            }
            in[size_t(bj)] = true;
            edges.push_back({bi, bj});
        }
        for (int loop = 0; loop < 2; ++loop) {  // the shortest joins not yet made
            float best = 1e18f;
            int bi = -1, bj = -1;
            for (int i = 0; i < n; ++i) {
                for (int j = i + 1; j < n; ++j) {
                    bool have = false;
                    for (auto &e : edges) {
                        have = have || (e.first == i && e.second == j) || (e.first == j && e.second == i);
                    }
                    const float d = sq(nodes[size_t(i)].x - nodes[size_t(j)].x) + sq(nodes[size_t(i)].z - nodes[size_t(j)].z);
                    if (!have && d < best && d > 60 * 60) {
                        best = d, bi = i, bj = j;
                    }
                }
            }
            if (bi >= 0) {
                edges.push_back({bi, bj});
            }
        }
        for (auto &e : edges) {
            add_trail(nodes[size_t(e.first)], nodes[size_t(e.second)], seed + uint32_t(n_trail_));
        }
    }
    index_trails();
    make_landforms();
    make_joints();
    make_breaks();  // (from their own stream, after the trails and landforms they keep clear of)
    make_ledges();  // (the same, clear of the breaks too)
    hf.init(CELL, [](void *ctx, float x, float z) {
        return static_cast<const World *>(ctx)->height_fn(x, z);
    }, this);
    cells_.forget();
    trees_.forget();
    for (int reg = 0; reg < NREGIONS; ++reg) {
        water_[reg] = 0;
    }
    for (int s = 0; s < n_sites_; ++s) {
        sites_[s].p.y = height_fn(sites_[s].p.x, sites_[s].p.z);
    }
    for (int i = 0; i < n_landforms_; ++i) {
        landforms_[i].top = height_fn(landforms_[i].x, landforms_[i].z);
    }
    coarse_.assign(size_t(COARSE_NX * COARSE_NZ), 0);
    for (int j = 0; j < COARSE_NZ; ++j) {
        for (int i = 0; i < COARSE_NX; ++i) {
            coarse_[size_t(j * COARSE_NX + i)] = int16_t(clampf(height_fn(float(i) * COARSE - HALF_W, float(j) * COARSE) * 10, -32000, 32000));
        }
    }
    // The rivers' levels: 2.25 m below the hills at the bed, but always a
    // little below the ground on either bank (to 26 m out, where the water
    // ends), so it stays in its channel instead of flooding low ground beside
    // it or hanging over a dip (a stretch whose banks fall away runs low).
    for (int reg = 0; reg < NREGIONS; ++reg) {
        for (int k = 0; k < RIVER_N; ++k) {
            const float x = float(k) * 2 - HALF_W, zr = river_z(reg, x);
            float lv = hills(x, zr, false, salt_) - 2.25f;
            for (float off : {
                        -26.f, -21.f, -16.f, -11.f, 11.f, 16.f, 21.f, 26.f
                    }) {
                lv = std::min(lv, height_fn(x, zr + off) - 0.25f);
            }
            river_lv_[reg][k] = lv;
        }
        // Then eased along its course, so its surface slopes gently instead of zigzagging wherever a bank dips:
        // averaged twice over 4 m each way, then over 2 m four times, never more than 0.2 m over where it was (which
        // was 0.25 m under the banks: still in its channel, and about as much of it under water as before).
        float *lv = river_lv_[reg], raw[RIVER_N], a[RIVER_N];
        std::copy(lv, lv + RIVER_N, raw);
        auto ease = [&](int r) {
            for (int k = 0; k < RIVER_N; ++k) {
                float s = 0;
                for (int m = k - r; m <= k + r; ++m) {
                    s += lv[std::clamp(m, 0, RIVER_N - 1)];
                }
                a[k] = s / float(2 * r + 1);
            }
            for (int k = 0; k < RIVER_N; ++k) {
                lv[k] = std::min(a[k], raw[k] + 0.2f);
            }
        };
        for (int r : {
                    2, 2, 1, 1, 1, 1
                }) {
            ease(r);
        }
    }
    make_challenges(r);
    {
        Rng rr(seed ^ 0x5C1A7Bu);  // (the crawls from their own stream: the rest of the land as it was)
        make_crawls(rr);
    }
    Rng cr(seed ^ 0xC2A7Eu);  // (the second two of each region's crates from their own stream: the first land's first eight stay put)
    for (int i = 0; i < CRATES; ++i) {  // crates: off the trails, by rocks or in the woods, away from camps and places
        const int reg = i < 2 * NREGIONS ? i / 2 : (i - 2 * NREGIONS) / 2;
        Rng &rr = i < 2 * NREGIONS ? r : cr;
        V3 best{0, 0, float(reg) * BAND + 180}, best_climb{};
        float score = -1e9f, score_climb = -1e9f;
        const bool climb = crate_climb_slot(i);
        crate_up_[i] = 0;
        float climb_fallback = -1e9f, fallback_dh = 0;  // (no climb to be had: the best height over distance; a pennant if it is
        V3 best_fallback{};                               // a lesser climb still, 4 m up and 8.5 degrees on the way)
        for (int tries = 0; tries < (climb ? 200 : 40); ++tries) {
            V3 p{rr.range(-HALF_W + 90, HALF_W - 90), 0, float(reg) * BAND + rr.range(40, BAND - 50)};
            if (climb && (tries & 1) && n_trail_ > 0) {  // (half of them up off a trail or a summit's track: where climbs are)
                const V3 t = trail_[size_t(rr.range(0, float(n_trail_) - 0.01f))];
                const float a = rr.range(0, TAU), r = rr.range(30, 110);
                p = V3{t.x + sinf(a) * r, 0, t.z + cosf(a) * r};
                if (region_at(p.z) != reg || fabsf(p.x) > HALF_W - 90 || p.z < float(reg) * BAND + 40 || p.z > float(reg + 1) * BAND - 50) {
                    continue;
                }
            }
            float near_site = 1e9f;
            for (int s = 0; s < n_sites_; ++s) {
                near_site = std::min(near_site, length(V3{sites_[s].p.x - p.x, 0, sites_[s].p.z - p.z}));
            }
            float level;
            bool crowded = false;  // apart from the region's other crates
            for (int k = 0; k < i; ++k) {
                crowded = crowded || (region_at(crates_[k].z) == reg && length(V3{crates_[k].x - p.x, 0, crates_[k].z - p.z}) < (i < 2 * NREGIONS ? 150.f : 110.f));
            }
            if (near_site < 45 || trail_distance(p.x, p.z) < 18 || water(p.x, p.z, &level) || crowded || in_break(p.x, p.z, 4) >= 0) {
                continue;
            }
            const float sc = rockiness(p.x, p.z) + vnoise(p.x / 40, p.z / 40, 31 + salt_) + rr.f() * 0.3f;  // a rock field or a wood
            if (sc > score) {
                score = sc, best = p;
            }
            if (climb) {  // (one a region up a climb from a trail: 30-110 m off it, 5 m or more over it, 14 degrees or more on the way)
                float bd = 1e18f;
                V3 tp{};
                for (int t = 0; t < n_trail_; ++t) {
                    const float d2 = sq(trail_[t].x - p.x) + sq(trail_[t].z - p.z);
                    if (d2 < bd) {  // (any trail, a summit's track too: no easy way up to it)
                        bd = d2, tp = trail_[t];
                    }
                }
                const float dist = sqrtf(bd), dh = height_fn(p.x, p.z) - height_fn(tp.x, tp.z);
                // (passable, if hard: no step on the straight way up steeper than ~42 degrees, nor the spot itself)
                float worst = 0, h0 = height_fn(tp.x, tp.z);
                for (int k = 1; k <= 12; ++k) {
                    const float u = float(k) / 12, h = height_fn(tp.x + (p.x - tp.x) * u, tp.z + (p.z - tp.z) * u);
                    worst = std::max(worst, fabsf(h - h0) / std::max(0.5f, dist / 12));
                    h0 = h;
                }
                const bool passable = worst < 0.9f && terrain(p.x, p.z).n.y > 0.75f;
                const float c = rockiness(p.x, p.z) + 0.05f * dh + rr.f() * 0.2f;
                if (dist > 30 && dist < 110 && dh > 5 && dh > 0.25f * dist && passable && c > score_climb) {
                    score_climb = c, best_climb = p;
                }
                if (dist > 30 && dist < 110 && passable && dh / dist > climb_fallback) {
                    climb_fallback = dh / dist, best_fallback = p, fallback_dh = dh;
                }
            }
        }
        if (climb && score_climb > -1e8f) {
            best = best_climb, crate_up_[i] = 2;
        } else if (climb && climb_fallback > 0.08f) {
            best = best_fallback;  // (up something, at least)
            crate_up_[i] = fallback_dh > 4 && climb_fallback > 0.15f ? 1 : 0;
        }
        for (int pass = 0; pass < 3; ++pass) {  // out of any rock it landed in (it would hide inside)
            const int ci = int(floorf(best.x / CELL)), cj = int(floorf(best.z / CELL));
            for (int j = cj - 2; j <= cj + 2; ++j) {
                for (int k = ci - 2; k <= ci + 2; ++k) {
                    const CellInfo &c = cell(k, j);
                    V3 d{best.x - c.rk.c.x, 0, best.z - c.rk.c.z};
                    const float l = length(d), need = c.rk.r + 0.9f;
                    if (c.rock && l < need) {
                        d = l > 0.01f ? d * (1 / l) : V3{1, 0, 0};
                        best = V3{c.rk.c.x, 0, c.rk.c.z} + d * need;
                    }
                }
            }
        }
        crates_[i] = {best.x, height_fn(best.x, best.z), best.z};
    }
    make_posts();
    // The falls' pools and streams last (by the rivers' levels; no draws), so the trails, crawls, crates and posts
    // lie as they did before falls had them; what was cached on the way (heights, cells, trees) made again with them.
    make_streams();
    hf.forget();
    cells_.forget();
    trees_.forget();
    return true;
}

// Marker posts: along each trail line, one every ~30 m (the first 15 m in), on alternate sides 3.1 m off the middle;
// none by a place, in water, on a rock, or at the world's rim.
void World::make_posts()
{
    n_posts_ = 0;
    float run = 15;
    int side = 1;
    for (int i = 0; i < n_trail_ && n_posts_ < int(sizeof(posts_) / sizeof(posts_[0])); ++i) {
        const int n = trail_link_[i];
        if (n < 0) {
            run = 15;  // (a line's end: the next line starts afresh)
            continue;
        }
        const V3 a = trail_[i], b = trail_[n];
        run -= sqrtf(sq(b.x - a.x) + sq(b.z - a.z));
        if (run > 0) {
            continue;
        }
        run = 30;
        side = -side;
        const V3 d = norm(V3{b.x - a.x, 0, b.z - a.z} + V3{1e-4f, 0, 0});
        const float x = a.x - d.z * 3.1f * float(side), z = a.z + d.x * 3.1f * float(side);
        float level;
        bool ok = fabsf(x) < HALF_W - 60 && z > 20 && z < WORLD_Z - 20 && !water(x, z, &level) && fabsf(z - river_z(region_at(z), x)) > 14;
        for (int s = 0; ok && s < n_sites_; ++s) {
            ok = sq(sites_[s].p.x - x) + sq(sites_[s].p.z - z) > 16 * 16;
        }
        const int ci = int(floorf(x / CELL)), cj = int(floorf(z / CELL));
        for (int j = cj - 1; ok && j <= cj + 1; ++j) {
            for (int k = ci - 1; ok && k <= ci + 1; ++k) {
                const CellInfo &c = cell(k, j);
                ok = !c.rock || sq(c.rk.c.x - x) + sq(c.rk.c.z - z) > sq(c.rk.r + 0.8f);
            }
        }
        if (ok) {
            posts_[n_posts_++] = {x, height_fn(x, z), z};
        }
    }
}

float World::rockiness(float x, float z) const
{
    return vnoise(x / 40, z / 40, 77 + salt_);
}

float World::softness(float x, float z) const
{
    return vnoise(x / 26, z / 26, 40 + salt_);
}

float World::woods(float x, float z) const
{
    return vnoise(x / 40, z / 40, 31 + salt_);
}

// Each region's three challenge trails: from a trailhead near a camp or a
// place, a route of flags picked step by step through the hardest ground that
// is still drivable (no slope past about 32 degrees, no water past the
// stock wading depth), towards another place.
void World::make_crawls(Rng &r)
{
    n_crawl_rocks_ = n_crawls_ = 0;
    auto add = [&](V3 m, float rad, float ry, float sink) {  // a rock, in a cell of its own, off the roads
        const int i = int(floorf(m.x / CELL)), j = int(floorf(m.z / CELL));
        const int32_t key = j * 65536 + (i + 32768);
        if (n_crawl_rocks_ >= MAX_CRAWL_ROCKS || trail_distance(m.x, m.z) < rad + 2.5f) {
            return;
        }
        for (int k = 0; k < n_crawl_rocks_; ++k) {
            if (crawl_rocks_[k].key == key) {
                return;
            }
        }
        crawl_rocks_[n_crawl_rocks_++] = {key, m.x, m.z, rad, ry, sink};
    };
    for (int reg = 0; reg < NREGIONS && n_challenges_ < MAX_CHALLENGES; ++reg) {
        const float z0 = float(reg) * BAND;
        // the region's hardest line up: a landform's long end or a flank, 85-140 m out to 12 m short of its top,
        // steep (the steepest 2 m of it at most 35 degrees) and climbing far, dry, clear of places and of its road, its
        // sign on fair ground
        float best = -1e9f;
        V3 A{}, B{};
        for (int pass = 0; pass < 2 && best < -1e8f; ++pass)  // (none found: again, a shorter line, more of it by a road)
            for (int k = 0; k < n_landforms_; ++k) {
                const Landform &f = landforms_[k];
                if (f.region != reg) {
                    continue;
                }
                for (int side = 0; side < 4; ++side) {
                    const float sg = (side & 1) ? -1.f : 1.f;
                    const V3 dir = side < 2 ? V3{f.ca * sg, 0, f.sa * sg} : V3{-f.sa * sg, 0, f.ca * sg};
                    const V3 top{f.x, 0, f.z};
                    for (float L = pass ? 60.f : 85.f; L <= 140; L += 27.5f) {
                        const V3 a = top + dir * L, b = top + dir * 12.f;
                        if (a.z < z0 + 30 || a.z > z0 + BAND - 30 || fabsf(a.x) > HALF_W - 80) {
                            continue;
                        }
                        // (the sign: on ground a truck stands on, the way up not yet steep)
                        const V3 a10 = a + dir * 10.f, lat{-dir.z * 2, 0, dir.x * 2};
                        if (fabsf(height_fn(a10.x, a10.z) - height_fn(a.x, a.z)) > (pass ? 4.f : 3.f) ||
                                fabsf(height_fn(a.x + lat.x, a.z + lat.z) - height_fn(a.x - lat.x, a.z - lat.z)) > (pass ? 1.5f : 1.f)) {
                            continue;
                        }
                        bool ok = true;
                        float steep = 0, h = height_fn(a.x, a.z);
                        int roadside = 0;
                        const int n = int((L - 12) / 2);
                        for (int t = 1; t <= n && ok; ++t) {
                            const V3 p = a + (b - a) * (float(t) / float(n));
                            const float hp = height_fn(p.x, p.z);
                            steep = std::max(steep, fabsf(hp - h) / 2), h = hp;
                            float lv;
                            ok = !water(p.x, p.z, &lv) && fabsf(p.z - river_z(reg, p.x)) > 14;
                            for (int s = 0; s < n_sites_ && ok; ++s) {
                                ok = sq(sites_[s].p.x - p.x) + sq(sites_[s].p.z - p.z) > 20 * 20;
                            }
                            roadside += trail_distance(p.x, p.z) < 7 ? 1 : 0;
                        }
                        ok = ok && roadside * (pass ? 3 : 8) <= n;  // (an eighth of it by a road at most: it is its own way up)
                        const float climb = height_fn(b.x, b.z) - height_fn(a.x, a.z);
                        if (!ok || steep > 0.7f || climb < (pass ? 6 : 8)) {
                            continue;
                        }
                        const float score = climb + 25 * std::min(steep, 0.7f) + r.range(0, 3);
                        if (score > best) {
                            best = score, A = a, B = b;
                        }
                    }
                }
            }
        int forms[MAX_LANDFORMS], nforms = 0;
        for (int k = 0; k < n_landforms_; ++k) {
            if (landforms_[k].region == reg) {
                forms[nforms++] = k;
            }
        }
        for (int t = 0; t < 900 && best < -1e8f; ++t) {  // (still none, as a mesa's cliffs leave: a long climb on a landform's skirts)
            V3 a{r.range(-HALF_W + 100, HALF_W - 100), 0, z0 + r.range(50, BAND - 50)};
            if (nforms > 0) {
                const Landform &f = landforms_[forms[t % nforms]];
                const float ang = r.range(0, TAU), d = r.range(f.r + 10, f.r + 80);
                a = V3{f.x + cosf(ang) * d, 0, f.z + sinf(ang) * d};
                if (a.z < z0 + 50 || a.z > z0 + BAND - 50 || fabsf(a.x) > HALF_W - 100) {
                    continue;
                }
            }
            const float e = 2, gx = height_fn(a.x + e, a.z) - height_fn(a.x - e, a.z), gz = height_fn(a.x, a.z + e) - height_fn(a.x, a.z - e);
            if (gx * gx + gz * gz < 0.04f) {
                continue;
            }
            const V3 dir = norm(V3{gx, 0, gz}), b = a + dir * r.range(70, 110);
            bool ok = b.z > z0 + 30 && b.z < z0 + BAND - 30 && fabsf(b.x) < HALF_W - 80;
            float steep = 0, h = height_fn(a.x, a.z);
            int roadside = 0;
            const int n = int(length(b - a) / 2);
            for (int k = 1; k <= n && ok; ++k) {
                const V3 p = a + (b - a) * (float(k) / float(n));
                const float hp = height_fn(p.x, p.z);
                steep = std::max(steep, fabsf(hp - h) / 2), h = hp;
                float lv;
                ok = !water(p.x, p.z, &lv) && fabsf(p.z - river_z(reg, p.x)) > 14;
                for (int si = 0; si < n_sites_ && ok; ++si) {
                    ok = sq(sites_[si].p.x - p.x) + sq(sites_[si].p.z - p.z) > 20 * 20;
                }
                roadside += trail_distance(p.x, p.z) < 7 ? 1 : 0;
            }
            const float climb = height_fn(b.x, b.z) - height_fn(a.x, a.z);
            if (ok && steep <= 0.7f && climb >= (t < 600 ? 10.f : 4.f) && roadside * 4 <= n) {  // (late on: a lesser climb will do)
                best = climb, A = a, B = b;
            }
        }
        if (best < -1e8f) {
            continue;
        }
        // the trail: its sign at the foot, then a flag in each feature of rock (a narrow ring: the rock is driven, not
        // gone round), the line weaving from side to side between them, the last below the top
        Challenge &c = challenges_[n_challenges_];
        c.region = uint8_t(reg), c.level = 4, c.n = 0, c.name = uint8_t(12 + reg);
        const float len = length(B - A);
        c.flag[c.n++] = {A.x, height_fn(A.x, A.z), A.z};
        crawl_a_[n_crawls_] = A, crawl_b_[n_crawls_] = B, ++n_crawls_;
        // its rock, a feature every 6-8 m from 10 m in, in turn (higher in the harder lands). The rocks are level on
        // top, so on a slope their downhill face stands taller: past 20 degrees only a low boulder under one wheel;
        // past 31 the grade is the test
        const V3 dir = norm(B - A), side{-dir.z, 0, dir.x};
        const float hi = 1 + 0.08f * float(reg);
        int kind = int(r.below(4));
        float weave = r.f() < 0.5f ? 1.f : -1.f;
        for (float s = 10; s < len - 6 && c.n < MAX_FLAGS - 1; s += r.range(6, 8)) {
            weave = -weave;
            const V3 m = A + dir * s + side * (weave * r.range(0.6f, 1.5f)), m0 = m - dir * 2.f, m1 = m + dir * 2.f;
            const float grade = fabsf(height_fn(m1.x, m1.z) - height_fn(m0.x, m0.z)) / 4;
            V3 flag = m;  // (where the feature is driven: its flag)
            if (grade > 0.6f) {
                flag = A + dir * s;  // (the grade alone: on the line)
            } else if (grade > 0.36f) {  // (steep: one low boulder under one wheel, a twist the grade lets a truck climb)
                add(m + side * (weave * 0.8f), 0.5f, 0.32f, 0.1f);
            } else {
                switch (kind++ % 4) {
                case 0:  // a step across the line: both wheels up a ledge of ~0.3-0.4 m
                    add(m, 1.3f, 0.5f * hi, 0.1f);
                    break;
                case 1:  // a boulder under the left wheels, then one under the right: the axles twist
                    add(m + side * 0.8f, 0.6f, 0.55f * hi, 0.12f);
                    add(m - side * 0.8f + dir * 3.5f, 0.6f, 0.55f * hi, 0.12f);
                    flag = m + dir * 1.75f;
                    break;
                case 2:  // a squeeze: two tall rocks, a truck's width and a little between them
                    add(m + side * 2.2f, 0.9f, 1.1f, 0.2f);
                    add(m - side * 2.3f, 0.95f, 1.2f, 0.2f);
                    break;
                default:  // a scatter to pick a line through
                    for (int k = 0; k < 3; ++k) {
                        add(m + side * r.range(-1.1f, 1.1f) + dir * r.range(-1.2f, 1.2f), r.range(0.45f, 0.7f), r.range(0.4f, 0.6f) * hi, 0.1f);
                    }
                }
            }
            c.flag[c.n++] = {flag.x, height_fn(flag.x, flag.z), flag.z};
        }
        c.flag[c.n++] = {B.x, height_fn(B.x, B.z), B.z};
        ++n_challenges_;
    }
    // Each region's second and third trails: their ledge's boulders, fallen from the wall above (the way past them by
    // the edge), and a boulder field over the third's two rockiest legs. Smaller and fewer on an easy trail.
    for (int ci = 0; ci < n_challenges_; ++ci) {
        const Challenge &c = challenges_[ci];
        const int k = c.name < 12 ? c.name % 3 : -1;
        const float big = c.level <= 1 ? 0.55f : c.level == 2 ? 0.8f : 1.f;
        if (k == 1) {
            for (int l = 0; l < n_ledges_; ++l) {
                const Ledge &L = ledges_[l];
                if (L.region != c.region) {
                    continue;
                }
                for (float s = 9; s < L.len - 6; s += r.range(8, 12)) {  // (all on its inner half: the lane by the edge kept)
                    switch (int(r.below(3))) {
                    case 0:  // a boulder against the wall: round it by the edge
                        add(L.at(s, Ledge::HALF - 0.5f * big), 1.1f * big, 0.9f * big, 0.15f);
                        break;
                    case 1:  // a scatter by the wall, the odd one to straddle in the middle
                        for (int n = 0; n < 2; ++n) {
                            add(L.at(s + r.range(-1.5f, 1.5f), n ? r.range(1.6f, Ledge::HALF - 0.6f) : r.range(0.6f, 1.4f)), r.range(0.35f, 0.55f) * big, r.range(0.25f, 0.4f) * big, 0.08f);
                        }
                        break;
                    default:  // a step of rock across its inner half: over it, or round it by the edge
                        add(L.at(s, 1.9f), 1.2f * big, 0.35f * big, 0.1f);
                    }
                }
            }
        } else if (k == 2 && c.n >= 3) {
            int legs[2] = {-1, -1};
            float rough[2] = {-1, -1};
            for (int f = 1; f < c.n; ++f) {
                const float m = rockiness((c.flag[f - 1].x + c.flag[f].x) / 2, (c.flag[f - 1].z + c.flag[f].z) / 2);
                if (m > rough[0]) {
                    legs[1] = legs[0], rough[1] = rough[0], legs[0] = f, rough[0] = m;
                } else if (m > rough[1]) {
                    legs[1] = f, rough[1] = m;
                }
            }
            for (int leg : legs) {
                if (leg < 0) {
                    continue;
                }
                const V3 a = c.flag[leg - 1], b = c.flag[leg];
                const float lg = std::max(1.f, length(V3{b.x - a.x, 0, b.z - a.z}));
                const V3 dir{(b.x - a.x) / lg, 0, (b.z - a.z) / lg}, side{-dir.z, 0, dir.x};
                for (int n = 0; n < 6; ++n) {  // (clear of its flags: those are driven through)
                    const V3 m = V3{a.x, 0, a.z} + dir * (lg * r.range(0.2f, 0.8f)) + side * (r.range(0.6f, 2.6f) * (n % 2 ? 1.f : -1.f));
                    add(m, r.range(0.45f, 0.8f) * big, r.range(0.35f, 0.6f) * big * (1 + 0.08f * float(c.region)), 0.1f);
                }
            }
        }
    }
    std::sort(crawl_rocks_, crawl_rocks_ + n_crawl_rocks_, [](const CrawlRock & a, const CrawlRock & b) {
        return a.key < b.key;
    });
}

bool World::crawl_rock(int i, int j, Rock *out) const
{
    const int32_t key = j * 65536 + (i + 32768);
    const CrawlRock *end = crawl_rocks_ + n_crawl_rocks_;
    const CrawlRock *it = std::lower_bound(crawl_rocks_, end, key, [](const CrawlRock & a, int32_t k) {
        return a.key < k;
    });
    if (it == end || it->key != key) {
        return false;
    }
    out->r = it->r, out->ry = it->ry;
    out->c = {it->x, hf.ground(it->x, it->z).h - it->sink, it->z};
    out->seed = uint32_t(i * 7919 + j * 104729);
    out->region = uint8_t(region_at(it->z));
    return true;
}

float World::crawl_distance(float x, float z) const
{
    float best = 1e9f;
    for (int k = 0; k < n_crawls_; ++k) {
        const V3 a = crawl_a_[k], b = crawl_b_[k];
        const float dx = b.x - a.x, dz = b.z - a.z, t = clampf(((x - a.x) * dx + (z - a.z) * dz) / (dx * dx + dz * dz + 1e-6f), 0, 1);
        best = std::min(best, sq(x - a.x - dx * t) + sq(z - a.z - dz * t));
    }
    return sqrtf(best);
}

// ---- ledges --------------------------------------------------------------------------------------
V3 Ledge::at(float along, float across, V3 *way) const
{
    int i = 0;
    while (i + 2 < n && s[i + 1] < along) {
        ++i;
    }
    const V3 a = p[i], b = p[i + 1];
    const float l = std::max(0.01f, s[i + 1] - s[i]), t = (along - s[i]) / l;
    const V3 dir{(b.x - a.x) / l, 0, (b.z - a.z) / l};
    const float sg = -dir.z * up[i].x + dir.x * up[i].z > 0 ? 1.f : -1.f;  // (the side of its way uphill lies)
    if (way) {
        *way = dir;
    }
    return {a.x + (b.x - a.x) * t - dir.z * sg * across, a.y + (b.y - a.y) * clampf(t, 0, 1), a.z + (b.z - a.z) * t + dir.x * sg * across};
}

// Each region's ledge, from its own stream (the rest of the land as it was). Of up to 1200 tries on its steep flanks
// (17 to 54 degrees across; most round its landforms, where they are): from there, round the flank both ways at the
// level of the shelf's outer edge there, 5 m a step (back onto the level each step, at most 1.5 m across; never
// bending more than 26 degrees a step), until the flank eases, or it comes by a road, a place, water, a break or a
// summit, 110 m at most. A ledge 50 m or more long whose run-outs end on gentle ground (a way on and off it), within the
// region's second trail's reach (no further out of its way than its length allows; in at the end nearer its start),
// with a wall of 2 m or more above it and a drop of 3.5 m or more 12 m out. The highest drop (and the longest) wins.
void World::make_ledges()
{
    Rng r(seed_ ^ 0x1ED6Eu);
    n_ledges_ = 0;
    auto flat = [](V3 a, V3 b) {
        return sqrtf(sq(a.x - b.x) + sq(a.z - b.z));
    };
    auto slope = [&](V3 c, float * g) {  // uphill (unit, level) and how steep
        const float e = 2, gx = (height_fn(c.x + e, c.z) - height_fn(c.x - e, c.z)) / (2 * e), gz = (height_fn(c.x, c.z + e) - height_fn(c.x, c.z - e)) / (2 * e);
        *g = sqrtf(gx * gx + gz * gz);
        return *g > 1e-4f ? V3{gx / *g, 0, gz / *g} : V3{0, 0, 1};
    };
    for (int reg = 0; reg < NREGIONS; ++reg) {
        const float z0 = float(reg) * BAND;
        int rs[16], ns = 0;  // (the second trail's places, as make_challenges picks them)
        for (int s = 0; s < n_sites_ && ns < 16; ++s) {
            if (sites_[s].region == reg) {
                rs[ns++] = s;
            }
        }
        if (ns < 2) {
            continue;
        }
        const int from = rs[4 % ns], to = rs[8 % ns] == from ? rs[9 % ns] : rs[8 % ns];
        const V3 pf = sites_[from].p, pt = sites_[to].p;
        const float direct = flat(pf, pt), reach = std::max(1.9f * direct + 120, 300 + 150 * float(std::min(2, (reg + 1) / 2)));
        int forms[MAX_LANDFORMS], nforms = 0;
        for (int k = 0; k < n_landforms_; ++k) {
            if (landforms_[k].region == reg) {
                forms[nforms++] = k;
            }
        }
        // room for a ledge's line there (a road's bench reaches 8.5 m from its middle; the wall and the fill stop a
        // metre or two past the shelf)
        auto clear = [&](V3 c, float road) {
            float lv;
            bool ok = fabsf(c.x) < HALF_W - 70 && c.z > z0 + 30 && c.z < z0 + BAND - 30 && trail_distance(c.x, c.z) > road && in_break(c.x, c.z, 10) < 0 && !water(c.x, c.z, &lv);
            for (int si = 0; si < n_sites_ && ok; ++si) {
                ok = flat(sites_[si].p, c) > 35;
            }
            for (int k = 0; k < n_landforms_ && ok; ++k) {
                ok = sq(landforms_[k].x - c.x) + sq(landforms_[k].z - c.z) > 16 * 16;
            }
            return ok;
        };
        Ledge best;
        float best_score = -1e9f;
        int tried = 0;
        for (int t = 0; t < 4000 && tried < 80; ++t) {
            V3 p{r.range(-HALF_W + 100, HALF_W - 100), 0, z0 + r.range(70, BAND - 70)};
            if (nforms > 0 && t % 4 != 3) {  // (on a landform's flanks, mostly)
                const Landform &f = landforms_[forms[t % nforms]];
                const float ang = r.range(0, TAU), d = r.range(8, std::max(f.r, f.len) + 30);
                p = V3{f.x + cosf(ang) * d, 0, f.z + sinf(ang) * d};
            }
            if (flat(pf, p) + flat(p, pt) > reach - 60) {  // (only where the trail can reach it)
                continue;
            }
            float g;
            const V3 up0 = slope(p, &g);
            if (g < 0.3f || g > 1.4f || !clear(p, 11)) {
                continue;
            }
            ++tried;
            const V3 e0 = p - up0 * Ledge::HALF;
            const float level = height_fn(e0.x, e0.z);
            // round the flank each way from p: its points, the far ones first
            V3 pts[2][Ledge::MAX_PTS / 2], ups[2][Ledge::MAX_PTS / 2];
            int np[2] = {0, 0};
            for (int side = 0; side < 2; ++side) {
                V3 c = p, a = V3{-up0.z, 0, up0.x} * (side ? -1.f : 1.f);
                while (np[side] < Ledge::MAX_PTS / 2 - 1) {
                    V3 q = c + a * Ledge::STEP, u = slope(q, &g);
                    if (g < 0.25f) {
                        break;
                    }
                    const V3 eq = q - u * Ledge::HALF;
                    q = q - u * clampf((height_fn(eq.x, eq.z) - level) / g, -1.5f, 1.5f);  // (back onto the level)
                    u = slope(q, &g);
                    const V3 an = norm(V3{q.x - c.x, 0, q.z - c.z});
                    if (g < 0.25f || an.x * a.x + an.z * a.z < 0.9f || !clear(q, 11)) {
                        break;
                    }
                    c = q, a = an;
                    pts[side][np[side]] = q, ups[side][np[side]] = u, ++np[side];
                }
            }
            Ledge L;
            L.region = uint8_t(reg);
            for (int k = np[1] - 1; k >= 0; --k) {
                L.p[L.n] = pts[1][k], L.up[L.n++] = ups[1][k];
            }
            L.p[L.n] = p, L.up[L.n++] = up0;
            for (int k = 0; k < np[0]; ++k) {
                L.p[L.n] = pts[0][k], L.up[L.n++] = ups[0][k];
            }
            if (L.n < 11) {
                continue;
            }
            if (flat(L.p[L.n - 1], pf) < flat(L.p[0], pf)) {  // (in at the end nearer the trail's start)
                std::reverse(L.p, L.p + L.n);
                std::reverse(L.up, L.up + L.n);
            }
            L.s[0] = 0;
            for (int k = 0; k < L.n; ++k) {
                L.p[k].y = level;
                L.s[k] = k ? L.s[k - 1] + flat(L.p[k], L.p[k - 1]) : 0;
            }
            L.len = L.s[L.n - 1];
            const float way = flat(pf, L.p[0]) + L.len + flat(L.p[L.n - 1], pt);
            // a way on and off: straight on past each run-out's end, 4 m a step (40 m at most), to gentle ground, none of
            // it steeper than a kitted truck takes; the run-outs graded (no more than 5 m to make up) and clear of roads
            auto way_off = [&](float from_s, float dir, float * to_s) {
                for (float s = from_s; fabsf(s - from_s) <= 40; s += 4 * dir) {
                    const V3 c = L.at(s, 0);
                    float g;
                    slope(c, &g);
                    if (g > 0.5f || !clear(c, -1)) {
                        return false;
                    }
                    if (g < 0.3f) {
                        *to_s = s;
                        return true;
                    }
                }
                return false;
            };
            const V3 ra = L.at(-Ledge::RUN, 0), rb = L.at(L.len + Ledge::RUN, 0);
            if (way > reach || fabsf(height_fn(ra.x, ra.z) - level) > 5 || fabsf(height_fn(rb.x, rb.z) - level) > 5 || !clear(L.at(-Ledge::RUN / 2, 0), 6) ||
                    !clear(L.at(L.len + Ledge::RUN / 2, 0), 6) || !way_off(-Ledge::RUN, -1, &L.in) || !way_off(L.len + Ledge::RUN, 1, &L.out)) {
                continue;
            }
            // its wall above, its drop below; the outer edge at the shelf's level all along (a ledge, not a trench)
            bool ok = true;
            float wall = 0, drop = 0;
            for (int k = 0; k < L.n && ok; ++k) {
                const V3 c = L.p[k], u = L.up[k], o = c - u * Ledge::HALF, hi = c + u * (Ledge::HALF + 2), lo = c - u * (Ledge::HALF + 12);
                ok = fabsf(height_fn(o.x, o.z) - level) < 1.5f;
                wall += height_fn(hi.x, hi.z) - level, drop += level - height_fn(lo.x, lo.z);
            }
            wall /= float(L.n), drop /= float(L.n);
            if (!ok || drop < 3.5f || wall < 2) {
                continue;
            }
            const float m = Ledge::HALF + 16 + Ledge::RUN;
            L.x0 = L.z0 = 1e9f, L.x1 = L.z1 = -1e9f;
            for (int k = 0; k < L.n; ++k) {
                L.x0 = std::min(L.x0, L.p[k].x - m), L.x1 = std::max(L.x1, L.p[k].x + m), L.z0 = std::min(L.z0, L.p[k].z - m), L.z1 = std::max(L.z1, L.p[k].z + m);
            }
            const float score = drop + 0.5f * std::min(wall, 6.f) + L.len / 20 - 0.01f * (way - direct) + r.range(0, 2);
            if (score > best_score) {
                best_score = score, best = L;
            }
        }
        if (best_score > -1e8f) {
            ledges_[n_ledges_++] = best;
        }
    }
}

bool World::by_ledge(float x, float z, float reach, float *along, float *across, int *which) const
{
    for (int i = 0; i < n_ledges_; ++i) {
        float s, d, y;
        if (ledges_[i].nearest(x, z, &s, &d, &y) && s > -Ledge::RUN - reach && s < ledges_[i].len + Ledge::RUN + reach && fabsf(d) < Ledge::HALF + reach) {
            if (along) {
                *along = s;
            }
            if (across) {
                *across = d;
            }
            if (which) {
                *which = i;
            }
            return true;
        }
    }
    return false;
}

// ---- breaks: ravines and rock walls ------------------------------------------------------------
const char *break_name(int kind, int region)
{
    static const char *const RAVINE[NREGIONS] = {"a gully", "a ravine", "an arroyo", "a crevasse"};
    static const char *const WALL[NREGIONS] = {"a rock wall", "a rock wall", "a rock fin", "a rock rib"};
    region = std::clamp(region, 0, NREGIONS - 1);
    return kind ? WALL[region] : RAVINE[region];
}

namespace {
// Whether two pieces of line cross (on the ground).
bool crosses(V3 a, V3 b, V3 c, V3 d, float *t = nullptr)
{
    auto side = [](V3 p, V3 q, V3 r) {
        return (q.x - p.x) * (r.z - p.z) - (q.z - p.z) * (r.x - p.x);
    };
    const float s1 = side(a, b, c), s2 = side(a, b, d), s3 = side(c, d, a), s4 = side(c, d, b);
    if (s1 * s2 >= 0 || s3 * s4 >= 0) {
        return false;
    }
    if (t) {
        *t = s3 / (s3 - s4);  // where along a..b
    }
    return true;
}
}  // namespace

int World::in_break(float x, float z, float margin) const
{
    for (int i = 0; i < n_breaks_; ++i) {
        const Break &b = breaks_[i];
        if (x < b.x0 - margin || x > b.x1 + margin || z < b.z0 - margin || z > b.z1 + margin) {
            continue;
        }
        float along;
        const float reach = b.half * 1.18f + margin;
        if (nearest_on(b, x, z, &along, reach) < reach * reach && break_ease(b, along, x, z) > 0.05f) {
            return i;
        }
    }
    return -1;
}

bool World::break_clear(V3 p, int reg, float reach) const
{
    const float z0 = float(reg) * BAND;
    if (fabsf(p.x) > HALF_W - 80 || p.z < z0 + 58 || p.z > z0 + BAND - 58) {  // (off the ridges between regions and the world's rim)
        return false;
    }
    for (int s = 0; s < n_sites_; ++s) {  // (a place stands on level ground, its knoll and its yard whole)
        if (sq(sites_[s].p.x - p.x) + sq(sites_[s].p.z - p.z) < sq(38 + reach)) {
            return false;
        }
    }
    const float m = reach + 2;  // (nor up a landform, past its foot: a summit's climb, a mesa's ramp and a ridge crawl kept whole)
    if (landform_h(p.x, p.z) > 3 || landform_h(p.x + m, p.z) > 3 || landform_h(p.x - m, p.z) > 3 || landform_h(p.x, p.z + m) > 3 || landform_h(p.x, p.z - m) > 3) {
        return false;
    }
    for (int i = 0; i < n_breaks_; ++i) {  // (apart from the others)
        float along;
        if (nearest_on(breaks_[i], p.x, p.z, &along) < sq(breaks_[i].half + reach + 24)) {
            return false;
        }
    }
    return true;
}

// Each region's breaks, from their own stream (the rest of the land as it was): 1 to 4 by region and roughness, each
// grown both ways from a start, 40 m a step, gently curving, until it is as long as asked or runs into a place, a
// landform, another break, the region's edge, or along a trail. Of 20 tries the one that parts most of the region's
// places from each other (the straight way between two crossing it) is kept, the longer the better.
void World::make_breaks()
{
    Rng r(seed_ ^ 0xB4EA7u);
    n_breaks_ = n_crossings_ = 0;
    constexpr float STEP = 40;
    for (int reg = 0; reg < NREGIONS; ++reg) {
        const float z0 = float(reg) * BAND, tier = float(reg) + 3 * rough_;  // (0 the first land's first region; 6 the last of a land as rough as it gets)
        const int count = 1 + int((tier + 1) / 2);
        int rs[16], ns = 0;
        for (int s = 0; s < n_sites_ && ns < 16; ++s) {
            if (sites_[s].region == reg) {
                rs[ns++] = s;
            }
        }
        for (int nb = 0; nb < count && n_breaks_ < MAX_BREAKS; ++nb) {
            const uint8_t kind = r.f() < (reg == DESERT ? 0.45f : reg == AUTUMN ? 0.35f : 0.2f) ? 1 : 0;
            const float half = kind ? r.range(5.5f, 7.f) : reg == SNOW ? r.range(4.6f, 6.f) : r.range(5.6f, 7.4f);
            const float want = std::min(740.f, (150 + 85 * tier) * r.range(0.85f, 1.15f));
            Break best;
            float best_score = -1e9f;
            for (int tries = 0; tries < 20; ++tries) {
                const V3 start{r.range(-HALF_W + 120, HALF_W - 120), 0, z0 + r.range(90, BAND - 90)};
                if (!break_clear(start, reg, half)) {
                    continue;
                }
                V3 arm[2][Break::MAX_PTS];
                int na[2] = {0, 0};
                float ang[2], base[2], turn[2] = {0, 0}, total = 0;
                ang[0] = base[0] = r.range(0, TAU), ang[1] = base[1] = ang[0] + PI;
                bool open[2] = {true, true};
                while (total < want && (open[0] || open[1]) && na[0] + na[1] + 1 < Break::MAX_PTS) {
                    const int side = open[0] && (!open[1] || na[0] <= na[1]) ? 0 : 1;
                    const V3 from = na[side] ? arm[side][na[side] - 1] : start;
                    turn[side] = clampf(turn[side] + r.range(-0.22f, 0.22f), -0.38f, 0.38f);
                    // (blocked ahead: it bends round a place, a landform or another break, keeping its way across)
                    static const float BEND[7] = {0, 0.3f, -0.3f, 0.6f, -0.6f, 0.9f, -0.9f};
                    const float flip = r.f() < 0.5f ? 1.f : -1.f;
                    bool stepped = false;
                    for (int bend = 0; bend < 7 && !stepped; ++bend) {
                        const float a = ang[side] + turn[side] + flip * BEND[bend], sa = sinf(a), ca = cosf(a);
                        if (fabsf(angle_diff(base[side], a)) > 1.25f) {
                            continue;
                        }
                        const V3 to{from.x + sa * STEP, 0, from.z + ca * STEP};
                        bool ok = true;
                        for (int s2 = 0; s2 < 2 && ok; ++s2) {  // (never curling back on itself)
                            for (int k = 0; k < na[s2] && ok; ++k) {
                                ok = (s2 == side && k == na[side] - 1) || sq(arm[s2][k].x - to.x) + sq(arm[s2][k].z - to.z) > 45 * 45;
                            }
                        }
                        ok = ok && (na[side] == 0 || sq(start.x - to.x) + sq(start.z - to.z) > 45 * 45);
                        for (int t = 1; t <= 4 && ok; ++t) {  // (every 10 m)
                            const float u = float(t) / 4;
                            const V3 q{from.x + (to.x - from.x) * u, 0, from.z + (to.z - from.z) * u};
                            ok = break_clear(q, reg, half);
                            V3 way{0, 0, 1};
                            if (ok && trail_distance(q.x, q.z, &way) < 12) {  // (across a trail, not along one: its fill would be all of it)
                                ok = fabsf(way.x * sa + way.z * ca) < 0.85f;
                            }
                        }
                        if (ok) {
                            ang[side] = a, turn[side] = bend ? 0.f : turn[side];
                            arm[side][na[side]++] = to;
                            total += STEP;
                            stepped = true;
                        }
                    }
                    if (!stepped) {
                        open[side] = false;
                    }
                }
                if (total < std::max(80.f, 0.4f * want)) {
                    continue;
                }
                Break c;
                c.kind = kind, c.region = uint8_t(reg), c.half = half;
                for (int k = na[1] - 1; k >= 0; --k) {
                    c.p[c.n++] = arm[1][k];
                }
                c.p[c.n++] = start;
                for (int k = 0; k < na[0]; ++k) {
                    c.p[c.n++] = arm[0][k];
                }
                int parted = 0;
                for (int i = 0; i < ns; ++i) {
                    for (int j = i + 1; j < ns; ++j) {
                        for (int k = 0; k + 1 < c.n; ++k) {
                            if (crosses(sites_[rs[i]].p, sites_[rs[j]].p, c.p[k], c.p[k + 1])) {
                                ++parted;
                                break;
                            }
                        }
                    }
                }
                const float score = float(parted) + total / 120 + r.f() * 0.5f;
                if (score > best_score) {
                    best_score = score, best = c;
                }
            }
            if (best.n < 2) {
                continue;
            }
            Break &b = breaks_[n_breaks_];
            b = best;
            b.s[0] = 0;
            for (int k = 1; k < b.n; ++k) {
                b.s[k] = b.s[k - 1] + length(V3{b.p[k].x - b.p[k - 1].x, 0, b.p[k].z - b.p[k - 1].z});
            }
            b.len = b.s[b.n - 1];
            b.depth = (kind ? 3.f + 0.4f * tier : 3.2f + 0.45f * tier + (reg == SNOW ? 0.8f : 0)) + r.range(0, 0.8f);
            b.n_notch = std::min(4, int(b.len / (150 + 45 * tier)));  // (a notch to cross by, here and there: fewer the further on)
            for (int k = 0; k < b.n_notch; ++k) {
                b.notch[k] = clampf((float(k) + 0.5f + r.range(-0.15f, 0.15f)) * b.len / float(b.n_notch), 35, b.len - 35);
            }
            const float m = b.half * 1.18f + 1;
            b.x0 = b.z0 = 1e9f, b.x1 = b.z1 = -1e9f;
            for (int k = 0; k < b.n; ++k) {
                b.x0 = std::min(b.x0, b.p[k].x - m), b.x1 = std::max(b.x1, b.p[k].x + m);
                b.z0 = std::min(b.z0, b.p[k].z - m), b.z1 = std::max(b.z1, b.p[k].z + m);
            }
            ++n_breaks_;
        }
    }
    for (int bi = 0; bi < n_breaks_; ++bi) {  // what the map draws of each: every 4 m where it is deep (or high), off the trails
        Break &b = breaks_[bi];
        int k = 0;
        for (int q = 0; q < 192 && float(q) * 4 <= b.len; ++q) {
            const float s = float(q) * 4;
            while (k + 2 < b.n && b.s[k + 1] < s) {
                ++k;
            }
            const float u = (s - b.s[k]) / std::max(1.f, b.s[k + 1] - b.s[k]);
            const float x = b.p[k].x + (b.p[k + 1].x - b.p[k].x) * u, z = b.p[k].z + (b.p[k + 1].z - b.p[k].z) * u;
            if (break_ease(b, s, x, z) > 0.35f && trail_distance(x, z) > 7) {
                b.shown[q >> 5] |= 1u << (q & 31);
            }
        }
    }
    // where the trails cross them (deep enough there to need a fill or a cut)
    for (int i = 0; i < n_trail_; ++i) {
        const int j = trail_link_[i];
        if (j < 0) {
            continue;
        }
        const V3 a = trail_[i], c = trail_[j];
        for (int bi = 0; bi < n_breaks_ && n_crossings_ < MAX_CROSSINGS; ++bi) {
            const Break &b = breaks_[bi];
            if (std::max(a.x, c.x) < b.x0 || std::min(a.x, c.x) > b.x1 || std::max(a.z, c.z) < b.z0 || std::min(a.z, c.z) > b.z1) {
                continue;
            }
            for (int k = 0; k + 1 < b.n; ++k) {
                float t;
                if (!crosses(a, c, b.p[k], b.p[k + 1], &t)) {
                    continue;
                }
                const V3 x = a + (c - a) * t;
                float along;
                nearest_on(b, x.x, x.z, &along);
                bool dup = break_ease(b, along, x.x, x.z) < 0.3f;
                for (int e = 0; e < n_crossings_ && !dup; ++e) {
                    dup = crossings_[e].brk == bi && sq(crossings_[e].p.x - x.x) + sq(crossings_[e].p.z - x.z) < 20 * 20;
                }
                if (!dup) {
                    const V3 d = norm(V3{c.x - a.x, 0, c.z - a.z}), e = norm(V3{b.p[k + 1].x - b.p[k].x, 0, b.p[k + 1].z - b.p[k].z});
                    const float across = std::max(0.35f, fabsf(d.x * e.z - d.z * e.x));  // (the sine of the angle it crosses at)
                    crossings_[n_crossings_++] = {{x.x, height_fn(x.x, x.z), x.z}, d.x, d.z, clampf(b.half * 1.1f / across + 1, 5, 14), uint8_t(bi)};
                }
            }
        }
    }
}

// The trails as a graph: each line's ends joined to the nearest point of another line within 8 m (a junction, the
// pass's two sides, a summit's track leaving a trail), as lists by point.
void World::make_joints()
{
    std::vector<int16_t> line(size_t(n_trail_), 0);
    for (int i = 0, l = 0; i < n_trail_; ++i) {
        line[size_t(i)] = int16_t(l);
        if (trail_link_[i] < 0) {
            ++l;
        }
    }
    std::vector<std::pair<int16_t, int16_t>> pairs;
    for (int e = 0; e < n_trail_; ++e) {
        const bool start = e == 0 || trail_link_[e - 1] != e, end = trail_link_[e] < 0;
        if (!start && !end) {
            continue;
        }
        const int bx = int((trail_[e].x + HALF_W) / BUCKET), bz = int(trail_[e].z / BUCKET);
        if (bx < 0 || bx >= BX || bz < 0 || bz >= BZ) {
            continue;
        }
        const int b = bz * BX + bx;
        constexpr int MAXL = 12;  // (each other line's nearest point: a pass joins the lines meeting on either side of it)
        int near_line[MAXL], near_pt[MAXL], nl = 0;
        float near_d[MAXL];
        for (int k = bucket_first_[b]; k < bucket_first_[b + 1]; ++k) {
            const int i = bucket_items_[k];
            const int ends[2] = {i, trail_link_[i]};  // (the segment's two points)
            for (int q : ends) {
                if (q < 0 || line[size_t(q)] == line[size_t(e)]) {
                    continue;
                }
                const float d = sq(trail_[q].x - trail_[e].x) + sq(trail_[q].z - trail_[e].z);
                if (d > 8 * 8) {
                    continue;
                }
                int l = 0;
                while (l < nl && near_line[l] != line[size_t(q)]) {
                    ++l;
                }
                if (l == nl && nl < MAXL) {
                    near_line[nl] = line[size_t(q)], near_d[nl] = 1e18f, ++nl;
                }
                if (l < nl && d < near_d[l]) {
                    near_d[l] = d, near_pt[l] = q;
                }
            }
        }
        for (int l = 0; l < nl; ++l) {
            pairs.push_back({int16_t(e), int16_t(near_pt[l])});
            pairs.push_back({int16_t(near_pt[l]), int16_t(e)});
        }
    }
    joint_a_.assign(size_t(n_trail_ + 1), 0);  // (each point's first joint in joint_b_)
    for (auto &p : pairs) {
        ++joint_a_[size_t(p.first + 1)];
    }
    for (int i = 0; i < n_trail_; ++i) {
        joint_a_[size_t(i + 1)] = int16_t(joint_a_[size_t(i + 1)] + joint_a_[size_t(i)]);
    }
    joint_b_.assign(pairs.size(), 0);
    std::vector<int16_t> fill(joint_a_.begin(), joint_a_.end() - 1);
    for (auto &p : pairs) {
        joint_b_[size_t(fill[size_t(p.first)]++)] = p.second;
    }
}

void World::road_from(V3 a, float *to_sites) const
{
    for (int s = 0; s < n_sites_; ++s) {
        to_sites[s] = -1;
    }
    if (n_trail_ == 0 || joint_a_.size() != size_t(n_trail_ + 1)) {
        return;
    }
    auto nearest = [&](V3 p) {
        int bi = 0;
        float bd = 1e18f;
        for (int i = 0; i < n_trail_; ++i) {
            const float d = sq(trail_[i].x - p.x) + sq(trail_[i].z - p.z);
            if (d < bd) {
                bd = d, bi = i;
            }
        }
        return bi;
    };
    std::vector<float> dist(size_t(n_trail_), 1e18f);
    std::vector<std::pair<float, int16_t>> heap;  // (a min-heap by distance)
    auto push = [&](float d, int i) {
        if (d < dist[size_t(i)]) {
            dist[size_t(i)] = d;
            heap.push_back({-d, int16_t(i)});
            std::push_heap(heap.begin(), heap.end());
        }
    };
    push(0, nearest(a));
    while (!heap.empty()) {
        std::pop_heap(heap.begin(), heap.end());
        const float d = -heap.back().first;
        const int i = heap.back().second;
        heap.pop_back();
        if (d > dist[size_t(i)]) {
            continue;
        }
        const int nx = trail_link_[i], pv = i > 0 && trail_link_[i - 1] == i ? i - 1 : -1;
        const int along[2] = {nx, pv};
        for (int q : along) {
            if (q >= 0) {
                push(d + length(V3{trail_[q].x - trail_[i].x, 0, trail_[q].z - trail_[i].z}), q);
            }
        }
        for (int k = joint_a_[size_t(i)]; k < joint_a_[size_t(i + 1)]; ++k) {
            const int q = joint_b_[size_t(k)];
            push(d + length(V3{trail_[q].x - trail_[i].x, 0, trail_[q].z - trail_[i].z}), q);
        }
    }
    for (int s = 0; s < n_sites_; ++s) {
        const float yaw = site_yaw(s);
        const float d = dist[size_t(nearest(sites_[s].p + V3{sinf(yaw), 0, cosf(yaw)} * 13.f))];
        to_sites[s] = d < 1e17f ? d : -1.f;
    }
}

void World::make_challenges(Rng &r)
{
    // Each trail leaves a place for another in its region by way of the
    // roughest ground near (two detours for the brutal ones): about 300, 450
    // and 600 m by level; the longest of three tries is kept. Each of a region's
    // three has its own: the first the frozen river (in the snow), the second
    // the region's ledge along its whole shelf, the third a boulder field
    // (World::make_crawls lays it).
    n_challenges_ = 0;
    for (int reg = 0; reg < NREGIONS; ++reg) {
        const float z0 = float(reg) * BAND;
        int region_sites[16], ns = 0;
        for (int s = 0; s < n_sites_ && ns < 16; ++s) {
            if (sites_[s].region == reg) {
                region_sites[ns++] = s;
            }
        }
        for (int k = 0; k < 3 && n_challenges_ < MAX_CHALLENGES && ns >= 2; ++k) {
            const int from = region_sites[(k * 3 + 1) % ns];
            int to = region_sites[(k * 3 + 5) % ns];
            if (to == from) {
                to = region_sites[(k * 3 + 6) % ns];
            }
            const Ledge *region_ledge = nullptr;
            for (int l = 0; l < n_ledges_ && k == 1; ++l) {
                region_ledge = ledges_[l].region == reg ? &ledges_[l] : region_ledge;
            }
            const int level = std::max(region_ledge ? 2 : 1, 1 + std::min(2, (reg + k) / 2));  // (a ledge is never an easy trail)
            const float want = 150 + 150 * float(level);
            const bool river = reg == SNOW && k == 0;  // (one trail on the ice, not all three: the others cross it, not follow it)
            Challenge &best = challenges_[n_challenges_];
            best.n = 0;
            float best_len = 0;
            // (three tries; for the ledge's trail three more without it if none came out: never a trail short)
            for (int attempt = 0; attempt < 3 ? best_len < want : best.n < 6 && attempt < 6; ++attempt) {
                const Ledge *ledge = attempt < 3 ? region_ledge : nullptr;
                Challenge &c = scratch_;
                V3 way[4];
                int nw = 0, rail = -1;
                V3 at = sites_[from].p;
                if (ledge) {  // the ledge: to its way on, along its run-out and shelf (rail), off the far end
                    way[nw++] = ledge->at(ledge->in, 0);
                    rail = nw;
                    way[nw++] = ledge->p[0];
                    way[nw++] = ledge->at(ledge->out, 0);
                }
                for (int d = 0; d < (ledge ? 0 : level == 3 ? 2 : 1); ++d) {  // a detour through rock, mud or ice
                    V3 pick = at;
                    float ps = -1e9f;
                    for (int t = 0; t < 24; ++t) {
                        const V3 q{r.range(-HALF_W + 90, HALF_W - 90), 0, z0 + r.range(40, BAND - 40)};
                        const float dist = length(V3{q.x - at.x, 0, q.z - at.z});
                        float lv;
                        if (dist < 110 || dist > 240 || water(q.x, q.z, &lv)) {
                            continue;
                        }
                        const float on_ice = reg == SNOW && fabsf(q.z - river_z(reg, q.x)) < 12 ? (river ? 0.8f : -0.8f) : 0;
                        const float sc = rockiness(q.x, q.z) + softness(q.x, q.z) + on_ice + r.range(0, 0.4f);
                        if (sc > ps) {
                            ps = sc, pick = q;
                        }
                    }
                    way[nw++] = pick;
                    at = pick;
                }
                way[nw++] = sites_[to].p;
                int wi = 0;
                V3 p = sites_[from].p + norm(V3{way[0].x - sites_[from].p.x, 0, way[0].z - sites_[from].p.z}) * 18.f;  // the trailhead, out of the place
                c.n = 0, c.region = uint8_t(reg), c.level = uint8_t(level);
                c.flag[c.n++] = {p.x, height_fn(p.x, p.z), p.z};
                const float L = 22;
                // (the steepest a leg may climb, by level: an easy trail stays drivable on the truck as it comes)
                static const float MAX_SLOPE[4] = {0, 0.36f, 0.47f, 0.58f};
                bool arrived = false;
                for (int step = 0; step < 48 && c.n < MAX_FLAGS; ++step) {
                    V3 goal = way[wi];
                    float gd = length(V3{goal.x - p.x, 0, goal.z - p.z});
                    if (gd < (wi + 1 == rail ? 12 : 28) && wi + 1 < nw && wi != rail) {  // on to the next leg (right to a ledge's run-out)
                        goal = way[++wi];
                        gd = length(V3{goal.x - p.x, 0, goal.z - p.z});
                    }
                    if (wi == rail) {  // at the ledge: in up its run-out, a flag every 12 m or so down the lane by its edge, off the far end
                        const int need = c.n + 3 + int(ledge->in < -Ledge::RUN - 6) + int(ledge->out > ledge->len + Ledge::RUN + 6);
                        if (need > MAX_FLAGS) {
                            break;  // (no room left for the ledge's flags: not this try)
                        }
                        auto flag = [&](float along, float across) {
                            const V3 q = ledge->at(along, across);
                            c.flag[c.n++] = {q.x, height_fn(q.x, q.z), q.z};
                        };
                        const int nf = std::max(3, int(ledge->len / 12));
                        if (ledge->in < -Ledge::RUN - 6) {
                            flag((ledge->in - Ledge::RUN) / 2, 0);
                        }
                        flag(-Ledge::RUN / 2, -0.5f);
                        for (int f = 0; f <= nf && c.n < MAX_FLAGS - 6; ++f) {
                            flag(ledge->len * float(f) / float(nf), -0.9f);
                        }
                        flag(ledge->len + Ledge::RUN / 2, -0.5f);
                        if (ledge->out > ledge->len + Ledge::RUN + 6) {
                            flag((ledge->out + ledge->len + Ledge::RUN) / 2, 0);
                        }
                        flag(ledge->out, 0);
                        p = ledge->at(ledge->out, 0), ++wi;
                        continue;
                    }
                    if (gd < 28 && c.n >= 6 && wi + 1 != rail) {  // (there; or as near as it gets)
                        arrived = wi + 1 >= nw;
                        break;
                    }
                    // (the flags running out: straight for the end, so it finishes at its place)
                    float left = gd;
                    for (int w2 = wi + 1; w2 < nw; ++w2) {
                        left += length(V3{way[w2].x - way[w2 - 1].x, 0, way[w2].z - way[w2 - 1].z});
                    }
                    const bool hurry = c.n + int(left / L) + 3 >= MAX_FLAGS;
                    const float head = atan2f(goal.x - p.x, goal.z - p.z);
                    float score_best = -1e9f;
                    V3 pick = p;
                    for (int relax = 0; relax < (ledge ? 2 : 1) && score_best < -1e8f; ++relax) {  // (to a ledge, boxed in: tilted ground too, any way round)
                        for (int a = -6; a <= 7; ++a) {  // (and near a ledge's run-out: right to it, if it can be)
                            if (a == 7 && !(wi + 1 == rail && gd < 30)) {
                                continue;
                            }
                            const float ang = head + float(a) * (relax ? 0.5f : 0.22f), seg = a == 7 ? std::max(1.f, gd) : L;
                            const V3 q = a == 7 ? V3{goal.x, 0, goal.z} : V3{p.x + sinf(ang) * seg, 0, p.z + cosf(ang) * seg};
                            if (q.z < z0 + 22 || q.z > z0 + BAND - 26 || fabsf(q.x) > HALF_W - 70) {
                                continue;
                            }
                            // drivable? the steepest stretch and the deepest water on the way
                            float slope = 0, h0 = height_fn(p.x, p.z), water_hit = 0;
                            bool ok = true;
                            for (int t = 1; t <= 8 && ok; ++t) {
                                const float u = float(t) / 8;
                                const float x = p.x + (q.x - p.x) * u, z = p.z + (q.z - p.z) * u, h = height_fn(x, z);
                                slope = std::max(slope, fabsf(h - h0) / (seg / 8));
                                h0 = h;
                                float lv;
                                if (water(x, z, &lv) && lv - h > 0.45f) {
                                    ok = false;
                                } else if (water(x, z, &lv) && lv > h) {
                                    water_hit = 1;
                                }
                            }
                            // (no trunk on the line between flags)
                            for (int t = 1; t <= 6 && ok; ++t) {
                                const float u = float(t) / 7, x = p.x + (q.x - p.x) * u, z = p.z + (q.z - p.z) * u;
                                Tree tr;
                                const int bi = int(floorf(x / (CELL * 3))), bj = int(floorf(z / (CELL * 3)));
                                ok = !(tree_in(bi, bj, &tr) && tr.kind != 3 && sq(tr.base.x - x) + sq(tr.base.z - z) < 2.2f * 2.2f);
                            }
                            // (on the way to a ledge, nor across ground too steep to stand on, by level: never a roll, where it can be helped)
                            static const float MAX_CROSS[4] = {0, 0.42f, 0.5f, 0.58f};
                            const int ncross = std::max(4, int(seg / 3));  // (every 3 m or so, on every trail's legs; a later try a looser bound, never none)
                            const float max_cross = attempt < 3 ? MAX_CROSS[level] : MAX_CROSS[3];
                            for (int t = 1; t <= ncross && ok && !relax; ++t) {  // (across its wheels)
                                const float u = float(t) / float(ncross), x = p.x + (q.x - p.x) * u, z = p.z + (q.z - p.z) * u, sx = -(q.z - p.z) / seg * 1.5f, sz = (q.x - p.x) / seg * 1.5f;
                                ok = fabsf(height_fn(x + sx, z + sz) - height_fn(x - sx, z - sz)) / 3 <= max_cross;
                            }
                            if (!ok || slope > MAX_SLOPE[level]) {
                                continue;
                            }
                            const float mx = (p.x + q.x) / 2, mz = (p.z + q.z) / 2;
                            const float hard = 0.4f + 0.3f * float(level);  // (the hard parts count for more the harder the trail)
                            float cross = 0;  // (an easy trail keeps off bogs and off rock tilted across its way)
                            if (level == 1) {  // (looked at every metre: never through a bog, nor over rock tilted across its way)
                                const float sx = -(q.z - p.z) / seg, sz = (q.x - p.x) / seg;
                                cross = fabsf(height_fn(mx + sx * 1.5f, mz + sz * 1.5f) - height_fn(mx - sx * 1.5f, mz - sz * 1.5f)) / 3;
                                bool bad = false;
                                for (int t2 = 0; t2 <= int(seg) && !bad; ++t2) {
                                    const float u = float(t2) / seg, ux = p.x + (q.x - p.x) * u, uz = p.z + (q.z - p.z) * u;
                                    bad = softness(ux, uz) > 0.8f || (rockiness(ux, uz) > 0.6f && fabsf(height_fn(ux + sx * 1.5f, uz + sz * 1.5f) - height_fn(ux - sx * 1.5f, uz - sz * 1.5f)) / 3 > 0.4f);
                                }
                                if (bad) {
                                    continue;
                                }
                            }
                            float score = (hurry ? 8.f : 1.6f) * (gd - length(V3{goal.x - q.x, 0, goal.z - q.z})) / L;  // getting there
                            score += (rockiness(mx, mz) > 0.68f ? (level == 1 && cross > 0.2f ? -2.f : 2.f) : 0) * hard;
                            score += (softness(mx, mz) > 0.7f ? (level == 1 ? -2.f : 1.5f) : 0) * hard;
                            score += water_hit * 2 * hard;
                            score += (reg == SNOW && fabsf(mz - river_z(reg, mx)) < 10 ? (river ? 1.5f : -1.f) : 0) * hard;  // the frozen river
                            score += level > 1 && slope > 0.25f ? (slope - 0.25f) * 6 : 0;
                            score += trail_distance(mx, mz) > 7 ? 0.6f : -1.f;  // off the beaten track
                            for (int f = 0; f + 1 < c.n; ++f) {                // never doubling back on itself
                                if (length(V3{c.flag[f].x - q.x, 0, c.flag[f].z - q.z}) < L * 0.8f) {
                                    score -= 3;
                                }
                            }
                            score += r.range(-0.5f, 0.5f) + (a == 7 ? 4.f : 0.f);
                            if (score > score_best) {
                                score_best = score, pick = q;
                            }
                        }
                    }
                    if (score_best < -1e8f) {
                        break;  // boxed in: end it here
                    }
                    p = pick;
                    c.flag[c.n++] = {p.x, height_fn(p.x, p.z), p.z};
                }
                if (ledge && wi <= rail) {  // (never got to its ledge: not this one)
                    c.n = 0;
                }
                float len = 0;
                for (int f = 1; f < c.n; ++f) {
                    len += length(V3{c.flag[f].x - c.flag[f - 1].x, 0, c.flag[f].z - c.flag[f - 1].z});
                }
                if (!arrived && c.n >= 6 && c.n < MAX_FLAGS) {  // near its place but not at it: a last flag where a truck parks there
                    const float yaw = site_yaw(to);
                    const V3 park = sites_[to].p + V3{sinf(yaw), 0, cosf(yaw)} * 13.f;
                    // (its leg checked as the others are: never steeper than the level allows, through deep water, into a
                    // trunk, nor across ground too tilted to stand on)
                    bool park_ok = true;
                    {
                        static const float PARK_CROSS[4] = {0, 0.42f, 0.5f, 0.58f};
                        const V3 a = c.flag[c.n - 1];
                        const float pl = std::max(0.5f, length(V3{park.x - a.x, 0, park.z - a.z}));
                        const int np = std::max(8, int(pl / 3));
                        float h0 = height_fn(a.x, a.z);
                        for (int t = 1; t <= np && park_ok; ++t) {
                            const float u = float(t) / float(np), x = a.x + (park.x - a.x) * u, z = a.z + (park.z - a.z) * u, h = height_fn(x, z);
                            const float sx = -(park.z - a.z) / pl * 1.5f, sz = (park.x - a.x) / pl * 1.5f;
                            float lv;
                            park_ok = fabsf(h - h0) / (pl / float(np)) <= MAX_SLOPE[level] && !(water(x, z, &lv) && lv - h > 0.45f) &&
                                      fabsf(height_fn(x + sx, z + sz) - height_fn(x - sx, z - sz)) / 3 <= PARK_CROSS[level];
                            Tree tr;
                            const int bi = int(floorf(x / (CELL * 3))), bj = int(floorf(z / (CELL * 3)));
                            park_ok = park_ok && !(tree_in(bi, bj, &tr) && tr.kind != 3 && sq(tr.base.x - x) + sq(tr.base.z - z) < 2.2f * 2.2f);
                            h0 = h;
                        }
                    }
                    if (park_ok && length(V3{c.flag[c.n - 1].x - park.x, 0, c.flag[c.n - 1].z - park.z}) < 80) {
                        c.flag[c.n++] = {park.x, height_fn(park.x, park.z), park.z};
                        len += length(V3{c.flag[c.n - 1].x - c.flag[c.n - 2].x, 0, c.flag[c.n - 1].z - c.flag[c.n - 2].z});
                        arrived = true;
                    }
                }
                if (c.n >= 6 && (arrived ? len + 10000 : len) > best_len) {  // (one that finishes at its place beats a longer one that doesn't)
                    best = c, best_len = arrived ? len + 10000 : len;
                }
            }
            if (best_len >= 10000) {
                best_len -= 10000;
            }
            if (best.n >= 6) {
                if (best_len < want * 0.6f) {  // it came out short (boxed in): graded by what it is, not what was asked
                    best.level = uint8_t(std::max(1, level - (best_len < want * 0.4f ? 2 : 1)));
                }
                float steep = 0;  // (and never easier than its steepest leg)
                for (int f = 1; f < best.n; ++f) {
                    const V3 a = best.flag[f - 1], b = best.flag[f];
                    for (int t = 1; t <= 8; ++t) {
                        const float u0 = float(t - 1) / 8, u1 = float(t) / 8;
                        const float h0 = height_fn(a.x + (b.x - a.x) * u0, a.z + (b.z - a.z) * u0), h1 = height_fn(a.x + (b.x - a.x) * u1, a.z + (b.z - a.z) * u1);
                        steep = std::max(steep, fabsf(h1 - h0) / std::max(0.5f, length(V3{b.x - a.x, 0, b.z - a.z}) / 8));
                    }
                }
                best.level = uint8_t(std::max<int>(best.level, steep > 0.47f ? 3 : steep > 0.36f ? 2 : 1));
                for (int f = 1; f < best.n && best.level == 1; ++f) {  // (an easy one has no bog and no tilted rock, its last leg and a cut-short one included)
                    const V3 a = best.flag[f - 1], b = best.flag[f];
                    const float lg = std::max(0.5f, length(V3{b.x - a.x, 0, b.z - a.z})), sx = -(b.z - a.z) / lg, sz = (b.x - a.x) / lg;
                    for (float u = 0; u <= lg; u += 1) {
                        const float x = a.x + (b.x - a.x) * u / lg, z = a.z + (b.z - a.z) * u / lg;
                        if (softness(x, z) > 0.8f || (rockiness(x, z) > 0.6f && fabsf(height_fn(x + sx * 1.5f, z + sz * 1.5f) - height_fn(x - sx * 1.5f, z - sz * 1.5f)) / 3 > 0.4f)) {
                            best.level = 2;
                            break;
                        }
                    }
                }
                best.name = uint8_t(3 * reg + k);
                ++n_challenges_;
            }
        }
    }
}

// ---- the big landforms ---------------------------------------------------------------------------
// Three a region, from their own random stream: placed clear of the camps and places (they stand on level
// ground), the river and the ridges between regions; mesas and peaks clear of the trails too (a ridge or
// a hill may carry one over it).
void World::make_landforms()
{
    Rng lr(seed_ ^ 0x1A4DF0u);
    n_landforms_ = 0, lf_bands_n_ = -1;
    static const uint8_t KIND[NREGIONS][3] = {{0, 0, 0}, {0, 0, 0}, {1, 1, 1}, {2, 2, 0}};
    for (int reg = 0; reg < NREGIONS; ++reg) {
        const float z0 = float(reg) * BAND;
        for (int k = 0; k < 3; ++k) {
            const uint8_t kind = KIND[reg][k];
            Landform best{};
            bool ok = false;
            for (int tries = 0; tries < 160 && !ok; ++tries) {
                Landform f{};
                f.kind = kind, f.region = uint8_t(reg);
                const float ang = lr.range(0, TAU);
                f.ca = cosf(ang), f.sa = sinf(ang);
                if (kind == 0) {  // a long forested ridge in the pines, rounder hills among the birches
                    f.h = lr.range(24, 34), f.r = std::max(lr.range(46, 60), (reg == SNOW ? 2.6f : 1.9f) * f.h), f.len = reg == PINE ? lr.range(85, 120) : std::max(f.r, lr.range(55, 72));
                } else if (kind == 1) {  // a mesa: cliffs all round but its ramp
                    f.h = lr.range(24, 32), f.r = lr.range(38, 52), f.len = lr.range(50, 70);
                } else {  // a broad snowy peak
                    f.h = lr.range(24, 29), f.r = lr.range(104, 116), f.len = f.r;
                }
                if (k == 0) {  // the region's landmark: half as high again and more, seen from all over (a mesa's ramp would run too long)
                    f.landmark = true;
                    f.h *= kind == 1 ? 1.35f : 1.8f;
                    if (kind == 0) {
                        f.r = std::max(f.r, 1.9f * f.h), f.len = reg == PINE ? std::max(f.len, 1.12f * f.r) : std::max(f.len, f.r);
                    }  // (a peak keeps its breadth: taller is steeper, and it finds room)
                }
                const float shrink = tries < (k == 0 ? 110 : 60) ? 1.f : tries < (k == 0 ? 140 : 110) ? 0.82f : 0.68f;  // no room: a smaller one (a landmark tries longer)
                // (a hill or a peak keeps its slope; a landmark peak keeps most of its height, steeper: the land's crown
                // whatever room it finds, its track a spiral at a steady grade all the same)
                f.r *= shrink, f.len *= shrink, f.h *= kind == 1 ? 0.5f + 0.5f * shrink : k == 0 && kind == 2 ? std::max(shrink, 0.92f) : shrink;
                f.x = lr.range(-HALF_W + 120, HALF_W - 120), f.z = z0 + lr.range(75, BAND - 75);
                if (k == 0) {  // (a landmark well inside its region: clear of the ridges and gates between)
                    const float reach = (kind == 2 ? 0.85f : 0.7f) * std::max(f.r, f.len) + 20;
                    f.z = std::clamp(f.z, z0 + std::min(reach, BAND / 2), z0 + BAND - std::min(reach, BAND / 2));
                    f.x = std::clamp(f.x, -HALF_W + std::min(reach + 60, HALF_W), HALF_W - std::min(reach + 60, HALF_W));
                }
                // how far it rises off the plain: a place stands beyond that (on its own level ground)
                const float extent = kind == 0 ? 0.95f * std::max(f.r, f.len) : kind == 1 ? 1.15f * std::max(f.r, f.len) : 0.85f * f.r;
                bool clear = fabsf(f.z - river_z(reg, f.x)) > 0.55f * std::max(f.r, f.len) + 26;
                for (int s = 0; s < n_sites_ && clear; ++s) {  // (a camp with room to park and set off)
                    clear = sq(sites_[s].p.x - f.x) + sq(sites_[s].p.z - f.z) > sq(extent + (sites_[s].kind == CAMP ? 34.f : 16.f));
                }
                for (int o = 0; o < n_landforms_ && clear; ++o) {
                    const Landform &g = landforms_[o];
                    clear = sq(g.x - f.x) + sq(g.z - f.z) > sq(std::max(g.r, g.len) + std::max(f.r, f.len) + 20) && !(g.kind == 1 && ramp_blocked(g, f));
                }
                if (clear && kind != 0) {  // no trail under a cliff or up a peak
                    for (int a = 0; a < 8 && clear; ++a) {
                        const float u = float(a) * TAU / 8;
                        clear = trail_distance(f.x + cosf(u) * f.r * 0.8f, f.z + sinf(u) * f.r * 0.8f) > 14 && trail_distance(f.x, f.z) > f.r;
                    }
                }
                if (clear && kind == 1) {  // a mesa's ramp: the way up over the gentlest ground (none steeper than ~20 degrees)
                    float best_steep = 1e9f, best_ang = 0;
                    for (int a = 0; a < 8; ++a) {
                        const float ang2 = float(a) * TAU / 8, ca = cosf(ang2), sa = sinf(ang2);
                        const float ramp = std::max(2.6f * f.len, 5.2f * f.h) + 8;
                        float steep = 0, prev = height_fn(f.x + ca * ramp, f.z + sa * ramp);
                        for (float u = ramp - 8; u > f.len * 0.8f; u -= 8) {
                            const float h = height_fn(f.x + ca * u, f.z + sa * u);
                            steep = std::max(steep, fabsf(h - prev) / 8);
                            prev = h;
                        }
                        float lv;
                        if (water(f.x + ca * f.len * 1.6f, f.z + sa * f.len * 1.6f, &lv)) {
                            steep += 1;
                        }
                        if (steep < best_steep) {
                            best_steep = steep, best_ang = ang2;
                        }
                    }
                    f.ca = cosf(best_ang), f.sa = sinf(best_ang);
                    clear = best_steep < 0.14f;  // (the ramp's own climb goes on top of the ground's: it must be gentle)
                    for (int o = 0; o < n_landforms_ && clear; ++o) {  // (and nothing standing on its ramp)
                        clear = !ramp_blocked(f, landforms_[o]);
                    }
                }
                if (clear) {
                    best = f, ok = true;
                }
            }
            if (ok && n_landforms_ < MAX_LANDFORMS) {
                landforms_[n_landforms_++] = best;
            }
        }
    }
    for (int reg = 0; reg < NREGIONS; ++reg) {  // two a region at least: a smaller one where there was no room
        int have = 0;
        for (int i = 0; i < n_landforms_; ++i) {
            have += landforms_[i].region == reg;
        }
        for (int tries = 0; tries < 400 && have < 2 && n_landforms_ < MAX_LANDFORMS; ++tries) {
            Landform f{};
            f.kind = 0, f.region = uint8_t(reg);
            const float ang = lr.range(0, TAU);
            f.ca = cosf(ang), f.sa = sinf(ang);
            f.h = lr.range(20, 26), f.r = std::max(lr.range(36, 46), (reg == SNOW ? 2.6f : 1.9f) * f.h), f.len = std::max(f.r, lr.range(40, 55));
            f.x = lr.range(-HALF_W + 110, HALF_W - 110), f.z = float(reg) * BAND + lr.range(70, BAND - 70);
            const float extent = 0.95f * std::max(f.r, f.len);
            bool clear = fabsf(f.z - river_z(reg, f.x)) > 0.5f * std::max(f.r, f.len) + 22;
            for (int s = 0; s < n_sites_ && clear; ++s) {
                clear = sq(sites_[s].p.x - f.x) + sq(sites_[s].p.z - f.z) > sq(extent + (sites_[s].kind == CAMP ? 26.f : 10.f));
            }
            for (int o = 0; o < n_landforms_ && clear; ++o) {
                const Landform &g = landforms_[o];
                clear = sq(g.x - f.x) + sq(g.z - f.z) > sq(std::max(g.r, g.len) + std::max(f.r, f.len) + 10) && !(g.kind == 1 && ramp_blocked(g, f));
            }
            if (clear) {
                landforms_[n_landforms_++] = f;
                ++have;
            }
        }
    }
    // the trails off the big landforms: one that runs over a hill or a ridge is eased round its shoulder (a few
    // relaxing passes: each inner point steps across its way to lower ground, kept in line with its neighbours)
    const int network = n_trail_;
    for (int pass = 0; pass < 8; ++pass) {
        for (int i = 1; i < network; ++i) {
            const int nx = trail_link_[i];
            if (nx < 0 || trail_link_[i - 1] != i) {
                continue;  // (the ends stay: they join places and gates)
            }
            const V3 pv = trail_[i - 1], nv = trail_[nx], here = trail_[i];
            if (landform_h(here.x, here.z) < 1.5f && pass > 0) {
                continue;
            }
            const V3 d = norm(V3{nv.x - pv.x, 0, nv.z - pv.z}), side{d.z, 0, -d.x}, mid = (pv + nv) * 0.5f;
            const int reg = region_at(here.z);
            float best = 1e9f;
            V3 pick = here;
            for (int o = -2; o <= 2; ++o) {
                const V3 q = here + side * (float(o) * 5);
                if (q.z < float(reg) * BAND + 20 || q.z > float(reg + 1) * BAND - 20 || fabsf(q.x) > HALF_W - 60) {
                    continue;
                }
                const float c = landform_h(q.x, q.z) + 0.004f * (sq(q.x - mid.x) + sq(q.z - mid.z)) + (fabsf(q.z - river_z(reg, q.x)) < 12 ? 3.f : 0.f);
                if (c < best) {
                    best = c, pick = q;
                }
            }
            trail_[i] = pick;
        }
    }
    index_trails();
    // a track up to each summit from the nearest trail (up a mesa's ramp, a hill's gentlest side)
    for (int i = 0; i < n_landforms_; ++i) {
        const Landform &f = landforms_[i];
        const V3 top{f.x, 0, f.z}, axis{f.ca, 0, f.sa};
        V3 start = top;
        if (f.kind == 1) {
            const float L = std::max(2.6f * f.len, 5.2f * f.h);
            start = top + axis * (L + 8);
            landforms_[i].track = int16_t(n_trail_);
            add_trail(start, top + axis * (0.2f * f.len), seed_ + 900 + uint32_t(i), false);
            memset(trail_graded_ + landforms_[i].track, 1, size_t(n_trail_ - landforms_[i].track));
            landforms_[i].way[0] = landforms_[i].way[1] = landforms_[i].way[2] = start, landforms_[i].way[3] = top + axis * (0.2f * f.len);
        } else {  // a hill or a peak: from its gentlest side, a track that winds up at a steady grade (as a mountain road does)
            const float R = std::max(f.r, f.len) * 1.1f + 6;
            float best = 1e9f;
            V3 dir{1, 0, 0};
            for (int a = 0; a < 12; ++a) {
                const V3 d{sinf(float(a) * TAU / 12), 0, cosf(float(a) * TAU / 12)};
                const float fx = f.x + d.x * R, fz = f.z + d.z * R;
                if (fabsf(fx) > HALF_W - 75 || fz < float(f.region) * BAND + 30 || fz > float(f.region + 1) * BAND - 30) {
                    continue;  // (its foot in its own region)
                }
                float steep = 0, prev = height_fn(fx, fz);
                for (float u = R - 8; u > 4; u -= 8) {
                    const float h = height_fn(f.x + d.x * u, f.z + d.z * u);
                    steep = std::max(steep, fabsf(h - prev) / 8);
                    prev = h;
                }
                float lv;
                steep += water(f.x + d.x * R, f.z + d.z * R, &lv) ? 1.f : 0.f;
                if (steep < best) {
                    best = steep, dir = d;
                }
            }
            start = top + dir * R;
            // the bed's height as the track will have it (the smooth land and the landform, at the middle)
            auto bed = [&](float x, float z) {
                const float b = landform_h(x, z);
                return hills(x, z, false, salt_) * (1 - 0.8f * smoothstep(2, 12, b)) + b;
            };
            const float z0 = float(f.region) * BAND + 26, z1 = float(f.region + 1) * BAND - 26;
            auto flat_dist = [](V3 a, V3 b) {
                return sqrtf(sq(a.x - b.x) + sq(a.z - b.z));
            };
            // a spiral up: round the top one way, each 10 m step inward just enough for the grade it wants
            // (about 12 degrees), so it climbs steadily with no hairpins; both ways round are laid, the better kept
            V3 *path = path_;
            int n = 0;
            V3 way_path[2][64];
            int way_n[2] = {};
            float way_cost[2] = {1e9f, 1e9f};
            for (int w = 0; w < 2; ++w) {
                const float sgn = w == 0 ? 1.f : -1.f;
                V3 *pp = way_path[w];
                int m = 0;
                pp[m++] = start;
                V3 p = start;
                float worst = 0, swept = 0;
                bool ok = true;
                while (m < 60 && flat_dist(p, top) > 12 && swept < TAU * 1.6f) {
                    const float rho = flat_dist(p, top), th = atan2f(p.x - top.x, p.z - top.z), h0 = bed(p.x, p.z);
                    float best_score = 1e9f, best_grade = 0, best_dth = 0;
                    V3 pick = p;
                    for (int k = -2; k <= 7; ++k) {  // how far in (metres) this step goes
                        const float dr = float(k), arc = sqrtf(std::max(0.f, 100 - dr * dr)), dth = sgn * arc / std::max(rho, 8.f);
                        const float r2 = rho - dr;
                        const V3 q{top.x + sinf(th + dth) * r2, 0, top.z + cosf(th + dth) * r2};
                        float lv;
                        if (fabsf(q.x) > HALF_W - 70 || q.z < z0 || q.z > z1 || water(q.x, q.z, &lv)) {
                            continue;
                        }
                        bool by_place = false;  // (round a place, not through its buildings)
                        for (int s2 = 0; s2 < n_sites_ && !by_place; ++s2) {
                            by_place = sq(sites_[s2].p.x - q.x) + sq(sites_[s2].p.z - q.z) < 11 * 11;
                        }
                        if (by_place) {
                            continue;
                        }
                        const float grade = (bed(q.x, q.z) - h0) / 10;
                        const float score = fabsf(grade - 0.21f) + (grade > 0.3f ? 4.f : 0.f) + (dr < 0 ? 0.08f : 0.f);
                        if (score < best_score) {
                            best_score = score, best_grade = grade, best_dth = dth, pick = q;
                        }
                    }
                    if (best_score >= 1e8f) {
                        ok = false;  // (walled in: water or the edge)
                        break;
                    }
                    worst = std::max(worst, best_grade), swept += fabsf(best_dth);
                    p = pick;
                    pp[m++] = p;
                }
                for (int k = 0; k < 2 && m < 62 && flat_dist(p, top) > 4; ++k) {  // the last of it: up to the top
                    const float d = flat_dist(p, top), l = std::min(10.f, d - 3);
                    p = p + norm(V3{top.x - p.x, 0, top.z - p.z}) * l;
                    pp[m++] = p;
                }
                way_n[w] = m;
                way_cost[w] = (ok ? 0.f : 10.f) + std::max(0.f, worst - 0.25f) * 20 + float(m) * 0.01f;
            }
            const int w = way_cost[1] < way_cost[0] ? 1 : 0;
            for (int k = 0; k < way_n[w]; ++k) {
                path[n++] = way_path[w][k];
            }
            const V3 p = path[n - 1];
            path[n++] = top + norm(V3{p.x - top.x, 0, p.z - top.z} + V3{1e-3f, 0, 0}) * 3.f;
            landforms_[i].track = int16_t(n_trail_);
            add_path(path, n);
            memset(trail_graded_ + landforms_[i].track, 1, size_t(n_trail_ - landforms_[i].track));
            landforms_[i].way[0] = path[0], landforms_[i].way[1] = path[n / 3], landforms_[i].way[2] = path[2 * n / 3], landforms_[i].way[3] = path[n - 1];
        }
        int near = -1;
        float nd = 1e18f;
        for (int k = 0; k < network; ++k) {
            const float d = sq(trail_[k].x - start.x) + sq(trail_[k].z - start.z);
            if (d < nd && region_at(trail_[k].z) == f.region) {
                bool clear = true;  // (the way from it must not pass through a place's buildings)
                for (int s = 0; s < n_sites_ && clear; ++s) {
                    const V3 a = trail_[k], b = start, sp = sites_[s].p;
                    const float dx = b.x - a.x, dz = b.z - a.z, t = clampf(((sp.x - a.x) * dx + (sp.z - a.z) * dz) / (dx * dx + dz * dz + 1e-6f), 0, 1);
                    clear = sq(a.x + dx * t - sp.x) + sq(a.z + dz * t - sp.z) > 22 * 22;  // (its wiggle too; nor from a place's own front)
                }
                if (clear && d < nd) {  // (and no wall on the way: none of its line steeper than ~31 degrees, a mesa's cliff)
                    const V3 a = trail_[k];
                    const float len = sqrtf(d);
                    float prev = height_fn(a.x, a.z);
                    for (float u = 4; u <= len && clear; u += 4) {
                        const float h = height_fn(a.x + (start.x - a.x) * u / len, a.z + (start.z - a.z) * u / len);
                        clear = fabsf(h - prev) < 0.6f * 4, prev = h;
                    }
                }
                if (clear) {
                    nd = d, near = k;
                }
            }
        }
        if (near < 0 || nd > 320.f * 320.f) {  // none clear: of the nearest dozen, the first whose way (round a place in it) has no wall
            auto steepest = [&](V3 a, V3 b) {
                const float len = std::max(1.f, sqrtf(sq(a.x - b.x) + sq(a.z - b.z)));
                float prev = height_fn(a.x, a.z), worst = 0;
                for (float u = 4; u <= len; u += 4) {
                    const float h = height_fn(a.x + (b.x - a.x) * u / len, a.z + (b.z - a.z) * u / len);
                    worst = std::max(worst, fabsf(h - prev) / 4), prev = h;
                }
                return worst;
            };
            int cand[12], nc = 0;
            float cd[12];
            for (int k = 0; k < network; ++k) {
                const float d = sq(trail_[k].x - start.x) + sq(trail_[k].z - start.z);
                if (region_at(trail_[k].z) != f.region || d > 320.f * 320.f) {
                    continue;
                }
                if (nc == 12 && cd[11] <= d) {
                    continue;  // (full, and nearer ones held)
                }
                int at = nc < 12 ? nc++ : 11;
                for (; at > 0 && cd[at - 1] > d; --at) {
                    cand[at] = cand[at - 1], cd[at] = cd[at - 1];
                }
                cand[at] = k, cd[at] = d;
            }
            float best_worst = 1e9f;
            V3 best_a{}, best_mid{};
            bool best_detour = false, found = false;
            for (int c = 0; c < nc && !found; ++c) {
                const V3 a = trail_[cand[c]], b = start;
                int blocking = -1;
                float bd = 22 * 22;
                V3 close = a;
                for (int s2 = 0; s2 < n_sites_; ++s2) {
                    const V3 sp = sites_[s2].p;
                    const float dx = b.x - a.x, dz = b.z - a.z, t = clampf(((sp.x - a.x) * dx + (sp.z - a.z) * dz) / (dx * dx + dz * dz + 1e-6f), 0, 1);
                    const V3 q{a.x + dx * t, 0, a.z + dz * t};
                    const float d = sq(q.x - sp.x) + sq(q.z - sp.z);
                    if (d < bd) {
                        bd = d, blocking = s2, close = q;
                    }
                }
                V3 mid = a;
                float worst;
                if (blocking >= 0) {
                    const V3 away = norm(V3{close.x - sites_[blocking].p.x, 0, close.z - sites_[blocking].p.z} + V3{1e-3f, 0, 0});
                    mid = sites_[blocking].p + away * 30.f;
                    worst = std::max(steepest(a, mid), steepest(mid, b));
                } else {
                    worst = steepest(a, b);
                }
                if (worst < best_worst) {
                    best_worst = worst, best_a = a, best_mid = mid, best_detour = blocking >= 0;
                }
                found = worst < 0.6f;
            }
            if (best_worst < 1e8f) {
                if (best_detour) {
                    add_trail(best_a, best_mid, seed_ + 960 + uint32_t(i), false);
                    add_trail(best_mid, start, seed_ + 970 + uint32_t(i), false);
                } else {
                    add_trail(best_a, start, seed_ + 950 + uint32_t(i), false);
                }
            }
        } else {
            add_trail(trail_[near], start, seed_ + 950 + uint32_t(i), false);  // (straight: as its slope was checked)
        }
    }
    index_trails();
    for (int reg = 0; reg < NREGIONS; ++reg) {  // each region's mark on the skyline: its landmark, else its tallest
        int best = -1;
        for (int i = 0; i < n_landforms_; ++i) {
            Landform &f = landforms_[i];
            if (f.region != reg) {
                continue;
            }
            if (f.landmark) {
                best = -2, f.marked = true;
                break;
            }
            best = best < 0 || f.h > landforms_[best].h ? i : best;
        }
        if (best >= 0) {
            landforms_[best].marked = true;
        }
    }
}

// A mesa's ramp runs out along its +long axis to max(2.6 len, 5.2 h), as landform_h lays it, and a truck comes up it
// from beyond: another landform within reach of that line (or of the ground past its foot) would break the way up.
uint32_t World::outer_colour(float x, float z, float h, uint32_t hash) const
{
    const int reg = region_at(z);
    const Palette &p = palette(reg);
    uint32_t c = mixhex(p.ground[0], p.ground[1], float(hash & 255) / 255 * 0.8f);
    c = mixhex(c, p.high[0], smoothstep(14, 40, h) * 0.7f);
    if (reg != DESERT) {  // the woods, as the far land raises them: darker
        const float wood = smoothstep(0.55f, 0.68f, vnoise(x / 40, z / 40, 31 + salt_));
        c = mixhex(c, reg == SNOW ? 0x3E5A4C : reg == AUTUMN ? 0x9A6A2E : 0x2F5A2A, wood * 0.75f);
    }
    if (reg == SNOW) {  // snow on the heights
        c = mixhex(c, 0xEEF2F6, smoothstep(8, 22, h) * 0.8f);
    }
    float level;
    if (water(x, z, &level) && level > h - 0.6f) {
        c = reg == SNOW ? 0xD8ECF6 : p.water;
    }
    return c;
}

uint32_t World::outer_block_colour(int i, int j) const
{
    auto work_out = [&] {
        const float x0 = float(i) * OUTER - HALF_W, z0 = float(j) * OUTER;
        const float hm = (coarse_h(x0, z0) + coarse_h(x0 + OUTER, z0) + coarse_h(x0, z0 + OUTER) + coarse_h(x0 + OUTER, z0 + OUTER)) * 0.25f;
        return outer_colour(x0 + OUTER / 2, z0 + OUTER / 2, hm, uint32_t(hash2(i, j, 91) * 255));
    };
    if (i < 0 || j < 0 || i >= OUTER_NX || j >= OUTER_NZ) {
        return work_out();
    }
    uint32_t &c = outer_col_[size_t(j * OUTER_NX + i)];
    if (c == 0) {
        c = work_out() | 0x01000000;  // (the top byte: worked out)
    }
    return c & 0xFFFFFF;
}

bool World::ramp_blocked(const Landform &m, const Landform &o) const
{
    const float L = std::max(2.6f * m.len, 5.2f * m.h) + 30, reach = (o.kind == 1 ? 1.15f : o.kind == 2 ? 0.85f : 0.95f) * std::max(o.r, o.len) + 14;
    for (float u = 0.8f * m.len; u <= L; u += 8) {
        if (sq(m.x + m.ca * u - o.x) + sq(m.z + m.sa * u - o.z) < reach * reach) {
            return true;
        }
    }
    return false;
}

V3 World::summit(int i) const
{
    const Landform &f = landforms_[std::clamp(i, 0, std::max(0, n_landforms_ - 1))];
    return {f.x, f.top, f.z};
}

const char *World::summit_name(int i) const
{
    static const char *const NAMES[NREGIONS][6] = {
        {"Bald Knob", "Lookout Ridge", "Eagle Crest", "Spruce Top", "Blue Ridge", "Raven Hill"},
        {"Harvest Hill", "Copper Knoll", "Fiddler's Hill", "Windmill Rise", "Rook Hill", "Lantern Hill"},
        {"Table Mesa", "Anvil Butte", "Red Altar", "Sunset Table", "Coyote Mesa", "The Pulpit"},
        {"Whitecap", "Frost Dome", "Cloud Shoulder", "The Snow Bell", "Icy Crown", "Old Grey"},
    };
    const Landform &f = landforms_[std::clamp(i, 0, std::max(0, n_landforms_ - 1))];
    int nth = 0;  // which of its region's
    for (int k = 0; k < i; ++k) {
        nth += landforms_[k].region == f.region;
    }
    // (a later land turns each region's list by bits of its own: the land's low two were all it took before, and
    // with the salt odd that put Windmill Rise in every land and never a region's first name; the first land: no turn)
    const int turn = salt_ == 0 ? 0 : int((salt_ >> (8 + 5 * f.region)) % 6);
    return NAMES[f.region][(nth + turn) % 6];
}

// ---- land --------------------------------------------------------------------------------------
const Tree *World::tree(int bi, int bj) const
{
    const TreeSlot &s = trees_.get(bi, bj, [this](int i, int j, TreeSlot * t) {
        t->has = tree_in(i, j, &t->t);
    });
    return s.has ? &s.t : nullptr;
}

float World::ground(float x, float z) const
{
    return hf.ground(x, z).h;
}

Ground World::terrain(float x, float z)
{
    return hf.ground(x, z);
}

float World::river_level(int reg, float x) const
{
    const float u = clampf((x + HALF_W) / 2, 0, float(RIVER_N - 2));
    const int k = int(u);
    return mixf(river_lv_[reg][k], river_lv_[reg][k + 1], u - float(k));
}

bool World::water(float x, float z, float *level) const
{
    const int reg = region_at(z);
    if (reg == DESERT || reg == SNOW) {
        return false;
    }
    const float zr = river_z(reg, x);
    if (fabsf(z - zr) > 26) {
        return false;
    }
    *level = river_level(reg, x);
    return true;
}

Mat World::material(float x, float z, float ny, float h) const
{
    const int reg = region_at(z);
    const float zr = river_z(reg, x);
    if (fabsf(z - zr) < 24 && h < river_level(reg, x) + 0.45f) {
        return BANK;
    }
    float across;
    if (n_ledges_ > 0 && by_ledge(x, z, 0.4f, nullptr, &across) && fabsf(across) < Ledge::HALF + 0.4f) {  // a ledge's shelf: rock
        return STONE;
    }
    const float d = trail_distance(x, z);
    if (n_breaks_ > 0 && d > 4.5f) {
        float fl;
        int which;
        break_h(x, z, d, &fl, &which);
        if (which >= 0 && fl > 0.15f) {
            if (breaks_[which].kind == 1) {  // a wall: rock, its crest too
                return STONE;
            }
            if (fl > 0.8f && ny > 0.85f) {  // a ravine's floor: a creek's mud, an arroyo's sand, a crevasse's drifted snow
                return reg == DESERT || reg == SNOW ? SOFT : BANK;
            }
        }
    }
    float soft = vnoise(x / 26, z / 26, 40 + salt_);
    for (int s = 0; s < n_sites_ && soft > 0.6f; ++s) {  // firm ground round camps and places
        if (sq(sites_[s].p.x - x) + sq(sites_[s].p.z - z) < 26 * 26) {
            soft = 0;
        }
    }
    // (mud lies where water stands: on the flats and in the hollows, not on a slope; a trail's puddles on less than ~12 degrees)
    if (d < 2.3f) {  // (on a big landform, a summit's track: firm)
        return soft > 0.66f - 0.07f * rough_ && ny > 0.978f - 0.01f * rough_ && vnoise(x / 2.5f, z / 2.5f, 45 + salt_) > 0.3f - 0.2f * rough_ && landform_h(x, z) < 2 ? SOFT : TRAIL;
    }
    if (ny < 0.8f) {
        return STONE;
    }
    if (soft > 0.7f - 0.05f * rough_ && ny > 0.96f) {
        return SOFT;
    }
    return GROUND;
}

uint32_t World::soil(Mat m, int reg) const
{
    const Palette &p = palette(reg);
    switch (m) {
    case SOFT:
        return p.soft[0];
    case BANK:
        return p.bank[1];
    case GROUND:
        return reg == SNOW ? 0xF4F8FC : reg == DESERT ? p.ground[1] : p.trail[1];
    default:
        return p.trail[1];
    }
}

bool World::rock_in(int i, int j, Rock *out) const
{
    if (crawl_rock(i, j, out)) {
        return true;
    }
    const float x = (float(i) + 0.2f + 0.6f * hash2(i, j, 78u + salt_)) * CELL, z = (float(j) + 0.2f + 0.6f * hash2(i, j, 79u + salt_)) * CELL;
    if (crawl_distance(x, z) < 4.5f) {
        return false;  // (a crawl's line holds only its own rock: none of the land's, whose flank might reach it)
    }
    const float d = trail_distance(x, z);
    const int reg = region_at(z);
    const bool field = vnoise(x / 40, z / 40, 77 + salt_) > 0.68f - 0.07f * rough_;
    float chance, r0, r1;
    if (field && d < 3.2f && landform_h(x, z) < 2) {
        chance = 0.42f + 0.16f * rough_, r0 = 0.42f, r1 = 0.75f + 0.25f * rough_;  // a rock garden across the trail (not on a summit's climb: its grade is the challenge)
    } else if (d > 4.5f) {
        chance = field ? 0.18f : reg == DESERT ? 0.045f : 0.025f, r0 = 0.45f, r1 = reg == DESERT ? 1.8f : 1.4f;
    } else {
        return false;
    }
    if (hash2(i, j, 77u + salt_) > chance) {
        return false;
    }
    if (n_breaks_ > 0 && d > 4.5f) {  // (none on a ravine's walls, a wall's flanks or a notch: a ravine's floor keeps its stones)
        float fl;
        int which;
        break_h(x, z, d, &fl, &which);
        if (which >= 0 && fl > 0.02f && !(breaks_[which].kind == 0 && fl > 0.9f)) {
            return false;
        }
    }
    for (int s = 0; s < n_sites_; ++s) {
        if (sq(sites_[s].p.x - x) + sq(sites_[s].p.z - z) < 14 * 14) {
            return false;
        }
    }
    for (int k = 0; k < n_landforms_; ++k) {  // (a summit's top kept clear for its cairn and a truck)
        if (sq(landforms_[k].x - x) + sq(landforms_[k].z - z) < 12 * 12) {
            return false;
        }
    }
    if (fabsf(z - river_z(reg, x)) < 12 || by_ledge(x, z, 3)) {
        return false;
    }
    const float r = mixf(r0, r1, hash2(i, j, 80u + salt_));
    out->r = r;
    out->ry = r * (reg == DESERT ? 0.85f : 0.7f);
    out->c = {x, hf.ground(x, z).h - out->ry * 0.2f, z};
    out->seed = uint32_t(i * 7919 + j * 104729);
    out->region = uint8_t(reg);
    return true;
}

bool World::tree_in(int bi, int bj, Tree *out) const
{
    const float x = (float(bi) + 0.15f + 0.7f * hash2(bi, bj, 51u + salt_)) * CELL * 3, z = (float(bj) + 0.15f + 0.7f * hash2(bi, bj, 52u + salt_)) * CELL * 3;
    if (trail_distance(x, z) < 6.5f || crawl_distance(x, z) < 5.5f) {
        return false;
    }
    const Blend B = blend_at(z);
    const int reg = hash2(bi, bj, 56u + salt_) < B.k ? B.b : B.a;
    const float forest = vnoise(x / 40, z / 40, 31 + salt_);
    float chance = forest > 0.55f ? 0.72f : 0.07f;
    if (reg == DESERT) {
        chance = forest > 0.5f ? 0.2f : 0.07f;
    }
    if (hash2(bi, bj, 53u + salt_) > chance) {
        return false;
    }
    if (fabsf(z - river_z(region_at(z), x)) < 14 || in_break(x, z, 1.5f) >= 0 || by_ledge(x, z, 6)) {  // (nor on a ravine's walls, a wall's flanks or a ledge)
        return false;
    }
    for (int s = 0; s < n_sites_; ++s) {
        if (sq(sites_[s].p.x - x) + sq(sites_[s].p.z - z) < 13 * 13) {
            return false;
        }
    }
    const float hv = hash2(bi, bj, 54u + salt_), tone = hash2(bi, bj, 55u + salt_);
    out->base = {x, hf.ground(x, z).h - 0.1f, z};
    out->seed = uint32_t(bi * 92821 + bj * 68917);
    switch (reg) {
    case AUTUMN:
        out->kind = tone < 0.72f ? 1 : 0;
        out->h = out->kind == 1 ? 4.5f + 2.5f * hv : 4.2f + 3.2f * hv;
        out->tone = out->kind == 1 ? (tone < 0.3f ? 0xF4B634 : tone < 0.55f ? 0xEA7430 : 0xF6CE48) : 0x3A5A34;
        break;
    case DESERT:
        out->kind = tone < 0.55f ? 2 : 3;
        out->h = out->kind == 2 ? 2.4f + 2.2f * hv : 0.7f + 0.6f * hv;
        out->tone = out->kind == 2 ? 0x5E8A4A : 0x76703E;
        break;
    case SNOW:
        out->kind = 4;
        out->h = 4.0f + 3.6f * hv;
        out->tone = tone > 0.5f ? 0x2A4A3A : 0x34543E;
        break;
    default:
        out->kind = 0;
        out->h = 4.2f + 3.2f * hv;
        out->tone = tone > 0.5f ? 0x2F5C3A : 0x3E6B3A;
    }
    return true;
}

const CellInfo &World::cell(int i, int j) const
{
    return cells_.get(i, j, [this](int ci, int cj, CellInfo * c) {
        const float x0 = float(ci) * CELL, z0 = float(cj) * CELL;
        const V3 p00 = hf.vertex(ci, cj), p10 = hf.vertex(ci + 1, cj), p01 = hf.vertex(ci, cj + 1), p11 = hf.vertex(ci + 1, cj + 1);
        V3 way{0, 0, 1};
        c->toff = 0;
        c->trail = trail_distance(x0 + CELL / 2, z0 + CELL / 2, &way, &c->toff);
        c->tdx = way.x, c->tdz = way.z;
        const int reg = region_at(z0 + CELL / 2);
        // The river (or the frozen river's ice): its surface slopes along its course, so wet where a corner lies
        // under the surface at that corner's edge (the level kept for the middle).
        float level;
        c->water = -1e9f, c->wet = false, c->stream = 0;
        if (water(x0 + CELL / 2, z0 + CELL / 2, &level) || (reg == SNOW && fabsf(z0 + CELL / 2 - river_z(reg, x0 + CELL / 2)) < 26)) {
            const float t0 = river_top(reg, x0), t1 = river_top(reg, x0 + CELL);
            c->water = (t0 + t1) * 0.5f;
            c->wet = p00.y < t0 || p01.y < t0 || p10.y < t1 || p11.y < t1;
        }
        const V3 tris[2][3] = {{p00, p10, p11}, {p00, p11, p01}};
        for (int k = 0; k < 2; ++k) {
            const V3 *v = tris[k];
            const V3 ctr = (v[0] + v[1] + v[2]) * (1.f / 3);
            V3 n = norm(cross(v[2] - v[0], v[1] - v[0]));
            if (n.y < 0) {
                n = n * -1;
            }
            const Mat m = material(ctr.x, ctr.z, n.y, ctr.y);
            c->mat[k] = m;
            c->n[k] = n;
            const float hv = hash2(ci * 2 + k, cj, 61);
            uint32_t col = ground_colour(ctr.x, ctr.z, n, ctr.y, hv, m);
            const int st = n_streams_ > 0 && !c->wet ? stream_at(ctr.x, ctr.z) : -1;
            if (st >= 0) {  // (a falls' water: the river's over a bank's mud, a little of the sky in it)
                const Palette &pal = palette(reg);
                col = mixhex(mixhex(pal.bank[hv > 0.5f ? 0 : 1], pal.water, 0.72f), pal.zenith, 0.2f);
                c->stream = uint8_t(st + 1);
            }
            c->col[k] = col;
        }
        c->rock = rock_in(ci, cj, &c->rk);
        c->lit_for = 0;
    });
}

uint32_t World::ground_colour(float x, float z, V3 n, float y, float hv, Mat m) const
{
    const Blend B = blend_at(z);
    const V3 ctr{x, y, z};
    auto pick = [&](const uint32_t *a, const uint32_t *b) {  // a region's colour, blended
        const uint32_t ca = a[hv > 0.5f ? 0 : 1];
        return B.k <= 0 ? ca : mixhex(ca, b[hv > 0.5f ? 0 : 1], B.k);
    };
    const Palette &pa = palette(B.a), &pb = palette(B.b);
    uint32_t col;
    switch (m) {
    case TRAIL:
        col = pick(pa.trail, pb.trail);
        break;
    case SOFT:
        col = pick(pa.soft, pb.soft);
        {
            // the deepest of it (a bog to the axles) darker and wetter, puddles in it; deep snow drifts bluer
            const float deep = smoothstep(0.78f, 0.9f, softness(x, z));
            const float snow = (B.a == SNOW ? 1 - B.k : 0) + (B.b == SNOW ? B.k : 0);
            if (deep > 0) {
                col = snow > 0.5f ? mixhex(col, 0xB4C4DA, 0.45f * deep) : mixhex(col, hv > 0.72f ? 0x4A5A62 : 0x2C2219, (hv > 0.72f ? 0.55f : 0.42f) * deep);
            }
            if (n_breaks_ > 0) {  // (an arroyo's sand, a crevasse's drift: in the shade of its walls)
                float fl;
                int which;
                break_h(x, z, -1, &fl, &which);
                if (which >= 0 && breaks_[which].kind == 0) {
                    col = mixhex(col, snow > 0.5f ? 0x7FA8CC : 0x5A3A26, 0.35f * smoothstep(0.5f, 1, fl));
                }
            }
        }
        break;
    case BANK:
        col = pick(pa.bank, pb.bank);
        if (n_breaks_ > 0) {  // (a gully's creek bed: in the shade of its walls)
            float fl;
            int which;
            break_h(x, z, -1, &fl, &which);
            col = mixhex(col, 0x2A2018, 0.4f * smoothstep(0.5f, 1, fl));
        }
        break;
    case STONE: {
        col = pick(pa.stone, pb.stone);
        const bool band = (int(floorf(ctr.y * 1.3f)) & 1) != 0;  // strata
        const float desert = (B.a == DESERT ? 1 - B.k : 0) + (B.b == DESERT ? B.k : 0);
        const float snow = (B.a == SNOW ? 1 - B.k : 0) + (B.b == SNOW ? B.k : 0);
        if (desert > 0 && band) {
            col = mixhex(col, B.k <= 0 ? pa.strata : mixhex(pa.strata, pb.strata, B.k), desert);
        }
        if (snow > 0 && n.y > 0.62f) {
            col = mixhex(col, 0xF2F6FA, snow);
        }
        if (n_breaks_ > 0) {  // a ravine's walls: darker the deeper (its shade), a crevasse's blue ice, deeper blue lower down
            float fl;
            int which;
            break_h(x, z, -1, &fl, &which);
            if (which >= 0 && breaks_[which].kind == 0 && fl > 0.05f) {
                col = snow > 0.5f ? mixhex(hv > 0.5f ? 0xBFE0F2 : 0xA6D0EA, 0x4E84B8, 0.7f * smoothstep(0.2f, 1, fl))
                      : mixhex(col, 0x241C16, 0.55f * smoothstep(0.1f, 1, fl));
            }
        }
        break;
    }
    default: {
        const int g = hv > 0.66f ? 0 : hv > 0.33f ? 1 : 2;
        const float high = smoothstep(9, 15, ctr.y);
        col = high > 0.5f ? pick(pa.high, pb.high) : (B.k <= 0 ? pa.ground[g] : mixhex(pa.ground[g], pb.ground[g], B.k));
        const float d = trail_distance(x, z);
        if (d < 4.4f) {  // the verge: trodden darker along a trail's edges (in the snow banked up, bluer), so its line reads
            const float k = 1 - smoothstep(2.5f, 4.4f, d), snow = (B.a == SNOW ? 1 - B.k : 0) + (B.b == SNOW ? B.k : 0);
            col = snow > 0.5f ? mixhex(col, 0xC2CFE0, 0.6f * k) : mixhex(col, mixhex(col, 0x2A2016, 0.45f), 0.5f * k);
        }
    }
    }
    return col;
}

// The far land, a 64 m block of it: corner heights (canopy over the woods, the surface over water) and cell colours.
void World::far_block(int bi, int bj) const
{
    far_done_[size_t(bj * FAR_BX + bi)] = 1;
    const int i0 = bi * FAR_B, j0 = bj * FAR_B, i1 = std::min(FAR_NX, i0 + FAR_B), j1 = std::min(FAR_NZ, j0 + FAR_B);
    for (int j = j0; j <= j1; ++j) {
        for (int i = i0; i <= i1; ++i) {
            const float x = float(i) * FAR_CELL - HALF_W, z = float(j) * FAR_CELL;
            float h = height_fn(x, z), level;
            far_raw_[(j - j0) * (FAR_B + 1) + (i - i0)] = h;

            if (water(x, z, &level) && level > h) {
                h = level;
            } else if (region_at(z) != DESERT) {  // the woods: their canopy, so a far forest stands up off the land
                h += 4.5f * smoothstep(0.55f, 0.68f, vnoise(x / 40, z / 40, 31 + salt_));
            }
            far_h_[size_t(j * (FAR_NX + 1) + i)] = int16_t(clampf(h * 10, -32000, 32000));
        }
    }
    for (int j = j0; j < j1; ++j) {
        for (int i = i0; i < i1; ++i) {
            const float x = (float(i) + 0.5f) * FAR_CELL - HALF_W, z = (float(j) + 0.5f) * FAR_CELL;
            const float *r = far_raw_ + (j - j0) * (FAR_B + 1) + (i - i0);
            const float h00 = r[0], h10 = r[1], h01 = r[FAR_B + 1], h11 = r[FAR_B + 2];
            const V3 n = norm(V3{(h00 + h01 - h10 - h11) * 0.5f, FAR_CELL, (h00 + h10 - h01 - h11) * 0.5f});
            const float y = (h00 + h10 + h01 + h11) * 0.25f;
            const int reg = region_at(z);
            uint32_t col = ground_colour(x, z, n, y, hash2(i, j, 61), material(x, z, n.y, y));
            float level;
            if (water(x, z, &level) && level > y - 0.3f) {
                col = reg == SNOW ? 0xD8ECF6 : palette(reg).water;
            } else {
                const float forest = reg == DESERT ? 0 : smoothstep(0.55f, 0.68f, vnoise(x / 40, z / 40, 31 + salt_));
                static const uint32_t CANOPY[NREGIONS] = {0x34603A, 0xD08A36, 0x5E8A4A, 0x2E4E3C};
                col = mixhex(col, CANOPY[reg], forest * 0.8f);
                col = mixhex(col, palette(reg).stone[0], 0.35f * smoothstep(0.66f - 0.07f * rough_, 0.74f - 0.07f * rough_, rockiness(x, z)));
            }
            if (fabsf(x) > HALF_W - 48 || z < 16 || z > WORLD_Z - 16) {
                col = 0;  // the world's rim: not drawn from afar (the sky's far ridges stand there)
            }
            far_col_[size_t(j * FAR_NX + i)] = col;
        }
    }
}

// ---- touching ------------------------------------------------------------------------------------
Contact World::touch(float x, float z) const
{
    const Ground g = hf.ground(x, z);
    Contact c{g.h, g.n, 0, false, false};
    const int reg = region_at(z);
    const int ci = int(floorf(x / CELL)), cj = int(floorf(z / CELL));
    const CellInfo &info = const_cast<World *>(this)->cell(ci, cj);
    c.surface = uint8_t(info.mat[0] + NMATS * reg);
    if (reg == SNOW && info.wet && river_top(reg, x) > c.h) {  // the frozen river: a slippery top, sloping gently along it
        c.h = river_top(reg, x);
        c.n = norm(V3{(river_top(reg, x - 0.5f) - river_top(reg, x + 0.5f)), 1, 0});
        c.ice = true;
        c.surface = uint8_t(ICE + NMATS * reg);
    }
    for (int j = cj - 1; j <= cj + 1; ++j) {
        for (int i = ci - 1; i <= ci + 1; ++i) {
            const CellInfo &ri = const_cast<World *>(this)->cell(i, j);
            if (!ri.rock) {
                continue;
            }
            const Rock &r = ri.rk;
            const float dx = x - r.c.x, dz = z - r.c.z, d2 = (dx * dx + dz * dz) / (r.r * r.r);
            if (d2 >= 1) {
                continue;
            }
            const float yy = r.ry * sqrtf(1 - d2), h = r.c.y + yy;
            if (h > c.h) {
                c.h = h;
                c.n = norm({dx / (r.r * r.r), yy / (r.ry * r.ry), dz / (r.r * r.r)});
                c.rock = true;
                c.surface = uint8_t(STONE + NMATS * reg);
            }
        }
    }
    return c;
}

// A rock as a solid (VehicleWorld::solid): its half-ellipsoid above its centre, and straight down below that (its
// buried foot), so a point low on its side is pushed out sideways. The deepest rock the point is in wins.
bool World::solid(V3 p, float *depth, V3 *n) const
{
    const int ci = int(floorf(p.x / CELL)), cj = int(floorf(p.z / CELL));
    bool in = false;
    for (int j = cj - 1; j <= cj + 1; ++j) {
        for (int i = ci - 1; i <= ci + 1; ++i) {
            const CellInfo &ri = const_cast<World *>(this)->cell(i, j);
            if (!ri.rock) {
                continue;
            }
            const Rock &r = ri.rk;
            const V3 d{p.x - r.c.x, std::max(0.f, p.y - r.c.y), p.z - r.c.z};
            const float q = sqrtf((d.x * d.x + d.z * d.z) / (r.r * r.r) + d.y * d.y / (r.ry * r.ry));
            if (q >= 1 || q < 1e-4f) {
                continue;
            }
            const float deep = length(d) * (1 / q - 1);  // (to its surface, straight out from its middle)
            if (!in || deep > *depth) {
                in = true, *depth = deep;
                *n = norm(V3{d.x / (r.r * r.r), d.y / (r.ry * r.ry), d.z / (r.r * r.r)});
            }
        }
    }
    return in;
}

float World::grip(uint8_t surface, bool aired) const
{
    static const float G[NMATS][NREGIONS] = {
        {0.8f, 0.78f, 0.82f, 0.5f},   // ground
        {0.92f, 0.9f, 0.8f, 0.58f},   // trail
        {0.5f, 0.5f, 0.6f, 0.42f},    // soft: mud, soft sand, deep snow
        {1.0f, 0.95f, 0.95f, 0.7f},   // stone
        {0.7f, 0.7f, 0.75f, 0.5f},    // bank
        {0.15f, 0.15f, 0.15f, 0.15f}, // ice
    };
    const int m = surface % NMATS, reg = surface / NMATS;
    float g = G[m][std::min(reg, NREGIONS - 1)] * (m == ICE ? 1.f : grip_k);
    // (soaked dirt is slick mud; drifted sand and fresh snow give less to bite on)
    const float c = condition(m, std::min(reg, NREGIONS - 1));
    g *= 1 - c * (m == SOFT ? 0.08f : reg == DESERT ? 0.12f : reg == SNOW ? 0.1f : 0.2f);
    if (aired) {
        g *= (m == SOFT || m == BANK || reg == SNOW) ? 1.18f : m == STONE ? 1.1f : 1.03f;
    }
    return g;
}

SurfaceLook World::surface_look(uint8_t surface) const
{
    const int m = surface % NMATS, reg = std::min(surface / NMATS, NREGIONS - 1);
    SurfaceLook s;
    s.soil = soil(Mat(m), reg);
    s.track = palette(reg).track;
    const bool snow = reg == SNOW, desert = reg == DESERT;
    const float c = condition(m, reg);
    if (!snow && !desert && c > 0.45f && (m == TRAIL || m == GROUND)) {  // soaked: the dirt is mud, thrown and caked on
        s.kind = SURF_MUD, s.track_k = 18, s.dirt = 0.012f * c, s.dust = 0;
        return s;
    }
    switch (m) {
    case STONE:
        s.kind = SURF_HARD, s.track_k = 0, s.dirt = 0, s.dust = 0;
        break;
    case ICE:
        s.kind = SURF_ICE, s.track_k = 0, s.dirt = 0, s.dust = 0;
        break;
    case SOFT:
        s.kind = snow ? SURF_POWDER : desert ? SURF_SAND : SURF_MUD;
        s.track_k = snow ? 14 : 20, s.dirt = snow ? 0.0004f : 0.02f, s.dust = snow ? 0 : desert ? 0.006f : 0;
        break;
    case BANK:
        s.kind = snow ? SURF_POWDER : desert ? SURF_SAND : SURF_MUD;
        s.track_k = 13, s.dirt = 0.008f, s.dust = snow ? 0 : 0.003f;
        break;
    case TRAIL:
        s.kind = snow ? SURF_POWDER : desert ? SURF_SAND : SURF_DUST;
        s.track_k = snow ? 10 : 8, s.dirt = 0.0012f, s.dust = snow ? 0 : desert ? 0.006f : 0.003f;
        break;
    default:
        s.kind = snow ? SURF_POWDER : desert ? SURF_SAND : SURF_TURF;
        s.track_k = snow ? 12 : desert ? 9 : 6, s.dirt = 0.0004f, s.dust = desert ? 0.006f : 0;
        if (!snow && !desert) {
            s.soil = mixhex(palette(reg).ground[1], palette(reg).trail[1], 0.5f);
        }
    }
    if (desert) {
        s.dust *= 1 + 1.2f * c;  // (drifted sand: a bigger plume)
    }
    return s;
}

float World::sink(uint8_t surface) const
{
    static const float S[NREGIONS] = {0.26f, 0.24f, 0.16f, 0.2f};  // mud, mud, soft sand, deep snow
    const int m = surface % NMATS, reg = surface / NMATS % NREGIONS;
    const float c = condition(m, reg);  // (soaked dirt, drifted sand, fresh snow: a tyre sinks into it)
    const float k = reg == DESERT ? sand_k : 1.f;
    return k * (m == SOFT ? S[reg] * (1 + 0.5f * c) : m == GROUND || m == TRAIL ? 0.05f * c : m == BANK ? 0.06f * c : 0);
}

float World::sink_at(float x, float z, uint8_t surface) const
{
    const float base = sink(surface);
    if (base <= 0) {
        return 0;
    }
    const float soft = softness(x, z);
    const float packed = soft < 0.85f && trail_distance(x, z) < 2.6f ? 0.4f + 0.3f * rough_ : 1.f;  // (a trail's puddles packed by use; a real bog stays a bog)
    return std::min(0.6f, packed * base * (1 + 2.2f * smoothstep(0.78f, 0.92f, soft)));
}

// Rolling drag (N per m/s a wheel) on top of the truck's own: none on a trail, so the trails are the quick way; open
// ground (grass, scrub, sand, snow) holds a truck to about two thirds of its trail speed, rock slabs a little less,
// banks and bogs more.
float World::drag(uint8_t surface) const
{
    const int m = surface % NMATS;
    const float c = condition(m, surface / NMATS % NREGIONS);  // (and slower in mud, drifted sand, fresh snow)
    return (m == SOFT ? 300 : m == BANK ? 160 : m == GROUND ? 130 : m == STONE ? 90 : 0) + (m == SOFT ? 60 : 40) * c;
}

void World::land(const FxBit &b, bool wet)
{
    const float now = clock ? *clock : 0;
    if (b.kind == FX_MUD && !wet && splats) {
        splats->add({{b.p.x, b.p.y + 0.03f, b.p.z}, {0, 0, 0}, b.size * 2.6f, now, 45, b.seed, b.color, 22, false});
    }
    if (wet && (b.kind == FX_DROP || b.kind == FX_BLADE) && ripples && hash2(int(b.seed * 1000), 1, 2) < 0.35f) {
        ripples->add({b.p.x, b.p.y + 0.02f, b.p.z}, now);
    }
}

int World::nearest_camp(V3 p, int reg) const
{
    int best = -1;
    float bd = 1e18f;
    for (int s = 0; s < n_sites_; ++s) {
        if (sites_[s].kind != CAMP || (reg >= 0 && sites_[s].region != reg) || (reg < 0 && sites_[s].region >= open_regions)) {
            continue;
        }
        const float d = sq(sites_[s].p.x - p.x) + sq(sites_[s].p.z - p.z);
        if (d < bd) {
            bd = d, best = s;
        }
    }
    return best;
}

}  // namespace rb
}  // namespace games
