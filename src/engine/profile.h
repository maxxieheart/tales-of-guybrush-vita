// Frame-time breakdown: named timers summed over a while, printed with the frame-rate line
// (src/app/game_main.cpp). Cheap enough to leave in: one clock read at each end of a section.
//   { tt::ProfileScope p("scripts"); ... }
#pragma once

#include <cstdint>
#include <string>

namespace tt {

void profile_add(const char *name, uint64_t us);
// "name ms, name ms, ..." averaged per frame over `frames`, then cleared
std::string profile_report(int frames, size_t max_entries = 40);

uint64_t profile_now_us();

// the timers since the last call (or the last profile_report), largest first, those of 1 ms and over:
// the breakdown of one long frame (game_main logs it with the frame). Called where profile_report is.
std::string profile_since_last(size_t max_entries = 12);

// a lasting copy of a name made at run time (for profile_add / ProfileScope)
const char *profile_name(const std::string &name);
// TOMI_SCRIPT_PROFILE: script threads and engine functions timed one by one
bool profile_scripts();

struct ProfileScope {
    const char *name;
    uint64_t t0;
    explicit ProfileScope(const char *n) : name(n), t0(profile_now_us()) {}
    ~ProfileScope() { profile_add(name, profile_now_us() - t0); }
};

}  // namespace tt
