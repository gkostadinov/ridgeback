// SPDX-License-Identifier: Apache-2.0
// Ridgeback's achievements, tows and jobs (the class: ridgeback_game.h).
#include "game_ridgeback.h"
#include "ridgeback_game.h"

namespace games {
namespace rb {

// ---- the trail board ------------------------------------------------------------------------------

namespace {
void say_time(char *out, int n, int tenths)
{
    snprintf(out, size_t(n), "%d:%02d.%d", tenths / 600, tenths / 10 % 60, tenths % 10);
}
}  // namespace

int Ridgeback::board_find(uint32_t seed, int trail) const
{
    for (int e = 0; e < BOARD_ENTRIES; ++e) {
        if (board_[e].used && board_[e].seed == seed && board_[e].trail == trail && (seed != world_.seed() || board_[e].stamp == trail_stamp(trail))) {
            return e;
        }
    }
    return -1;
}

// A trail's best times: on that land, that trail as it was run (its stamp).
int Ridgeback::times_find(uint32_t seed, int trail, int stamp) const
{
    for (int i = 0; i < times_n_; ++i) {
        if (times_[i].seed == seed && times_[i].trail == trail && times_[i].stamp == stamp) {
            return i;
        }
    }
    return -1;
}

// A trail's best times brought to the front, as the latest run: a new one there, the oldest going when the table is
// full (the oldest not of the first land, which other lands' runs never push out).
Ridgeback::BoardTimes &Ridgeback::times_take(uint32_t seed, int trail, int stamp)
{
    int i = times_find(seed, trail, stamp);
    BoardTimes t;
    t.seed = seed, t.trail = uint8_t(trail), t.stamp = uint8_t(stamp);
    if (i >= 0) {
        t = times_[i];
    } else if (times_n_ < BOARD_TIMES) {
        i = times_n_++;
    } else {
        i = times_n_ - 1;
        for (int k = times_n_ - 1; k >= 0; --k) {
            if (times_[k].seed != FIRST_LAND) {
                i = k;
                break;
            }
        }
    }
    for (; i > 0; --i) {
        times_[i] = times_[i - 1];
    }
    times_[0] = t;
    return times_[0];
}

// A trail's shape as a stamp (1..15): its flags to the metre. A run is kept with its trail's stamp, so one kept before
// the trail was laid out anew (by another build's rules) is known not to be of it.
uint8_t Ridgeback::trail_stamp(int t) const
{
    const Challenge &c = world_.challenge(std::clamp(t, 0, std::max(0, world_.challenge_count() - 1)));
    uint32_t h = 2166136261u ^ uint32_t(c.n) ^ uint32_t(c.level) << 8;
    for (int f = 0; f < c.n; ++f) {
        h = (h ^ uint32_t(lroundf(c.flag[f].x))) * 16777619u;
        h = (h ^ uint32_t(lroundf(c.flag[f].z))) * 16777619u;
    }
    return uint8_t(1 + h % 15);
}

// Whether a kept run is of this land's trail as it lies: its ghost comes by every flag in turn, near enough to have
// counted, and ends at the last, as a run does (one along a longer trail can come by all of a shorter one's flags and
// go on); the samples' spacing allowed for (the truck turns between them; the run ends between two, after its last
// sample; a run from before the ghost's spacing grew stops at its last sample, short of the flags after).
bool Ridgeback::ghost_fits(const BoardEntry &b) const
{
    if (b.trail >= world_.challenge_count() || b.ghost_n < 2) {
        return false;
    }
    const Challenge &c = world_.challenge(b.trail);
    const float T = float(1 << b.shift), slack = 3 + 0.75f * T * T;  // (runs driven on every trail needed 2.5 m at most)
    auto ring = [&](int k) {  // (as challenges() has it)
        const bool last = k + 1 >= c.n;
        return (c.level >= 4 ? (last ? 4.5f : 3.f) : last ? 7.5f : 5.5f) + slack;
    };
    auto off = [](V3 f, V3 a, V3 q) {  // a flag's distance off a sample's leg
        const float dx = q.x - a.x, dz = q.z - a.z, u = clampf(((f.x - a.x) * dx + (f.z - a.z) * dz) / (dx * dx + dz * dz + 1e-6f), 0, 1);
        return sqrtf(sq(a.x + dx * u - f.x) + sq(a.z + dz * u - f.z));
    };
    V3 p{c.flag[0].x + float(b.start[0]) * 0.5f, 0, c.flag[0].z + float(b.start[1]) * 0.5f};
    int k = 1;  // the next flag to come by
    for (int i = 0; i < b.ghost_n; ++i) {
        const V3 q = p + V3{float(b.ghost[i][0]) * 0.5f, 0, float(b.ghost[i][1]) * 0.5f};
        while (k < c.n && off(c.flag[k], p, q) <= ring(k)) {
            ++k;
        }
        p = q;
    }
    if (k + 1 >= c.n && flat_dist(c.flag[c.n - 1], p) <= ring(c.n - 1) + 17 * T) {
        return true;  // (over at the last flag, perhaps reached after the last sample)
    }
    // (a run cut short: on its way to the next flag)
    return k < c.n && b.ghost_n >= GHOST_MAX && b.shift == 0 && k > 1 && flat_dist(c.flag[k], p) <= flat_dist(c.flag[k], c.flag[k - 1]) + ring(k);
}

// This land's runs on the board checked against its trails (the land made, the board given): a run kept before its
// trail was laid out anew (an older build's, or stamped for another shape of the trail) goes, its times with it, unless
// its ghost still runs the trail as it lies: then it is stamped as the trail's, and its times too. So no time is ever
// shown or raced on a trail it wasn't run on (times of another shape with no such run go too). A run on a trail that
// has one kept already (run again on an older build, which couldn't find the stamped one) joins it: each driver's best
// of the two, and the ghost of the best of all.
void Ridgeback::board_land()
{
    if (!world_.built()) {
        return;
    }
    auto stale = [this](uint32_t seed, int trail, int stamp) {  // (this land's, not of the trail as it lies)
        return seed == world_.seed() && (trail >= world_.challenge_count() || stamp != trail_stamp(trail));
    };
    int lead[BOARD_ENTRIES];  // each run's time (its leader's best on the trail as run), before any times move
    bool fits[BOARD_ENTRIES];
    for (int e = 0; e < BOARD_ENTRIES; ++e) {
        const BoardEntry &b = board_[e];
        const int ti = b.used ? times_find(b.seed, b.trail, b.stamp) : -1;
        lead[e] = ti >= 0 && b.leader < BOARD_DRIVERS && times_[ti].best[b.leader] ? times_[ti].best[b.leader] : 65536;
        fits[e] = b.used && stale(b.seed, b.trail, b.stamp) && ghost_fits(b);
    }
    for (int i = 0; i < times_n_;) {
        BoardTimes &t = times_[i];
        if (!stale(t.seed, t.trail, t.stamp)) {
            ++i;
            continue;
        }
        ++board_seq_;  // (changed: the app keeps it so)
        bool fit = false;  // (a run of theirs still runs the trail)
        for (int e = 0; e < BOARD_ENTRIES; ++e) {
            fit = fit || (fits[e] && board_[e].trail == t.trail && board_[e].stamp == t.stamp);
        }
        const int to = fit ? times_find(t.seed, t.trail, trail_stamp(t.trail)) : -1;
        if (fit && to < 0) {  // (stamped as the trail's)
            t.stamp = trail_stamp(t.trail);
            ++i;
            continue;
        }
        for (int d = 0; fit && d < BOARD_DRIVERS; ++d) {  // (joined to the trail's: each driver's best of the two)
            const uint16_t x = times_[to].best[d], y = t.best[d];
            times_[to].best[d] = x && y ? std::min(x, y) : std::max(x, y);
        }
        for (int k = i + 1; k < times_n_; ++k) {  // (gone: the rest kept in their order)
            times_[k - 1] = times_[k];
        }
        --times_n_;
    }
    for (int e = 0; e < BOARD_ENTRIES; ++e) {
        BoardEntry &b = board_[e];
        if (!b.used || !stale(b.seed, b.trail, b.stamp)) {
            continue;
        }
        ++board_seq_;
        if (!fits[e]) {
            b = BoardEntry{};
            continue;
        }
        b.stamp = trail_stamp(b.trail);
        for (int k = 0; k < BOARD_ENTRIES; ++k) {
            BoardEntry &o = board_[k];
            if (k == e || !o.used || o.seed != b.seed || o.trail != b.trail || o.stamp != b.stamp) {
                continue;
            }
            if (lead[e] < lead[k]) {
                o.leader = b.leader, o.ghost_n = b.ghost_n, o.shift = b.shift, lead[k] = lead[e];
                memcpy(o.start, b.start, sizeof(o.start)), memcpy(o.ghost, b.ghost, sizeof(o.ghost));
            }
            o.used = std::max(o.used, b.used);
            b = BoardEntry{};
            break;
        }
    }
}

// A run begins at a trail's sign: the clock from nought, its way kept a sample a second; the board's times for this
// trail said, and the leader's ghost set going beside it.
void Ridgeback::run_begin()
{
    ch_time_ = 0, run_sample_t_ = 1, run_n_ = 0, run_shift_ = 0, run_last_ = truck_.p, ghost_e_ = -1, ghost_shift_ = 0, ghost_seg_ = 0;
    const V3 head = world_.challenge(ch_).flag[0];
    run_start_[0] = int8_t(std::clamp(int(lroundf((truck_.p.x - head.x) * 2)), -127, 127));
    run_start_[1] = int8_t(std::clamp(int(lroundf((truck_.p.z - head.z) * 2)), -127, 127));
    run_last_ = {head.x + float(run_start_[0]) * 0.5f, 0, head.z + float(run_start_[1]) * 0.5f};
    const int e = board_find(world_.seed(), ch_), ti = times_find(world_.seed(), ch_, trail_stamp(ch_));
    if (ti < 0 || demo_ || bot_) {  // (never run: nothing on the board; a ghost's times are always kept)
        return;
    }
    char line[96] = "Best: ", t[16];
    for (int d = 0, n = 0; d < BOARD_DRIVERS; ++d) {
        if (times_[ti].best[d]) {
            say_time(t, sizeof(t), times_[ti].best[d]);
            const size_t l = strlen(line);
            snprintf(line + l, sizeof(line) - l, "%s%s %s", n++ ? ", " : "", d == driver_ ? "you" : driver_names_[d], t);
        }
    }
    if (e >= 0 && board_[e].ghost_n > 1 && board_[e].leader < BOARD_DRIVERS) {
        const BoardEntry &b = board_[e];
        ghost_e_ = e, ghost_shift_ = b.shift;
        V3 p{head.x + float(b.start[0]) * 0.5f, 0, head.z + float(b.start[1]) * 0.5f};
        ghost_pts_[0] = p;
        for (int i = 0; i < b.ghost_n; ++i) {
            p = p + V3{float(b.ghost[i][0]) * 0.5f, 0, float(b.ghost[i][1]) * 0.5f};
            ghost_pts_[i + 1] = p;
        }
        const size_t l = strlen(line);
        if (b.leader == driver_) {
            snprintf(line + l, sizeof(line) - l, ". The pale truck is your best run");
        } else {
            snprintf(line + l, sizeof(line) - l, ". The pale truck is %s's run", driver_names_[b.leader]);
        }
    }
    toast("%s", line);
}

// Under way: the clock, and the truck's way each second (each step from the last, so the kept run never drifts).
void Ridgeback::run_sample(float dt)
{
    ch_time_ += dt;
    if ((run_sample_t_ -= dt) > 0) {
        return;
    }
    if (run_n_ >= GHOST_MAX) {  // full: each two samples made one, twice as far apart (the clamp's remainder carried on)
        int cx = 0, cz = 0;
        for (int i = 0; i < GHOST_MAX / 2; ++i) {
            const int x = run_[2 * i][0] + run_[2 * i + 1][0] + cx, z = run_[2 * i][1] + run_[2 * i + 1][1] + cz;
            const int qx = std::clamp(x, -127, 127), qz = std::clamp(z, -127, 127);
            cx = x - qx, cz = z - qz;
            run_[i][0] = int8_t(qx), run_[i][1] = int8_t(qz);
        }
        run_last_ = run_last_ - V3{float(cx) * 0.5f, 0, float(cz) * 0.5f};  // (what wasn't kept: the next sample takes it up)
        run_n_ = GHOST_MAX / 2;
        run_sample_t_ += float(1 << run_shift_);  // (the next sample: one old spacing on, at a multiple of the new one)
        ++run_shift_;
        return;
    }
    run_sample_t_ += float(1 << run_shift_);
    const int dx = std::clamp(int(lroundf((truck_.p.x - run_last_.x) * 2)), -127, 127), dz = std::clamp(int(lroundf((truck_.p.z - run_last_.z) * 2)), -127, 127);
    run_[run_n_][0] = int8_t(dx), run_[run_n_][1] = int8_t(dz);
    ++run_n_;
    run_last_ = run_last_ + V3{float(dx) * 0.5f, 0, float(dz) * 0.5f};
}

// The last flag: the time against the board. The driver's best kept (with every trail's times); the best of all
// keeps its run as the ghost.
void Ridgeback::run_end()
{
    ghost_e_ = -1;
    if (demo_ || bot_) {
        return;
    }
    const int tenths = std::clamp(int(lroundf(ch_time_ * 10)), 1, 65535), d = std::clamp(driver_, 0, BOARD_DRIVERS - 1);
    BoardTimes &bt = times_take(world_.seed(), ch_, trail_stamp(ch_));
    const uint16_t was = bt.best[d];
    int lead = 65536, leader = 0;  // (the best of all, and whose)
    for (int k = 0; k < BOARD_DRIVERS; ++k) {
        if (bt.best[k] && bt.best[k] < lead) {
            lead = bt.best[k], leader = k;
        }
    }
    for (int k = 0; k < BOARD_DRIVERS; ++k) {  // another's time beaten now, not before: a line for their title (said once)
        if (k != d && bt.best[k] && tenths < bt.best[k] && (!was || was >= bt.best[k])) {
            snprintf(beaten_lines_[k], sizeof(beaten_lines_[k]), "%s beat your time on %s", driver_names_[d], trail_name(ch_));
            beaten_mask_ = uint8_t(beaten_mask_ | 1 << k);
        }
    }
    if (!was || tenths < was) {
        bt.best[d] = uint16_t(tenths);
    }
    // (paid on top: past another driver's lead, once a trail; a best of your own, a little, once a day)
    const Challenge &c = world_.challenge(ch_);
    const bool past = tenths < lead && lead < 65536 && (!was || lead < was) && !(beaten_ >> ch_ & 1);
    const bool best = was && tenths < was && best_day_ != daily_key();
    const int bonus = int((past ? 60 * float(c.level) : 0) * REGION_PAY[c.region]) + (best ? int(20 * float(c.level) * REGION_PAY[c.region]) + 20 : 0);
    if (bonus > 0) {
        earn(bonus);
        beaten_ = uint16_t(beaten_ | (past ? 1 << ch_ : 0));
        best_day_ = best ? daily_key() : best_day_;
    }
    ++board_seq_;
    int e = board_find(world_.seed(), ch_);
    if (e < 0 && tenths < lead) {  // (a new leader's run to keep: in place of the ghost least lately run)
        e = 0;
        for (int k = 1; k < BOARD_ENTRIES; ++k) {
            if (board_[k].used < board_[e].used) {
                e = k;
            }
        }
        board_[e] = BoardEntry{};
        board_[e].seed = world_.seed(), board_[e].trail = uint8_t(ch_), board_[e].stamp = trail_stamp(ch_);
    }
    if (e >= 0) {
        board_[e].used = board_seq_;
    }
    char t[16], l[16];
    say_time(t, sizeof(t), tenths);
    if (tenths < lead) {
        BoardEntry &b = board_[e];
        b.leader = uint8_t(d), b.ghost_n = uint8_t(run_n_), b.shift = uint8_t(run_shift_);
        b.start[0] = run_start_[0], b.start[1] = run_start_[1];
        memcpy(b.ghost, run_, sizeof(run_[0]) * size_t(run_n_));
        if (past) {
            toast("%s beats %s: the best on the board, +%d Marks! You're the pale truck now", t, driver_names_[leader], bonus);
        } else if (best) {
            toast("%s: the best on the board and your best: +%d Marks (once a day). You're the pale truck", t, bonus);
        } else {
            toast(lead < 65536 ? "%s: the best on the board! Your run is the pale truck now" : "%s: the first time on the board", t);
        }
    } else if (!was || tenths < was) {
        say_time(l, sizeof(l), lead);
        if (best) {
            toast("%s, your best: +%d Marks (once a day). %s leads with %s", t, bonus, driver_names_[leader], l);
        } else {
            toast("%s, your best. %s leads with %s", t, driver_names_[leader], l);
        }
    } else {
        say_time(l, sizeof(l), was);
        toast("%s (your best: %s)", t, l);
    }
}

// The ghost now: where the leader was this far into their run (between their samples), facing the way they went.
bool Ridgeback::ghost_at(V3 *p, float *yaw) const
{
    if (ghost_e_ < 0 || ch_ < 0) {
        return false;
    }
    const int n = board_[ghost_e_].ghost_n;
    const float u = ch_time_ / float(1 << ghost_shift_);  // (in the ghost's samples)
    const int i = std::min(int(u), n - 1);
    const float k = std::min(1.f, u - float(i));
    const V3 a = ghost_pts_[i], b = ghost_pts_[std::min(i + 1, n)];
    *p = a + (b - a) * k;
    const V3 way = ghost_pts_[std::min(i + 2, n)] - ghost_pts_[std::max(i - 1, 0)];
    *yaw = atan2f(way.x, way.z);
    return int(u) <= n;  // (their run over: no ghost)
}

// A flag passed racing a ghost: ahead of it (it came within the flag's ring later in its run, or not yet) or behind.
// Its pass: the first close one on from the last flag's (not a later one round a bend), timed between its samples.
uint32_t Ridgeback::ghost_flag(const V3 &flag, float ring)
{
    if (ghost_e_ < 0) {
        return 0;
    }
    const int n = board_[ghost_e_].ghost_n;
    int seg = ghost_seg_;
    float at = float(seg), best_d = 1e9f;
    for (int i = ghost_seg_; i < n; ++i) {  // (each leg's point nearest the flag; then back to where it came into the ring)
        const V3 a = ghost_pts_[i], ab = ghost_pts_[i + 1] - a;
        const float len = sqrtf(ab.x * ab.x + ab.z * ab.z);
        const float k = len > 0.01f ? clampf(((flag.x - a.x) * ab.x + (flag.z - a.z) * ab.z) / (len * len), 0, 1) : 0.f;
        const float d = flat_dist(a + ab * k, flag);
        if (d < best_d) {
            best_d = d, seg = i, at = float(i) + k - (d < ring && len > 0.01f ? sqrtf(ring * ring - d * d) / len : 0.f);
        } else if (best_d < 15 && d > best_d + 10) {
            break;
        }
    }
    ghost_seg_ = seg;
    return ch_time_ < at * float(1 << ghost_shift_) ? EV_AHEAD : EV_BEHIND;
}

// The board as the app keeps it: "RBT1", each ghost in use (its land, trail and stamp, leader, the trail's best times,
// the leader's run), then the best times. An older build finds no trail of its own in a stamped ghost (its trail byte
// past 15): its trails were laid out by other rules. The times go in chunks shaped as entries an older build takes for
// empty ones (used 0: never looked up, never written back; 0.3.0 reads at most 12 entries, the ghosts first): seed
// "RBTT", used 0, trail the times' version (1), leader 0xFF, ghost_n their bytes / 2, then how many and three spare in
// the four times, start 0; then each trail's (land, trail and stamp, the four best: 13 B), the latest run first.
constexpr uint32_t BOARD_TAG = 0x31544252, TIMES_TAG = 0x54544252;
constexpr int TIMES_CHUNK = 36, TIMES_ITEM = 13;  // (36 times: 468 B, within an entry's 240 ghost samples)

int Ridgeback::board_write(uint8_t *out, int cap) const
{
    static_assert(4 + BOARD_ENTRIES * (21 + 2 * GHOST_MAX) + (BOARD_TIMES + TIMES_CHUNK - 1) / TIMES_CHUNK * 21 + BOARD_TIMES * TIMES_ITEM <=
                  RIDGEBACK_BOARD_CAP, "the board's room");
    Writer w{out, cap};
    w.put(BOARD_TAG);
    for (const BoardEntry &b : board_) {
        if (!b.used) {
            continue;
        }
        const int ti = times_find(b.seed, b.trail, b.stamp);
        w.put(b.seed);
        w.put(b.used);
        w.put(uint8_t(b.trail | b.stamp << 4));
        w.put(uint8_t(b.leader < BOARD_DRIVERS ? b.leader | b.shift << 4 : 0xFF));  // (the ghost's spacing in the high bits)
        w.put(b.ghost_n);
        for (int d = 0; d < BOARD_DRIVERS; ++d) {  // (its trail's times, for a build without the table)
            w.put(uint16_t(ti >= 0 ? times_[ti].best[d] : 0));
        }
        w.bytes(reinterpret_cast<const uint8_t *>(b.start), 2);
        w.bytes(reinterpret_cast<const uint8_t *>(b.ghost), 2 * b.ghost_n);
    }
    for (int at = 0; at < times_n_; at += TIMES_CHUNK) {
        const int n = std::min(TIMES_CHUNK, times_n_ - at), bytes = (n * TIMES_ITEM + 1) & ~1;
        w.put(TIMES_TAG);
        w.put(uint32_t(0));
        w.put(uint8_t(1));
        w.put(uint8_t(0xFF));
        w.put(uint8_t(bytes / 2));
        w.put(uint16_t(n));
        w.put(uint16_t(0));
        w.put(uint16_t(0));
        w.put(uint16_t(0));
        w.put(uint16_t(0));  // (start)
        for (int i = at; i < at + n; ++i) {
            w.put(times_[i].seed);
            w.put(uint8_t(times_[i].trail | times_[i].stamp << 4));
            for (const uint16_t t : times_[i].best) {
                w.put(t);
            }
        }
        if (n * TIMES_ITEM < bytes) {
            w.put(uint8_t(0));
        }
    }
    return w.n <= cap ? w.n : 0;
}

void Ridgeback::board_read(const uint8_t *d, int len)
{
    for (BoardEntry &b : board_) {
        b = BoardEntry{};
    }
    times_n_ = 0;
    board_seq_ = 0;
    Reader r{d, len};
    if (!d || len < 4 || r.get<uint32_t>() != BOARD_TAG) {
        return;
    }
    uint16_t ghost_best[BOARD_ENTRIES][BOARD_DRIVERS] = {};  // (each ghost's times as written with it)
    int ghosts = 0;
    while (r.size - r.n >= 21) {
        BoardEntry b;
        uint16_t best[BOARD_DRIVERS];
        b.seed = r.get<uint32_t>(), b.used = r.get<uint32_t>(), b.trail = r.get<uint8_t>(), b.leader = r.get<uint8_t>();
        b.stamp = uint8_t(b.trail >> 4), b.trail &= 0x0F;
        if (b.leader != 0xFF) {
            b.shift = uint8_t(std::min(b.leader >> 4, 5)), b.leader &= 0x0F;
        }
        b.ghost_n = std::min<uint8_t>(r.get<uint8_t>(), GHOST_MAX);
        for (uint16_t &t : best) {
            t = r.get<uint16_t>();
        }
        r.bytes(reinterpret_cast<uint8_t *>(b.start), 2);
        const uint8_t *ghost = r.skip(2 * b.ghost_n);
        if (!r.ok) {
            break;
        }
        if (!b.used) {  // (not a ghost: the best times, when this build knows their version; else passed over)
            for (int i = 0; b.seed == TIMES_TAG && b.trail == 1 && i < best[0] && (i + 1) * TIMES_ITEM <= 2 * b.ghost_n && times_n_ < BOARD_TIMES; ++i) {
                const uint8_t *p = ghost + i * TIMES_ITEM;
                BoardTimes &t = times_[times_n_++];
                memcpy(&t.seed, p, 4);
                t.trail = p[4] & 0x0F, t.stamp = uint8_t(p[4] >> 4);
                memcpy(t.best, p + 5, sizeof(t.best));
            }
            continue;
        }
        if (ghosts < BOARD_ENTRIES) {  // (more than this build keeps: passed over)
            memcpy(b.ghost, ghost, size_t(2 * b.ghost_n));
            memcpy(ghost_best[ghosts], best, sizeof(best));
            board_[ghosts++] = b;
            board_seq_ = std::max(board_seq_, b.used);
        }
    }
    // the ghosts' times with the table's, each driver's best of the two (a board from before the table, or one an
    // older build wrote back without it, has only theirs: put in front, the least lately run first, so the latest
    // end up first)
    int order[BOARD_ENTRIES];
    for (int k = 0; k < ghosts; ++k) {
        int j = k;
        for (; j > 0 && board_[order[j - 1]].used > board_[k].used; --j) {
            order[j] = order[j - 1];
        }
        order[j] = k;
    }
    for (int k = 0; k < ghosts; ++k) {
        const BoardEntry &b = board_[order[k]];
        const uint16_t *g = ghost_best[order[k]];
        const int ti = times_find(b.seed, b.trail, b.stamp);
        if (ti < 0 && !(g[0] | g[1] | g[2] | g[3])) {
            continue;  // (none with it, none in the table: none to keep)
        }
        BoardTimes &t = ti >= 0 ? times_[ti] : times_take(b.seed, b.trail, b.stamp);
        for (int i = 0; i < BOARD_DRIVERS; ++i) {
            const uint16_t a = t.best[i];
            t.best[i] = a && g[i] ? std::min(a, g[i]) : std::max(a, g[i]);
        }
    }
}

// ---- achievements --------------------------------------------------------------------------------

// those the progress so far has earned (a clean trail is told as it is run: feats_due_)
// ---- the trail of the day ---------------------------------------------------------------------------

// One of the trails of the regions open (found or not: the family's, the same for every driver on the land with the
// same passes open; one not found yet is to be found), picked afresh each day: by the date when the board knows it,
// else by the game's own days. Run that day, it pays on top of what a run pays.
int Ridgeback::daily_trail() const
{
    const uint32_t key = daily_key();
    auto ok = [&](int t) {
        return t >= 0 && t < world_.challenge_count() && world_.challenge(t).region < world_.open_regions;
    };
    if (daily_pick_key_ == key && ok(daily_pick_)) {  // (told today: it stays today's)
        return daily_pick_;
    }
    // (the trail that ranks highest for the day: a pass opened puts its trails in, one ranking higher takes its place)
    int best = -1;
    uint32_t best_h = 0;
    for (int t = 0; t < world_.challenge_count(); ++t) {
        if (ok(t)) {
            uint32_t h = key * 2654435761u ^ world_.seed() ^ uint32_t(t + 1) * 0x9E3779B9u;
            h ^= h >> 16, h *= 0x7feb352du, h ^= h >> 15, h *= 0x846ca68bu, h ^= h >> 16;
            if (best < 0 || h > best_h) {
                best = t, best_h = h;
            }
        }
    }
    return best;
}

int Ridgeback::daily_pay(int t) const
{
    const Challenge &c = world_.challenge(t);
    return int((80 * float(std::min<int>(c.level, 3)) * REGION_PAY[c.region] + 50) * (1 + 0.5f * standing()));  // (well known: more)
}

void Ridgeback::daily_tell(float dt)
{
    if (demo_ || bot_ || ch_ >= 0 || menu_.open || (daily_wait_ -= dt) > 0) {
        return;
    }
    daily_wait_ = 5;
    const uint32_t key = daily_key();
    const int t = daily_trail();
    if (daily_told_ == key || t < 0) {
        return;
    }
    daily_told_ = key;
    daily_pick_ = t, daily_pick_key_ = key;
    const V3 p = world_.challenge(t).flag[0];
    const int c = world_.nearest_camp(p);
    if (daily_done_ != key && (ch_found_ >> t & 1 || c < 0)) {
        toast("The trail of the day: %s. Run it today for %d Marks more", trail_name(t), daily_pay(t));
    } else if (daily_done_ != key) {  // (not found yet: where to look, from the camp nearest it; the compass leads)
        static const char *const WAY[8] = {"north", "north-east", "east", "south-east", "south", "south-west", "west", "north-west"};
        const V3 dir = p - world_.site(c).p;
        toast("The trail of the day: %s, %s of %s. Find it: +%d Marks", trail_name(t), WAY[int(fmodf(atan2f(dir.x, dir.z) / TAU * 8 + 8.5f, 8))],
              site_name(world_.site(c).name), daily_pay(t));
    }
}

uint32_t Ridgeback::feats_met() const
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
        restored_ != 0, popcount(vehicles_) >= NTRUCKS, kitted, popcount(album_photos_) >= NSPECIES, distance_ >= 100000, distance_ - tow_at_ >= 30000,
        night_m_ >= 5000, hooks_ >= 10, flips_ > 0, meteors_got_ > 0, popcount(crates_) >= 10, lifetime_ >= 20000, dailies_ >= 5,
    };
    uint32_t m = 0;
    for (int f = 0; f < NFEATS; ++f) {
        m |= met[f] ? 1u << f : 0u;
    }
    return m;
}

