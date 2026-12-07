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
// This file: the Game's calls and the set-up; the class and the rest of it: ridgeback_game.h says where.
#include "game_ridgeback.h"
#include "ridgeback_game.h"

namespace games {
namespace rb {

const PartInfo &part_info(int p)
{
    return PARTS[std::clamp(p, 0, NPARTS - 1)];
}

// This build's place in the order builds came, as its saves say it (TAG_BUILD): one up with every release whose saves
// an older build would read otherwise (new records, or ones read otherwise), so a save of another build is known as
// one (an older build's, or a newer one's) and the app keeps it aside before this build first writes over it.
constexpr uint16_t SAVE_BUILD = 1;

Ridgeback::Ridgeback()
{
    world_.splats = &splats_;
    world_.ripples = &ripples_;
    world_.clock = &time_;
    truck_.spec.hull = hull_;
    cam_.focal = 150;
}

// On from a save: the land there kept until the load makes the save's (if it is another), so it is made once.
bool Ridgeback::resume(uint32_t seed, const uint8_t *d, int size)
{
    start(false, true);
    if (load(d, size)) {
        return true;
    }
    reset(seed, false);
    refused_ = d && size > 0;  // (a save it can't take, a newer build's or damaged: the run played instead never saves over it)
    return false;
}

void Ridgeback::start(bool demo, bool keep_land)
{
    ++scene_seq_;
    demo_ = demo, over_ = false, events_ = 0;
    refused_ = ended_ = false, other_build_ = false;  // (a run begun afresh: its saves are its own)
    reveal_t_ = 0;  // (a part's reveal ends with its run: not on into the title or the next driver's)
    welcome_ = !demo;
    way_n_ = way_n_open_ = 0;  // (Easy's way along the trails: the last driver's no more)
    engine_on_ = true, stall_t_ = 0;
    feats_ = feats_due_ = 0, night_m_ = 0, hooks_ = flips_ = 0, feat_wait_ = 2, feat_page_ = 0;  // (a new driver: nothing earned yet)
    album_seen_ = album_photos_ = 0, album_later_[0] = album_later_[1] = 0;  // (nor an animal in the album)
    stamps_n_ = stamped_ = golds_ = 0;  // (nor a land in the passport; this one's counts from its start)
    end_land_ = 0, end_days0_ = 0, end_m0_ = end_wait_ = 0, end_tows0_ = 0, end_state_ = 0;
    cards_ = card_told_ = 0, postcards_ = 0;  // (nor a postcard)
    days_ = daily_done_ = daily_told_ = 0, dailies_ = 0, daily_wait_ = 8;
    daily_pick_ = -1, daily_pick_key_ = 0;
    if (!demo) {  // a driver's run: the new driver's tips and the one-time words afresh (the last driver's are not theirs)
        hint_ = map_hints_ = 0;
        locker_hint_ = pennant_hint_ = salvage_hint_ = false;
        bind_tip_ = heat_tip_ = false;
        rattle_tip_ = hit_tip_ = spin_tips_ = coach_tips_ = 0;
        break_told_ = 0;
        memset(hints_, 0, sizeof(hints_));
        call_wait_ = 360;  // (the first radio call a few minutes in, as for the first driver of the day)
    }
    const bool keep = keep_land && world_.built();
    new_expedition(keep ? world_.seed() : FIRST_LAND, keep ? world_.rough() : 0, keep && world_.mixed());
    if (demo) {  // the title screen: a kitted truck exploring at a gentle pace
        tiers_[P_TYRES] = tiers_[P_SUSPENSION] = 1;
        livery_ = 0;
        tod_ = 0.36f;
        apply_parts();
    }
}

bool Ridgeback::load(const uint8_t *d, int size)
{
    ++scene_seq_;
    last_top_ = -1;  // (a load: no summit just topped, no crest under way)
    crest_wait_ = crest_t_ = crest_ = 0;
    refused_ = !demo_ && d && size > 0;  // (till it is taken: a save not taken is never written over)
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
    // (a damaged save's numbers: a full tank, mended, the morning, nothing driven)
    const float fuel = r.num(1e4f, 1e4f), cond = r.num(2, 1), tod = r.num(1e6f, 0.3f), dist = r.num(1e9f, 0);
    const uint32_t jobs = r.get<uint32_t>();
    Job j;
    j.kind = r.get<uint8_t>(), j.from = r.get<uint8_t>(), j.to = r.get<uint8_t>(), j.crates = r.get<uint8_t>();
    j.fragile = r.get<uint8_t>() != 0;
    j.pay = r.get<int32_t>(), j.rep = r.get<int32_t>();
    j.par = r.num(1e7f, -1), j.time = r.num(1e7f, -1), j.value = r.num(2, -1);  // (-1: damaged, the job not kept)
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
        spot_x = r.num(2 * HALF_W, 2 * HALF_W), spot_z = r.num(2 * WORLD_Z, -1), spot_yaw = r.num(2 * TAU, 0);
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
            pin_.x = r.num(2 * HALF_W, 2 * HALF_W), pin_.z = r.num(2 * WORLD_Z, -1);
        }
        gen = version >= 8 ? r.get<uint16_t>() : 0;
    }
    const uint8_t lands = version >= 9 ? r.get<uint8_t>() : 0;  // (before 9: as the first, the way it was built)
    const uint64_t salvaged = version >= 10 ? r.get<uint64_t>() : 0;
    const float storm_in = version >= 11 ? r.num(1e7f, -1) : -1;  // (seconds to the next storm; before 11 as a new game's)
    uint8_t paint[NTRUCKS];
    memcpy(paint, FACTORY_PAINT, NTRUCKS);
    uint32_t feats = 0;
    float night_m = 0;
    uint16_t hooks = 0, flips = 0, tows = 0;
    if (version >= 12) {
        r.bytes(paint, NTRUCKS);
        feats = r.get<uint32_t>(), night_m = r.num(1e9f, 0);
        hooks = r.get<uint16_t>(), flips = r.get<uint16_t>(), tows = r.get<uint16_t>();
    }
    uint32_t custom[NTRUCKS] = {};
    for (int t = 0; version >= 14 && t < NTRUCKS; ++t) {
        custom[t] = r.get<uint32_t>();
    }
    uint32_t days = 0, daily_done = 0;
    uint16_t dailies = 0;
    if (version >= 15) {
        days = r.get<uint32_t>(), daily_done = r.get<uint32_t>(), dailies = r.get<uint16_t>();
    }
    // the records after them (save_records), up to the title's notes: [notes][their length][progress][PROGRESS_TAG]
    struct Record {
        SaveTag tag;
        const uint8_t *d;
        int len;
    } records[32];
    int n_records = 0;
    uint16_t end_tag = 0;
    if (size >= 5) {
        memcpy(&end_tag, d + size - 2, 2);
    }
    const int notes_at = end_tag == PROGRESS_TAG ? size - 5 - d[size - 5] : 0;
    while (version >= 15 && r.ok && r.n + 3 <= notes_at && n_records < 32) {
        const SaveTag tag = SaveTag(r.get<uint8_t>());
        const int len = r.get<uint16_t>();
        if (tag == TAG_END || r.n + len > notes_at) {
            break;  // (the last, or one cut short: the rest left)
        }
        records[n_records++] = {tag, r.skip(len), len};
    }
    if (gen != WORLD_GEN) {  // (laid out by other rules: from its camp, no pin)
        have_spot = false, pin_on_ = false;
    }
    // (where it was left, and the pin: on the land, else none, as a damaged save's numbers would put them off it)
    have_spot = have_spot && fabsf(spot_x) <= HALF_W && spot_z >= 0 && spot_z <= WORLD_Z;
    if (fabsf(pin_.x) > HALF_W || pin_.z < 0 || pin_.z > WORLD_Z) {
        pin_on_ = false, pin_ = V3{0, 0, 0};
    }
    if (!r.ok) {
        return false;
    }
    ch_found_ = uint16_t(ch_found & 0xFFFF), ch_done_ = uint16_t(ch_done & 0xFFFF), crates_ = uint16_t(crates), anchors_ = std::min<int>(anchors, 9), meteors_got_ = meteors_got;
    vehicles_ = uint8_t((vehicles | 1) & ((1 << NTRUCKS) - 1));
    vehicle_ = vehicle < NTRUCKS && (vehicles_ >> vehicle & 1) ? vehicle : 0;
    lands_ = lands;
    if (storm_in > 0) {
        const Temper *t = land_temper(seed, lands);
        storm_wait_ = clampf(storm_in, 60, 3 * DAY / (t ? t->storms : 1.f));
    }
    salvaged_ = salvaged, tow_ = -1, tow_free_ = false;  // (a tow under way when it was kept: the wreck back where it lay)
    feats_ = feats, night_m_ = std::max(0.f, night_m), hooks_ = hooks, flips_ = flips, tows_ = tows, feat_wait_ = 3;
    days_ = days, daily_done_ = daily_done, dailies_ = dailies, daily_told_ = 0, daily_wait_ = 8;
    daily_pick_ = -1, daily_pick_key_ = 0;
    welcome_ = false;
    // how the land was made, read before it is made again: a save without it, as made then. But the family's lands
    // are made only with their places mixed, so one of theirs without it went through an older build (which keeps no
    // record it doesn't know): made as it was, its trails and their times on the board with it
    bool mixed = lands >= 1 && lands < 200 && seed == family_land(lands);
    for (int i = 0; i < n_records; ++i) {
        if (records[i].tag == TAG_LAND && records[i].len >= 1) {
            mixed = (records[i].d[0] & 1) != 0;
        }
    }
    if (world_.build(seed, land_rough(), mixed)) {  // (another land than the one there)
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
    jobs_done_ = int(jobs), distance_ = std::max(0.f, dist);
    const bool timed = j.par >= 0 && j.time >= 0 && j.value >= 0;
    job_ = (j.kind == J_DELIVER || j.kind == J_SCOUT || j.kind == J_RECOVER) && j.to < world_.site_count() && timed ? j : Job{};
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
    // (an older build's later land: none past this one's, those kept for it as they came)
    const uint16_t ours = uint16_t((1u << world_.landform_count()) - 1);
    summits_ = uint16_t(summits & ours), summits_past_ = uint16_t(summits & ~ours);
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
    // (in the river, its water over the ground: water() answers for 26 m either side of its line, its dry banks too,
    // and a truck left on a bank came back at its camp, or on its roof was towed with a jack aboard)
    const bool wet = world_.water(spot_x, spot_z, &level) && level > world_.ground(spot_x, spot_z);
    const bool spot_ok = have_spot && region_at(spot_z) < world_.open_regions && fabsf(spot_x) < HALF_W - 40 && !wet;
    const bool jack = rolled && !drowned && spot_ok && jacks_ > 0;  // (on its roof with a jack left: righted there, as a tap would)
    const bool towed_in = (rolled || drowned) && have_spot && !jack;
    if (towed_in) {  // left on its roof or in deep water: the tow it would have needed, then the camp (a tow, as in play)
        const TowQuote q = tow_quote({spot_x, 0, spot_z}, rolled, 0);
        const int marks0 = marks_, owed0 = owed_;
        char part[64];
        settle(q.cost, true, part, sizeof(part));  // (Marks, the slate, then a part: the tow firm is paid somehow)
        towed(q, marks0 - marks_, owed_ - owed0, part, rolled ? "Left on its roof" : "Left in deep water");
    } else if (spot_ok) {
        // where it was left, on its wheels (on its roof: righted with a jack near there)
        truck_.place({spot_x, world_.ground(spot_x, spot_z) + 1.2f, spot_z}, spot_yaw);
        if (jack) {
            right_with_jack();
        } else {
            // (square on what its four wheels stood on, rocks and river ice too, at the height it stands on its springs
            // and 15 cm over anything under a tyre, braked and held on its spot as its springs take it: set down level
            // on a steep slope, or on the slope at its middle over a hollow, a crest, a rock or a frozen river, a wheel
            // started in the ground and it was thrown over)
            const VehicleSpec &s = truck_.spec;
            const float rest = clampf(s.free_len - s.mass * 9.81f / 4 / s.spring, s.ext_min, s.ext_max);
            const float up = s.radius + rest - (s.mounts[0].y - s.com.y), cy = cosf(spot_yaw), sy = sinf(spot_yaw);
            const float across = fabsf(s.mounts[0].x), fore = s.mounts[0].z - s.com.z, aft = s.mounts[2].z - s.com.z;
            V3 n = world_.terrain(spot_x, spot_z).n;
            float py = 0;
            for (int pass = 0; pass < 2; ++pass) {  // (the second from where the wheels touch as the first leans it)
                const float fx = spot_x - n.x * up, fz = spot_z - n.z * up;
                float h[4][3];  // (under each wheel, and 35 cm before and behind it)
                for (int k = 0; k < 4; ++k) {
                    for (int j = 0; j < 3; ++j) {
                        const float a = (k & 1) ? across : -across, l = (k < 2 ? fore : aft) + 0.35f * float(j - 1);
                        h[k][j] = world_.touch(fx + a * cy + l * sy, fz - a * sy + l * cy).h;
                    }
                }
                const float along = ((h[0][1] + h[1][1]) - (h[2][1] + h[3][1])) / (2 * (fore - aft)), side = ((h[1][1] + h[3][1]) - (h[0][1] + h[2][1])) / (4 * across);
                const float gx = along * sy + side * cy, gz = along * cy - side * sy;
                const float mx = fx + (fore + aft) / 2 * sy, mz = fz + (fore + aft) / 2 * cy;
                const float mid = (h[0][1] + h[1][1] + h[2][1] + h[3][1]) / 4;
                float bump = 0;  // (the most anything under a tyre stands over the lean)
                for (int k = 0; k < 4; ++k) {
                    for (int j = 0; j < 3; ++j) {
                        const float a = (k & 1) ? across : -across, l = (k < 2 ? fore : aft) + 0.35f * float(j - 1);
                        const float qx = fx + a * cy + l * sy, qz = fz - a * sy + l * cy;
                        bump = std::max(bump, h[k][j] - (mid + gx * (qx - mx) + gz * (qz - mz)));
                    }
                }
                n = norm(V3{-gx, 1, -gz});
                py = mid + gx * (spot_x - mx) + gz * (spot_z - mz) + (up + 0.15f + bump) / n.y;
            }
            truck_.by = n, truck_.bz = norm(V3{sy, -(n.x * sy + n.z * cy) / n.y, cy}), truck_.bx = cross(truck_.by, truck_.bz);
            truck_.p.y = py;
            for (VehicleWheel &wh : truck_.wheel) {
                wh.ext = wh.ext_prev = rest;
            }
            truck_.ctl = VehicleControls{};
            truck_.ctl.brake = 1;
            for (int k = 0; k < 90; ++k) {
                truck_.step(STEP, world_);
                if (k < 45) {  // (held for the first 45 steps, 0.375 s of the 0.75 s it settles, then let go to rest on its brake)
                    truck_.p.x = spot_x, truck_.p.z = spot_z, truck_.v.x = truck_.v.z = 0;
                }
            }
        }
        truck_.v = truck_.w = {0, 0, 0};
        for (VehicleWheel &wh : truck_.wheel) {  // (left in a bog: still dug in)
            wh.sink = wh.contact && !jack ? 0.8f * world_.sink_at(wh.cp.x, wh.cp.z, wh.surface) : 0.f;
        }
        eye_set_ = false;
        region_ = last_region_ = region_at(truck_.p.z);
        chase(1, Input{});
        if (jack) {
            toast("Back where you left off in %s: righted with a jack (%d left)", region_name(region_), jacks_);
        } else {
            toast("Back where you left off in %s", region_name(region_));
        }
    } else {
        toast("Back at %s", site_name(world_.site(camp_).name));
    }
    if (version < 12) {
        feats_ = feats_met();  // (a save from before achievements: what it had already done, earned quietly)
    }
    reset_records();
    for (int i = 0; i < n_records; ++i) {
        load_record(records[i].tag, records[i].d, records[i].len);
    }
    other_build_ = gen != WORLD_GEN || save_build_ != SAVE_BUILD;  // (its land's rules or its records another build's)
    if (towed_in) {
        tow_at_ = distance_;  // (Self-reliant from the tow just made: the record was kept before it)
    }
    if (trail_names_n_ >= 0) {  // the trail bits, and the records' own by trail, each on its trail here
        trails_by_name(trail_names_, trail_names_n_);
    } else {  // (a save from before the trails' names were kept)
        trails_unnamed(gen);
    }
    score_ = marks_;
    engine_on_ = fuel_ > 0 && condition_ > 0, stall_t_ = 0;  // (left empty or wrecked: it stays quiet till it can start)
    refresh_hud_line();
    refused_ = false;
    return true;
}

// How much of the land is done, per mille: its places, trails, passes, summits, crates and animals, the trucks and
// the achievements (those last kept across lands).
// The camera's colour for the paint shop's scan (or -1: put away): the truck painted it, its own from now.
void Ridgeback::scanned(int32_t rgb)
{
    ++scene_seq_;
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

int Ridgeback::progress() const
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
    const float p = part(places, all, 375) + part(popcount(ch_done_), world_.challenge_count(), 250) + part(world_.open_regions - 1, NREGIONS - 1, 125) +
                    part(popcount(summits_), world_.landform_count(), 125) + part(popcount(crates_), World::CRATES, 62.5f) + part(popcount(photos_), NSPECIES, 62.5f);
    return std::clamp(int(p), 0, 1000);
}

// The title's message board: the achievement nearest to earned, the next truck or pass, where the expedition
// was left (a line each, empty when there is nothing to say).
void Ridgeback::board(char out[NOTES][NOTE_LEN], char *next, int next_cap) const
{
    for (int i = 0; i < NOTES; ++i) {
        out[i][0] = 0;
    }
    if (next && next_cap > 0) {
        next[0] = 0;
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
        {F_SELF, int((distance_ - tow_at_) / 1000), 30, tows_ ? "km since the last tow" : "km with no tow"},
        {F_RICH, lifetime_, 20000, "Marks earned"},
        {F_FLEET, popcount(vehicles_), NTRUCKS, "trucks"},
        {F_ALBUM, popcount(album_photos_), NSPECIES, "animals photographed"},
        {F_TRAILS, popcount(ch_done_), world_.challenge_count(), "trails"},
        {F_MAPPER, explored * 100 / (EXX * EXZ), 25, "% of the map"},
        {F_DAILY, dailies_, 5, "trails of the day"},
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
            if (next && next_cap > 0) {
                snprintf(next, size_t(next_cap), "Next: %s, %s of %s %s", FEATS[c.feat].name, Num(c.have).s, Num(c.need).s, c.what);
            }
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
        snprintf(out[2], NOTE_LEN, "Left in %s with %s Mark%s%s", region_name(region_at(truck_.p.z)), Num(marks_).s, plural(marks_),
                 job_.kind != J_NONE ? ", a job under way" : "");
    }
}

// The nearest goal, for the pause card: the achievement nearest done ("Next: Summiteer, 3 of 5 summits"), else the
// next truck or pass, as the title's notes have them.
void Ridgeback::goal(char *out, int cap) const
{
    char notes[NOTES][NOTE_LEN];
    board(notes, out, cap);
    if (cap > 0 && !out[0]) {
        snprintf(out, size_t(cap), "%s", notes[1]);
    }
}

int Ridgeback::save(uint8_t *out, int cap) const
{
    if (demo_ || refused_) {  // (in place of a save it couldn't take: nothing, so that one is never written over)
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
    w.put(uint16_t(summits_ | summits_past_));
    for (int t = 0; t < NTRUCKS; ++t) {
        w.bytes(t == vehicle_ ? tiers_ : stash_[t], NPARTS);
    }
    w.put(uint8_t(species_ & 0x7F));  // (the first seven kinds, all an older build knows: the rest in TAG_ALBUM)
    w.put(uint8_t(boards_));
    w.put(uint8_t(kits_));
    w.put(uint8_t(photos_ & 0x7F));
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
    w.put(days_);
    w.put(daily_done_);
    w.put(uint16_t(std::min(dailies_, 65535)));
    save_records(w);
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

// The save's records (SaveTag says how they sit in it): each kind of state kept since SAVE_VERSION 15 writes its own.
void Ridgeback::save_records(Writer &w) const
{
    // the land and its trails
    put_record(w, TAG_TRAILS, [this](Writer & o) {
        o.put(uint8_t(world_.challenge_count()));
        for (int t = 0; t < world_.challenge_count(); ++t) {
            o.put(world_.challenge(t).name);
        }
    });
    put_record(w, TAG_LAND, [this](Writer & o) {
        o.put(uint8_t(world_.mixed() ? 1 : 0));
    });
    // driving
    // jobs, tows and rewards
    put_record(w, TAG_SINCE_TOW, [&](Writer & rec) {
        rec.put(distance_ - tow_at_);
    });
    put_record(w, TAG_TRAIL_PAY, [&](Writer & rec) {
        rec.put(beaten_);
        rec.put(clean_paid_);
        rec.put(best_day_);
    });
    put_record(w, TAG_PENNANT, [&](Writer & rec) {
        rec.put(pennant_);
        rec.put(pennants_);
    });
    // the save itself
    // a driver's first steps, the family's lands
    put_record(w, TAG_DAILY, [&](Writer & o) {  // the trail of the day told: the same one till the day turns, off or on
        o.put(int8_t(daily_pick_));
        o.put(daily_pick_key_);
    });
    // drawing
    // how it looks
    // the world's places and weather
    put_record(w, TAG_FALLEN, [&](Writer & o) {  // a gale's fallen trunk (none: only its 0)
        o.put(uint8_t(fallen_.on ? 1 : 0));
        if (fallen_.on) {
            o.put(fallen_.root.x), o.put(fallen_.root.z), o.put(fallen_.top.x), o.put(fallen_.top.z);
            o.put(fallen_.day);
            o.put(uint8_t(fallen_.swung * 255 + 0.5f)), o.put(fallen_.kind);
        }
    });
    // sound
    // the app's settings
    put_record(w, TAG_BUILD, [](Writer & o) {  // (the build that wrote it)
        o.put(SAVE_BUILD);
    });
    // albums and the expedition's end
    put_record(w, TAG_ALBUM, [&](Writer & rec) {
        rec.put(uint16_t(album_seen_ | album_later_[0]));
        rec.put(uint16_t(album_photos_ | album_later_[1]));
        rec.put(uint16_t(species_ | album_later_[2]));
        rec.put(uint16_t(photos_ | album_later_[3]));
    });
    put_record(w, TAG_LAND_END, [&](Writer & rec) {
        rec.put(end_land_);
        rec.put(end_days0_);
        rec.put(end_m0_);
        rec.put(uint16_t(std::clamp(end_tows0_, 0, 65535)));
        rec.put(end_state_);
    });
    put_record(w, TAG_PASSPORT, [&](Writer & rec) {
        rec.put(uint16_t(std::min(stamped_, 65535)));
        rec.put(uint16_t(std::min(golds_, 65535)));
        rec.put(uint8_t(stamps_n_));
        for (int i = 0; i < stamps_n_; ++i) {
            const Stamp &s = stamps_[i];
            rec.put(s.seed);
            rec.put(s.days);
            rec.put(s.km10);
            rec.put(s.lands);
            rec.put(s.tows);
            rec.put(s.trails);
            rec.put(s.gold);
        }
    });
    put_record(w, TAG_POSTCARDS, [&](Writer & rec) {
        rec.put(cards_);
        rec.put(uint16_t(std::min(postcards_, 65535)));
    });
    w.put(uint8_t(TAG_END));
}

void Ridgeback::load_record(SaveTag tag, const uint8_t *d, int len)
{
    Reader r{d, len};  // (a record shorter than this build writes: what it lacks keeps reset_records()'s)
    switch (tag) {
    // the land and its trails
    case TAG_TRAILS: {  // (the bits moved by them once every record is read: load())
        const int n = std::min<int>(r.get<uint8_t>(), MAX_CHALLENGES);
        r.bytes(trail_names_, n);
        trail_names_n_ = r.ok ? n : -1;
        break;
    }
    case TAG_LAND:  // (read before the land is made: load())
        break;
    // driving
    // jobs, tows and rewards
    case TAG_SINCE_TOW: {
        const float since = r.num(1e9f, 0);
        tow_at_ = r.ok ? distance_ - clampf(since, 0, distance_) : tow_at_;
        break;
    }
    case TAG_TRAIL_PAY: {
        const uint16_t beaten = r.get<uint16_t>(), clean = r.get<uint16_t>();
        const uint32_t day = r.get<uint32_t>();
        if (r.ok) {
            beaten_ = beaten, clean_paid_ = clean, best_day_ = day;
        }
        break;
    }
    case TAG_PENNANT: {
        const uint8_t flown = r.get<uint8_t>(), bought = r.get<uint8_t>();
        if (r.ok) {
            pennants_ = uint8_t((bought | 1) & ((1 << NPENNANTS) - 1)), pennant_ = flown < NPENNANTS && (pennants_ >> flown & 1) ? flown : 0;
        }
        break;
    }
    // the save itself
    // a driver's first steps, the family's lands
    case TAG_DAILY: {
        const int8_t pick = r.get<int8_t>();
        const uint32_t key = r.get<uint32_t>();
        if (r.ok) {
            daily_pick_ = pick, daily_pick_key_ = key;
        }
        break;
    }
    // drawing
    // how it looks
    // the world's places and weather
    case TAG_FALLEN: {  // (where it lay: on the ground as this land has it)
        const bool on = r.get<uint8_t>() != 0;
        const float rx = r.num(HALF_W, 1e9f), rz = r.num(WORLD_Z, 1e9f), tx = r.num(HALF_W, 1e9f), tz = r.num(WORLD_Z, 1e9f);
        const uint32_t day = r.get<uint32_t>();
        const uint8_t swung = r.get<uint8_t>(), kind = r.get<uint8_t>();
        const float span = sqrtf(sq(tx - rx) + sq(tz - rz));
        if (on && r.ok && span > 6 && span < 14) {
            fallen_.root = {rx, world_.ground(rx, rz), rz}, fallen_.top = {tx, world_.ground(tx, tz), tz};
            fallen_.day = day, fallen_.swung = float(swung) / 255, fallen_.kind = uint8_t(kind & 1), fallen_.on = true;
        }
        break;
    }
    // sound
    // the app's settings
    case TAG_BUILD: {
        const uint16_t build = r.get<uint16_t>();
        save_build_ = r.ok ? build : save_build_;
        break;
    }
    // albums and the expedition's end
    case TAG_ALBUM: {
        const uint16_t seen = r.get<uint16_t>(), shot = r.get<uint16_t>(), here = r.get<uint16_t>(), here_shot = r.get<uint16_t>();
        const int all = (1 << NSPECIES) - 1;  // (a later build's kinds: not this one's, kept for it)
        if (r.ok) {
            album_seen_ = uint16_t((album_seen_ | seen) & all), album_photos_ = uint16_t((album_photos_ | shot) & all);
            species_ = uint16_t((species_ | here) & all), photos_ = uint16_t((photos_ | here_shot) & all);
            album_later_[0] = uint16_t(seen & ~all), album_later_[1] = uint16_t(shot & ~all);
            album_later_[2] = uint16_t(here & ~all), album_later_[3] = uint16_t(here_shot & ~all);
        }
        break;
    }
    case TAG_LAND_END: {
        const uint32_t land = r.get<uint32_t>(), days = r.get<uint32_t>();
        const float m = r.num(1e9f, 0);
        const uint16_t tows = r.get<uint16_t>();
        const uint8_t state = r.get<uint8_t>();
        if (r.ok && land == world_.seed()) {  // (another land's: this one's counted from nought, as with none)
            end_days0_ = std::min(days, days_), end_m0_ = clampf(m, 0, distance_), end_tows0_ = std::min<int>(tows, tows_);
            end_state_ = uint8_t(state & (END_STAMPED | END_SHOWN | END_GOLD));
        }
        break;
    }
    case TAG_PASSPORT: {
        const int all = r.get<uint16_t>(), golds = r.get<uint16_t>(), n = std::min<int>(r.get<uint8_t>(), STAMPS);
        Stamp got[STAMPS];
        for (int i = 0; i < n; ++i) {
            got[i].seed = r.get<uint32_t>(), got[i].days = r.get<uint16_t>(), got[i].km10 = r.get<uint16_t>();
            got[i].lands = r.get<uint8_t>(), got[i].tows = r.get<uint8_t>(), got[i].trails = r.get<uint8_t>(), got[i].gold = r.get<uint8_t>() & 1;
        }
        if (r.ok) {
            stamps_n_ = n, stamped_ = std::max(all, n), golds_ = std::min(golds, stamped_);
            std::copy(got, got + n, stamps_);
        }
        break;
    }
    case TAG_POSTCARDS: {
        uint64_t places = 0;  // (only places found here)
        for (int i = 0; i < world_.site_count(); ++i) {
            places |= world_.site(i).kind != CAMP ? uint64_t(1) << i : 0;
        }
        const uint64_t cards = r.get<uint64_t>();
        const uint16_t all = r.get<uint16_t>();
        if (r.ok) {
            cards_ = cards & places & found_, postcards_ = std::max<int>(all, popcount(uint32_t(cards_)) + popcount(uint32_t(cards_ >> 32)));
        }
        break;
    }
    default:  // (a later build's: not this one's to read)
        break;
    }
}

void Ridgeback::reset_records()
{
    // the land and its trails
    trail_names_n_ = -1;
    // driving
    // jobs, tows and rewards
    tow_at_ = tows_ ? distance_ : 0;  // (never towed: all of it counts; towed: from here, when is not known)
    // (no leader beaten yet; a clean finish ever made: its trail not known, so none done pays it again)
    beaten_ = 0, clean_paid_ = feats_ >> F_CLEAN & 1 ? ch_done_ : 0, best_day_ = 0;
    pennant_ = 0, pennants_ = 1;
    // the save itself
    // a driver's first steps, the family's lands
    daily_pick_ = -1, daily_pick_key_ = 0;
    // drawing
    // how it looks
    // the world's places and weather
    fallen_ = Fallen{};
    // sound
    // the app's settings
    save_build_ = 0;  // (none: a build from before it)
    // albums and the expedition's end
    album_seen_ = species_, album_photos_ = photos_;  // (none kept: the land's own)
    memset(album_later_, 0, sizeof(album_later_));
    // (none: the land counted from the expedition's start, its ending to come; no stamp kept)
    end_land_ = world_.seed(), end_days0_ = 0, end_m0_ = 0, end_tows0_ = 0, end_state_ = 0;
    stamps_n_ = stamped_ = golds_ = 0;
    cards_ = card_told_ = 0, postcards_ = 0;
}

void Ridgeback::step(float dt, const Input &input_in)
{
    ++steps_;
    const uint32_t card = menu_.seq;  // (the card's words as the step begins)
    camera_ = input_in.camera;  // (whatever else the input is set aside for: a reveal, a swallowed tap)
    show_speed_ = input_in.show_speed;
    const float kmh = fabsf(truck_.speed()) * 3.6f;  // (the speed shown moves on past 0.75 km/h: no flicker between two)
    kmh_ = fabsf(kmh - float(kmh_)) > 0.75f ? int(std::min(kmh, 999.f) + 0.5f) : kmh_;
    level_ = demo_ || bot_ ? 1 : uint8_t(std::min<int>(input_in.level, 2));
    day_in_ = input_in.day;
    // a step of no time (none, less or NaN, as a host's tool may give): its input taken, the world waits. Told by its
    // bits, as a save's numbers are: fast-math takes every float to be finite, so a compare can't be trusted with a NaN
    uint32_t dt_bits;
    memcpy(&dt_bits, &dt, sizeof(dt_bits));
    const bool no_time = dt_bits - 1u >= 0x7F800000u;  // (time: past nought, up to infinity; nought less 1 wraps round past all)
    if (!menu_.open && !map_open_ && !no_time) {  // the frames' pace (for the vistas; not a card's, whose frames may be kept, not drawn)
        dt_avg_ += (std::min(dt, 0.2f) - dt_avg_) * 0.05f;
    }
    dt = no_time ? 0.f : std::min(dt, 0.1f);
    toasts(dt);
    stall_t_ = std::max(0.f, stall_t_ - dt);  // (a stall dies away under a card or the map too)
    thud_ = 0, heard_level_ = 0;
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
    if (welcome_ && !demo_ && !bot_ && !menu_.open) {  // a new driver's first steps: the camp's card, and where to start
        welcome_ = false;
        open_menu(M_CAMP);
        snprintf(menu_.body, sizeof(menu_.body), "Start here: take a job. It pays, and the compass leads there.\n%s  ·  %d Mark%s  ·  Fuel %d of %d L",
                 region_name(world_.site(camp_).region), marks_, plural(marks_), int(fuel_), int(tank()));
    }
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
            postcard();                          // (a place at its moment in it: its postcard taken too)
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
        const float was[3] = {map_zoom_, map_cx_, map_cz_};
        map_move(dt, input);
        scene_seq_ += was[0] != map_zoom_ || was[1] != map_cx_ || was[2] != map_cz_;
    }
    // (a finger or a button, or a card's new words: the picture may change; the world moving changes it)
    scene_seq_ += input_in.action || input_in.tap_x >= 0 || input_in.button >= 0 || input_in.choice != -1 || input_in.look || menu_.seq != card;
    if (menu_.open || map_open_ || no_time) {  // the world waits while a card or the map is up
        refresh_hud_line();
        return;
    }
    ++scene_seq_;
    time_ += dt;
    // the clock: a minute an hour, nights as long as days
    tod_ += dt / DAY;
    if (tod_ >= 1) {
        tod_ = fmodf(tod_, 1.f), ++days_;
    }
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
    air_.step(dt, cam_.pos, mote_ == MOTE_RAIN ? 9.f : mote_ == MOTE_SNOW ? 1.1f : 0.5f, wind * (mote_ == MOTE_RAIN ? 0.6f : 1.f), time_, motes_);
    prof_step_.mark(3);
    if (!demo_) {
        progress(dt);
        // out of fuel it coughs and stalls, wrecked it dies with a clank (in the step of the blow that did it, its knock's
        // place); it starts when it can again (fuel, a repair)
        const bool can_run = fuel_ > 0 && condition_ > 0;
        if (engine_on_ && !can_run) {
            stall_t_ = stall_len_ = condition_ <= 0 ? 0.5f : 1.f;
            events_ |= condition_ <= 0 ? uint32_t(EV_WRECK) : 0u;
        } else if (!engine_on_ && can_run) {
            events_ |= EV_CRANK;
        }
        engine_on_ = can_run;
    }
    way_step(dt);
    chase(dt, input);
    winch_aim_wait_ -= dt;
    if (winch_aim_wait_ <= 0) {  // where the winch would go now (shown while slow)
        winch_aim_wait_ = 0.12f;
        aim_ok_ = !demo_ && !truck_.winch_on && fabsf(truck_.speed()) < 2.5f && find_anchor(&aim_);
    }
    refresh_hud_line();
    prof_step_.mark(4);
}

void Ridgeback::render(uint16_t *fb)
{
    prof_.start();
    const int64_t render_t0 = clock_us ? clock_us() : 0;
    drawn_seq_ = scene_seq_;
    View v;
    set_light(&v);
    // (how deep an animal is drawn and still made out: inside the near land's reach, the haze not three-quarters thick)
    animal_reach_ = std::min(Scenery::DRAW - 2, v.light.fog0 + 0.75f * (v.light.fog1 - v.light.fog0));
    v.far = far_;
    // (its trees in outline come in as its reach grows past the least, which it does only while the frames have
    // time to spare, and go as it comes back; and first of all while frames run slow)
    v.far_trees = int(float(Scenery::FAR_TREES) * std::min(clampf((far_ - FAR_MIN) / 16, 0, 1), outline_k_));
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
    v.fallen_on = fallen_.on, v.fallen_root = fallen_.root, v.fallen_top = fallen_.top, v.fallen_kind = fallen_.kind;
    v.beacon_on = pin_on_ || (job_.kind != J_NONE && !(job_.kind == J_RECOVER && flat_dist(stranded_, truck_.p) < 30));
    v.beacon_at = pin_on_ ? pin_ : job_spot();
    v.stranded_on = job_.kind == J_RECOVER || stranded_leave_ > 0, v.stranded = stranded_, v.stranded_yaw = stranded_yaw_;
    v.trail = ch_, v.trail_next = ch_next_, v.trails_done = ch_done_;
    v.ghost_on = ghost_at(&v.ghost, &v.ghost_yaw);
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
        if (anchor_what_ > 0 && anchor_trunk_ > 0) {  // a tree: a yellow strap round its trunk, the side facing the camera
            const V3 a = truck_.anchor;
            const uint16_t strap = to565(mixc(C3{226, 172, 40}, c3(v.light.haze), v.light.fog(length(a - cam_.pos))));
            const float r = anchor_trunk_ + 0.025f;
            for (int k = 0; k < 12; ++k) {
                const float a0 = float(k) * TAU / 12, a1 = float(k + 1) * TAU / 12, am = (a0 + a1) / 2;
                const V3 n{cosf(am), 0, sinf(am)};
                if (dot(n, cam_.pos - a) <= 0) {
                    continue;
                }
                for (float dy = -0.04f; dy <= 0.041f; dy += 0.02f) {
                    cam_.edge_world(fb, a + V3{r * cosf(a0), dy, r * sinf(a0)}, a + V3{r * cosf(a1), dy, r * sinf(a1)}, strap);
                }
            }
        }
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
    prof_.mark(0);
    if (map_open_) {
        draw_map(fb);
    } else if (bare < 0.5f && !demo_ && reveal_t_ <= 0) {  // (the title's demo: no minimap under the title's toggles; a part's reveal: the truck alone)
        draw_minimap(fb);
        draw_compass(fb);
        draw_spot(fb);
        draw_tilt(fb);
        if (show_speed_) {
            draw_speed(fb);
        }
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
            far_in_view_ = view, far_cap_ = FAR_VIEW, far_cap_at_ = cam_.pos, outline_off_ = false, outline_wait_ = 0;
        }
        const float line = view ? FAR_SLOW_MS + 7 : FAR_SLOW_MS + 2;  // (the drawing's time past which it is slow)
        const bool slow = render_avg_ > line || (!view && dt_avg_ > 1.f / 27.f);
        const bool quick = view ? render_avg_ < FAR_SLOW_MS + 4 : render_avg_ < FAR_SLOW_MS - 3 && dt_avg_ < 1.f / 29.f;
        // (the far land's trees in outline go before its reach does, and stay off here: no coming and going; the
        // reach waits while they go and a second after, for the frames' average to show what that did. Unless a view's
        // frames run far over the line, by more than the outlines could give back: they are worth 1-1.5 ms of a
        // board's 33 ms frame, so 3 ms past it a view's reach steps back at once, as they go. Not the driving reach:
        // a place set down in draws its first frames slowly, which the wait rides out)
        const bool far_over = view && render_avg_ > line + 3;
        outline_off_ = outline_off_ || slow;
        outline_k_ = outline_off_ ? std::max(0.f, outline_k_ - 0.1f) : quick ? std::min(1.f, outline_k_ + 0.02f) : outline_k_;
        outline_wait_ = outline_off_ && outline_k_ > 0 ? 30 : std::max(0, outline_wait_ - 1);
        if (!view && far_ > far_drive_) {
            far_ = std::max(far_drive_, far_ - 4.f);  // (the view over: back to the driving reach as the camera swings back)
        } else {
            if (!view) {
                far_drive_ = std::min(far_drive_, far_);  // (a view that settled nearer: on from there, no jump out)
            }
            // (back 12 m at most at a time, then a second for the frames' average to catch up: it lags, and
            // would otherwise take far more back than the slowness asked for)
            float &reach = view ? far_ : far_drive_;
            if (slow && (outline_wait_ == 0 || far_over) && reach > FAR_MIN && far_back_ > 0) {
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

bool Ridgeback::still() const
{
    return (menu_.open || map_open_) && drawn_seq_ == scene_seq_;
}

void Ridgeback::hud(Hud *out) const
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
    // (the map up: idling; stalling: under its idle to nothing, coughing; the fuel all but gone, it stumbles)
    out->engine = demo_ || (!engine_on_ && stall_t_ <= 0) ? -1.f : !engine_on_ ? std::min(revs_, 0.14f) * stall_t_ / stall_len_
                  : map_open_ ? std::min(revs_, 0.12f) : revs_;
    out->engine_miss = out->engine < 0 ? 0.f : !engine_on_ ? 0.7f : fuel_ < 0.5f ? 0.65f - fuel_ : 0.f;  // (under half a litre: 15% to 65%)
    out->engine_load = map_open_ ? 0.f : fabsf(truck_.ctl.throttle) * (shift_t_ > 0 ? 0.3f : 1.f);  // (a gear change eases it off)
    // (as ENGINES reads: the Ridgeback and the Burro a four, from the 4.0 a V6; the Bison a V8, the Jackal a turbo
    // four, the Ox a diesel six; the garage's engine tier on top, << 3)
    static const uint8_t VOICE[NTRUCKS] = {1, 1, 2, 3, 4};
    const int voice = vehicle_ <= 1 && tiers_[P_ENGINE] >= 2 ? 5 : VOICE[std::clamp(vehicle_, 0, NTRUCKS - 1)];
    out->engine_kind = uint8_t(voice | (tiers_[P_ENGINE] & 3) << 3);
    const float lean = std::max(fabsf(atan2f(truck_.bx.y, truck_.by.y)), fabsf(atan2f(truck_.bz.y, truck_.by.y))) * (180 / PI);
    // (or the weight shifting off one side's wheels, before they lift)
    out->tip = demo_ || map_open_ ? 0.f : truck_.by.y < 0.25f ? 1.f : clampf(std::max((lean - 24) / 14, (side_load_ - TIP_LOAD) / 0.2f), 0, 1);
    out->reversing = !demo_ && truck_.ctl.throttle < -0.05f;
    out->speed = demo_ ? 0.f : fabsf(truck_.speed());
    out->jolt = demo_ || map_open_ ? 0.f : jolt_;
    out->thud = thud_;
    out->call = heard_, out->call_level = heard_level_;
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
        out->ambient_birds = (reg == PINE || reg == AUTUMN) && night < 0.3f && weather_.rain < 0.3f ? 0.7f
                             : reg == DESERT && night < 0.3f && weather_.dust < 0.5f ? 0.6f : 0.f;  // (the desert's insects)
        out->ambient_land = uint8_t(reg == DESERT ? 1 : reg == SNOW ? 2 : 0);
        out->ambient_crickets = night > 0.6f && reg != SNOW && weather_.rain < 0.3f ? 0.6f : 0.f;
        float falls = 0;  // a falls: heard from about 120 m, roaring within 14
        for (int s = 0; s < world_.site_count(); ++s) {
            const float d = std::max(1.f, flat_dist(world_.site(s).p, truck_.p));
            if (world_.site(s).kind == FALLS && d < 120) {
                falls = std::max(falls, std::min(1.f, 14 / d) * smoothstep(120, 70, d));
            }
        }
        out->ambient_falls = falls;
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
        out->pulse = ch_ >= 0 ? clampf(fabsf(truck_.speed()) / top_base_, 0.01f, 1) : 0.f;  // (a run under way: the pulse, by the truck's top speed)
    }
    out->cinematic = map_open_ || menu_.open ? 0.f : smoothstep(0.4f, 0.9f, vista_cam_);
    snprintf(out->title, sizeof(out->title), "%s", view_title_);
    snprintf(out->subtitle, sizeof(out->subtitle), "%s", view_sub_);
}

bool Ridgeback::debug(int op, int arg)
{
    ++scene_seq_;
    if (op == 2) {  // what the view waits on, as a message
        show_toast("");
        snprintf(toast_, sizeof(toast_), "v%.2f r%.1f s%.2f y%.2f h%.0f in %.2f %.2f %d off%d w%d st%.1f", double(vista_cam_), double(rest_t_), double(truck_.speed()),
                 double(truck_.by.y), double(high_), double(last_x_), double(last_y_), int(last_look_), int(view_off_), int(truck_.winch_on), double(stuck_t_));
        return true;
    }
    if (op == 9) {  // where the sun stands, as a message: "sun 90 7" (its bearing, clockwise from north, and height, in degrees)
        View v;
        set_light(&v);
        show_toast("");
        const int bearing = int(floorf(atan2f(v.light.sun.x, v.light.sun.z) * 180 / PI + 360.5f)) % 360;
        snprintf(toast_, sizeof(toast_), "sun %d %d", bearing, int(floorf(asinf(v.light.sun.y) * 180 / PI + 0.5f)));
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
    if (op == 7 && arg > M_NONE && arg <= M_POSTCARDS) {  // a card by its kind (MenuKind), to look at
        menu_ = Menu{}, map_open_ = false;
        open_menu(MenuKind(arg));
        return true;
    }
    if (op == 8) {  // a run on trail arg % 16 (in an open region), back at its flag arg / 16 as "Back to the last flag" has it
        const int t = arg % 16, k = arg / 16;
        if (t >= world_.challenge_count() || k < 1 || k + 1 >= world_.challenge(t).n || world_.challenge(t).region >= world_.open_regions) {
            return false;
        }
        menu_ = Menu{}, map_open_ = false;
        if (ch_ != t) {
            ch_ = t, ch_clean_ = true;
            run_begin();
        }
        ch_next_ = k + 1;
        back_to_flag();
        return true;
    }
    if (op == 10 && arg >= 0 && arg % 16 < world_.challenge_count()) {  // a run of trail arg % 16 just ended, in arg / 16 tenths (the trail board)
        ch_ = arg % 16, ch_time_ = float(arg / 16) / 10, run_n_ = run_shift_ = 0;
        run_end();
        ch_ = -1;
        return true;
    }
    if (op == 92) {  // the fuel, in tenths of a litre (3: its firings miss; 0: it coughs and stalls; more again: the starter)
        fuel_ = std::min(tank(), float(std::max(arg, 0)) / 10);
        return true;
    }
    if (op == 93) {  // the truck's condition, in percent (0: wrecked, a clank; more again: the starter)
        condition_ = float(std::clamp(arg, 0, 100)) / 100;
        return true;
    }
    if (op == 94) {  // the truck dropped from arg tenths of a metre where it stands: a landing to feel, as hard as its fall
        truck_.place({truck_.p.x, world_.ground(truck_.p.x, truck_.p.z) + 1.2f + float(std::max(arg, 0)) / 10, truck_.p.z}, atan2f(truck_.bz.x, truck_.bz.z));
        truck_.v = truck_.w = V3{0, 0, 0};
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
    if (op == 26) {  // the Marks in hand (a truck's price, to buy one)
        marks_ = std::max(arg, 0);
        return true;
    }
    // (the set-downs below stop short of a closed pass's bar, as set_down_spot's: never past it)
    const float bar = world_.open_regions < NREGIONS ? BAND * float(world_.open_regions) - 5 : 1e9f;
    if (op == 27) {  // an old wreck on the winch, arg m off: the truck set down at rest facing the nearest one not salvaged
        // (in a region open), on firm, dry ground, and the cable hooked on to it as a tap does
        int s = -1;
        for (int i = 0; i < world_.site_count(); ++i) {
            const bool wreck = world_.site(i).kind == WRECK && !(salvaged_ >> i & 1) && world_.site(i).region < world_.open_regions;
            s = wreck && (s < 0 || flat_dist(world_.site(i).p, truck_.p) < flat_dist(world_.site(s).p, truck_.p)) ? i : s;
        }
        for (int a = 0; s >= 0 && a < 8; ++a) {
            const V3 w = world_.site(s).p, p{w.x + sinf(float(a) * PI / 4) * float(arg), 0, w.z + cosf(float(a) * PI / 4) * float(arg)};
            float level;
            if (p.z > bar || world_.water(p.x, p.z, &level) || world_.terrain(p.x, p.z).n.y < 0.9f) {
                continue;
            }
            menu_ = Menu{}, map_open_ = false, truck_.winch_on = false;
            truck_.place({p.x, world_.ground(p.x, p.z) + 1.2f, p.z}, atan2f(w.x - p.x, w.z - p.z));
            for (int k = 0; k < 90; ++k) {
                truck_.ctl = VehicleControls{};
                truck_.ctl.brake = 1;
                truck_.step(STEP, world_);
            }
            truck_.v = truck_.w = V3{0, 0, 0};
            if (truck_.by.y < 0.9f) {
                continue;
            }
            drive_dir_ = 1, stuck_t_ = 0, eye_set_ = false;
            hook_to(w + V3{0, 0.6f, 0});
            tow_ = s, tow_free_ = false, tow_pull_ = 0, tow_p_ = tow_from_ = w, tow_yaw_ = site_yaw(s);
            return true;
        }
        return false;
    }
    // (20..25: the driving checks' shortcuts)
    if (op == 20) {  // the truck driven: arg % 8 which (TRUCKS), arg / 8 the tier of its engine, tyres, suspension and lockers
        const int t = std::clamp(arg % 8, 0, NTRUCKS - 1);
        vehicle_ = t, vehicles_ = uint8_t(vehicles_ | 1 << t);
        tiers_[P_ENGINE] = tiers_[P_TYRES] = tiers_[P_SUSPENSION] = tiers_[P_LOCKERS] = uint8_t(std::clamp(arg / 8, 0, 3));
        memcpy(stash_[t], tiers_, NPARTS);
        livery_ = paint_[t];
        apply_parts();
        return true;
    }
    if (op == 21) {  // set down at rest where the ground is a steady grade of arg percent 8 m either way, facing up it (arg < 0:
        // down it): the spot nearest the truck in the regions open, firm, clear of rocks, trees and water, and away from
        // the places (their cards)
        const float want = float(std::min(arg < 0 ? -arg : arg, 150)) / 100;
        auto fits = [&](float x, float z, V3 * up) {
            const float gx = (world_.ground(x + 2, z) - world_.ground(x - 2, z)) / 4, gz = (world_.ground(x, z + 2) - world_.ground(x, z - 2)) / 4;
            const float g = sqrtf(gx * gx + gz * gz), ux = g > 0.001f ? gx / g : 0, uz = g > 0.001f ? gz / g : 1, h0 = world_.ground(x, z);
            if (fabsf(g - want) > 0.025f || fabsf(x) > HALF_W - 40 || z < 40 || z > BAND * float(NREGIONS) - 40 || region_at(z) >= world_.open_regions) {
                return false;
            }
            for (int s = 0; s < world_.site_count(); ++s) {
                if (flat_dist(world_.site(s).p, V3{x, 0, z}) < 50) {
                    return false;
                }
            }
            for (float a = -8; a <= 8; a += 2) {
                for (float c = -2.5f; c <= 2.5f; c += 2.5f) {
                    const float px = x + ux * a - uz * c, pz = z + uz * a + ux * c, h = world_.ground(px, pz);
                    const Contact k = world_.touch(px, pz);
                    const Tree *tr = world_.tree(int(floorf(px / (CELL * 3))), int(floorf(pz / (CELL * 3))));
                    float level;
                    if (fabsf(h - (h0 + g * a)) > 0.3f || k.rock || fabsf(k.h - h) > 0.15f || world_.sink(k.surface) > 0.02f || world_.water(px, pz, &level) ||
                            (tr && tr->kind != 3 && sq(tr->base.x - px) + sq(tr->base.z - pz) < 9)) {
                        return false;
                    }
                }
            }
            *up = V3{ux, g, uz};
            return true;
        };
        V3 at{}, up{};
        bool found = false;
        for (int r = 0; r <= 250 && !found; ++r) {  // (out from the truck in rings 6 m apart)
            for (int i = -r; i <= r && !found; ++i) {
                for (int j = -r; j <= r && !found; j += i == -r || i == r ? 1 : 2 * r) {
                    found = fits(truck_.p.x + 6 * float(i), truck_.p.z + 6 * float(j), &up);
                    at = V3{truck_.p.x + 6 * float(i), 0, truck_.p.z + 6 * float(j)};
                }
            }
        }
        if (!found) {
            return false;
        }
        // square on the slope, its wheels just touching at the height it stands on its springs, settled on the brake
        const float yaw = arg >= 0 ? atan2f(up.x, up.z) : atan2f(-up.x, -up.z);
        const V3 n = norm(V3{-up.x * up.y, 1, -up.z * up.y}), f{sinf(yaw), 0, cosf(yaw)};
        menu_ = Menu{}, map_open_ = false, truck_.winch_on = false;
        truck_.place(at, yaw);
        truck_.by = n, truck_.bz = norm(f - n * dot(f, n)), truck_.bx = cross(truck_.by, truck_.bz);
        const VehicleSpec &s = truck_.spec;
        const float rest = clampf(s.free_len - s.mass * 9.81f / 4 / s.spring, s.ext_min, s.ext_max);
        truck_.p = V3{at.x, world_.ground(at.x, at.z), at.z} + n * (s.radius + rest - (s.mounts[0].y - s.com.y));
        for (VehicleWheel &wh : truck_.wheel) {
            wh.ext = wh.ext_prev = rest;
        }
        for (int k = 0; k < 120; ++k) {
            truck_.ctl = VehicleControls{};
            truck_.ctl.brake = 1;
            truck_.step(STEP, world_);
        }
        truck_.v = truck_.w = V3{0, 0, 0};
        drive_dir_ = 1, stuck_t_ = 0, eye_set_ = false;
        return true;
    }
    if (op == 22) {  // the truck, as a message: where it is (m), its speed (m/s), how upright and how far nose up (the heights
        // of its up and its forward), its fuel (L), its wheels off the ground
        int off = 0;
        for (const VehicleWheel &wh : truck_.wheel) {
            off += wh.contact ? 0 : 1;
        }
        show_toast("");
        snprintf(toast_, sizeof(toast_), "%.2f %.2f %.2f %.2f %.3f %.3f %.1f %d", double(truck_.p.x), double(truck_.p.y), double(truck_.p.z),
                 double(truck_.speed()), double(truck_.by.y), double(truck_.bz.y), double(fuel_), off);
        return true;
    }
    if (op == 23) {  // the fuel in the tank, litres (0: dry)
        fuel_ = clampf(float(arg), 0, tank());
        return true;
    }
    if (op == 24) {  // rolling straight on at arg km/h (below 0: back, as a climb lost; the pedals as they were)
        truck_.v = truck_.bz * (float(arg) / 3.6f), truck_.w = V3{0, 0, 0};
        return true;
    }
    if (op == 25) {  // rolled over where it is, on its roof, stopped, with arg jacks left
        truck_.ctl = VehicleControls{};
        truck_.place({truck_.p.x, world_.ground(truck_.p.x, truck_.p.z) + 2.f, truck_.p.z}, atan2f(truck_.bz.x, truck_.bz.z), PI);
        for (int k = 0; k < 120; ++k) {
            truck_.step(STEP, world_);
        }
        truck_.v = truck_.w = V3{0, 0, 0};
        jacks_ = std::clamp(arg, 0, 2);
        return true;
    }
    // how it looks (30-39)
    if (op == 30) {  // how many trees the last frame drew in outline on the far land, as a message: "outlines 41"
        show_toast("");
        snprintf(toast_, sizeof(toast_), "outlines %d", stats_.outlines);
        return true;
    }
    if (op == 31) {  // the far land's reach, arg m, as frames with time to spare grow it (its trees in outline come in past FAR_MIN)
        far_ = far_drive_ = fog_far_ = clampf(float(arg), FAR_MIN, FAR_VIEW);
        return true;
    }
    if (op == 32) {  // set down at rest arg m in from the land's south end, facing out over the world's rim
        menu_ = Menu{}, map_open_ = false, truck_.winch_on = false;
        stuck_t_ = summit_view_ = 0, view_off_ = false;
        truck_.ctl = VehicleControls{};
        truck_.place({0, world_.ground(0, float(arg)) + 1.2f, float(arg)}, PI);
        truck_.v = truck_.w = V3{0, 0, 0};
        eye_set_ = false, vista_cam_ = 0, rest_t_ = 0;
        return true;
    }
    // the world's places and weather (40-49)
    if (op == 44) {  // set down at rest before the arg-th place in an open region with a look of its own (by site order), facing it
        int f = -1;
        for (int s = 0, n = 0; s < world_.site_count() && f < 0; ++s) {
            if (scenery_.look(s) != 0 && world_.site(s).region < world_.open_regions && n++ == arg) {
                f = s;
            }
        }
        if (f < 0) {
            return false;
        }
        const int kind = world_.site(f).kind;
        const float yaw = world_.place_yaw(f), out = kind == TOWER || kind == ARCH || kind == GIANT ? 18.f : 10.f;  // (a tall one whole)
        const V3 p = world_.site(f).p + V3{sinf(yaw), 0, cosf(yaw)} * out;
        menu_ = Menu{}, map_open_ = false, truck_.winch_on = false;
        truck_.ctl = VehicleControls{};
        truck_.place({p.x, world_.ground(p.x, p.z) + 1.2f, p.z}, yaw + PI);
        for (int k = 0; k < 90; ++k) {
            truck_.step(STEP, world_);
        }
        truck_.v = truck_.w = V3{0, 0, 0};
        eye_set_ = false, vista_cam_ = 0, rest_t_ = 0;
        return true;
    }
    if (op == 42) {  // a gale's tree down across a woodland trail near the truck now, as one comes down (arg: its dice)
        return fell_trunk(uint32_t(arg));
    }
    if (op == 43 && fallen_.on) {  // set down at rest on the trail arg m before the fallen trunk (on the truck's side), facing it
        V3 way{0, 0, 1};
        float side = 0;
        world_.trail_distance(fallen_.root.x, fallen_.root.z, &way, &side);
        const V3 at = fallen_.root - V3{way.z, 0, -way.x} * side;  // (where it lay across the trail: off its root, swung or not)
        const float s = dot(truck_.p - at, way) < 0 ? -1.f : 1.f;
        V3 p = at + way * (s * float(std::max(arg, 0))), on = way;
        for (int k = 0; k < 3; ++k) {  // (on the trail where it bends)
            float off = 0;
            world_.trail_distance(p.x, p.z, &on, &off);
            p = p - V3{on.z, 0, -on.x} * off;
        }
        on = on * (dot(at - p, on) < 0 ? -1.f : 1.f);
        if (p.z > bar) {
            return false;  // (a trunk near a closed pass, the spot past its bar)
        }
        menu_ = Menu{}, map_open_ = false, truck_.winch_on = false;
        truck_.ctl = VehicleControls{};
        truck_.place({p.x, world_.ground(p.x, p.z) + 1.2f, p.z}, atan2f(on.x, on.z));
        for (int k = 0; k < 90; ++k) {
            truck_.step(STEP, world_);
        }
        truck_.v = truck_.w = V3{0, 0, 0};
        eye_set_ = false, vista_cam_ = 0, rest_t_ = 0;
        return true;
    }
    if (op == 41) {  // a storm due in arg s (its front up the sky from two minutes before; said as it shows)
        storm_t_ = -1, storm_wait_ = float(std::max(arg, 1)), storm_told_ = false;
        weather_.storm = weather_.front = 0;
        return true;
    }
    if (op == 40) {  // set down at rest arg m out from the nearest falls in an open region, down its stream, facing it
        int f = -1;
        for (int s = 0; s < world_.site_count(); ++s) {
            const Site &site = world_.site(s);
            if (site.kind == FALLS && site.region < world_.open_regions && (f < 0 || flat_dist(site.p, truck_.p) < flat_dist(world_.site(f).p, truck_.p))) {
                f = s;
            }
        }
        if (f < 0) {
            return false;
        }
        const float yaw = world_.place_yaw(f);
        const V3 p = world_.site(f).p + V3{sinf(yaw), 0, cosf(yaw)} * float(std::max(arg, 0));
        if (p.z > bar) {
            return false;  // (its stream runs on past a closed pass's bar)
        }
        menu_ = Menu{}, map_open_ = false, truck_.winch_on = false;
        truck_.ctl = VehicleControls{};
        truck_.place({p.x, world_.ground(p.x, p.z) + 1.2f, p.z}, yaw + PI);
        for (int k = 0; k < 90; ++k) {
            truck_.step(STEP, world_);
        }
        truck_.v = truck_.w = V3{0, 0, 0};
        eye_set_ = false, vista_cam_ = 0, rest_t_ = 0;
        return true;
    }
    // (60..69: the albums' and the expedition's end's)
    if (op == 63) {  // rain: arg 1 a shower here now (the mesas' own too; none in the snow); 0 none, nor any for long (the ground dry)
        weather_goal_ = Weather{}, weather_wait_ = 240;
        desert_shower_ = arg == 1 && region_ == DESERT;
        if (arg == 1 && region_ != SNOW) {
            weather_goal_.rain = weather_.rain = 0.6f, weather_goal_.cloud = weather_.cloud = 1;
        } else {
            weather_.rain = world_.wet = 0, dry_t_ = 1e6f;
        }
        return true;
    }
    if (op == 64 && arg >= 0 && arg < NREGIONS) {  // set down at rest in region arg (the passes open to it), on open, gentle ground
        // near its middle (out from it in rings 8 m apart), clear of the water, the rocks, the trees and the places
        opened_ = std::max(opened_, arg + 1), world_.open_regions = std::max(world_.open_regions, arg + 1);
        for (int r = 0; r < 40; ++r) {
            for (int k = 0, n = std::max(1, 6 * r); k < n; ++k) {
                const float a = float(k) * TAU / float(n), x = sinf(a) * 8 * float(r), z = (float(arg) + 0.5f) * BAND + cosf(a) * 8 * float(r);
                const Tree *tr = world_.tree(int(floorf(x / (CELL * 3))), int(floorf(z / (CELL * 3))));
                float level;
                bool clear = region_at(z) == arg && fabsf(x) < HALF_W - 60 && !world_.water(x, z, &level) && world_.terrain(x, z).n.y > 0.97f &&
                             !world_.touch(x, z).rock && !(tr && sq(tr->base.x - x) + sq(tr->base.z - z) < 25);
                for (int s = 0; s < world_.site_count() && clear; ++s) {
                    clear = flat_dist(world_.site(s).p, V3{x, 0, z}) > 40;
                }
                if (!clear) {
                    continue;
                }
                menu_ = Menu{}, map_open_ = false, truck_.winch_on = false;
                truck_.place({x, world_.ground(x, z) + 1.2f, z}, a);
                for (int i = 0; i < 90; ++i) {
                    truck_.ctl = VehicleControls{};
                    truck_.ctl.brake = 1;
                    truck_.step(STEP, world_);
                }
                truck_.v = truck_.w = V3{0, 0, 0};
                if (truck_.by.y < 0.95f) {
                    continue;
                }
                drive_dir_ = 1, stuck_t_ = 0, eye_set_ = false;
                region_ = last_region_ = arg;
                for (Animal &an : animals_) {
                    an.on = false;  // (the last place's left behind)
                }
                return true;
            }
        }
        return false;
    }
    if (op == 65) {  // the animals about, as a message: "animals", then each one's kind (Species); arg 1: then gone (others come)
        show_toast("");
        int n = snprintf(toast_, sizeof(toast_), "animals");
        for (Animal &a : animals_) {
            if (a.on && n < int(sizeof(toast_)) - 4) {
                n += snprintf(toast_ + n, sizeof(toast_) - size_t(n), " %d", int(a.kind));
            }
            a.on = a.on && arg != 1;
        }
        return true;
    }
    if (op == 66) {  // the one animal about: of kind arg % 16, arg / 16 m straight ahead of the truck, facing across, at rest (its
        // call due in a second)
        const V3 fwd = norm(V3{truck_.bz.x, 0, truck_.bz.z} + V3{1e-4f, 0, 0});
        for (Animal &a : animals_) {
            a.on = false;
        }
        Animal &a = animals_[0];
        a = Animal{};
        a.on = true, a.kind = uint8_t(std::clamp(arg % 16, 0, NSPECIES - 1));
        a.p = truck_.p + fwd * float(std::max(arg / 16, 1));
        a.p.y = world_.ground(a.p.x, a.p.z);
        a.yaw = atan2f(fwd.z, -fwd.x), a.turn_wait = 30, a.call = 1;
        animal_wait_ = 30, heard_wait_ = 0;  // (no other comes meanwhile)
        return true;
    }
    if (op == 60 && frost_top() >= 0) {  // the passes open, the truck stopped 4 m short of Frost Pass's summit (arg 1: the
        // passes only)
        opened_ = NREGIONS, world_.open_regions = NREGIONS;
        if (arg == 1) {
            return true;
        }
        const V3 top = world_.summit(frost_top()), p = top - V3{0, 0, 4};
        menu_ = Menu{}, map_open_ = false, truck_.winch_on = false;
        stuck_t_ = summit_view_ = 0, view_off_ = false;
        truck_.ctl = VehicleControls{};
        truck_.place({p.x, world_.ground(p.x, p.z) + 1.2f, p.z}, 0);
        truck_.v = truck_.w = V3{0, 0, 0};
        eye_set_ = false, vista_cam_ = 0, rest_t_ = 0;
        region_ = last_region_ = region_at(p.z);
        return true;
    }
    if (op == 61) {  // everything in the land found: its places, trails, summits, crates and animals (the passes open)
        opened_ = NREGIONS, world_.open_regions = NREGIONS;
        for (int s = 0; s < world_.site_count(); ++s) {
            found_ |= uint64_t(1) << s;
        }
        ch_found_ = ch_done_ = uint16_t((1 << world_.challenge_count()) - 1);
        summits_ = uint16_t((1 << world_.landform_count()) - 1), crates_ = uint16_t((1 << World::CRATES) - 1);
        species_ = photos_ = uint16_t((1 << NSPECIES) - 1);
        return true;
    }
    if (op == 67 && arg >= 0 && arg % 64 < world_.site_count() && world_.site(arg % 64).kind != CAMP) {  // place arg % 64 found
        // (its pass open), the truck stopped 30 m off facing it, at its moment (its time or weather; arg + 64: noon, the sky
        // clear); a falls from before its face (arg + 128: from behind it, none other having a behind)
        const int s = arg % 64;
        const Site &site = world_.site(s);
        const bool noon = arg & 64, behind = arg & 128;
        const float yaw = world_.place_yaw(s);
        if (behind && site.kind != FALLS) {
            return false;
        }
        opened_ = std::max<int>(opened_, site.region + 1), world_.open_regions = std::max<int>(world_.open_regions, site.region + 1);
        found_ |= uint64_t(1) << s;
        weather_ = weather_goal_ = Weather{}, weather_wait_ = 240, storm_t_ = -1, world_.fresh = 0;
        static constexpr float AT[3] = {0.27f, 0.73f, 0.f};  // (dawn, dusk, midnight)
        const Moment m = moment(s);
        tod_ = noon ? 0.5f : m <= MO_NIGHT ? AT[m] : 0.5f;
        if (!noon && m == MO_FRESH) {
            world_.fresh = 1;
        } else if (!noon && m == MO_WEATHER) {
            Weather &w = weather_goal_;
            (site.region == SNOW ? w.snow : site.region == DESERT ? w.dust : w.rain) = 1, w.cloud = 1;
            desert_shower_ = false;
            weather_ = w;
        }
        // (round it, 30 m off: a spot it stands on, dry and clear of trees, off the river; a falls, which stands by its
        // river, from its banks, well before its face or behind it)
        for (int k = 0; k < 64; ++k) {
            const float a = float(k) * 0.618f * TAU, x = site.p.x + sinf(a) * 30, z = site.p.z + cosf(a) * 30;
            const float side = site.kind == FALLS ? sinf(a) * sinf(yaw) + cosf(a) * cosf(yaw) : 1;
            const Tree *tr = world_.tree(int(floorf(x / (CELL * 3))), int(floorf(z / (CELL * 3))));
            float level;
            const bool wet = world_.water(x, z, &level) && (site.kind != FALLS || world_.ground(x, z) < level + 0.2f);
            if (region_at(z) >= world_.open_regions || fabsf(x) > HALF_W - 30 || wet || world_.terrain(x, z).n.y < 0.93f ||
                    (tr && sq(tr->base.x - x) + sq(tr->base.z - z) < 25) || (behind ? side > -0.35f : side < 0.35f)) {
                continue;
            }
            menu_ = Menu{}, map_open_ = false, truck_.winch_on = false;
            truck_.place({x, world_.ground(x, z) + 1.2f, z}, atan2f(site.p.x - x, site.p.z - z));
            for (int i = 0; i < 60; ++i) {
                truck_.ctl = VehicleControls{};
                truck_.ctl.brake = 1;
                truck_.step(STEP, world_);
            }
            truck_.v = truck_.w = V3{0, 0, 0};
            eye_set_ = false, vista_cam_ = 0, rest_t_ = 0, summit_view_ = 0, view_off_ = false;
            region_ = last_region_ = region_at(z);
            card_told_ = 0, card_wait_ = 0.2f;  // (said once the camera has come round behind the truck here)
            return true;
        }
        return false;
    }
    if (op == 68 && arg >= 0 && arg < world_.site_count() && world_.site(arg).kind != CAMP) {  // set down at rest where place
        // arg's trail ends (13 m out from it, as World::build lays it: where a truck parks), facing it
        const float yaw = site_yaw(arg);
        const V3 p = world_.site(arg).p + V3{sinf(yaw), 0, cosf(yaw)} * 13;
        const int reg = std::max<int>(world_.site(arg).region, region_at(p.z + 5));  // (its pass open, as 67's: never past a bar)
        opened_ = std::max<int>(opened_, reg + 1), world_.open_regions = std::max<int>(world_.open_regions, reg + 1);
        menu_ = Menu{}, map_open_ = false, truck_.winch_on = false;
        truck_.place({p.x, world_.ground(p.x, p.z) + 1.2f, p.z}, yaw + PI);
        for (int i = 0; i < 60; ++i) {
            truck_.ctl = VehicleControls{};
            truck_.ctl.brake = 1;
            truck_.step(STEP, world_);
        }
        truck_.v = truck_.w = V3{0, 0, 0};
        eye_set_ = false, vista_cam_ = 0, rest_t_ = 0, summit_view_ = 0, view_off_ = false;
        region_ = last_region_ = region_at(p.z);
        card_told_ = 0, card_wait_ = 0.2f;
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

void Ridgeback::profile(char *out, int capacity)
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

// ---- set-up ------------------------------------------------------------------------------------

// A new expedition: the first land (or another, by its seed and roughness), everything from the start.
void Ridgeback::new_expedition(uint32_t land, float rough, bool mixed)
{
    lands_ = 0;
    if (world_.build(land, rough, mixed)) {  // (the land there already: its scenery stands too)
        scenery_.build(world_);
    }
    index_lines();
    marks_ = 150, lifetime_ = 0, rep_ = 0, livery_ = 0, owned_ = 1, cans_ = 1, jobs_done_ = 0;
    memcpy(paint_, FACTORY_PAINT, NTRUCKS);
    memset(custom_, 0, sizeof(custom_));
    scan_ = false;
    pennant_ = 0, pennants_ = 1;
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
    daily_pick_ = -1, daily_pick_key_ = 0, daily_told_ = 0, daily_wait_ = 8;  // (the trail of the day this land's, told afresh)
    distance_ = 0, tows_ = 0, tow_at_ = 0;
    salvaged_ = 0, tow_ = -1, tow_free_ = false;
    job_ = Job{}, cargo_lost_ = cargo_wait_ = 0;  // (nor a load's knocks not yet told: the next load's report starts from its own)
    pin_on_ = false;
    ch_found_ = ch_done_ = crates_ = summits_ = summits_past_ = species_ = photos_ = 0, ch_ = -1, ch_next_ = 0, anchors_ = 2, vehicle_ = 0, vehicles_ = 1, meteors_got_ = 0, opened_ = 1, owed_ = 0;
    album_later_[2] = album_later_[3] = 0;  // (a later build's kinds seen in the last land)
    beaten_ = clean_paid_ = 0, best_day_ = 0;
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
    auto_low_ = auto_air_ = false;
    weather_ = weather_goal_ = Weather{};
    weather_wait_ = 90;
    fallen_ = Fallen{};  // (a new land: no tree down)
    desert_shower_ = false, dry_t_ = 1e6f;  // (no rain on the mesas of late: the last driver's shower brings out no tortoise)
    world_.wet = world_.drift = world_.fresh = 0, ground_told_ = 0;
    {
        // (the first a little sooner: within half a day to a day, at a time of its own each time the game starts)
        const float k = clock_us ? float(uint32_t(clock_us()) % 997) / 997.f : rng_.f();
        storm_t_ = -1, storm_wait_ = (0.5f + 0.7f * k) * DAY, storm_told_ = false;
    }
    menu_ = Menu{};
    menu_kind_ = M_NONE;
    toast_[0] = 0, n_queued_ = 0, toast_rest_ = 0, toast_left_ = 0;  // (the last expedition's messages, waiting or showing, go with it)
    apply_parts();
    fuel_ = tank();
    world_.open_regions = 1;
    camp_ = world_.nearest_camp({0, 0, 30}, 0);
    spawn_at_camp(camp_);
    score_ = marks_;
    refresh_hud_line();
}

// The seed new_land(own) makes the next land from: the family's next by the land's number (the same land as every
// driver's that far on), or one of the driver's own, from their way so far (the count mixed in too: two new lands in a
// row with no job or distance between would cancel back to the first; past the count's last, each one's own, not that
// one again).
uint32_t Ridgeback::next_land(bool own) const
{
    const int n = std::min(lands_ + 1, 200);
    return own || n >= 200 ? world_.seed() ^ (uint32_t(jobs_done_ + 7) * 2654435761u) ^ uint32_t(distance_) ^ (uint32_t(n) * 0x9E3779B9u) : family_land(n);
}

// A new land with the same garage: the trucks, parts, paint, Marks and slate go along; places, the map,
// trails, crates, cabins and reputation (so the passes) start over. The family's next, or one of the driver's own.
void Ridgeback::new_land(bool own)
{
    const uint32_t land = next_land(own);
    lands_ = std::min(lands_ + 1, 200);
    if (world_.build(land, land_rough(), true)) {  // (its places mixed: a land made new)
        scenery_.build(world_);
    }
    index_lines();
    found_ = 0;
    memset(explored_, 0, sizeof(explored_));
    // (the trail of the day this land's, told afresh: the last land's number names another trail here)
    daily_pick_ = -1, daily_pick_key_ = 0, daily_told_ = 0, daily_wait_ = 8;
    job_ = Job{};
    pin_on_ = false;
    salvaged_ = 0, tow_ = -1, tow_free_ = false;
    ch_found_ = ch_done_ = crates_ = summits_ = summits_past_ = species_ = photos_ = 0, ch_ = -1, ch_next_ = 0, opened_ = 1, rep_ = 0;
    album_later_[2] = album_later_[3] = 0;  // (a later build's kinds seen in the last land)
    beaten_ = clean_paid_ = 0;  // (this land's trails; a best's day goes on)
    restored_ = 0;
    memset(supplies_, 0, sizeof(supplies_));
    for (Meteorite &m : meteors_) {
        m.on = false;
    }
    hooked_ = -1, jacks_ = 2;
    fallen_ = Fallen{};  // (the last land's tree down stays there)
    world_.open_regions = 1;
    camp_ = world_.nearest_camp({0, 0, 30}, 0);
    fuel_ = tank(), condition_ = 1;
    spawn_at_camp(camp_);
    n_queued_ = 0, toast_rest_ = 0;  // (messages waiting name the last land's places: gone with it, the rest of a card's answer too)
    const Temper *t = land_temper(land, lands_);
    if (t) {
        storm_wait_ = std::min(storm_wait_, 3 * DAY / t->storms);  // (its storms as often as it has them from now)
        toast("A new land, %s weather: %s awaits", t->name, region_name(0));
    } else {
        toast(lands_ == 1 ? "A new land, rougher going: %s awaits" : "A rougher land yet: %s awaits", region_name(0));
    }
    events_ |= EV_SAVE | EV_LEVEL;
    refresh_hud_line();
}

void Ridgeback::index_lines()
{
    int line = 0;
    for (int i = 0; i < world_.trail_count(); ++i) {
        line_of_[i] = int16_t(line);
        if (world_.trail_next(i) < 0) {
            ++line;
        }
    }
    board_land();  // (and the trail board's runs on this land checked against its trails)
}

int Ridgeback::trail_by_name(int name) const
{
    for (int t = 0; t < world_.challenge_count(); ++t) {
        if (world_.challenge(t).name == name) {
            return t;
        }
    }
    return -1;
}

namespace {
uint16_t moved_bits(uint16_t bits, const int *to)  // each trail's bit put on trail to[t] (-1: gone)
{
    uint16_t m = 0;
    for (int t = 0; t < 16; ++t) {
        m = uint16_t(m | ((bits >> t & 1) && to[t] >= 0 ? 1 << to[t] : 0));
    }
    return m;
}
}  // namespace

// The save's trail bits by its trails' names, in its order: each put on the trail of that name here (one this land
// lacks gone with it), and so what its records keep by trail (what finished trails paid, the trail of the day told).
// A trail run was found.
void Ridgeback::trails_by_name(const uint8_t *names, int n)
{
    int to[16];
    for (int i = 0; i < 16; ++i) {
        to[i] = i < n ? trail_by_name(names[i]) : -1;
    }
    ch_done_ = moved_bits(ch_done_, to), ch_found_ = uint16_t(moved_bits(ch_found_, to) | ch_done_);
    beaten_ = moved_bits(beaten_, to), clean_paid_ = moved_bits(clean_paid_, to);
    daily_pick_ = daily_pick_ >= 0 && daily_pick_ < 16 ? to[daily_pick_] : -1;  // (a trail gone: picked afresh)
}

// A save from before the trails' names were kept has its trail bits by place in the land's list of trails. Laid out
// by these rules (WORLD_GEN), the list is the save's own. By older ones, the first land's list has every trail at the
// same place (the trails reshaped since: one run stays run), but a later land's has about one trail in five at another
// place, which nothing kept can tell: the bits stay where they are, except one on a trail past a pass never opened (or
// on none), which was never reached: it goes to the nearest trail with none this side of the passes (a later first).
// What finished trails paid goes where their done bits went.
void Ridgeback::trails_unnamed(int gen)
{
    ch_found_ |= ch_done_;
    if (gen == WORLD_GEN || world_.seed() == FIRST_LAND) {
        return;
    }
    const int n = world_.challenge_count();
    auto open = [&](int t) {
        return t >= 0 && t < n && world_.challenge(t).region < opened_;
    };
    int to[16];  // (where each trail's done bit went)
    for (int t = 0; t < 16; ++t) {
        to[t] = open(t) ? t : -1;
    }
    for (uint16_t *bits : {
                &ch_done_, &ch_found_
            }) {
        uint16_t kept = 0, moved = 0;
        for (int t = 0; t < 16; ++t) {
            if (*bits >> t & 1) {
                (open(t) ? kept : moved) |= uint16_t(1 << t);
            }
        }
        for (int t = 0; t < 16; ++t) {
            for (int d = 1; d < 16 && (moved >> t & 1); ++d) {
                for (const int k : {
                            t + d, t - d
                        }) {
                    if (open(k) && !(kept >> k & 1)) {
                        kept = uint16_t(kept | 1 << k);
                        moved = uint16_t(moved & ~(1 << t));
                        to[t] = bits == &ch_done_ ? k : to[t];
                        break;
                    }
                }
            }
        }
        *bits = kept;
    }
    ch_found_ |= ch_done_;
    beaten_ = moved_bits(beaten_, to), clean_paid_ = moved_bits(clean_paid_, to);
}

void Ridgeback::apply_parts()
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
    world_.sand_k = TRUCK_SAND[vehicle_];  // (in sand: the Jackal's tall desert tyres float)
    {
        // the lift, the big tyres and the softer springs stand the body higher than stock (h0: how high its weight
        // sat then): the tyres' forces act that much higher, so it tips and rears no more than it did; and sideways
        // they hold no more than its track stands (0.85 of its roll limit, never under the stock tyres' grip), so a
        // hard turn on new tyres slides it wide rather than rolls it
        const float r0 = RADIUS[0] * T.tyre, rest0 = clampf(0.54f - T.mass * 9.81f / 4 / SPRING[0], s.ext_min, EXT[0]);
        const float h0 = 0.2f + 0.3f * (r0 - 0.5f) + T.com - s.mounts[0].y + rest0 + r0;
        const float rest = clampf(s.free_len - T.mass * 9.81f / 4 / s.spring, s.ext_min, s.ext_max);
        s.force_lift = s.com.y - s.mounts[0].y + rest + s.radius - h0;
        s.side_grip = std::max(T.grip, 0.85f * fabsf(s.mounts[0].x) / h0);
    }
    if (tiers_[P_LOCKERS] == 0) {
        lock_ = false;
    }
    cans_ = std::clamp(cans_, 0, cans_max()), fuel_ = std::min(fuel_, tank());  // (a smaller tank: no more than it holds)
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
    body_lo_ = V3{1e9f, 1e9f, 1e9f}, body_hi_ = V3{-1e9f, -1e9f, -1e9f};
    for (const MPart &p : model_.model.parts) {
        if (p.special < 0) {  // (not an antenna's lines)
            body_lo_ = {std::min(body_lo_.x, p.lo.x), std::min(body_lo_.y, p.lo.y), std::min(body_lo_.z, p.lo.z)};
            body_hi_ = {std::max(body_hi_.x, p.hi.x), std::max(body_hi_.y, p.hi.y), std::max(body_hi_.z, p.hi.z)};
        }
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

// Regions open: by reputation, and a deed done in the region before (a cabin open again, or one of its
// challenge trails run); never closing again once open.
int Ridgeback::open_regions()
{
    int n = 1;
    while (n < NREGIONS && rep_ >= REP_GATE[n] && region_done(n - 1)) {
        ++n;
    }
    opened_ = std::max(opened_, n);
    return opened_;
}

// Reputation as the cards show it: what it is, and what the next pass wants ("34/120" or, all open, "34").
void Ridgeback::rep_text(char *out, size_t n)
{
    const int next = open_regions();
    if (next < NREGIONS) {
        snprintf(out, n, "%d/%d", rep_, REP_GATE[next]);
    } else {
        snprintf(out, n, "%d", rep_);
    }
}

bool Ridgeback::region_done(int r) const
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
void Ridgeback::spawn_at_camp(int c)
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
    if (truck_.by.y < 0.7071f) {  // (a spot too steep to set it down level, as at some later lands' camps and cabins:
        // thrown over there, it is set down near it instead, where it stands)
        set_down_near(p, yaw, 16, false);
    }
    truck_.v = truck_.w = {0, 0, 0};
    wear_.clear();
    engine_heat_ = 0.35f;  // (a cold start)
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
void Ridgeback::place_stranded()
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

int Ridgeback::nearest_base(V3 p) const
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

}  // namespace rb

std::unique_ptr<Game> make_ridgeback()
{
    return std::make_unique<rb::Ridgeback>();
}

uint32_t ridgeback_board_set(Game &g, const uint8_t *board, int len, int driver, const char *const names[4])
{
    return static_cast<rb::Ridgeback &>(g).set_board(board, len, driver, names);
}

int ridgeback_board_get(Game &g, uint8_t *out, int cap, uint32_t *seq)
{
    return static_cast<rb::Ridgeback &>(g).get_board(out, cap, seq);
}

int ridgeback_beaten(Game &g, char lines[4][48])
{
    return static_cast<rb::Ridgeback &>(g).take_beaten(lines);
}

void ridgeback_goal(Game &g, char *out, int cap)
{
    static_cast<const rb::Ridgeback &>(g).goal(out, cap);
}

int ridgeback_progress(const uint8_t *save, int len)
{
    uint32_t magic = 0;
    uint16_t version = 0, tag = 0, done = 0;
    if (!save || len < 12) {
        return -1;
    }
    memcpy(&magic, save, 4), memcpy(&version, save + 4, 2), memcpy(&tag, save + len - 2, 2), memcpy(&done, save + len - 4, 2);
    if (magic == rb::SAVE_MAGIC && version > rb::SAVE_VERSION) {
        return -2;  // (saved by a newer build: this one cannot go on with it)
    }
    return magic == rb::SAVE_MAGIC && version >= 12 && tag == rb::PROGRESS_TAG && done <= 1000 ? done : -1;
}

int ridgeback_save_state(const uint8_t *save, int len)
{
    uint32_t magic = 0;
    uint16_t version = 0;
    if (!save || len <= 0) {
        return RIDGEBACK_SAVE_NONE;
    }
    if (len >= 6) {
        memcpy(&magic, save, 4), memcpy(&version, save + 4, 2);
    }
    if (magic == rb::SAVE_MAGIC && version > rb::SAVE_VERSION) {
        return RIDGEBACK_SAVE_NEWER;
    }
    // (load() has the last word: one that looks right here but is cut short is refused there, as resume() says)
    return magic == rb::SAVE_MAGIC && version >= 1 && len >= 12 ? RIDGEBACK_SAVE_READABLE : RIDGEBACK_SAVE_DAMAGED;
}

bool ridgeback_ended(Game &g)
{
    return static_cast<rb::Ridgeback &>(g).take_ended();
}

bool ridgeback_other_build(Game &g)
{
    return static_cast<const rb::Ridgeback &>(g).other_build();
}

void ridgeback_level(Game &g, int level)
{
    static_cast<rb::Ridgeback &>(g).set_level(level);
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
