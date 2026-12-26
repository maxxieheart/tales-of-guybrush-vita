#include "dialog/dialog_manager.h"

#include "anim/read_ahead.h"

#include <algorithm>
#include <cstring>
#include <cctype>
#include <cstdlib>
#include <set>
#include <vector>

#include "platform.h"
#include "resource.h"
#include "scene/style.h"
#include "scene/world.h"
#include "script/script_manager.h"

extern "C" {
#include "lua.h"
}

namespace tt {

namespace {
// Random::RandomInt(0, n - 1) (the port's RandomInt uses rand() too, until the original generator)
int random_below(int n) { return n > 0 ? rand() % n : 0; }
}  // namespace

// ---- item state and exchanges ----------------------------------------------------------------

// DialogBaseInstance<DialogItem>::GetProps + DialogItemInstance::CheckForFirstTime 0x29caac:
// the first time (no state yet) the shuffle state is reset and the item made visible
DialogSystem::ItemState &DialogSystem::state(const DialogResource &res, const DialogElem &item) {
    std::string key = res.name + ":" + std::to_string(item.id);
    auto it = states_.find(key);
    if (it != states_.end()) return it->second;
    ItemState &st = states_[key];
    st.current = 0;   // "dlg current exchange index" before anything set it (assumed 0)
    st.visible = true;
    return st;
}

// DialogExchange::IsInstanceVisible 0x28d3b8: its Rule's conditions, if it has one
bool DialogSystem::exchange_visible(const DialogResource &res, int ex_id, ScriptManager &sm) {
    const DialogElem *ex = res.exchange(ex_id);
    if (!ex) return false;
    return !ex->has_rule || logic.test(ex->rule, sm.world());
}

// DialogItemInstance::GetCurrentExchangeIndex 0x29c7e8: -1 for an item without exchanges
int DialogSystem::current_exchange(const DialogResource &res, const DialogElem &item) {
    if (item.exchanges.empty()) return -1;
    return state(res, item).current;
}

int DialogSystem::visible_exchanges(const DialogResource &res, const DialogElem &item, ScriptManager &sm) {
    int n = 0;
    for (int ex : item.exchanges) n += exchange_visible(res, ex, sm);
    return n;
}

// DialogItemInstance::ResetShufflePlayedState 0x29c2a4 (playback modes 3-5 only): every
// exchange unplayed, then a random first one - mode 4 among the visible ones but the last;
// modes 3 / 5 among the visible ones but `except` (with one visible exchange: any)
void DialogSystem::reset_shuffle(const DialogResource &res, const DialogElem &item, int except, ScriptManager &sm) {
    ItemState &st = state(res, item);
    int vis = visible_exchanges(res, item, sm), mode = item.playback_mode, n = (int)item.exchanges.size();
    if (vis <= 0 || mode < 3 || mode > 5 || n <= 0) return;
    st.played.clear();
    std::vector<int> cand;
    if (mode == 4) {
        for (int i = 0; i < n - 1; i++)
            if (exchange_visible(res, item.exchanges[i], sm)) cand.push_back(i);
        play_shuffled(st, cand.empty() ? n - 1 : cand[random_below((int)cand.size())]);
    } else {
        for (int i = 0; i < n; i++) {
            if (i == except && vis >= 2) continue;
            if (vis == 1 || exchange_visible(res, item.exchanges[i], sm)) cand.push_back(i);
        }
        if (!cand.empty()) play_shuffled(st, cand[random_below((int)cand.size())]);
    }
}

// DialogItemInstance::AdvanceToNextExchange 0x29cae0, by mPlaybackMode:
//   0 the next visible exchange, wrapping round;  1 the next visible one, stopping at the end;
//   2 as 1, then the item hides;  3 shuffle (a random unplayed one; all played: start over);
//   4 shuffle all but the last, then the last;  5 shuffle once, then the item hides.
// true if it moved to a visible exchange.
bool DialogSystem::advance(const DialogResource &res, const DialogElem &item, ScriptManager &sm) {
    ItemState &st = state(res, item);
    int n = (int)item.exchanges.size(), cur = current_exchange(res, item), next = cur + 1;
    if (n < 1) return false;
    int vis = visible_exchanges(res, item, sm);
    auto visible = [&](int i) { return exchange_visible(res, item.exchanges[i], sm); };
    auto free_indices = [&](int last) {
        std::vector<int> f;
        for (int i = 0; i <= last; i++) if (!st.played.count(i)) f.push_back(i);
        return f;
    };
    const int kMaxTries = 1000;   // the original loops until it finds one; a guard against data that never does
    switch (item.playback_mode) {
    case 0:
        for (int tries = 0, i = next; tries < n; tries++, i++) {
            if (i >= n) i = 0;
            if (visible(i)) { st.current = i; return true; }
        }
        return false;
    case 1:
    case 2:
        for (int i = next; i < n; i++) {
            st.current = i;
            if (visible(i)) return true;
        }
        if (item.playback_mode == 2) st.visible = false;
        return false;
    case 3:
        if (vis <= 0) return false;
        for (int tries = 0; tries < kMaxTries; tries++) {
            std::vector<int> f = free_indices(n - 1);
            if (f.empty()) reset_shuffle(res, item, cur, sm);
            else play_shuffled(st, f[random_below((int)f.size())]);
            if (visible(st.current)) break;
        }
        return true;
    case 4: {
        int last = n - 1;
        if (n == 1 || cur == last) {
            play_shuffled(st, last);
            return visible(last);
        }
        if (vis < 1) return false;
        for (int tries = 0; tries < kMaxTries; tries++) {
            std::vector<int> f = free_indices(n - 2);
            if (f.empty()) break;
            play_shuffled(st, f[random_below((int)f.size())]);
            if (visible(st.current)) return true;
        }
        play_shuffled(st, last);
        return visible(last);
    }
    case 5:
        for (int tries = 0; tries < kMaxTries; tries++) {
            std::vector<int> f = free_indices(n - 1);
            if (f.empty()) break;
            play_shuffled(st, f[random_below((int)f.size())]);
            if (visible(st.current)) return true;
        }
        st.visible = false;
        return false;
    default:
        return false;
    }
}

// DialogItemInstance::EnsureCurrentExchangeVisible 0x29d794
bool DialogSystem::ensure_current_exchange_visible(const DialogResource &res, const DialogElem &item, ScriptManager &sm) {
    int n = (int)item.exchanges.size(), cur = current_exchange(res, item);
    if (n < 1 || cur >= n || cur < 0) return false;
    if (exchange_visible(res, item.exchanges[cur], sm)) return true;
    return advance(res, item, sm);
}

// DialogItemInstance::IsVisible 0x29e08c: "dlg visible", the current exchange (moved on to a
// visible one if needed), the dependent branch (DialogBase::TestDependentVisBranch - for items
// in branches; taken as passing) and the item's Rule
// DialogItemInstance::CheckForFirstTime 0x29caac (every new DialogItemInstance): the first time
// the item has no state, its shuffle state is reset and it is made visible
void DialogSystem::touch(const DialogResource &res, const DialogElem &item, ScriptManager &sm) {
    if (states_.count(res.name + ":" + std::to_string(item.id))) return;
    ItemState &st = state(res, item);
    reset_shuffle(res, item, -1, sm);
    st.visible = true;
}

bool DialogSystem::item_visible(const DialogResource &res, const DialogElem &item, ScriptManager &sm) {
    touch(res, item, sm);
    bool visible = state(res, item).visible;
    bool exchanges_ok = item.exchanges.empty() ? true : ensure_current_exchange_visible(res, item, sm);
    bool res_ok = visible && exchanges_ok;
    if (item.has_rule) res_ok = logic.test(item.rule, sm.world()) && res_ok;
    return res_ok;
}

const DialogElem *DialogSystem::solo_item(const DialogResource &res, const std::string &name, bool test_visible, ScriptManager &sm) {
    for (const DialogElem *e : res.solo_items_named(name))
        if (!test_visible || item_visible(res, *e, sm)) return e;
    return nullptr;
}

// ---- engine -> script ------------------------------------------------------------------------

// Callbacks<int> with a LUAFunction (LUAFunction::Call 0x37352c): the function with the value,
// as a thread (ScriptManager::Execute)
void DialogSystem::callback(Callback c, int64_t arg, ScriptManager &sm) {
    const std::string &fn = callbacks_[c];
    lua_State *L = sm.state();
    if (fn.empty() || !L) return;
    lua_getglobal(L, fn.c_str());
    if (!lua_isfunction(L, -1)) { lua_pop(L, 1); return; }
    int f = lua_gettop(L);
    lua_pushnumber(L, (lua_Number)arg);
    sm.create_thread(L, f);
    lua_settop(L, 0);
}

// DialogBaseInstance::RunScript 0x2a00cc: a non-empty script runs as a thread
void DialogSystem::run_script(const std::string &code, ScriptManager &sm) {
    if (!code.empty()) sm.execute(code);
}

// ---- instances -------------------------------------------------------------------------------

// World::preload_chore for every chore a dialog resource names, once per resource - and once more after a location change that
// threw the animations away (flush_anim_caches): back at the docks each line and remark read its own again when it came
void DialogSystem::preload_dialog(const std::string &res) {
    if (!sm_) return;
    uint32_t &at = preloaded_[lower(res)];
    const uint32_t gen = g_cache_gen.load(std::memory_order_relaxed);
    if (at == gen) return;
    at = gen;
    const DialogResource *d = store.resource(res);
    if (!d) return;
    const uint64_t t0 = plat_ticks_us();
    std::set<std::string> chores;
    auto take = [&](const DialogElem &e) {
        if (!e.chore.empty()) chores.insert(lower(e.chore));
        if (!e.bg_chore.empty()) chores.insert(lower(e.bg_chore));
    };
    for (const auto &e : d->dialogs) take(e);
    for (const auto &e : d->solo_items) take(e);
    for (const auto &kv : d->exchanges) take(kv.second);
    for (const auto &kv : d->items) take(kv.second);
    for (const auto &kv : d->branches) take(kv.second);
    // and the chores its scripts name (an exchange of demo.dlg sets LeChuckDemon's deck idle,
    // adv_demo_lechuckvoodoomonkeysfaceguybrush.chore, at the opening's end: read then, it made
    // that frame the longest of the end - with the autosave): every "<name>.chore" in the file
    // (read_ahead_named: by the background thread, below)
    if (!read_ahead_named()) {
        std::vector<uint8_t> raw;
        if (sm_->world().resources().load(res, raw)) {
            static const char tail[] = ".chore";
            for (size_t i = 0; i + 6 <= raw.size(); i++) {
                if (memcmp(raw.data() + i, tail, 6) != 0) continue;
                size_t b = i;
                while (b > 0) {
                    const char c = (char)raw[b - 1];
                    if (!(isalnum((unsigned char)c) || c == '_' || c == '-')) break;
                    b--;
                }
                if (b < i) chores.insert(lower(std::string((const char *)raw.data() + b, i + 6 - b)));
            }
        }
    }
    // and what the people here do while the player chooses a line: their "User Idle 1" - "User Idle 5" (scene/style.cpp)
    static const uint64_t kGuide = crc64("Style Guide");
    for (const auto &s : sm_->world().scenes()) {
        if (s->hidden) continue;
        auto &sets = sm_->world().props();
        for (const auto &a : s->agents) {
            if (!a->props || !a->props->find(kGuide, sets)) continue;
            for (int i = 1; i <= 5; i++) {
                const PropertySet::Key *k = a->props->find(crc64("User Idle " + std::to_string(i)), sets);
                if (k && k->value.s.size() > 6 && lower(k->value.s).compare(k->value.s.size() - 6, 6, ".chore") == 0) chores.insert(lower(k->value.s));
            }
        }
    }
    // ... while the C heap has room: a location's dialog names every action's chores (the dock's and
    // the player's own dialog, hundreds of clips) and the Vita's heap ran out at the dock (2026-12-18:
    // 109 of 136 MB used, a texture's few MB found no room). Below 40 MB left, the rest is read when used.
    if (!read_ahead_inline()) {   // (on a thread of its own: anim/read_ahead.h)
        plat_log(PLAT_LOG_INFO, "preload %s: %zu chores to read in the background", res.c_str(), chores.size());
        ResourceSystem &rs = sm_->world().resources();
        read_ahead_queue(rs, res, std::vector<std::string>(chores.begin(), chores.end()));
        if (read_ahead_named()) {
            ResourceSystem *r = &rs;
            read_ahead_job(rs, [r, res, had = std::move(chores)] {
                std::vector<uint8_t> raw;
                std::vector<std::string> more;
                if (r->load(res, raw)) names_in_text(*r, raw, ".chore", more);
                more.erase(std::remove_if(more.begin(), more.end(), [&](const std::string &n) { return had.count(n) != 0; }), more.end());
                read_ahead_queue(*r, res, std::move(more));
            });
            // (a place's own dialog, env_<place>.dlg: the talks there - in chapter 2 "adv_islandSpinner.scene" does not say that they are
            // spinnerCayCity_guybrush_<person>.dlg)
            const std::string n = lower(res);
            if (n.size() > 8 && n.compare(0, 4, "env_") == 0) read_talks_of(rs, n.substr(4, n.size() - 8));
        }
        return;
    }
    int clips = 0;
    size_t done = 0;
    for (const auto &c : chores) {
        if (plat_heap_free() < ((size_t)40 << 20)) break;
        clips += sm_->world().preload_chore(c);
        done++;
    }
    plat_log(PLAT_LOG_INFO, "preload %s: %zu chores, %d animations read in %.0f ms%s", res.c_str(), done, clips,
             (plat_ticks_us() - t0) / 1000.0, done < chores.size() ? " (stopped: the memory is short - the rest when used)" : "");
}

int DialogSystem::run(const std::string &res, const std::string &name, const std::string &branch) {
    const DialogResource *d = store.resource(res);
    if (!d) return -1;
    // the first time a dialog resource runs, every chore it names is read ahead (World::
    // preload_chore): the Vita stalled 0.5 - 1.3 s the first time an action on the deck
    // played (its animations read from the archive then; the monkey coffin: pose layers 110 ms a
    // frame for a second). The opening starts demo.dlg under the loading screen. no-preload.txt in
    // the data folder / TOMI_NO_PRELOAD=1: off.
    static const bool no_preload = [] {
        if (getenv("TOMI_NO_PRELOAD")) return true;
        PlatFile *f = plat_file_open("no-preload.txt");
        if (f) plat_file_close(f);
        return f != nullptr;
    }();
    if (!no_preload && sm_) {
        // the first read-ahead (the opening, under the loading screen) also takes the player's own
        // dialog (Game_GetPlayerDialog: guybrush.dlg) - read on its first use instead, it held the
        // recipe's close-up 233 ms on the PC (196 ms of it the read-ahead), the Vita longer
        preload_dialog(res);
        if (const uint32_t gen = g_cache_gen.load(std::memory_order_relaxed); player_ahead_ != gen) {
            player_ahead_ = gen;
            lua_State *L = sm_->state();
            const int top = lua_gettop(L);
            lua_getglobal(L, "Game_GetPlayerDialog");
            if (lua_isfunction(L, -1) && lua_pcall(L, 0, 1, 0) == 0) {
                std::string pd;
                if (ScriptObj *o = sm_->object_at(L, -1)) { if (o->kind == ScriptObj::ResourceObj) pd = o->name; }
                else if (lua_type(L, -1) == LUA_TSTRING) pd = lua_tostring(L, -1);
                if (!pd.empty() && pd.find('.') == std::string::npos) pd += ".dlg";
                if (!pd.empty()) preload_dialog(pd);
            }
            lua_settop(L, top);
            // and the interface's own chores (94, half a megabyte): the map's took 17 of the 53 million instructions of its opening
            ResourceSystem *r = &sm_->resources();
            if (!read_ahead_inline()) read_ahead_job(*r, [r] {
                read_ahead_queue(*r, "the interface", r->names("ui_", ".chore"));
                if (read_ahead_named()) for (const std::string &n : r->names("ui_", ".dlg")) load_dialog(*r, n);
            });
        }
    }
    const DialogElem *dlg = d->dialog(name), *solo = d->solo_item(name);   // GetSoloItem(name, false)
    if (!dlg == !solo) {
        plat_log(PLAT_LOG_WARN, "DialogRun: %s in %s is %s", name.c_str(), res.c_str(),
                 dlg ? "both a dialog and a solo item" : "neither a dialog nor a solo item");
        return -1;
    }
    // GenerateNextInstanceID 0x2a2c88: the next id no instance uses
    while (running_.count(next_id_) || pending_.count(next_id_)) next_id_ = next_id_ == 0x7fffffff ? 1 : next_id_ + 1;
    int id = next_id_++;
    auto in = std::make_unique<Instance>();
    in->id = id;
    in->res = d->name;
    in->name = name;
    in->branch = branch;
    in->solo = solo != nullptr;
    in->dres = d;
    if (!in->solo) {
        // one dialog at a time: the running one stops, a queued one is replaced
        if (running_.count(current_dialog_)) stop(current_dialog_);
        for (auto it = pending_.begin(); it != pending_.end();)
            it = it->second->solo ? std::next(it) : pending_.erase(it);
    }
    pending_[id] = std::move(in);
    return id;
}

bool DialogSystem::exists(int id) const { return running_.count(id) || pending_.count(id); }

bool DialogSystem::solo_running(int id) const {
    auto it = running_.find(id);
    // luaDialogIsSoloItemRunning 0x35fcdc: GetSoloInstance or IsPendingSoloItemInstance. A solo
    // dialog's begin callback (start: DlgBegin before RunSoloItem) runs before its item exists - the
    // item is still pending then, and dialog.lua:273 asks just there: true stops the background
    // chatter (DialogStop 2..7 in the real game, oracle combine.txt); the port said false
    if (it != running_.end()) return it->second->solo && (it->second->solo_item || !it->second->finished);
    auto p = pending_.find(id);
    return p != pending_.end() && p->second->solo;
}

bool DialogSystem::active() const { return !running_.empty() || !pending_.empty(); }

// DialogInstance::GetActiveBranch: the top branch of the running dialog
DialogSystem::BranchRun *DialogSystem::active_branch(int id) const {
    auto it = running_.find(id);
    if (it == running_.end()) return nullptr;
    auto d = it->second->dialogs.find(it->second->active);
    if (d == it->second->dialogs.end() || d->second.stack.empty()) return nullptr;
    return d->second.stack.back().get();
}

bool DialogSystem::jump_to_branch(int id, const std::string &branch) {
    if (id == -1) id = current_dialog_;
    BranchRun *b = branch.empty() ? nullptr : active_branch(id);
    if (!b) return false;
    b->pending_jump = branch;
    return true;
}

// DialogInstance::GetActiveDlgItemInstance: the solo item, or the active branch's item
int DialogSystem::exchange_controller(int id) const {
    auto it = running_.find(id);
    if (it == running_.end()) return 0;
    if (it->second->solo_item) return it->second->solo_item->chore;
    BranchRun *b = active_branch(id);
    return b && b->item ? b->item->chore : 0;
}

// StopDialog: a running instance exits (retired at the next PeriodicCall), a queued one goes
bool DialogSystem::stop(int id) {
    auto it = running_.find(id);
    if (it != running_.end()) { it->second->finished = true; return true; }
    return pending_.erase(id) != 0;
}

void DialogSystem::delete_all(ScriptManager &sm) {
    if (running_.empty() && pending_.empty()) return;
    plat_log(PLAT_LOG_INFO, "dialogs: %zu running, %zu queued ended (the scenes closed for a new location)",
             running_.size(), pending_.size());
    for (auto &kv : running_) {
        int c = exchange_controller(kv.first);
        stop_chore(c, sm);
        kv.second->finished = true;   // (retired, its subtitles ended, at the next update)
    }
    pending_.clear();
}

void DialogSystem::stop_all() {
    for (auto &kv : running_) kv.second->finished = true;
    pending_.clear();
}

void DialogSystem::reset() {
    running_.clear();
    pending_.clear();
    states_.clear();
    current_dialog_ = -1;
    logic.reset();
    subtitles.reset();
    chore_dialog_.clear();
}

std::vector<DialogSystem::SavedItem> DialogSystem::saved_items() const {
    std::vector<SavedItem> out;
    for (const auto &kv : states_) {
        SavedItem it;
        it.key = kv.first;
        it.current = kv.second.current;
        it.visible = kv.second.visible;
        it.played.assign(kv.second.played.begin(), kv.second.played.end());
        it.used.assign(kv.second.used.begin(), kv.second.used.end());
        out.push_back(std::move(it));
    }
    return out;
}

void DialogSystem::restore_items(const std::vector<SavedItem> &items) {
    states_.clear();
    for (const auto &it : items) {
        ItemState &st = states_[it.key];
        st.current = it.current;
        st.visible = it.visible;
        st.played.insert(it.played.begin(), it.played.end());
        st.used.insert(it.used.begin(), it.used.end());
    }
}

void DialogSystem::stop_chore(int &controller, ScriptManager &sm) {
    if (controller) {
        if (Controller *c = sm.world().find_controller(controller)) c->playing = false;
        controller = 0;
    }
}

// A dialog that is told to stop (DialogStop, another dialog starting, a new location) is retired without going
// through its items' and branches' exits, which stop these: they loop until stopped, and held the characters
// for good. TOMI_KEEP_OLD_CHORES=1: as before.
void DialogSystem::stop_backgrounds(Instance &in, ScriptManager &sm) {
    static const bool keep = getenv("TOMI_KEEP_OLD_CHORES") != nullptr;
    if (keep) return;
    auto end = [&](int &controller) {
        if (!controller) return;
        if (const Controller *c = sm.world().find_controller(controller); c && c->playing)
            plat_log(PLAT_LOG_DEBUG, "dialog %d (%s) stopped: its background chore %s ends", in.id, in.name.c_str(), c->chore.c_str());
        stop_chore(controller, sm);
    };
    if (in.solo_item) end(in.solo_item->bg_chore);
    for (auto &kv : in.dialogs) {
        end(kv.second.bg_chore);
        for (auto &b : kv.second.stack) {
            end(b->bg_chore);
            if (b->item) end(b->item->bg_chore);
        }
    }
}

// ---- items -----------------------------------------------------------------------------------

// DialogItemInstance::Run 0x29e8bc
void DialogSystem::run_item(Instance &in, ItemRun &r, ScriptManager &sm) {
    const DialogResource &res = *in.dres;
    const DialogElem &item = *r.item;
    r.ran = (flags_ & 2) != 0;         // DialogSetBCItemExecuteBehavior: counts as run even if hidden
    r.exchange_started = false;
    if (!item_visible(res, item, sm)) { complete(in, r, sm); return; }
    r.ran = true;
    callback(ItemBegin, in.id, sm);
    in.show_subtitles = item.spoken;
    if (!item.bg_chore.empty()) {                                   // RunBackgroundChore 0x2a0f98
        if (Controller *c = sm.world().play_chore(item.bg_chore)) { c->looping = true; c->anim_rank = -2; r.bg_chore = c->id; }   // loops until stopped
    }
    run_script(item.enter_script, sm);
    int idx = current_exchange(res, item);
    const DialogElem *ex = idx >= 0 && idx < (int)item.exchanges.size() ? res.exchange(item.exchanges[idx]) : nullptr;
    if (!ex) { complete(in, r, sm); return; }
    r.exchange_started = true;
    callback(ExchangeBegin, in.id, sm);
    if (!state(res, item).used.insert(ex->uid).second)              // "dlg used exchange IDs"
        callback(ExchangeRepeated, ex->uid, sm);
    run_script(ex->enter_script, sm);
    if (ex->chore.empty()) {
        // DialogUI::DisplayTempSpokenText: the exchange's text for a while (text display comes
        // with the UI) - done at once meanwhile (approximate)
        sm.note_stub("<Dialog exchange without a chore: no text display>");
        plat_log(PLAT_LOG_DEBUG, "dialog %d: %s %s (item %d) exchange %d: no chore (%zu lines)", in.id, res.name.c_str(), item.name.c_str(), item.id, idx, ex->lines.size());
        complete(in, r, sm);
        return;
    }
    plat_log(PLAT_LOG_DEBUG, "dialog %d: %s %s (item %d) exchange %d: %s", in.id, res.name.c_str(),
             item.name.c_str(), item.id, idx, ex->chore.c_str());
    // Chore::CreateInstance + PlaybackController::Play; its end calls SetGameExecutionComplete
    if (Controller *c = sm.world().play_chore(ex->chore)) {
        r.chore = c->id;
        chore_dialog_[c->id] = in.id;
    }
}

int DialogSystem::dialog_of_controller(int controller) const {
    auto it = chore_dialog_.find(controller);
    return it == chore_dialog_.end() ? -1 : it->second;
}

bool DialogSystem::shows_subtitles(int id) const {
    auto it = running_.find(id);
    return it == running_.end() || it->second->show_subtitles;
}

void DialogSystem::complete(Instance &in, ItemRun &r, ScriptManager &sm) {
    r.complete = true;
    r.chore = 0;   // the controller's end callback is removed; the chore itself plays on
    if (r.exchange_started) callback(ExchangeEnd, in.id, sm);
}

// DialogItemInstance::Exit 0x29d944: after an item that ran, the exchange's rule actions and
// exit script, its branch link (else the item's) and exit trigger, the move to the next
// exchange, the item's rule actions and exit script, then the item end callback. The
// background chore stops (StopBackgroundChoreStage1/2; the original keeps it when the next item
// has the same one).
void DialogSystem::exit_item(Instance &in, ItemRun &r, ScriptManager &sm) {
    stop_chore(r.bg_chore, sm);
    if (!r.ran) { r.finished = true; return; }
    const DialogResource &res = *in.dres;
    const DialogElem &item = *r.item;
    int idx = current_exchange(res, item);
    r.branch_link.clear();
    if (idx >= 0 && idx < (int)item.exchanges.size()) {
        if (const DialogElem *ex = res.exchange(item.exchanges[idx])) {
            if (ex->has_rule) logic.perform(ex->rule, sm.world());
            run_script(ex->exit_script, sm);
            r.branch_link = ex->branch_link;
            r.exit_trigger = ex->exit_trigger;
        }
    }
    if (r.branch_link.empty()) r.branch_link = item.branch_link;
    advance(res, item, sm);
    if (item.has_rule) logic.perform(item.rule, sm.world());
    r.finished = true;
    run_script(item.exit_script, sm);
    callback(ItemEnd, in.id, sm);
}

// the controller's end callback (SetGameExecutionComplete), then DialogItemInstance::PeriodicUpdate
void DialogSystem::update_item(Instance &in, ItemRun &r, ScriptManager &sm) {
    if (!r.complete && r.chore) {
        Controller *c = sm.world().find_controller(r.chore);
        if (!c || !c->playing) complete(in, r, sm);
    }
    if (r.complete && !r.finished) exit_item(in, r, sm);
}

// ---- dialogs and branches --------------------------------------------------------------------

// DialogInstance::InsertNewDlgDlgInstance 0x294f50 / DialogDialogInstance ctor 0x28ac24: the
// dialog's instance, made the first time with `branch` (or the one named "start") on its stack
DialogSystem::DlgRun &DialogSystem::dlg_run(Instance &in, const std::string &name, const std::string &branch) {
    std::string key = lower(name);
    auto it = in.dialogs.find(key);
    if (it != in.dialogs.end()) return it->second;
    DlgRun &d = in.dialogs[key];
    d.dialog = in.dres->dialog(name);
    if (d.dialog) {
        if (const DialogElem *b = in.dres->branch(*d.dialog, branch.empty() ? "start" : branch)) {
            d.stack.push_back(std::make_unique<BranchRun>());
            d.stack.back()->branch = b;
        }
    }
    return d;
}

void DialogSystem::dlg_start(Instance &in, DlgRun &d, ScriptManager &sm) {
    if (d.stack.empty()) { dlg_exit(d, sm); return; }
    if (d.dialog && !d.dialog->bg_chore.empty() && !d.bg_chore) {   // RunBackgroundChore
        if (Controller *c = sm.world().play_chore(d.dialog->bg_chore)) { c->looping = true; c->anim_rank = -2; d.bg_chore = c->id; }
    }
    branch_run(in, *d.stack.back(), sm);
}

void DialogSystem::dlg_exit(DlgRun &d, ScriptManager &sm) {
    stop_chore(d.bg_chore, sm);
    for (auto &b : d.stack) stop_chore(b->bg_chore, sm);
    d.stack.clear();
    d.finished = true;
}

void DialogSystem::dlg_pop(Instance &in, DlgRun &d, ScriptManager &sm) {
    if (d.stack.empty()) { dlg_exit(d, sm); return; }
    d.stack.pop_back();
    if (d.stack.empty()) dlg_exit(d, sm);
    else dlg_start(in, d, sm);
}

// After the top branch's update: an exit mode of 2 ends the dialog, another leaves the branch;
// a branch link pushes that branch (unknown name: leave), a finished branch is popped
void DialogSystem::dlg_update(Instance &in, DlgRun &d, ScriptManager &sm) {
    if (d.stack.empty()) return;
    BranchRun &b = *d.stack.back();
    branch_update(in, b, sm);
    if (d.stack.empty() || d.stack.back().get() != &b) return;
    if (b.exit_mode == 0) {
        if (b.link == 0) return;
        if (b.link == 2) {
            const DialogElem *target = d.dialog ? in.dres->branch(*d.dialog, b.link_name) : nullptr;
            if (!target) {
                plat_log(PLAT_LOG_WARN, "dialog %d: no branch %s", in.id, b.link_name.c_str());
                dlg_pop(in, d, sm);
                return;
            }
            // DialogBranchInstance::PrepForJump: the branch resumes with its choices on return
            b.link = 0;
            b.link_name.clear();
            d.stack.push_back(std::make_unique<BranchRun>());
            d.stack.back()->branch = target;
            dlg_start(in, d, sm);
            return;
        }
        dlg_pop(in, d, sm);
        return;
    }
    if (b.exit_mode == 2) dlg_exit(d, sm);
    else dlg_pop(in, d, sm);
}

// GetVisibleEnterItem 0x285460 / GetVisibleExitItem 0x2851ac: the first visible item that is not
// a fallback item (with DialogSetBCEnterItemBehavior, flag 1: the first one)
const DialogElem *DialogSystem::first_visible(const DialogResource &res, const std::vector<int> &ids, ScriptManager &sm) {
    if (flags_ & 1) return ids.empty() ? nullptr : res.item(ids[0]);
    for (int id : ids) {
        const DialogElem *it = res.item(id);
        if (it && item_visible(res, *it, sm) && !it->fallback) return it;
    }
    return nullptr;
}

// DialogBranchInstance::FallbackCategorySatisfied 0x28569c: nothing else is left in that list (1 enter items, 2 choices, 3 exit items)
bool DialogSystem::fallback_due(const DialogResource &res, const DialogElem &br, int list, ScriptManager &sm) {
    if (list == 1) return !first_visible(res, br.enter_items, sm);
    if (list == 3) return !first_visible(res, br.exit_items, sm);
    if (list != 2) return false;
    for (int id : br.items) {
        const DialogElem *it = res.item(id);
        if (it && item_visible(res, *it, sm) && !it->fallback) return false;
    }
    return true;
}

// GetFallbackEnterItem 0x285b4c / GetFallbackExitItem 0x285920
const DialogElem *DialogSystem::first_fallback(const DialogResource &res, const DialogElem &br, const std::vector<int> &ids, int list, ScriptManager &sm) {
    for (int id : ids) {
        const DialogElem *it = res.item(id);
        if (it && it->fallback && item_visible(res, *it, sm) && fallback_due(res, br, it->fallback_input ? it->fallback_input : list, sm)) return it;
    }
    return nullptr;
}

void DialogSystem::branch_item(Instance &in, BranchRun &b, const DialogElem *item, int kind, ScriptManager &sm) {
    b.item = std::make_unique<ItemRun>();   // RunItem 0x284f88
    b.item->item = item;
    b.kind = kind;
    run_item(in, *b.item, sm);
}

// DialogBranchInstance::Run 0x286084: the first time, items that ask for it get their exchange
// state reset and the branch begin callback and enter script run; then the enter item (once),
// else the visible items as choices - without any, its fallback items - and the new-choice
// callback; no choice: the branch exits
void DialogSystem::branch_run(Instance &in, BranchRun &b, ScriptManager &sm) {
    const DialogResource &res = *in.dres;
    const DialogElem &br = *b.branch;
    b.link = 0;
    if (!br.bg_chore.empty() && !b.bg_chore) {
        if (Controller *c = sm.world().play_chore(br.bg_chore)) { c->looping = true; c->anim_rank = -2; b.bg_chore = c->id; }
    }
    if (!b.reset_done) {
        for (const std::vector<int> *l : {&br.items, &br.enter_items, &br.exit_items})
            for (int id : *l) {
                const DialogElem *it = res.item(id);
                if (!it || !it->reset_on_reentry) continue;
                touch(res, *it, sm);                     // ResetItemExchangeState 0x284e04
                if (!it->exchanges.empty()) {
                    state(res, *it).current = 0;
                    reset_shuffle(res, *it, -1, sm);
                    state(res, *it).visible = true;
                }
            }
        b.reset_done = true;
    }
    if (!b.entered) {
        callback(BranchBegin, in.id, sm);
        run_script(br.enter_script, sm);
        b.entered = true;
    }
    const DialogElem *enter = first_visible(res, br.enter_items, sm);
    if (!enter) enter = first_fallback(res, br, br.enter_items, 1, sm);
    if (!b.enter_done && enter) {
        branch_item(in, b, enter, 0, sm);
        return;
    }
    b.enter_done = true;
    b.choices.clear();
    for (int id : br.items) {
        const DialogElem *it = res.item(id);
        if (it && item_visible(res, *it, sm) && !it->fallback) b.choices.push_back(it);
    }
    if (b.choices.empty())
        for (int id : br.items) {
            const DialogElem *it = res.item(id);
            if (it && it->fallback && item_visible(res, *it, sm) && fallback_due(res, br, it->fallback_input ? it->fallback_input : 2, sm)) b.choices.push_back(it);
        }
    if (b.choices.empty()) { branch_exit(in, b, sm); return; }
    callback(NewChoice, in.id, sm);                      // DialogInstance::CallInputCallback
}

// DialogBranchInstance::Exit 0x285d78: the exit item (once); then the exit script (once), the
// branch end callback, and the branch is left with its exit trigger
void DialogSystem::branch_exit(Instance &in, BranchRun &b, ScriptManager &sm) {
    const DialogElem *ex = first_visible(*in.dres, b.branch->exit_items, sm);
    if (!ex) ex = first_fallback(*in.dres, *b.branch, b.branch->exit_items, 3, sm);
    if (!b.exit_done && ex) {
        branch_item(in, b, ex, 2, sm);
        return;
    }
    if (!b.exit_script_done) {
        run_script(b.branch->exit_script, sm);
        b.exit_script_done = true;
    }
    callback(BranchEnd, in.id, sm);
    stop_chore(b.bg_chore, sm);
    b.exit_mode = b.trigger;
    b.link = 1;
}

// DialogBranchInstance::PeriodicUpdate 0x286bb8: when its item has finished, the item's link
// and exit trigger decide: a trigger leaves the branch, a link jumps, otherwise the branch runs
// again (its choices) - after the exit item it is left
void DialogSystem::branch_update(Instance &in, BranchRun &b, ScriptManager &sm) {
    if (!b.item) {
        if (!b.pending_jump.empty()) {
            b.link_name = b.pending_jump;
            b.link = 2;
            b.choices.clear();
            b.pending_jump.clear();
        }
        return;
    }
    update_item(in, *b.item, sm);
    if (!b.item->finished) return;
    std::string link = b.item->branch_link;
    if (!b.pending_jump.empty()) { link = b.pending_jump; b.pending_jump.clear(); }
    b.trigger = std::max(b.item->item->exit_trigger, b.item->exit_trigger);
    b.link_name = link;
    b.link = 0;
    b.item.reset();
    b.choices.clear();
    if (b.kind == 0) b.enter_done = true;
    else if (b.kind == 2) b.exit_done = true;
    if (b.trigger == 0) {
        if (!link.empty()) b.link = 2;
        else if (b.exit_done) branch_exit(in, b, sm);
    } else {
        branch_exit(in, b, sm);
    }
    if (b.link == 0 && !b.item) {
        if (!in.finished) branch_run(in, b, sm);
        else { b.trigger = 2; branch_exit(in, b, sm); }
    }
}

// ---- the active branch's choices -------------------------------------------------------------

int DialogSystem::num_choices(int id) const {
    BranchRun *b = active_branch(id);
    return b ? (int)b->choices.size() : 0;
}

bool DialogSystem::select_choice(int id, int index, ScriptManager &sm) {
    BranchRun *b = active_branch(id);
    if (!b || index < 0 || index >= (int)b->choices.size()) return false;
    auto it = running_.find(id);
    branch_item(*it->second, *b, b->choices[index], 1, sm);   // DialogBranchInstance::SelectItem 0x2868e4
    return true;
}

// DialogItemInstance::GetItemInGameDisplayText 0x29f354: the current (visible) exchange's display
// text when it has lines (or with DialogSetAllowDispTextForEmptyExchangesBehavior) and is not
// empty, else the item's. GetFirstLineText 0x29f0e4: the current exchange's first line.
std::string DialogSystem::choice_text(int id, int index, bool first_line, ScriptManager &sm) {
    BranchRun *b = active_branch(id);
    if (!b || index < 0 || index >= (int)b->choices.size()) return "";
    const DialogResource &res = *running_.find(id)->second->dres;
    const DialogElem &item = *b->choices[index];
    World &w = sm.world();
    touch(res, item, sm);
    const DialogElem *ex = nullptr;
    if (!item.exchanges.empty() && ensure_current_exchange_visible(res, item, sm))
        ex = res.exchange(item.exchanges[current_exchange(res, item)]);
    if (first_line) {
        if (!ex || ex->lines.empty()) return "";
        auto l = res.line_lang.find(ex->lines[0]);
        return l == res.line_lang.end() ? "" : store.text(l->second, w.preferences(), w.props());
    }
    if (ex && (!ex->lines.empty() || (flags_ & 8))) {
        std::string t = store.text(ex->lang_id, w.preferences(), w.props());
        if (!t.empty()) return t;
    }
    return store.text(item.lang_id, w.preferences(), w.props());
}

std::string DialogSystem::choice_name(int id, int index) const {
    BranchRun *b = active_branch(id);
    if (!b || index < 0 || index >= (int)b->choices.size()) return "";
    return b->choices[index]->name;
}

// DialogInstance::SetActiveBranch 0x295254 -> DialogDialogInstance::SetActiveBranch 0x28b5a0:
// the dialog's branch stack becomes that one branch
void DialogSystem::set_branch(int id, const std::string &dialog, const std::string &branch) {
    if (id == -1) id = current_dialog_;
    Instance *in = nullptr;
    if (running_.count(id)) in = running_[id].get();
    else if (pending_.count(id)) in = pending_[id].get();
    if (!in) return;
    DlgRun &d = dlg_run(*in, dialog, "");
    d.stack.clear();
    if (const DialogElem *b = d.dialog ? in->dres->branch(*d.dialog, branch) : nullptr) {
        d.stack.push_back(std::make_unique<BranchRun>());
        d.stack.back()->branch = b;
    }
}

// ---- the manager -----------------------------------------------------------------------------

// DialogInstance::PeriodicUpdate 0x29443c
void DialogSystem::update(Instance &in, ScriptManager &sm) {
    if (in.finished) return;
    if (in.solo) {
        if (!in.solo_item) return;
        update_item(in, *in.solo_item, sm);
        if (in.solo_item->finished) in.finished = true;   // ClearSolo, ExitDialog
        return;
    }
    auto it = in.dialogs.find(in.active);
    if (it == in.dialogs.end()) { in.finished = true; return; }
    if (!it->second.finished) dlg_update(in, it->second, sm);
    if (it->second.finished) in.finished = true;          // ClearDialogs, ExitDialog
}

// DialogManager::ExecutePeriodic 0x2a2974 for one queued instance
void DialogSystem::start(Instance &in, ScriptManager &sm) {
    if (!in.solo) {
        current_dialog_ = in.id;
        callback(DlgBegin, in.id, sm);
        // DialogInstance::RunDialog 0x295534
        in.active = lower(in.name);
        DlgRun &d = dlg_run(in, in.name, in.branch);
        dlg_start(in, d, sm);
        if (d.finished) in.finished = true;
        return;
    }
    const DialogElem *first = in.dres->solo_item(in.name);   // GetSoloItem(name, false)
    if (!first || first->spoken) callback(DlgBegin, in.id, sm);
    // DialogInstance::RunSoloItem 0x2957e0: the first visible item of that name
    const DialogElem *item = solo_item(*in.dres, in.name, true, sm);
    if (!item) { in.finished = true; return; }
    in.solo_item = std::make_unique<ItemRun>();
    in.solo_item->item = item;
    run_item(in, *in.solo_item, sm);
}

void DialogSystem::periodic(ScriptManager &sm) {
    sm_ = &sm;
    {   // what the dialog system holds, every 600 calls (~10 s): its time grew to 73 ms a frame over
        // ~20 min of play on the Vita (the beach's chapter card) - to see what piles up
        static unsigned calls = 0;
        if (++calls % 600 == 0)
            plat_log(PLAT_LOG_INFO, "dialog system: %zu running, %zu pending, %zu chore links, %zu subtitles, %zu controllers seen, %zu controllers",
                     running_.size(), pending_.size(), chore_dialog_.size(), subtitles.count_subtitles(), subtitles.count_seen(),
                     sm.world().controllers().size());
    }
    std::vector<int> done;
    for (auto &kv : running_) {
        update(*kv.second, sm);
        if (kv.second->finished) done.push_back(kv.first);
    }
    for (int id : done) {
        bool subtitles = running_[id]->show_subtitles;
        stop_backgrounds(*running_[id], sm);
        running_.erase(id);
        if (current_dialog_ == id) current_dialog_ = -1;
        if (subtitles) callback(DlgEnd, id, sm);
        // DialogUI::EndUI: ends the instance's text display (with the UI)
    }
    // ExecutePeriodic: the queued dialog first, then the solo items
    std::vector<int> ids;
    for (auto &kv : pending_) if (!kv.second->solo) ids.push_back(kv.first);
    for (auto &kv : pending_) if (kv.second->solo) ids.push_back(kv.first);
    for (int id : ids) {
        auto it = pending_.find(id);
        if (it == pending_.end()) continue;
        std::unique_ptr<Instance> in = std::move(it->second);
        pending_.erase(it);
        Instance &ref = *in;
        running_[id] = std::move(in);
        start(ref, sm);
    }
    subtitles.periodic(*this, sm);   // Subtitle::PeriodicCall (each subtitle is a Periodic)
    for (auto it = chore_dialog_.begin(); it != chore_dialog_.end();)
        it = sm.world().find_controller(it->first) ? std::next(it) : chore_dialog_.erase(it);
}

}  // namespace tt
