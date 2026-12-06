// SPDX-License-Identifier: Apache-2.0
// Ridgeback: an off-road expedition across four regions, on the games engine.
#pragma once

#include <memory>

#include "games_engine.h"

namespace games {
std::unique_ptr<Game> make_ridgeback();
// How much a kept save had done, per mille, read from its end without loading it (-1: a save from before it was kept).
int ridgeback_progress(const uint8_t *save, int len);
// And its notes for the title's message board (what is next), up to max lines of 64; how many (0: a save without them).
int ridgeback_notes(const uint8_t *save, int len, char lines[][64], int max);
// The trail board the drivers share (each one's best time on each trail of a land, the leader's run as a ghost): the
// app's copy given, with whose runs are driven now (0..3) and the four drivers' names; returns its seq.
uint32_t ridgeback_board_set(Game &g, const uint8_t *board, int len, int driver, const char *const names[4]);
// The board when it changed since *seq (its length, *seq brought up to date), else 0. At most RIDGEBACK_BOARD_CAP.
int ridgeback_board_get(Game &g, uint8_t *out, int cap, uint32_t *seq);
// (16 ghosts, an entry each: seed, used, trail, leader, ghost_n, 4 times, start: 21 B, and its ghost; then 96 trails'
// best times, 13 B each, in chunks of 36 shaped as entries)
constexpr int RIDGEBACK_BOARD_CAP = 4 + 16 * (21 + 2 * 240) + 3 * 21 + 96 * 13;
}
