// SPDX-License-Identifier: Apache-2.0
// Words the app draws, apart from rb_play.cpp so the host check (engine/host/ridgeback_check.cpp) measures them in its
// font where it draws them. The note on the settings card's first page (rb_play.cpp's draw_settings): whose the
// settings are (%s the driver's name), and the AI key, two lines of its 13 px, 352 pixels wide, with each driver's name;
// and the drivers' names.
#pragma once

#define RB_SETTINGS_NOTE "These are %s's: each driver keeps their own. The AI key pauses and resumes the game."
#define RB_DRIVER_NAMES {"Fox", "Hawk", "Bear", "Elk"}  // (rb_play.cpp's DRIVER_NAMES, one for each of RB_DRIVERS)

// The second page's Vibe Mode button (RB_VIBE_W by RB_VIBE_H, its ends rounded by half its height) and its words in
// the app's 16 px: as it is, tapped once (a second tap leaves for Vibe Mode), and in test mode (dimmed: it waits till
// the test ends). The host check measures them between its rounded ends.
#define RB_VIBE_W 150
#define RB_VIBE_H 34
#define RB_VIBE_WORDS {"Vibe Mode", "Tap again", "Test mode"}

// A driver's badge photo not kept (rb_play.cpp's photo_not_kept, draw_photo_card), as the storage was full or gave an
// error: with their name (%s) on the title's ribbon (and a full stop) and on the pause card (as it leaves, with ". Going
// to the title screen..."), two lines of the app's 13 px, 356 and 360 pixels wide; on their photo card, whose title
// names them, one line of 360 under the camera.
#define RB_PHOTO_NOT_KEPT {"%s's photo isn't kept: the board's storage is full", "%s's photo isn't kept: the board's storage gave an error"}
#define RB_PHOTO_CARD_NOT_KEPT {"Not kept: the board's storage is full.", "Not kept: the board's storage gave an error."}

// The pause card's line for a write of app_main's that didn't go through (rb_play.cpp's unsaved_note), as the storage
// was full or gave an error: a save, the trail board, a last expedition kept, a copy of the old save, the settings. Two
// lines of the app's 13 px, 360 pixels wide, as it is and as it leaves (with ". Going to the title screen...").
#define RB_UNSAVED_WORDS { \
    {"Couldn't save: the board's storage is full", "Couldn't save: the board's storage gave an error"}, \
    {"Couldn't save the trail times: the board's storage is full", "Couldn't save the trail times: the board's storage gave an error"}, \
    {"Couldn't keep the last expedition: the board's storage is full", "Couldn't keep the last expedition: the board's storage gave an error"}, \
    {"Couldn't keep a copy of the old save: the board's storage is full", "Couldn't keep a copy of the old save: the board's storage gave an error"}, \
    {"Couldn't save the settings: the board's storage is full", "Couldn't save the settings: the board's storage gave an error"}, \
}
