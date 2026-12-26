// Script API: collections LuaDialog, LuaLanguage and LuaGameLogic (iPad GameEngine/LuaDialog.cpp,
// LuaLanguage.cpp, LuaGameLogic.cpp): dialog and language data, running solo items
// (src/engine/dialog/dialog_manager.h), the game logic properties rules test.
#include <memory>
#include <string>

#include "dialog/dialog.h"
#include "dialog/dialog_manager.h"
#include "props/property_set.h"
#include "resource.h"
#include "scene/world.h"
#include "script_manager.h"
#include "script/script_value.h"

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}

namespace tt {

namespace {

ScriptManager &sm(lua_State *L) { return *ScriptManager::of(L); }

DialogStore &store(lua_State *L) { return dialog_system(sm(L)).store; }
DialogSystem &dialogs(lua_State *L) { return dialog_system(sm(L)); }

// ScriptManager::GetResourceHandle<T>(L, idx): a resource object or a file name; a name without
// an extension gets the type's (`ext`), as GetResourceHandle<PropertySet> adds .prop
std::string resource_arg(lua_State *L, int idx, const char *ext) {
    std::string n;
    if (ScriptObj *o = sm(L).object_at(L, idx)) {
        if (o->kind == ScriptObj::ResourceObj) n = o->name;
    } else if (lua_type(L, idx) == LUA_TSTRING) {
        n = lua_tostring(L, idx);
    }
    if (!n.empty() && n.find('.') == std::string::npos) n += ext;
    return n;
}

// The preference "Strip director's comments" (LanguageResource::msStripCommentsKey), true if
// the preferences do not have it
bool strip_comments(lua_State *L) {
    World &w = sm(L).world();
    PropertySet *prefs = w.preferences();
    const PropertySetKey *k = prefs ? prefs->find(crc64("Strip director's comments"), w.props()) : nullptr;
    return k ? k->value.i != 0 : true;
}

// luaDialogExists(dialogResource, name [, testVisible]) 0x3630b8: a dialog of that name
// (DialogResource::GetDialog 0x2a6868), else a solo item (GetSoloItem 0x2a6d84) - with
// testVisible the first visible one (DialogItem::IsInstanceVisible 0x2989d0 ->
// DialogItemInstance::IsVisible 0x29e08c: "dlg visible", the current exchange, the item's Rule)
int DialogExists(lua_State *L) {
    int n = lua_gettop(L);
    std::string res = resource_arg(L, 1, ".dlg");
    std::string name = lua_tostring(L, 2) ? lua_tostring(L, 2) : "";
    bool test_visible = n >= 3 && lua_toboolean(L, 3);
    lua_settop(L, 0);
    bool found = false;
    if (const DialogResource *d = store(L).resource(res))
        found = d->dialog(name) || dialogs(L).solo_item(*d, name, test_visible, sm(L));
    lua_pushboolean(L, found);
    return 1;
}

// luaDialogRun(dialogResource, name [, branch]) 0x3635e4: DialogManager::RunDialog - the
// instance id (it starts at the next PeriodicCall), -1 if there is no such dialog / item
int DialogRun(lua_State *L) {
    int n = lua_gettop(L);
    std::string res = resource_arg(L, 1, ".dlg");
    std::string name = lua_tostring(L, 2) ? lua_tostring(L, 2) : "";
    std::string branch = n > 2 && lua_tostring(L, 3) ? lua_tostring(L, 3) : "";
    lua_settop(L, 0);
    lua_pushinteger(L, dialogs(L).run(res, name, branch));
    return 1;
}

// luaDialogWait(id) 0x3624f0: when the instance exists, the thread sleeps until it exits
// (ScriptManager::SleepThread(thread, id, -1) -> ScriptObject::SetDialogWaitingOn)
int DialogWait(lua_State *L) {
    int id = (int)(float)lua_tonumber(L, 1);
    lua_settop(L, 0);
    DialogSystem *d = &dialogs(L);
    if (!d->exists(id)) return 0;
    sm(L).wait_current([d, id] { return !d->exists(id); });
    return sm(L).yield(L);
}

// luaDialogIsRunning([id]) 0x35fe08: that instance exists; without an id, any
int DialogIsRunning(lua_State *L) {
    bool r = lua_gettop(L) == 0 ? dialogs(L).active() : dialogs(L).exists((int)(float)lua_tonumber(L, 1));
    lua_settop(L, 0);
    lua_pushboolean(L, r);
    return 1;
}

// luaDialogGetCurPlaybackController([id]) 0x362068: the controller of the exchange chore the
// instance plays (without an id, or -1: the current dialog's); nil if none. (The original falls
// back to the controller of the instance's text display, which comes with the UI.)
int DialogGetCurPlaybackController(lua_State *L) {
    int id = lua_gettop(L) == 1 ? (int)(float)lua_tonumber(L, 1) : -1;
    lua_settop(L, 0);
    if (id == -1) id = dialogs(L).current_dialog();
    int c = dialogs(L).exchange_controller(id);
    Controller *k = c ? sm(L).world().find_controller(c) : nullptr;
    if (k) sm(L).push_controller(L, k);
    else lua_pushnil(L);
    return 1;
}

// luaDialogIsSoloItemRunning(id) 0x35fcdc
int DialogIsSoloItemRunning(lua_State *L) {
    bool r = dialogs(L).solo_running((int)(float)lua_tonumber(L, 1));
    lua_settop(L, 0);
    lua_pushboolean(L, r);
    return 1;
}

// luaDialogStop(id) 0x35fee0, luaDialogStopAll 0x35fe9c
int DialogStop(lua_State *L) {
    bool r = dialogs(L).stop((int)(float)lua_tonumber(L, 1));
    lua_settop(L, 0);
    lua_pushboolean(L, r);
    return 1;
}
int DialogStopAll(lua_State *L) {
    lua_settop(L, 0);
    dialogs(L).stop_all();
    return 0;
}

// luaDialogUISet*Callback(name) (e.g. 0x361080): the callback list gets only this Lua function
template <DialogSystem::Callback C>
int SetCallback(lua_State *L) {
    std::string fn = lua_tostring(L, 1) ? lua_tostring(L, 1) : "";
    lua_settop(L, 0);
    dialogs(L).set_callback(C, fn);
    return 0;
}

// luaDialogGetNumChoices(id) 0x3603c4: the choices the instance's active branch offers
int DialogGetNumChoices(lua_State *L) {
    int id = (int)(float)lua_tonumber(L, 1);
    lua_settop(L, 0);
    lua_pushinteger(L, dialogs(L).num_choices(id));
    return 1;
}

// luaDialogSelectChoice(id, n) 0x361680: runs choice n (1-based); false if there is none
int DialogSelectChoice(lua_State *L) {
    int id = (int)(float)lua_tonumber(L, 1), n = (int)(float)lua_tonumber(L, 2);
    lua_settop(L, 0);
    DialogSystem &d = dialogs(L);
    bool ok = n > 0 && n <= d.num_choices(id) && d.select_choice(id, n - 1, sm(L));
    lua_pushboolean(L, ok);
    return 1;
}

// luaDialogGetChoiceDispText(id, n) 0x3617ec / luaDialogGetChoiceFirstLine 0x361a24: the
// choice's display text / its first line, without comments unless the preference says so
template <bool FirstLine>
int DialogGetChoiceText(lua_State *L) {
    int id = (int)(float)lua_tonumber(L, 1), n = (int)(float)lua_tonumber(L, 2);
    lua_settop(L, 0);
    DialogSystem &d = dialogs(L);
    std::string t;
    if (n > 0 && n <= d.num_choices(id)) {
        t = d.choice_text(id, n - 1, FirstLine, sm(L));
        if (strip_comments(L)) t = remove_all_comments(t);
    }
    lua_pushstring(L, t.c_str());
    return 1;
}

// luaDialogGetChoiceName(id, n) 0x3604e4
int DialogGetChoiceName(lua_State *L) {
    int id = (int)(float)lua_tonumber(L, 1), n = (int)(float)lua_tonumber(L, 2);
    lua_settop(L, 0);
    lua_pushstring(L, n > 0 ? dialogs(L).choice_name(id, n - 1).c_str() : "");
    return 1;
}

// luaDialogGetCurrentID 0x360090: the running dialog's id, nil if none
int DialogGetCurrentID(lua_State *L) {
    lua_settop(L, 0);
    int id = dialogs(L).current_dialog();
    if (id == -1) lua_pushnil(L);
    else lua_pushinteger(L, id);
    return 1;
}

// luaDialogSetBranch(id or nil, dialog, branch) 0x3612d8
int DialogSetBranch(lua_State *L) {
    int id = lua_isnil(L, 1) ? -1 : (int)(float)lua_tonumber(L, 1);
    std::string dlg = lua_tostring(L, 2) ? lua_tostring(L, 2) : "";
    std::string br = lua_tostring(L, 3) ? lua_tostring(L, 3) : "";
    lua_settop(L, 0);
    dialogs(L).set_branch(id, dlg, br);
    return 0;
}

// luaDialogGetSoloItemUserdata(dialogResource, name) 0x365d4c: the first visible solo item's
// mUserData (a Symbol), nil if none
int DialogGetSoloItemUserdata(lua_State *L) {
    std::string res = resource_arg(L, 1, ".dlg");
    std::string name = lua_tostring(L, 2) ? lua_tostring(L, 2) : "";
    lua_settop(L, 0);
    const DialogElem *it = nullptr;
    if (const DialogResource *d = store(L).resource(res)) it = dialogs(L).solo_item(*d, name, true, sm(L));
    if (it) sm(L).push_symbol(L, it->user_data);
    else lua_pushnil(L);
    return 1;
}

// luaDialogClearRuntimeState 0x35fca4: DialogManager::ClearAllDlgState - every item's state goes
int DialogClearRuntimeState(lua_State *L) {
    lua_settop(L, 0);
    dialogs(L).clear_state();
    return 0;
}

// luaDialogSet*Behavior: a bit in the dialog manager's flags (+0x5c)
template <uint32_t F>
int SetBehavior(lua_State *L) {
    lua_settop(L, 0);
    dialogs(L).set_flag(F);
    return 0;
}

// ---- LuaSubtitle (iPad GameEngine/LuaSubtitle.cpp) -----------------------------------------

SubtitleSystem &subs(lua_State *L) { return dialogs(L).subtitles; }

// luaSubtitleSet*Callback(name) (0x3a4138 ...): the callback list gets only this function
template <SubtitleSystem::Callback C>
int SetSubtitleCallback(lua_State *L) {
    std::string fn = lua_tostring(L, 1) ? lua_tostring(L, 1) : "";
    lua_settop(L, 0);
    subs(L).set_callback(C, fn);
    return 0;
}

SubtitleSystem::Subtitle *subtitle_arg(lua_State *L) {
    int id = (int)(float)lua_tonumber(L, 1);
    return subs(L).find(id);
}

// luaSubtitleGetText(id) 0x3a4ac4: the line's text, without comments unless the preference
// "Strip director's comments" is false
int SubtitleGetText(lua_State *L) {
    SubtitleSystem::Subtitle *s = subtitle_arg(L);
    lua_settop(L, 0);
    std::string t = s ? subs(L).text(*s, dialogs(L), sm(L)) : "";
    if (strip_comments(L)) t = remove_all_comments(t);
    lua_pushstring(L, t.c_str());
    return 1;
}

// luaSubtitleGetPrefix(id) 0x3a4758: the speaker as written in the line ("ELAINE")
int SubtitleGetPrefix(lua_State *L) {
    SubtitleSystem::Subtitle *s = subtitle_arg(L);
    lua_settop(L, 0);
    lua_pushstring(L, s ? subs(L).prefix(*s, dialogs(L), sm(L)).c_str() : "");
    return 1;
}

// luaSubtitleGetAgentName(id) 0x3a4368: the speaker's agent (ActorAgentMapper::GameActorToAgent)
int SubtitleGetAgentName(lua_State *L) {
    SubtitleSystem::Subtitle *s = subtitle_arg(L);
    lua_settop(L, 0);
    std::string n = s ? subs(L).actor_to_agent(subs(L).prefix(*s, dialogs(L), sm(L)), sm(L)) : "";
    lua_pushstring(L, n.c_str());
    return 1;
}

// luaSubtitleBindDisplayAgent(id, agent) 0x3a5530 / luaSubtitleUnbindDisplayAgent(id) 0x3a531c:
// the agent that shows the text (Subtitle::BindDisplayAgent 0x33d524: its text renderer - with
// the renderer; the binding is kept meanwhile)
int SubtitleBindDisplayAgent(lua_State *L) {
    SubtitleSystem::Subtitle *s = subtitle_arg(L);
    Agent *a = agent_arg(L, 2);
    lua_settop(L, 0);
    if (s && a) s->display_agent = a->name;
    return 0;
}
int SubtitleUnbindDisplayAgent(lua_State *L) {
    SubtitleSystem::Subtitle *s = subtitle_arg(L);
    lua_settop(L, 0);
    if (s) s->display_agent.clear();
    return 0;
}

// luaSubtitleGetDlgInstanceID(id) 0x3a3de4: the dialog instance that played the line, -1 if none
int SubtitleGetDlgInstanceID(lua_State *L) {
    SubtitleSystem::Subtitle *s = subtitle_arg(L);
    lua_settop(L, 0);
    lua_pushinteger(L, s ? s->dialog : -1);
    return 1;
}

// luaSubtitleGetController(id) 0x3a5164: the controller of the chore that plays the line
int SubtitleGetController(lua_State *L) {
    SubtitleSystem::Subtitle *s = subtitle_arg(L);
    lua_settop(L, 0);
    Controller *c = s ? sm(L).world().find_controller(s->controller) : nullptr;
    if (c) sm(L).push_controller(L, c);
    else lua_pushnil(L);
    return 1;
}

// luaGameLogicSetAgent(agent) 0x3743c0: the agent's run-time properties become the game logic
// properties rules test (GameLogic::SetProperties(Ptr<Agent>) 0x330670)
int GameLogicSetAgent(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    lua_settop(L, 0);
    if (a && a->props) dialogs(L).logic.set_props(a->props->name);
    return 0;
}

// luaDialogGetText(dialogResource, name) 0x3637e0: the text of the DialogText `name`
// (DialogResource::GetText 0x2a69a8 -> LanguageResourceProxy::GetText(true): its language
// resource in the game language database), without [director's comments] and {acting
// commands} unless the preference "Strip director's comments" is false. "" if there is none.
int DialogGetText(lua_State *L) {
    std::string res = resource_arg(L, 1, ".dlg");
    std::string name = lua_tostring(L, 2) ? lua_tostring(L, 2) : "";
    lua_settop(L, 0);
    std::string text;
    if (const DialogResource *d = store(L).resource(res)) {
        if (const DialogElem *t = d->text(name)) {
            World &w = sm(L).world();
            text = store(L).text(t->lang_id, w.preferences(), w.props());
            if (strip_comments(L)) text = remove_all_comments(text);
        }
    }
    lua_pushstring(L, text.c_str());
    return 1;
}

// luaLanguageGetCurLanguage 0x379a1c: the game language database's name without its extension
// ("english"); "" if there is none
int LanguageGetCurLanguage(lua_State *L) {
    lua_settop(L, 0);
    World &w = sm(L).world();
    const LanguageDatabase *db = store(L).game_language_db(w.preferences(), w.props());
    std::string n = db ? db->name : "";
    size_t dot = n.rfind('.');
    if (dot != std::string::npos) n = n.substr(0, dot);
    lua_pushstring(L, n.c_str());
    return 1;
}

// luaLanguageSetDatabase(langdb) 0x37b19c: when the database exists, the preference "Game
// Language Database" and the game language database (LanguageDatabase::SetGameLangDB 0x3bf6c4;
// its localized-data switch comes with localization)
int LanguageSetDatabase(lua_State *L) {
    std::string n = resource_arg(L, 1, ".langdb");
    lua_settop(L, 0);
    if (n.empty() || !store(L).language_db(n)) return 0;
    World &w = sm(L).world();
    if (PropertySet *prefs = w.preferences()) {
        MetaValue v = default_value("String");
        v.s = lower(n);
        prefs->set(crc64("Game Language Database"), v);
    }
    store(L).set_game_language_db(n);
    return 0;
}

}  // namespace

// One dialog system per resource system: like the original's managers and resource cache it
// outlives Lua restarts (NewGame resets its instances and state).
DialogSystem &dialog_system(ScriptManager &m) {
    static std::unique_ptr<DialogSystem> s;
    static ResourceSystem *owner = nullptr;
    if (!s || owner != &m.resources()) {
        owner = &m.resources();
        s.reset(new DialogSystem(*owner));
    }
    return *s;
}

const ApiFunction kApiDialog[] = {
    {"DialogExists", DialogExists},
    {"DialogRun", DialogRun},
    {"DialogWait", DialogWait},
    {"DialogIsRunning", DialogIsRunning},
    {"DialogIsSoloItemRunning", DialogIsSoloItemRunning},
    {"DialogStop", DialogStop},
    {"DialogGetCurPlaybackController", DialogGetCurPlaybackController},
    {"DialogGetNumChoices", DialogGetNumChoices},
    {"DialogSelectChoice", DialogSelectChoice},
    {"DialogGetChoiceDispText", DialogGetChoiceText<false>},
    {"DialogGetChoiceFirstLine", DialogGetChoiceText<true>},
    {"DialogGetChoiceName", DialogGetChoiceName},
    {"DialogGetCurrentID", DialogGetCurrentID},
    {"DialogSetBranch", DialogSetBranch},
    {"DialogGetSoloItemUserdata", DialogGetSoloItemUserdata},
    {"DialogClearRuntimeState", DialogClearRuntimeState},
    {"DialogUISetNewChoiceCallback", SetCallback<DialogSystem::NewChoice>},
    {"DialogSetBCEnterItemBehavior", SetBehavior<1>},       // 0x360050
    {"DialogSetBCItemExecuteBehavior", SetBehavior<2>},     // 0x35ff58
    {"DialogSetBGChoreBehaviorVersion2", SetBehavior<4>},   // 0x360010 (background chores: not yet used)
    {"DialogSetAllowDispTextForEmptyExchangesBehavior", SetBehavior<8>},   // 0x35ffd0
    {"DialogStopAll", DialogStopAll},
    {"DialogUISetDlgBeginCallback", SetCallback<DialogSystem::DlgBegin>},
    {"DialogUISetDlgEndCallback", SetCallback<DialogSystem::DlgEnd>},
    {"DialogUISetBranchBeginCallback", SetCallback<DialogSystem::BranchBegin>},
    {"DialogUISetBranchEndCallback", SetCallback<DialogSystem::BranchEnd>},
    {"DialogUISetItemBeginCallback", SetCallback<DialogSystem::ItemBegin>},
    {"DialogUISetItemEndCallback", SetCallback<DialogSystem::ItemEnd>},
    {"DialogUISetExchangeBeginCallback", SetCallback<DialogSystem::ExchangeBegin>},
    {"DialogUISetExchangeEndCallback", SetCallback<DialogSystem::ExchangeEnd>},
    {"DialogSetExchangeRepeatedCallback", SetCallback<DialogSystem::ExchangeRepeated>},
    {"GameLogicSetAgent", GameLogicSetAgent},
    {"SubtitleSetCreateCallback", SetSubtitleCallback<SubtitleSystem::Create>},
    {"SubtitleSetDestroyCallback", SetSubtitleCallback<SubtitleSystem::Destroy>},
    {"SubtitleSetBeginSequenceCallback", SetSubtitleCallback<SubtitleSystem::BeginSequence>},
    {"SubtitleSetEndSequenceCallback", SetSubtitleCallback<SubtitleSystem::EndSequence>},
    {"SubtitleGetText", SubtitleGetText},
    {"SubtitleGetPrefix", SubtitleGetPrefix},
    {"SubtitleGetAgentName", SubtitleGetAgentName},
    {"SubtitleBindDisplayAgent", SubtitleBindDisplayAgent},
    {"SubtitleUnbindDisplayAgent", SubtitleUnbindDisplayAgent},
    {"SubtitleGetDlgInstanceID", SubtitleGetDlgInstanceID},
    {"SubtitleGetController", SubtitleGetController},
    {"DialogGetText", DialogGetText},
    {"LanguageGetCurLanguage", LanguageGetCurLanguage},
    {"LanguageSetDatabase", LanguageSetDatabase},
    {nullptr, nullptr},
};

// The text of an item of a dialog resource (DialogResource::GetText, as DialogGetText) - for text
// agents that show "Text Dialog File" / "Text Dialog Text Resource" (RenderObject_Text::CreateText).
std::string dialog_item_text(ScriptManager &m, const std::string &dlg, const std::string &item) {
    DialogStore &st = dialog_system(m).store;
    std::string res = dlg;
    if (lower(res).find(".dlg") == std::string::npos) res += ".dlg";
    const DialogResource *d = st.resource(res);
    const DialogElem *t = d ? d->text(item) : nullptr;
    if (!t) return "";
    World &w = m.world();
    std::string text = st.text(t->lang_id, w.preferences(), w.props());
    PropertySet *prefs = w.preferences();
    const PropertySetKey *k = prefs ? prefs->find(crc64("Strip director's comments"), w.props()) : nullptr;
    return (!k || k->value.i) ? remove_all_comments(text) : text;
}

}  // namespace tt
