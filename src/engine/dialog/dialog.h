// Dialog and language data at run time: the parts of DialogResource (.dlg) and LanguageDatabase
// (.langdb) the script API reads. iPad GameEngine/DialogResource.cpp, LanguageDatabase.cpp,
// LanguageResourceProxy.cpp. File formats: docs/formats.md 2 (meta_dialog.cpp).
//
// Running them: dialog_manager.h; rules: logic.h. Not here yet: the .dlog (Dlg) node system.
#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "dialog/logic.h"

namespace tt {

class ResourceSystem;
class PropertySet;
class PropCache;

// One element of a dialog resource (DialogDialog / DialogItem / DialogText / DialogExchange):
// what lookups by name and running solo items need.
struct DialogElem {
    int id = 0;               // key in the resource's map of its kind
    uint32_t uid = 0;         // DialogBase::mUID
    std::string name;         // mName (compared case-insensitively, String::IsEquivalentTo)
    int lang_id = 0;          // DialogText: mLangResProxy.mLangID; DialogItem / Exchange: mDispTextProxy
    bool has_rule = false;    // DialogBase::mFlags bit 0: `rule` decides visibility, acts on exit
    Rule rule;
    std::string bg_chore;     // DialogBase::mhBackgroundChore
    std::string enter_script, exit_script;   // run as threads (DialogBaseInstance::RunScript)
    std::string branch_link;  // mBranchLink
    int exit_trigger = 0;     // mExitTrigger
    // DialogItem
    std::vector<int> exchanges;   // mExchanges: ids of DialogExchange elements
    int playback_mode = 0;    // mPlaybackMode (DialogItemInstance::AdvanceToNextExchange cases 0-5)
    bool spoken = false;      // mbSpoken: show subtitles, dialog begin / end callbacks
    bool fallback = false;    // mbFallbackModeOn: only when nothing else is left (from Ch. 3 on)
    int fallback_input = 0;   // mFallbackInput: of which list (1 enter items, 2 choices, 3 exit items; 0: its own)
    bool reset_on_reentry = false;   // mbResetCurExchangeOnBranchReEntry
    uint64_t user_data = 0;   // mUserData (a Symbol)
    // DialogExchange
    std::string chore;        // mhChore: the lines (voice, lip sync, animation)
    std::vector<int> lines;   // mElems of type 1: DialogLine ids
    // DialogDialog: mBranches; DialogBranch: mItems (the choices), mEnterItems, mExitItems
    std::vector<int> branches, items, enter_items, exit_items;
};

struct DialogResource {
    std::string name;                     // "ui_text.dlg"
    // the resource's own lists (mDialogs, mSoloItems, mTexts), in order; GetDialog / GetSoloItem /
    // GetText search these
    std::vector<DialogElem> dialogs, solo_items, texts;
    std::map<int, DialogElem> exchanges;  // every DialogExchange by id
    std::map<int, DialogElem> items;      // every DialogItem by id (solo items and branch items)
    std::map<int, DialogElem> branches;   // every DialogBranch by id
    std::map<int, int> line_lang;         // DialogLine id -> mLangResProxy.mLangID

    const DialogElem *exchange(int id) const;
    const DialogElem *item(int id) const;
    // DialogDialog::GetBranch 0x288e8c (by name, among the dialog's mBranches); GetStartBranch
    // 0x289034 is the one named "start"
    const DialogElem *branch(const DialogElem &dialog, const std::string &name) const;

    const DialogElem *dialog(const std::string &n) const;      // GetDialog 0x2a6868
    const DialogElem *solo_item(const std::string &n) const;   // GetSoloItem 0x2a6d84 (name part)
    // every solo item of that name, in order (GetSoloItem with its visibility test takes the
    // first visible one)
    std::vector<const DialogElem *> solo_items_named(const std::string &n) const;
    const DialogElem *text(const std::string &n) const;        // GetText 0x2a69a8
};

struct LanguageResource {
    int id = 0;
    std::string prefix, text;             // mPrefix (the speaker), mText
    uint32_t flags = 0;                   // mFlags (4 / 0x10: no subtitle; 0x10: no voice, no lip sync)
    bool no_anim = false;                 // mbNoAnim: no lip-sync animation
    int voice_from = 0, anim_from = 0;    // mhVoiceData / mhAnimation ("<id>.wav", "<id>.anm"): the recording and the
                                          // mouth of another line; 0: its own
};

struct LanguageDatabase {
    std::string name;                     // "english.langdb"
    std::map<int, LanguageResource> resources;   // mLanguageResources
    const LanguageResource *get(int id) const;   // GetResource 0x3bee68
};

// A .dlg file (loaded on first use, kept); nullptr if there is no such file or it does not parse. From any thread.
const DialogResource *load_dialog(ResourceSystem &res, const std::string &name);

// Whose recording a line of the talks with the manatees (chapter 3) takes: 0 if it has its own or none is named. The English and
// the German text do not say it, so 68 lines are silent there; the French and the Russian do. From any thread.
int manatee_voice(ResourceSystem &res, int lang_id);
// The talk files with the manatees and their chores
inline bool is_manatee_talk(const std::string &lower_name) { return lower_name.compare(0, 27, "oceanfloormanatee_guybrush_") == 0; }

// What the first words of a place's talks play: per talk file <place>_guybrush_<person>.dlg of the scene, the chores of
// the items that open a branch ("Enter 1") and those that go on behind them. For the read-ahead of the people here (scene/style.cpp)
struct FirstWords { std::string person; std::vector<std::string> chores; };   // (lower case)
// (exact: `scene` is the <place> itself)
std::vector<FirstWords> first_words(ResourceSystem &res, const std::string &scene, bool exact = false);

class DialogStore {
public:
    explicit DialogStore(ResourceSystem &res) : res_(res) {}

    const DialogResource *resource(const std::string &name) { return load_dialog(res_, name); }
    const LanguageDatabase *language_db(const std::string &name);

    // LanguageDatabase::GetGameLangDB / SetGameLangDB (the static shLangDb). Until a script sets
    // one, the preference "Game Language Database" (prefs_language.prop: english.langdb).
    const LanguageDatabase *game_language_db(PropertySet *prefs, PropCache &cache);
    void set_game_language_db(const std::string &name);
    // changes whenever the game language does (texts kept elsewhere, as the drawing copy's, are
    // looked up again then)
    int lang_gen() const { return lang_gen_; }

    // LanguageResourceProxy::GetText(true) 0x3c4d88 -> RefreshFromDB 0x3c4a18: the text of
    // the game language database's resource `lang_id`, "" if it has none.
    std::string text(int lang_id, PropertySet *prefs, PropCache &cache);
    const LanguageResource *language_resource(int lang_id, PropertySet *prefs, PropCache &cache);

private:
    ResourceSystem &res_;
    std::map<std::string, std::unique_ptr<LanguageDatabase>> languages_;
    std::string game_db_;
    int lang_gen_ = 0;
};

// DialogUtils::RemoveAllComments 0x2b36c4: drops [director's comments] and {acting commands}
// (String::RemoveDelimited 0x410fc8, with the spaces around them), then the surrounding
// whitespace.
std::string remove_all_comments(std::string s);

}  // namespace tt
