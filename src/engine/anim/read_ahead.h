// Reading chores and their animations ahead, on a thread of its own (a dialog's read-ahead,
// DialogSystem::preload_dialog). Done in one go inside the script call that asked for it, the beach's
// arrival stood still for 17 s on the Vita (1,582 animations; play5 log, 2026-12-21). Here a
// low-priority thread on the update's cores reads one chore at a time when they are idle; whatever
// is played before it was read is read then, as without the read-ahead.
//
// The caches shared by the threads are filled (load_chore_anims, load_chore_lookats, load_clip: anim/mixer.h, resource.h
// shared_cached), and what the world, the sound and the subtitles keep of a chore is made ready for them (scene/chore_ready.h).
// Below 40 MB of free C heap it waits; at a location change (flush_anim_caches) what the last location
// queued is dropped (the rest: when used), the new one's is read after it.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace tt {

class ResourceSystem;

// queue these chores (lower-case names); `what` names them in the log (the dialog). first: before those waiting there
void read_ahead_queue(ResourceSystem &res, const std::string &what, std::vector<std::string> chores, bool first = false);

// something else to read on that thread, before the chores waiting there (a location's music:
// sound/sound_system.cpp). It must not touch what the game or the drawing use: they look for its result.
// last: when no chore and no other job waits there
void read_ahead_job(ResourceSystem &res, std::function<void()> job, bool last = false);

// whether there is such a thread to be had (it is started if it does not run yet)
bool read_ahead_thread();

// animations by name, on that thread, before the chores waiting there: a mood's mouth shapes, a dozen files of one frame
// each (dialog/lipsync.cpp). Nothing when it is switched off
void read_ahead_clips(ResourceSystem &res, std::vector<std::string> clips);

// While one is held, the thread reads nothing, and what was queued before the current location's
// loading began is dropped: for flush_anim_caches (it needs every other reader of the caches still).
struct ReadAheadHold {
    ReadAheadHold();
    ~ReadAheadHold();
    ReadAheadHold(const ReadAheadHold &) = delete;
    ReadAheadHold &operator=(const ReadAheadHold &) = delete;
};

// the chores that still wait to be read (while a ReadAheadHold is held: the current location's): what they use is wanted soon, and must not
// go because it was last used long ago (flush_anim_caches)
std::vector<std::string> read_ahead_waiting();

// What the game's files name is read ahead too, not only what a dialog lists: the chores in the text of a place's scripts,
// of the place itself and of a dialog, and those that a chore gives somebody (an idle, the moods of a style guide).
// named-ahead-off.txt in the data folder, or TOMI_NO_NAMED_AHEAD=1: not, as before
bool read_ahead_named();
// (the background thread) the files of a kind that a file's text names: every word of it that is the name of one, with or
// without its ending (".chore") behind it. Not the interface's ("ui_..."): they are all read once
void names_in_text(ResourceSystem &res, const std::vector<uint8_t> &text, const char *ending, std::vector<std::string> &out);

// the interface's own chores - the inventory's, the map's, the menu's: read ahead once, while the title menu is up (game_main), and kept:
// opening the inventory had to read four of them again after each flush, 0.1 - 0.2 s on the Vita (play8). TOMI_NO_INTERFACE_AHEAD=1: read at
// the first dialog, and they go as all others, as before
bool interface_chore(const std::string &name);
void read_ahead_interface(ResourceSystem &res);

// the switch: read-ahead-inline.txt in the data folder (or TOMI_READ_AHEAD_INLINE) - read in the
// script call, as before
bool read_ahead_inline();

}  // namespace tt
