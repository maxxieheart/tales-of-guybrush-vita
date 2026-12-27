// The chapters on the card. Each is a game of its own, as on the PC: its archives and its MonkeyIsland10<n>.exe (for the
// scripts' key) in a folder of its own, its saved games in another. With one there the game starts at once, as before;
// with several the player chooses first - the main menu's wooden frame with each chapter's own title in it.
#pragma once

#include <string>
#include <vector>

namespace tt {

struct Episode {
    int number = 1;             // 1 - 5
    std::string data, saves;    // folders
    std::string exe;            // the name of its exe
};

// The chapters whose exe is there: chapter 1 in `data` (ux0:data/tomi_pc) with its saved games in `saves`, the others in
// the folders of the same names with the chapter's number behind (tomi_pc2 ... tomi_pc5)
std::vector<Episode> find_episodes(const std::string &data, const std::string &saves);

// Lets the player choose, beginning with all[first]: d-pad, stick or the shoulder buttons to go from one to the next, a tap
// or CROSS on the one in the middle to start it. Returns its place in `all`; -1: the player leaves (CIRCLE; the window closed).
// Leaves the platform's data folder changed.
int choose_episode(const std::vector<Episode> &all, int first);

// The archive with a chapter's pictures (4_MonkeyIsland10<n>_pc_tx.ttarch), "": none. Changes the platform's data folder to
// that chapter's.
std::string picture_archive(const Episode &e);

}  // namespace tt
