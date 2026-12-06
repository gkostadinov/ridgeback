// SPDX-License-Identifier: Apache-2.0
// The note on the settings card's first page (rb_play.cpp's draw_settings): whose the settings are (%s the driver's
// name), and the AI key; and the drivers' names. Apart from rb_play.cpp so the host check
// (engine/host/ridgeback_check.cpp) measures the words the app draws: two lines of its 13 px, 352 pixels wide, with each
// driver's name.
#pragma once

#define RB_SETTINGS_NOTE "These are %s's: each driver keeps their own. The AI key pauses and resumes the game."
#define RB_DRIVER_NAMES {"Fox", "Hawk", "Bear", "Elk"}  // (rb_play.cpp's DRIVER_NAMES, one for each of RB_DRIVERS)

// The second page's Vibe Mode button (RB_VIBE_W by RB_VIBE_H, its ends rounded by half its height) and its words in
// the app's 16 px: as it is, tapped once (a second tap leaves for Vibe Mode), and in test mode (dimmed: it waits till
// the test ends). The host check measures them between its rounded ends.
#define RB_VIBE_W 150
#define RB_VIBE_H 34
#define RB_VIBE_WORDS {"Vibe Mode", "Tap again", "Test mode"}