// once a second: one new achievement at a time, told and kept
void Ridgeback::check_feats(float dt)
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

void Ridgeback::unlock_trucks()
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

void Ridgeback::mark_explored(float x, float z)
{
    const int cx = int((x + HALF_W) / EXC), cz = int(z / EXC);
    if (cx >= 0 && cx < EXX && cz >= 0 && cz < EXZ) {
        const int b = cz * EXX + cx;
        explored_[b >> 3] |= uint8_t(1 << (b & 7));
    }
}

bool Ridgeback::explored(float x, float z) const
{
    const int cx = int((x + HALF_W) / EXC), cz = int(z / EXC);
    if (cx < 0 || cx >= EXX || cz < 0 || cz >= EXZ) {
        return false;
    }
    const int b = cz * EXX + cx;
    return explored_[b >> 3] >> (b & 7) & 1;
}

// A camp's map board: the land round it, and the places in it (as yet unvisited: "?")
void Ridgeback::reveal(V3 c, float radius)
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

// The truck's worth: what it cost (the Ridgeback, given at the start, as a Burro less a little) and the parts on it.
// Mending goes by it: a dear truck and its kit cost more to put right.
int Ridgeback::truck_worth() const
{
    int w = TRUCKS[vehicle_].price > 0 ? TRUCKS[vehicle_].price : 6000;
    for (int i = 0; i < NPARTS; ++i) {
        for (int t = 1; t <= tiers_[i]; ++t) {
            w += PARTS[i].price[t];
        }
    }
    return w;
}

