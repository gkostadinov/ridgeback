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
// The nearest goal of the expedition under way, for the pause card ("Next: Summiteer, 3 of 5 summits"; with all of
// them earned, the next truck or pass). Up to cap bytes; empty when there is none.
void ridgeback_goal(Game &g, char *out, int cap);
// The drivers whose best time on a trail another driver just beat ("Hawk beat your time on Red Steps", each time beaten
// once): each one's bit in the result, their line in lines[driver]; taken (the next call has only newer ones).
int ridgeback_beaten(Game &g, char lines[4][48]);
constexpr int RIDGEBACK_BOARD_CAP = 4 + 16 * (21 + 2 * 240);  // (an entry: seed, used, trail, leader, ghost_n, 4 times, start: 21 B; its ghost)
}
