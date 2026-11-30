// SPDX-License-Identifier: Apache-2.0
// Ridgeback's demo, headless: the game drives itself for a while; every few
// seconds a frame is written (PPM) and the step and drawing are timed.
//   ridgeback-demo [seconds=60] [every=10] [out=frames]
#include <stdio.h>
#include <stdlib.h>

#include <chrono>
#include <string>
#include <vector>

#include "game_ridgeback.h"

namespace {
int64_t now_us()
{
    return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
void write_ppm(const std::string &path, const uint16_t *f)
{
    FILE *o = fopen(path.c_str(), "wb");
    if (!o) {
        return;
    }
    fprintf(o, "P6\n%d %d\n255\n", games::W, games::H);
    for (int i = 0; i < games::W * games::H; ++i) {
        const unsigned char px[3] = {uint8_t(((f[i] >> 11) & 31) * 255 / 31), uint8_t(((f[i] >> 5) & 63) * 255 / 63), uint8_t((f[i] & 31) * 255 / 31)};
        fwrite(px, 1, 3, o);
    }
    fclose(o);
}
}  // namespace

int main(int argc, char **argv)
{
    const float seconds = argc > 1 ? float(atof(argv[1])) : 60, every = argc > 2 ? float(atof(argv[2])) : 10;
    const std::string out = argc > 3 ? argv[3] : "frames";
    games::clock_us = now_us;
    auto game = games::make_ridgeback();
    game->reset(1, true);
    std::vector<uint16_t> frame(games::W * games::H);
    double step_us = 0, draw_us = 0;
    int frames = 0, shots = 0;
    float next = 0;
    for (float t = 0; t < seconds; t += 1.f / 30, ++frames) {
        const int64_t a = now_us();
        game->step(1.f / 30, games::Input{});
        const int64_t b = now_us();
        game->render(frame.data());
        draw_us += double(now_us() - b), step_us += double(b - a);
        if (t >= next) {
            char name[512];
            snprintf(name, sizeof(name), "%s-%02d.ppm", out.c_str(), shots++);
            write_ppm(name, frame.data());
            next += every;
        }
    }
    games::Hud hud;
    game->hud(&hud);
    printf("%d frames: step %.2f ms, draw %.2f ms on average; %d frames written; \"%s\"\n", frames, step_us / frames / 1000,
           draw_us / frames / 1000, shots, hud.line);
    return 0;
}