Ridgeback::TowQuote Ridgeback::tow_quote(V3 p, bool roof, float sink) const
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
    q.cost = int((150 + 0.4f * q.way) * q.hard * REGION_PAY[reg] * (level_ == 0 ? 0.5f : 1.f) / 5 + 0.5f) * 5;
    return q;
}

// How far p is from the trails (out to 400 m), and the nearest spot on one: its own patch's trails, else rings
// searched outward (a patch may hold none though one runs just past its edge).
float Ridgeback::off_trails(V3 p,  V3 *on) const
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

float Ridgeback::deepest_sink() const
{
    float s = 0;
    for (const VehicleWheel &w : truck_.wheel) {
        s = std::max(s, w.contact ? w.sink : 0.f);
    }
    return s;
}

int Ridgeback::part_for(int bill) const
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

// A bill paid as far as it goes: Marks, then the slate, then a part handed over (parts: allowed to; worth more than
// the rest of the bill, the difference back). Returns what was left unpaid (let go), and says how in how (the part
// that went and what it went back to, when one did).
int Ridgeback::settle(int bill, bool parts, char *how, int how_n)
{
    how[0] = 0;
    const int paid = std::min(marks_, bill);
    marks_ -= paid, bill -= paid;
    const int slate = std::min(bill, std::max(0, slate_max() - owed_));
    owed_ += slate, bill -= slate;
    if (bill > 0 && parts) {
        const int p = part_for(bill);
        if (p >= 0) {
            char what[24], back[24];
            traded(p, what, back);
            snprintf(how, how_n, "%s, back to %s", what, back);
            give_back(part_trade(p) - bill);  // (worth more than was left to pay: the difference back)
            bill -= std::min(bill, part_trade(p));
            --tiers_[p];
            memcpy(stash_[vehicle_], tiers_, NPARTS);
            apply_parts();
        }
    }
    return bill;
}

