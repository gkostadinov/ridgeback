// SPDX-License-Identifier: Apache-2.0
// Ridgeback: an off-road expedition across four regions, on the games engine.
#pragma once

#include <memory>

#include "games_engine.h"

namespace games {
std::unique_ptr<Game> make_ridgeback();
// How much a kept save had done, per mille, read from its end without loading it (-1: a save from before it was kept).
int ridgeback_progress(const uint8_t *save, int len);
}
