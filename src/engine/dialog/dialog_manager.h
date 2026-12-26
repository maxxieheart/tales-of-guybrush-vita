// Running dialogs: DialogManager / DialogInstance / DialogItemInstance (iPad
// GameEngine/DialogManager.cpp, DialogInstance.cpp, DialogItemInstance.cpp).
//
// DialogRun queues an instance (an id); the manager's PeriodicCall, once a frame, updates the
// running instances, retires finished ones (dialog end callback) and starts the queued ones
// (dialog begin callback). An item runs one exchange per run: its enter script, the exchange's
// chore (its lines: voice, lip sync, animation), and when the chore has played, the exit
// scripts, the rules' actions and the move to the next exchange (by the item's playback mode).
// A dialog (DialogDialog) is a stack of branches (DialogDialogInstance): a branch runs its
// enter item, then offers its visible items as choices (new-choice callback; the script picks
// one with DialogSelectChoice) until an item's branch link jumps to another branch (pushed), an
// exit trigger leaves (1: back to the previous branch, 2: out of the dialog) or no choice is
// left (the exit item, then back). The scripts follow through the UI callbacks
// (DialogUISet*Callback) and DialogWait.
//
// Not here yet: fallback items (none in Ch. 1), subtitles and the text display of exchanges
// without a chore, background-chore hand-over between items, DialogContinue / JumpToBranch.
// Save games keep the items' state (saved_items), not running dialogs - as the original.
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "dialog/dialog.h"
#include "dialog/logic.h"
#include "dialog/subtitle.h"

namespace tt {

class ScriptManager;
class ResourceSystem;

class DialogSystem {
public:
    explicit DialogSystem(ResourceSystem &res) : store(res) {}

    DialogStore store;
    GameLogic logic;
    SubtitleSystem subtitles;

    // DialogUI callbacks (DialogUISet*Callback: a Lua function name, called as a thread with
    // the instance id; the exchange-repeated one gets the exchange's UID)
    enum Callback { DlgBegin, DlgEnd, BranchBegin, BranchEnd, ItemBegin, ItemEnd, ExchangeBegin,
                    ExchangeEnd, ExchangeRepeated, NewChoice, CallbackCount };
    void set_callback(Callback c, const std::string &fn) { callbacks_[c] = fn; }

    // DialogManager::RunDialog 0x2a3268: queues `name` (a dialog or a solo item) of `res`;
    // the instance id, -1 if neither (or both) exist
    int run(const std::string &res, const std::string &name, const std::string &branch);
    void periodic(ScriptManager &sm);          // DialogManager::PeriodicCall 0x2a41f8
    bool exists(int id) const;                 // GetDialogInstance 0x20a38 (running or queued)
    bool solo_running(int id) const;           // luaDialogIsSoloItemRunning 0x35fcdc
    bool active() const;                       // IsInstanceActive 0x2a218c
    int current_dialog() const { return current_dialog_; }
    // the dialog instance whose exchange started this chore controller (-1: none); the original
    // passes it through DialogManager +0x68 to LanguageResource::MetaOperation_AddToChoreInst
    int dialog_of_controller(int controller) const;
    bool shows_subtitles(int id) const;        // DialogInstance::GetShowSubtitles
    // the active branch's choices (DialogInstance::GetNumItemChoices 0x2942dc ...)
    int num_choices(int id) const;
    bool select_choice(int id, int index, ScriptManager &sm);   // 0-based (SelectItem 0x293d50)
    // ItemDisplayTextAtIndex / ItemFirstLineTextAtIndex / ItemNameAtIndex (raw text)
    std::string choice_text(int id, int index, bool first_line, ScriptManager &sm);
    std::string choice_name(int id, int index) const;
    // DialogSetBranch 0x3612d8 -> DialogInstance::SetActiveBranch 0x295254
    void set_branch(int id, const std::string &dialog, const std::string &branch);
    // luaDialogJumpToBranch 0x361c5c: the instance's (-1: the current dialog's) active branch takes
    // `branch` as its next one (DialogBranchInstance +0x48), followed when its item ends
    // (branch_update); false if there is no such branch running
    bool jump_to_branch(int id, const std::string &branch);
    void clear_state() { states_.clear(); }    // DialogClearRuntimeState (ClearAllDlgState 0x2a21dc)
    void set_flag(uint32_t f) { flags_ |= f; } // DialogManager +0x5c (DialogSet*Behavior)
    // the controller of the exchange chore the instance's item plays (0: none)
    int exchange_controller(int id) const;
    bool stop(int id);                         // StopDialog 0x2a3084
    void stop_all();                           // StopAll 0x2a3a6c
    // Scene::ShutdownAll's DialogManager::DeleteAll (every scene closed for a new location, iPad
    // 0x327c24): every running and queued dialog goes - its current line's chore stopped
    void delete_all(ScriptManager &sm);
    void reset();                              // a new game: every instance and state goes
    // The dialog state a save game keeps (the original's per-item property sets of
    // DialogManager::GetAllDlgState, saved with the other run-time property sets): per item,
    // keyed by dialog resource and item
    struct SavedItem {
        std::string key;
        int current = 0;
        bool visible = true;
        std::vector<int> played;
        std::vector<uint32_t> used;
    };
    std::vector<SavedItem> saved_items() const;
    void restore_items(const std::vector<SavedItem> &items);   // replaces every item's state