// Towed to the quote's base: paid (Marks, slate) and maybe a part handed over (its change: Marks back, or the slate
// down). Said as it went: what was handed over, the Marks, the slate.
void Ridgeback::towed(const TowQuote &q, int paid, int slated, const char *part, const char *left)
{
    if (job_.kind == J_DELIVER && job_.value > 0.5f) {
        job_.value *= 0.5f;  // (the cargo rode on the tow truck: half pay, if it is delivered that way)
    }
    if (q.camp >= 0) {  // (always one: the first camp's pass is never closed)
        camp_ = q.camp;
        spawn_at_camp(q.camp);
    }
    fuel_ = std::max(fuel_, 5.f), condition_ = std::max(condition_, 0.1f);
    ++tows_;
    tow_at_ = distance_;  // (Self-reliant counts from here)
    char marks[24] = "", slate[32] = "", bill[64];
    if (paid != 0) {
        snprintf(marks, sizeof(marks), paid > 0 ? "-%d Mark%s" : "+%d Mark%s", abs(paid), plural(abs(paid)));
    }
    if (slated != 0) {
        snprintf(slate, sizeof(slate), slated > 0 ? "%d on your slate" : "%d off your slate", abs(slated));
    }
    // (the slate down: a part's change, which goes there first; then any Marks back)
    snprintf(bill, sizeof(bill), "%s%s%s", slated < 0 ? slate : marks, marks[0] && slate[0] ? ", " : "", slated < 0 ? marks : slate);
    const char *to = site_name(world_.site(camp_).name);
    if (part[0]) {  // (a part: what went and what it went back to, then the Marks and the slate after it, each whole)
        if (left) {  // (on load, why first, the camp's name left out for room: the truck stands at it)
            toast("%s. Towed in for your %s", left, part);
        } else {
            toast("Towed to %s for your %s", to, part);
        }
        if (bill[0]) {
            toast("Settled: %s", bill);
        }
    } else {
        toast("%s%sTowed to %s: %s", left ? left : "", left ? ". " : "", to, bill[0] ? bill : "the bill let go");
    }
    events_ |= EV_SAVE;
}

