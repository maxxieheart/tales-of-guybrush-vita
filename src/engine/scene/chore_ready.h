// What the game makes of a chore when it starts: its keyed values (ChoreData), its sounds, its lines. Each of the three read the file
// and took it apart for itself, in the frame in which the chore started, beside its length and the bone animations': a line of
// a talk stood still for it on the Vita - "dialog" 49 - 124 ms, "sound" 27 - 110 ms (play7, 2026-12-23), for one to three chores.
//
// The background thread (anim/read_ahead.h) takes every chore that a talk names apart anyway. It makes the three from the
// same reading, and the game takes them over when the chore starts. What is not here - not read yet, or named by no talk - the game makes
// then, with the same functions (make_chore_data, make_chore_sounds, make_chore_lines). What nobody took goes at a location change.
// TOMI_NO_READY_CHORES=1, or ready-chores-off.txt in the data folder: as before.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "dialog/subtitle.h"
#include "scene/world.h"
#include "sound/sound_system.h"

namespace tt {

class ResourceSystem;

// the background thread's (chore: its lower-case name): the chore and those played inside it.
// named: what their values give somebody, chores and animations (lower case): an idle ("Walk Animation - Idle": in the
// sword fight on deck in chapter 2 the way both stand, Winslow at the wheel), the moods of the style guide that they set
void ready_chore_make(ResourceSystem &res, const std::string &chore, std::vector<std::string> *named = nullptr);

// The game made this chore itself (it began before the background thread came to it: the scene that a place opens with): what its
// values name is read ahead all the same
void chore_names_ahead(ResourceSystem &res, const ChoreData &d);

// The game's: true: handed over, once each. false: not here - the game makes it itself, and the background thread need not any more.
bool ready_chore_data(const std::string &chore, std::unique_ptr<ChoreData> &out);
bool ready_chore_sounds(const std::string &chore, std::vector<SoundSystem::ChoreSound> &out);
bool ready_chore_lines(const std::string &chore, std::vector<SubtitleSystem::Line> &out);

// The pictures that the chores made ready since the last call put in place of others (lower case): the drawing loads those that it does
// not have, before they are shown (Renderer::load_later)
std::vector<std::string> ready_chore_pictures();

// a location change (flush_anim_caches, the background thread held): what was made before `epoch` and not taken goes
void ready_chores_flush(uint32_t epoch);

}  // namespace tt
