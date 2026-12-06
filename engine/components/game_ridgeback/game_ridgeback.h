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
// What a kept save is to this build, read without loading it: nothing, one it goes on with, one a newer build made, or
// one it can't read. The last two are never played or written over here (Game::resume() refuses them, and the run
// played in their place saves nothing): the app keeps them aside before a new expedition takes their place. (One
// that looks readable but is cut short is refused by resume() all the same.)
enum : int { RIDGEBACK_SAVE_NONE, RIDGEBACK_SAVE_READABLE, RIDGEBACK_SAVE_NEWER, RIDGEBACK_SAVE_DAMAGED };
int ridgeback_save_state(const uint8_t *save, int len);
// An expedition the player ended for a new one (a new land, start over) since the last call: the app keeps its last
// save of it (made as the card asked for the second tap) aside before it saves the new one.
bool ridgeback_ended(Game &g);
// The save the last resume() took was written by another build than this one (an older one, or a newer one): the
// app keeps it aside as it was before this build first writes over it, so a bad upgrade can be undone.
bool ridgeback_other_build(Game &g);
// The driver's level (0 Easy, 1 Normal, 2 Hard), given before their save is loaded (resume()): a tow made as it loads
// (left on its roof or in deep water) is priced and put on the slate by it, as each step's Input has it from then on.
void ridgeback_level(Game &g, int level);
// The trail board the drivers share (each one's best time on each trail of a land, the leader's run as a ghost): the
// app's copy given, with whose runs are driven now (0..3) and the four drivers' names; returns its seq.
uint32_t ridgeback_board_set(Game &g, const uint8_t *board, int len, int driver, const char *const names[4]);
// The board when it changed since *seq (its length, *seq brought up to date), else 0. At most RIDGEBACK_BOARD_CAP.
int ridgeback_board_get(Game &g, uint8_t *out, int cap, uint32_t *seq);
// What a kept board is to this build, as a save is (RIDGEBACK_SAVE_*): none, one it reads, or one it can't keep whole
// (another build's kind, or longer than RIDGEBACK_BOARD_CAP): that one is never given to the game nor written over.
int ridgeback_board_state(const uint8_t *board, int len);
// The nearest goal of the expedition under way, for the pause card ("Next: Summiteer, 3 of 5 summits"; with all of
// them earned, the next truck or pass). Up to cap bytes; empty when there is none.
void ridgeback_goal(Game &g, char *out, int cap);
// The drivers whose best time on a trail another driver just beat ("Hawk beat your time on Red Steps", each time beaten
// once): each one's bit in the result, their line in lines[driver]; taken (the next call has only newer ones).
int ridgeback_beaten(Game &g, char lines[4][48]);
// (16 ghosts, an entry each: seed, used, trail, leader, ghost_n, 4 times, start: 21 B, and its ghost; then 96 trails'
// best times, 13 B each, in chunks of 36 shaped as entries)
constexpr int RIDGEBACK_BOARD_CAP = 4 + 16 * (21 + 2 * 240) + 3 * 21 + 96 * 13;
}