// Waited for help that costs no Marks: near a trail someone passing, an hour or few; far out a search party, most of
// a day and some of the camps' trust. Either pulls the truck back onto the trail, righted and dug out, and leaves it
// a few litres (never a dead end: no Marks, a full slate and nothing to trade still get the truck going again).
void Ridgeback::passer_by(const TowQuote &q)
{
    static const char *const WHO[NREGIONS] = {"forester", "shepherd", "prospector", "ranger"};
    const bool near = q.off < NEAR_TRAIL;
    const float hours = near ? 2 + 2 * q.off / NEAR_TRAIL + 2 * rng_.f() : 6 + 4 * rng_.f();
    tod_ += hours / 24;
    if (tod_ >= 1) {
        tod_ = fmodf(tod_, 1.f), ++days_;
    }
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
    // (set down on the nearest spot by it where it stands, as at a flag: dropped level on the trail itself, on a steep
    // stretch of a climb it was thrown over or slid away)
    set_down_near(at, atan2f(way.x, way.z), 16, false);
    truck_.winch_on = false;
    for (VehicleWheel &w : truck_.wheel) {
        w.sink = 0;
    }
    eye_set_ = false;
    last_top_ = -1, crest_wait_ = crest_t_ = crest_ = 0;
    fuel_ = std::max(fuel_, 3.f);
    const bool wrecked = condition_ < 0.1f;
    condition_ = std::max(condition_, 0.1f);  // (as the tow truck leaves it: enough to limp to a camp)
    const int h = std::max(1, int(hours + 0.5f));
    if (near) {
        toast(wrecked ? "A %s comes by after %d hour%s: back on the trail, patched up to limp home" : "A %s comes by after %d hour%s and pulls you back onto the trail",
              WHO[std::clamp(region_at(at.z), 0, NREGIONS - 1)], h, h == 1 ? "" : "s");
    } else {
        toast(wrecked ? "The search party finds you after %d hours, patches it up, back to the trail (-%d rep)"
              : "The search party finds you after %d hours and brings you to the trail (-%d rep)", h, SEARCH_REP);
    }
    events_ |= EV_CLUNK | EV_SAVE;
}

