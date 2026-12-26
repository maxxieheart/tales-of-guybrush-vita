// The drawing's copy of a frame (docs/frame-snapshot.md): the game's World copied (WorldMirror)
// together with what the renderer reads beside it - the walk clocks, the lip sync's mouth shapes,
// the subtitle texts and their progress. take() runs after an update, while neither the update
// nor the drawing runs; the renderer (made on world()) then reads only this copy, and the next
// update can run meanwhile.
#pragma once

#include <map>
#include <string>
#include <utility>
#include <vector>

#include "dialog/dialog_manager.h"
#include "dialog/lipsync.h"
#include "profile.h"
#include "render/renderer.h"
#include "scene/footsteps.h"
#include "scene/world_mirror.h"
#include "script/script_manager.h"

namespace tt {

std::string dialog_item_text(ScriptManager &m, const std::string &dlg, const std::string &item);

class DrawCopy {
public:
    DrawCopy(World &live, ResourceSystem &res) : mirror_(live, res) {}
    World &world() { return mirror_.world(); }
    WorldMirror &mirror() { return mirror_; }

    // the renderer's links to the game, to this copy (once, after the renderer is made on world())
    void bind(Renderer &ren) {
        ren.text_lookup = [this](const std::string &d, const std::string &i) {
            auto it = items_.find({d, i});
            return it != items_.end() ? it->second : std::string();
        };
        ren.text_progress = [this](const std::string &a) {
            auto it = progress_.find(a);
            return it != progress_.end() ? it->second : -1.0f;
        };
        ren.set_lipsync(&lipsync_);
    }

    // the live game into the copy (after sm.update; nothing else running). `check`: the copy then
    // compared with the live game (WorldMirror::check, before the texts are asked: that may load
    // property sets) - the differences are returned
    int take(ScriptManager &sm, Renderer &ren, bool check = false) {
        mirror_.sync();
        const int bad = check ? mirror_.check(5) : 0;
        const uint64_t t0 = profile_now_us();
        walks_.clear();
        for (const auto &s : footstep_system(sm).states()) walks_[s.first] = {s.second.time, s.second.contribution};
        ren.set_clocks(sm.total_time(), &walks_);
        DialogSystem &dlg = dialog_system(sm);
        lipsync_.copy_entries(dlg.subtitles.lipsync);
        // the texts draw_texts will ask for (the copy's text agents), answered by the live game now
        ren.text_queries(q_items_, q_agents_);
        // (a dialog item's text does not change but with the game language: answers kept till then)
        if (dlg.store.lang_gen() != lang_gen_) { items_.clear(); lang_gen_ = dlg.store.lang_gen(); }
        for (const auto &q : q_items_)
            if (!items_.count(q)) items_[q] = dialog_item_text(sm, q.first, q.second);
        progress_.clear();
        for (const auto &a : q_agents_) progress_[a] = dlg.subtitles.display_progress(a);
        profile_add("snap texts", profile_now_us() - t0);   // (the clocks, lip sync and texts)
        return bad;
    }

private:
    WorldMirror mirror_;
    std::map<std::string, Renderer::WalkClock> walks_;
    LipSyncSystem lipsync_;
    std::map<std::pair<std::string, std::string>, std::string> items_;
    int lang_gen_ = 0;   // (DialogStore::lang_gen the answers are of)
    std::map<std::string, float> progress_;
    std::vector<std::pair<std::string, std::string>> q_items_;
    std::vector<std::string> q_agents_;
};

}  // namespace tt