    // DialogItemInstance::IsVisible 0x29e08c (may move the item to its next visible exchange,
    // as the original does)
    bool item_visible(const DialogResource &res, const DialogElem &item, ScriptManager &sm);
    // DialogResource::GetSoloItem(name, testVisible) 0x2a6d84
    const DialogElem *solo_item(const DialogResource &res, const std::string &name, bool test_visible, ScriptManager &sm);

private:
    ScriptManager *sm_ = nullptr;          // (set by periodic: run() reads chores ahead through it)
    std::map<std::string, uint32_t> preloaded_;   // dialog resources whose chores were read ahead, and g_cache_gen then
    uint32_t player_ahead_ = 0;                   // ... the player's own dialog's
    void preload_dialog(const std::string &res);   // their chores read ahead (World::preload_chore)
    // The item's run-time state; the original keeps it in a property set per item in the
    // dialog state (DialogManager::GetAllDlgState): "dlg current exchange index", "dlg
    // visible", "dlg used exchange IDs", the shuffle-played keys "sp_<n>".
    struct ItemState {
        int current = 0;
        bool visible = true;
        std::set<int> played;          // shuffle-played exchange indices
        std::set<uint32_t> used;       // exchanges that ran (by UID)
    };
    // DialogItemInstance
    struct ItemRun {
        const DialogElem *item = nullptr;
        bool ran = false, exchange_started = false, complete = false, finished = false;
        int chore = 0, bg_chore = 0;   // controller ids
        std::string branch_link;       // set on exit: the exchange's or the item's mBranchLink
        int exit_trigger = 0;          // the exchange's mExitTrigger
    };
    // DialogBranchInstance
    struct BranchRun {
        const DialogElem *branch = nullptr;
        bool reset_done = false, entered = false, exit_script_done = false;
        bool enter_done = false, exit_done = false;
        int link = 0;                  // 0 none, 1 left (back), 2 jump to link_name
        int trigger = 0, exit_mode = 0;
        int kind = 0;                  // the item running: 0 enter item, 1 a choice, 2 exit item
        std::string link_name, pending_jump;
        std::unique_ptr<ItemRun> item;
        std::vector<const DialogElem *> choices;
        int bg_chore = 0;
    };
    // DialogDialogInstance
    struct DlgRun {
        const DialogElem *dialog = nullptr;
        std::vector<std::unique_ptr<BranchRun>> stack;
        bool finished = false;
        int bg_chore = 0;
    };
    struct Instance {
        int id = 0;
        std::string res, name, branch;
        bool solo = true;
        bool finished = false;         // ExitDialog: the manager retires it next PeriodicCall
        bool show_subtitles = true;
        const DialogResource *dres = nullptr;
        std::unique_ptr<ItemRun> solo_item;          // a solo item's instance
        std::map<std::string, DlgRun> dialogs;       // by name (lower case)
        std::string active;                          // the running dialog's name
    };

