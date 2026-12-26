// The port's own additions to the game's menus - not in the original game.
//
// The frame rate (Settings > Graphics, "Frame Rate"): Auto, 30 or 60.
//   Auto: 60 while the game keeps up, an even 30 (every second refresh) after two seconds under
//         45 fps, back to 60 when there is room again (game_main.cpp).
//   30:   every second refresh - a steady 30.
//   60:   every refresh - 60 at most, lower where the game cannot keep up.
// Remembered in the save folder as port-framerate.txt ("auto", "30" or "60").
//
// The FPS counter (Settings > Graphics, "FPS Counter", in the Resolution row's place): On or Off,
// the frame counter in the corner (app/fps_overlay). Remembered as port-fpscounter.txt ("on", "off").
//
// Depth of field (Settings > Graphics, "Depth of Field", in the Full Screen row's place): On (slow)
// or Off (render/dof.h). Remembered as port-dof.txt ("on", "off").
#pragma once

struct lua_State;

namespace tt {

enum FrameRateChoice { kFrameRateAuto = 0, kFrameRate30 = 30, kFrameRate60 = 60 };

// the current choice (any thread)
int frame_rate_choice();
// a new choice; `remember`: also written to the save folder
void frame_rate_choose(int choice, bool remember);
// at start: the choice remembered in the save folder, `fallback` when there is none
void frame_rate_load(int fallback);
const char *frame_rate_name(int choice);   // "Auto", "30", "60"

// the frame counter shown (any thread); a new state (`remember`: written to the save folder); at
// start: the remembered one, `fallback` when there is none
bool fps_counter_shown();
void fps_counter_choose(bool on, bool remember);
void fps_counter_load(bool fallback);

// depth of field chosen (any thread); a new choice (`remember`: written to the save folder); at
// start: the remembered one, `fallback` (the platform's default) when there is none
bool depth_of_field_chosen();
void depth_of_field_choose(bool on, bool remember);
void depth_of_field_load(bool fallback);

// load_hook: menusettings.lua as loaded (a function on the top of the stack) - replaced by one that
// runs it and then puts the port's rows (Frame Rate, FPS Counter, Depth of Field) into the menu
// its MenuSettings makes
void port_menu_wrap(lua_State *L, const char *filename);

}  // namespace tt
