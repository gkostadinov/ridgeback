// SPDX-License-Identifier: Apache-2.0
// The land's noise and a break's nearest point (ridgeback_land.cpp), for the rest of the world's making.
#pragma once

#include <stdint.h>

#include "ridgeback.h"

namespace games {
namespace rb {
namespace land {
// Smooth value noise, 0..1, a unit apart.
float vnoise(float x, float z, uint32_t seed);
// A region's rolling hills (fine: with the small bumps), and the hills anywhere (blended between regions).
float hills_for(int b, float x, float z, bool fine, uint32_t salt);
float hills(float x, float z, bool fine, uint32_t salt);
// The nearest point of a break's line within reach (m; past it: 1e18): the distance squared, and how far along it.
float nearest_on(const Break &b, float x, float z, float *along, float reach = 1e9f);
}  // namespace land
}  // namespace rb
}  // namespace games