    ItemState &state(const DialogResource &res, const DialogElem &item);
    void touch(const DialogResource &res, const DialogElem &item, ScriptManager &sm);
    bool exchange_visible(const DialogResource &res, int ex_id, ScriptManager &sm);
    int current_exchange(const DialogResource &res, const DialogElem &item);
    int visible_exchanges(const DialogResource &res, const DialogElem &item, ScriptManager &sm);
    bool ensure_current_exchange_visible(const DialogResource &res, const DialogElem &item, ScriptManager &sm);
    bool advance(const DialogResource &res, const DialogElem &item, ScriptManager &sm);
    void reset_shuffle(const DialogResource &res, const DialogElem &item, int except, ScriptManager &sm);
    void play_shuffled(ItemState &st, int idx) { st.current = idx; st.played.insert(idx); }

    void start(Instance &in, ScriptManager &sm);           // ExecutePeriodic part for one instance
    void run_item(Instance &in, ItemRun &r, ScriptManager &sm);    // DialogItemInstance::Run 0x29e8bc
    void complete(Instance &in, ItemRun &r, ScriptManager &sm);    // SetGameExecutionComplete(true) 0x29bb14
    void exit_item(Instance &in, ItemRun &r, ScriptManager &sm);   // DialogItemInstance::Exit 0x29d944
    void update_item(Instance &in, ItemRun &r, ScriptManager &sm); // PeriodicUpdate 0x29df9c
    void update(Instance &in, ScriptManager &sm);          // DialogInstance::PeriodicUpdate 0x29443c

    DlgRun &dlg_run(Instance &in, const std::string &name, const std::string &branch);
    void dlg_start(Instance &in, DlgRun &d, ScriptManager &sm);    // DialogDialogInstance::Run 0x28aaf0
    void dlg_update(Instance &in, DlgRun &d, ScriptManager &sm);   // PeriodicUpdate 0x28b0f4
    void dlg_pop(Instance &in, DlgRun &d, ScriptManager &sm);      // PopAndContinue 0x28abcc
    void dlg_exit(DlgRun &d, ScriptManager &sm);                   // Exit 0x28a990
    void branch_run(Instance &in, BranchRun &b, ScriptManager &sm);     // DialogBranchInstance::Run 0x286084
    void branch_exit(Instance &in, BranchRun &b, ScriptManager &sm);    // Exit 0x285d78
    void branch_update(Instance &in, BranchRun &b, ScriptManager &sm);  // PeriodicUpdate 0x286bb8
    void branch_item(Instance &in, BranchRun &b, const DialogElem *item, int kind, ScriptManager &sm);
    const DialogElem *first_visible(const DialogResource &res, const std::vector<int> &ids, ScriptManager &sm);
    bool fallback_due(const DialogResource &res, const DialogElem &br, int list, ScriptManager &sm);
    const DialogElem *first_fallback(const DialogResource &res, const DialogElem &br, const std::vector<int> &ids, int list, ScriptManager &sm);
    BranchRun *active_branch(int id) const;
    void stop_chore(int &controller, ScriptManager &sm);
    void stop_backgrounds(Instance &in, ScriptManager &sm);
    void callback(Callback c, int64_t arg, ScriptManager &sm);
    void run_script(const std::string &code, ScriptManager &sm);

    std::string callbacks_[CallbackCount];
    std::map<int, std::unique_ptr<Instance>> running_, pending_;
    std::map<std::string, ItemState> states_;
    int current_dialog_ = -1;          // the one dialog (not solo item) that may run
    int next_id_ = 1;
    std::map<int, int> chore_dialog_;  // exchange chore controller -> dialog instance
    uint32_t flags_ = 0;               // 2 item execute, 4 background chores v2, 8 text for empty exchanges
};

// The dialog system of a script manager (api_dialog.cpp)
DialogSystem &dialog_system(ScriptManager &sm);

}  // namespace tt