// Fuel, cans and repairs, as far as the Marks go (the camp helps a broke driver out).
void Ridgeback::service()
{
    const int before = marks_, owed_before = owed_;
    // broke: enough to get going, on the slate as far as it has room, as a bill is settled (a slate past the limit, run
    // up on Normal before the level went to Hard, is never cut back to it)
    if (marks_ < 15 && fuel_ < 10) {
        owed_ += std::min(int((10 - fuel_) * fuel_price() + 0.5f), std::max(0, slate_max() - owed_));
        fuel_ = 10;
    }
    if (marks_ < 40 && condition_ < 0.25f) {
        owed_ += std::min(int((0.25f - condition_) * repair_rate() + 0.5f), std::max(0, slate_max() - owed_));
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
    const int kits = std::min(marks_ / kit_price(), kits_due());  // repair kits, two at most (after fuel and repairs)
    kits_ += kits, marks_ -= kits * kit_price();
    anchors_ = std::max(anchors_, 2);  // the stakes put back in the truck, and the jacks
    jacks_ = 2;
    if (owed_ > owed_before) {
        toast("The camp helps out: %d Mark%s on your slate", owed_ - owed_before, plural(owed_ - owed_before));
    } else if (before == marks_) {
        toast("The camp sorts you out");
    } else if (fuel_paid == 0 && fix == 0) {
        toast("A spare repair kit%s: -%d Marks", kits > 1 ? " or two" : "", before - marks_);
    } else {
        toast("Filled up and fixed: -%d Mark%s", before - marks_, plural(before - marks_));
    }
    events_ |= EV_POWER;
}

// Marks earned: half goes to what is owed to the camps first.
void Ridgeback::earn(int m)
{
    lifetime_ += m;
    if (owed_ > 0) {
        const int pay = std::min(owed_, owed_ >= slate_max() ? m : m / 2);  // at the limit, all of it
        owed_ -= pay, m -= pay;
    }
    marks_ += m;
}

void Ridgeback::region_complete(int reg)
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

void Ridgeback::make_offers(int camp)
{
    const int open = open_regions();
    float road[MAX_SITES];  // (the way by trail from here: a job round a ravine pays for the long way)
    world_.road_from(world_.site(camp).p, road);
    for (int k = 0; k < 3; ++k) {
        Rng r(world_.seed() ^ uint32_t(camp * 7919) ^ uint32_t(jobs_done_ * 104729) ^ uint32_t(k * 31 + 1));
        r.next();
        Job j;
        j.from = uint8_t(camp);
        int type = k == 0 ? J_DELIVER : k == 1 ? (r.f() < 0.6f ? J_SCOUT : J_DELIVER) : (r.f() < 0.55f ? J_RECOVER : r.f() < 0.5f ? J_SCOUT : J_DELIVER);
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
        for (int tries = 0; tries < 120 && best < 0; ++tries) {
            if (tries == 40 || tries == 80) {  // none of its kind to be had (no place left to scout): other work, so no
                type = (tries == 40) == (k == 2) ? J_RECOVER : J_DELIVER;  // slot is empty (the last slot's mostly recoveries)
            }
            const int t = r.below(world_.site_count());
            const Site &to = world_.site(t);
            if (t == camp || to.region >= open || (r.f() < 0.7f && to.region != from.region && tries % 40 < 20)) {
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
            j.fragile = r.f() < 0.3f + 0.2f * standing();  // (well known: trusted with more of them)
            j.pay = int((50 + 0.78f * d) * (1 + 0.3f * float(j.crates - 1)) * mult * (j.fragile ? 1 + 0.01f * float(fragile_pay()) : 1));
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

void Ridgeback::describe(const Job &j, char *out, int cap, char *note, int ncap) const
{
    const char *to = site_name(world_.site(j.to).name);
    const float d = flat_dist(world_.site(j.to).p, truck_.p);
    switch (j.kind) {
    case J_DELIVER:
        if (world_.site(j.to).kind == CABIN && !(restored_ >> j.to & 1)) {
            snprintf(out, size_t(cap), "Supplies %d/%d: %s", supplies_[j.to] + 1, CABIN_LOADS, to);  // (short: a row shows ~30 letters)
        } else {
            snprintf(out, size_t(cap), "%d %scrate%s: %s", j.crates, j.fragile ? "fragile " : "", j.crates > 1 ? "s" : "", to);  // (as the board's row)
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

// A call on the radio: every 6-12 minutes of driving with no job, no trail and nothing wrong, a driver stuck near a
// place 250-900 m off (in an open region) asks for a pull; they pay what a tow out to them would cost. Well known
// (standing), you are called oftener (4-8 minutes at the most), from farther (to 1,400 m), for up to half as much again.
void Ridgeback::radio_call(float dt)
{
    if (demo_ || bot_ || job_.kind != J_NONE || ch_ >= 0 || menu_.open || map_open_ || tow_ >= 0 || stranded_leave_ > 0 || stuck_t_ > 0.5f ||
            fuel_ < 8 || condition_ < 0.3f || (call_wait_ -= dt) > 0) {
        return;
    }
    const float known = standing();
    call_wait_ = (360 + 360 * rng_.f()) * (1 - 0.35f * known);
    const int open = open_regions();
    int pick = -1, seen = 0;
    for (int s = 0; s < world_.site_count(); ++s) {  // (one of the places in range, at random)
        const Site &site = world_.site(s);
        const float d = flat_dist(site.p, truck_.p);
        if (site.kind != CAMP && site.region < open && d > 250 && d < 900 + 500 * known && rng_.below(++seen) == 0) {
            pick = s;
        }
    }
    const int from = nearest_base(truck_.p);
    if (pick < 0 || from < 0) {
        return;
    }
    Job j;
    j.kind = J_RECOVER, j.from = uint8_t(from), j.to = uint8_t(pick);
    job_ = j;  // (where its truck is: worked out as the job will)
    place_stranded();
    job_ = Job{};
    TowQuote q = tow_quote(stranded_, false, 0.35f);
    j.pay = std::max(150, level_ == 0 ? q.cost * 2 : q.cost);  // (what it would cost them: Easy's tows are half price only for you)
    call_more_ = int(50 * known);                               // (and more, asked for by name)
    j.pay += j.pay * call_more_ / 100;
    j.rep = int(10 + flat_dist(stranded_, truck_.p) / 40);
    call_ = j;
    const V3 dir = norm(V3{stranded_.x - truck_.p.x, 0, stranded_.z - truck_.p.z});
    call_dist_ = int(flat_dist(stranded_, truck_.p) / 10) * 10;
    call_way_ = int(fmodf(atan2f(dir.x, dir.z) / TAU * 8 + 8.5f, 8));
    events_ |= EV_POWER | EV_RADIO;
    open_menu(M_CALL);
}

void Ridgeback::take_job(const Job &j)
{
    job_ = j;
    job_.time = 0, job_.value = 1;
    cargo_lost_ = cargo_wait_ = 0;  // (the last load's knocks not yet told are not this one's: its report starts from its own)
    place_stranded();
    char d[48], n[24];
    describe(job_, d, sizeof(d), n, sizeof(n));
    toast(job_.kind == J_RECOVER ? "%s: follow the compass, paid once it's pulled free" : "%s: follow the compass, paid on arrival", d);
    events_ |= EV_POWER | EV_SAVE;
}

void Ridgeback::finish_job()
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
void Ridgeback::knock_cargo(float k)
{
    if (job_.kind != J_DELIVER || demo_ || level_ == 0) {  // (Easy: no damage, to the load either)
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
void Ridgeback::salvage(float dt)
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

}  // namespace rb

// (another build's kind of board, or longer than this build keeps whole: kept as it is, as a save this build can't read)
int ridgeback_board_state(const uint8_t *board, int len)
{
    uint32_t tag = 0;
    if (!board || len <= 0) {
        return RIDGEBACK_SAVE_NONE;
    }
    if (len >= 4) {
        memcpy(&tag, board, 4);
    }
    return tag == rb::BOARD_TAG && len <= RIDGEBACK_BOARD_CAP ? RIDGEBACK_SAVE_READABLE : RIDGEBACK_SAVE_NEWER;
}

}  // namespace games
