// SPDX-License-Identifier: Apache-2.0
// Ridgeback's lands made in bulk on a desktop, a check before a release: each seed (the first land's; the family's
// lands, the second to the 200th that every driver crosses to, each as rough as its number has it and its places mixed
// as a new land is made now; then a stream of others, at the roughness of a second, third or later land, every other
// one with its places mixed) made three ways, in a world of its own, after the first land and after the seed before
// it, and the first land made again after it. None may crash (built with -DRIDGEBACK_SANITIZE=ON, a stray read or
// write or undefined behaviour stops it too), and each land must come out the same every way (World::digest): exits
// non-zero when one doesn't.
// About 2,000 seeds of the stream: a crash in 1 land of 250 is then all but sure to be met (500 seeds would miss it 1
// time in 7).
//   cmake -S host -B build-host && cmake --build build-host && build-host/ridgeback-lands [seeds, 2,000: 8,800 lands]
#include <stdio.h>
#include <stdlib.h>

#include <algorithm>
#include <chrono>
#include <memory>

#include "ridgeback.h"

int main(int argc, char **argv)
{
    using games::rb::FIRST_LAND;
    using games::rb::World;
    constexpr int FAMILY = 199;  // (the family's lands: from the 200th on each driver's own)
    const int seeds = FAMILY + (argc > 1 ? std::max(1, atoi(argv[1])) : 2000);
    const auto t0 = std::chrono::steady_clock::now();
    std::unique_ptr<World> after_first(new World), after_other(new World);
    after_first->build(FIRST_LAND, 0);
    const uint64_t first = after_first->digest();
    int lands = 1, differ = 0;
    uint32_t stream = FIRST_LAND;
    for (int k = 0; k < seeds; ++k) {
        const int j = k - FAMILY;  // (in the stream)
        stream = j >= 0 ? stream * 1664525u + 1013904223u : stream;
        const uint32_t seed = j < 0 ? games::rb::family_land(k + 1) : stream;
        const float rough = std::min(1.f, 0.34f * float(j < 0 ? k + 1 : 1 + j % 4));  // (as land_rough has it, by the land's number)
        const bool mixed = j < 0 || j % 2 == 0;
        std::unique_ptr<World> fresh(new World);
        fresh->build(seed, rough, mixed);
        after_first->build(seed, rough, mixed);  // (the first land stands in it: built before the loop, then after each seed)
        after_other->build(seed, rough, mixed);
        const uint64_t a = fresh->digest(), b = after_first->digest(), c = after_other->digest();
        after_first->build(FIRST_LAND, 0);
        const uint64_t f = after_first->digest();
        lands += 4;
        if (a != b || a != c || f != first) {
            if (++differ <= 10) {
                printf("  seed %08x (rough %.2f%s): %016llx fresh, %016llx after the first land, %016llx after another; the first land after it %016llx (%016llx)\n",
                       seed, double(rough), mixed ? ", mixed" : "", (unsigned long long)a, (unsigned long long)b, (unsigned long long)c, (unsigned long long)f, (unsigned long long)first);
            }
        }
        if ((k + 1) % 100 == 0) {
            printf("  %d seeds, %d lands made\n", k + 1, lands);
            fflush(stdout);
        }
    }
    const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    printf("%d lands from %d seeds (the family's %d) made in %.1f s (%.1f ms each): %d seed%s came out otherwise; the first land %016llx\n", lands, seeds, FAMILY, s,
           1000 * s / lands, differ, differ == 1 ? "" : "s", (unsigned long long)first);
    return differ ? 1 : 0;
}
