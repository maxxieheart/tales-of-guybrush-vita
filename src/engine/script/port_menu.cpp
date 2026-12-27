// The port's own additions to the game's menus (port_menu.h). The port's code only: the game's
// scripts are run as they are, with a few lines of the port's Lua after them.
#include "port_menu.h"

#include <atomic>
#include <cstdlib>
#include <cstring>
#include <string>
extern "C" {
#include "lauxlib.h"
#include "lua.h"
}
#include "dialog/dialog_manager.h"
#include "render/font.h"
#include "render/text_layout.h"
#include "platform.h"
#include "resource.h"
#include "script/script_manager.h"
#include "script/script_value.h"

namespace tt {

namespace {

std::atomic<int> g_choice{kFrameRate60};
const char kFile[] = "port-framerate.txt";
std::atomic<bool> g_counter{true};
const char kCounterFile[] = "port-fpscounter.txt";
std::atomic<bool> g_dof{false};
const char kDofFile[] = "port-dof.txt";

// an On / Off choice kept in the save folder ("on" / "off"); none or unreadable: `fallback`
bool read_on_off(const char *file, bool fallback) {
    size_t size = 0;
    void *data = plat_save_read(file, &size);
    bool on = fallback;
    if (data) {
        const std::string t = lower(std::string((const char *)data, size));
        if (t.rfind("on", 0) == 0) on = true;
        else if (t.rfind("off", 0) == 0) on = false;
        plat_free(data);
    }
    return on;
}
void write_on_off(const char *file, const char *what, bool on) {
    const char *text = on ? "on\n" : "off\n";
    if (plat_save_write_async(file, text, strlen(text)) != 0)
        plat_log(PLAT_LOG_WARN, "%s: cannot write %s to %s", what, file, plat_save_root());
    plat_log(PLAT_LOG_INFO, "%s: %s (Settings, remembered)", what, on ? "on" : "off");
}

int parse(const std::string &s, int fallback) {
    const std::string t = lower(s);
    if (t.rfind("auto", 0) == 0) return kFrameRateAuto;
    if (t.rfind("30", 0) == 0) return kFrameRate30;
    if (t.rfind("60", 0) == 0) return kFrameRate60;
    return fallback;
}

// (Lua) the current choice's name, for the menu
int lua_rate_name(lua_State *L) {
    lua_settop(L, 0);
    lua_pushstring(L, frame_rate_name(frame_rate_choice()));
    return 1;
}
// (Lua) is there a script of that name ("Dock")
int lua_script_exists(lua_State *L) {
    const std::string n = lua_tostring(L, 1) ? lower(lua_tostring(L, 1)) : "";
    lua_settop(L, 0);
    ScriptManager *m = ScriptManager::of(L);
    lua_pushboolean(L, m && (m->resources().exists(n + ".lenc") || m->resources().exists(n + ".lua")));
    return 1;
}
// (Lua) one step through Auto, 30, 60 (delta 1 or -1, round), remembered
int lua_rate_step(lua_State *L) {
    const int delta = lua_tonumber(L, 1) < 0 ? -1 : 1;
    lua_settop(L, 0);
    static const int order[] = {kFrameRateAuto, kFrameRate30, kFrameRate60};
    int i = 0;
    while (i < 3 && order[i] != frame_rate_choice()) i++;
    frame_rate_choose(order[((i < 3 ? i : 2) + delta + 3) % 3], true);
    return 0;
}

// (Lua) the frame counter's state for the menu ("On" / "Off"), and a switch of it (remembered)
int lua_counter_name(lua_State *L) {
    lua_settop(L, 0);
    lua_pushstring(L, fps_counter_shown() ? "On" : "Off");
    return 1;
}
int lua_counter_toggle(lua_State *L) {
    lua_settop(L, 0);
    fps_counter_choose(!fps_counter_shown(), true);
    return 0;
}
// (Lua) depth of field for the menu ("On (slow)" / "Off": on the Vita it costs most of the frame
// rate - r53d: 48 -> 14 fps in the opening), and a switch of it (remembered)
int lua_dof_name(lua_State *L) {
    lua_settop(L, 0);
    lua_pushstring(L, depth_of_field_chosen() ? "On (slow)" : "Off");
    return 1;
}
int lua_dof_toggle(lua_State *L) {
    lua_settop(L, 0);
    depth_of_field_choose(!depth_of_field_chosen(), true);
    return 0;
}

// (Lua) Settings' "Resolution" (platform.h plat_resolution_chosen / _choose; "Full" and
// "Performance" for the 60 fps work): the button's text and the row's label - "Restart to apply"
// while the saved choice is not the one this start draws at (the Vita fixes its drawing size when
// vitaGL starts). Only where the platform has the choice (the Vita); TOMI_RES_ROW=1 shows it on the
// PC too, with a choice kept in memory (to see the row).
bool res_row_test() { static const bool t = getenv("TOMI_RES_ROW") != nullptr; return t; }
int g_res_test = 0;
int res_chosen() { return res_row_test() ? g_res_test : plat_resolution_chosen(); }
int lua_res_name(lua_State *L) {
    static const int at_start = res_chosen();
    const int c = res_chosen();
    lua_settop(L, 0);
    lua_pushstring(L, c == 1 ? "Performance" : "Full");
    lua_pushstring(L, c == at_start ? "Resolution" : "Restart to apply");
    return 2;
}
int lua_res_toggle(lua_State *L) {
    lua_settop(L, 0);   // (lua_res_name has run first - the page shows the row - and kept the start's choice)
    if (res_row_test()) g_res_test = 1 - g_res_test;
    else plat_resolution_choose(1 - plat_resolution_chosen());
    return 0;
}
bool res_row_available() {
#ifdef __vita__
    return true;
#else
    return res_row_test();
#endif
}

// The Graphics page's "Graphics Quality" row (a number and two arrows) becomes "Frame Rate": the
// port has no quality levels (RenderGetQualityLevels: none), so the game's own row does nothing
// here. The row's two arrows step the choice, its number shows it; the game's Refresh writes the
// quality number back, so the row is shown again after each of the menu's own handlers.
// The "Resolution" row (a list of the display's modes and Apply: the port has none - the Vita one
// screen, the PC window as it is) becomes "FPS Counter": its list hidden, Apply (moved up beside
// Full Screen) shows On / Off and switches the frame counter in the corner. The "Full Screen" row
// (the port: always the whole screen on the Vita, the PC window as it is) becomes "Depth of Field".
const char kHook[] = R"LUA(
local chunk, rate_name, rate_step, counter_name, counter_toggle, dof_name, dof_toggle, script_exists, res_name, res_toggle = ...
return function(...)
  local results = {chunk(...)}
  local make = MenuSettings
  if type(make) == "function" then
    MenuSettings = function(scene)
      local menu = make(scene)
      local label = AgentFind("ui_menu_graphics_textGfxQuality")
      local value = AgentFind("ui_menu_graphics_textGfxQualityNum")
      local down = AgentFind("ui_menu_graphics_buttonQualityDown")
      local up = AgentFind("ui_menu_graphics_buttonQualityUp")
      if type(menu) ~= "table" or not (label and value and down and up) then return menu end
      local res_label = AgentFind("ui_menu_graphics_textResolution")
      local toggle = AgentFind("ui_menu_graphics_buttonApply")
      local res_parts = {}
      for _, n in ipairs({"resolutionBackground", "resolutionBackgroundShadow", "resolutionSelection",
                          "resolutionIcon1", "resolutionIcon2", "resolutionIcon3", "resolutionIcon4",
                          "resolutionArrowDown", "resolutionArrowUp"}) do
        local a = AgentFind("ui_menu_graphics_" .. n)
        if a then table.insert(res_parts, a) end
      end
      if not (res_label and toggle) then toggle = nil end
      -- (the On / Off button up to the Full Screen button's height, where the list began)
      local full = AgentFind("ui_menu_graphics_buttonFullScreen")
      if toggle and full then
        local dy = AgentGetWorldPos(full).y - AgentGetWorldPos(toggle).y
        local shadow = AgentFind("ui_menu_graphics_buttonApplyShadow")
        local sy = shadow and AgentGetWorldPos(shadow).y
        local p = AgentGetWorldPos(toggle)
        p.y = p.y + dy
        AgentSetWorldPos(toggle, p)
        if shadow and AgentGetWorldPos(shadow).y == sy then   -- (not attached to the button)
          p = AgentGetWorldPos(shadow)
          p.y = p.y + dy
          AgentSetWorldPos(shadow, p)
        end
      end
      local dof_label = AgentFind("ui_menu_graphics_textFullScreen")
      local dof_button = full
      if not dof_label then dof_button = nil end
      local function show()
        if dof_button then
          dof_label.mProps[kText] = "Depth of Field"
          dof_button.mProps[kText] = dof_name()
        end
        label.mProps[kText] = "Frame Rate"
        value.mProps[kText] = rate_name()
        if toggle then
          res_label.mProps[kText] = "FPS Counter"
          toggle.mProps[kText] = counter_name()
          for _, a in ipairs(res_parts) do AgentHide(a, true) end
        end
      end
      -- the port's extra: "Go To" - a fourth row on the Gameplay page (copies of the game's own row
      -- parts: AgentCreate with the original's properties as the parent) to jump to a place of the
      -- chapter: its name on the left, the hint row's two arrows to choose, a small "Go" button
      -- (the Subtitles button's) between them. Go closes the menu and leaves for the place as the
      -- scenes' own exits do (Game_EndScene; the jungle through its first part - the bare
      -- FlotsamJungleDay did not leave the title menu); the three rows move up to make room.
      -- On the d-pad: Left / Right choose, Cross goes.
      -- (each chapter has its own places: those whose script is there)
      local places = {}
      for _, p in ipairs({{"Ship Deck", "Prologue"}, {"Beach", "Beach"}, {"Dock", "Dock"},
                          {"Voodoo Lady", "VoodooLady"}, {"The Lab", "Lab"}, {"Jungle", "FlotsamJungleDay_1"},
                          {"Isle of Ewe", "IsleOfEwe"}, {"Spinner Cay", "SpinnerIsland"}, {"Roe Island", "RoeIsland"},
                          {"Spoon Isle", "SpoonJungleSunset_1"}, {"Brillig", "BrilligIsland"},
                          {"Manatee Belly", "ManateeBelly"},
                          {"Courtroom", "Courtroom"}, {"Club 41", "Club"}, {"Jungle", "FlotsamJungleNight_1"},
                          {"Gateway", "CrossroadsGateway"}, {"Crossroads", "CrossroadsCenter"}, {"Sword Fight", "CrossroadsSwordfight"},
                          {"Thieves' Den", "CrossroadsThievesDen"}, {"Treasure Hunt", "CrossroadsTreasureHunt"},
                          {"The Raft", "OceanRaft"}, {"Sea Floor", "OceanFloor"}, {"The Jail", "Jail"}, {"Clearing", "JungleClearing"},
                          {"LeChuck's Ship", "OceanShip"}, {"Open Sea", "OpenSea"},
                          {"Finale", "Finale"}}) do
        if script_exists(p[2]) then table.insert(places, p) end
      end
      PortJumpPlace = PortJumpPlace or 2
      local gp = AgentFind("ui_menu_gameplay_parent")
      local jump_parent, jump_label, jump_down, jump_up, jump_go
      local function clone(name, src_name, parent, x, y)
        local src = AgentFind(src_name)
        local a = AgentFind(name)
        if not a and src then
          AgentCreate(name, AgentGetProperties(src), Vector(0, 0, 0), Vector(0, 0, 0), AgentGetScene(src))
          a = AgentFind(name)   -- (the table the menu's clicks will carry)
        end
        if a and parent then
          AgentAttach(a, parent, false)
          local sp = src and AgentGetPos(src)
          local pos = Vector(x or (sp and sp.x) or 0, y or 0, sp and sp.z or 0)
          AgentSetPos(a, pos)
          if src then AgentSetRot(a, AgentGetRot(src)) end
          -- its companions: the arrow sign and the shadow (src .. "Arrow" / "Shadow"), at the same
          -- offset from the copy as from the original - as its children, or beside it
          for _, suffix in ipairs({"Arrow", "Shadow"}) do
            local cs = AgentFind(src_name .. suffix)
            if cs and sp then
              local cn = name .. suffix
              local c = AgentFind(cn)
              if not c then c = AgentCreate(cn, AgentGetProperties(cs), Vector(0, 0, 0), Vector(0, 0, 0), AgentGetScene(cs)) end
              if c then
                local cp = AgentGetPos(cs)
                AgentSetRot(c, AgentGetRot(cs))
                local par = AgentGetParent(cs)
                if par and AgentGetName(par) == src_name then
                  AgentAttach(c, a, false)
                  AgentSetPos(c, cp)
                else
                  AgentAttach(c, parent, false)
                  AgentSetPos(c, Vector(pos.x + cp.x - sp.x, pos.y + cp.y - sp.y, pos.z + cp.z - sp.z))
                end
              end
            end
          end
        end
        return a
      end
      if gp and #places > 0 then
        local rows_y = {{"ui_menu_gameplay_hintsParent", -1.75}, {"ui_menu_gameplay_popUpTextParent", -2.63},
                        {"ui_menu_gameplay_subtitlesParent", -3.51}}
        local sub = AgentFind("ui_menu_gameplay_subtitlesParent")
        for _, r in ipairs(rows_y) do
          local a = AgentFind(r[1])
          if a then local p = AgentGetPos(a) AgentSetPos(a, Vector(p.x, r[2], p.z)) end
        end
        if sub then
          local sp = AgentGetPos(sub)
          jump_parent = clone("ui_menu_gameplay_jumpParent", "ui_menu_gameplay_subtitlesParent", gp, sp.x, -4.39)
        end
        if jump_parent then
          jump_label = clone("ui_menu_gameplay_textJump", "ui_menu_gameplay_textSubtitles", jump_parent, nil, 0)
          jump_down = clone("ui_menu_gameplay_buttonJumpDown", "ui_menu_gameplay_buttonHintsDown", jump_parent, 3.12, 0)
          jump_up = clone("ui_menu_gameplay_buttonJumpUp", "ui_menu_gameplay_buttonHintsUp", jump_parent, 5.30, 0)
          jump_go = clone("ui_menu_gameplay_buttonJumpGo", "ui_menu_gameplay_buttonSubtitles", jump_parent, 4.21, 0)
          if jump_go then
            -- narrowed, and its click box with it: the picture was drawn at 0.3 of the width but the
            -- box ("Extents Min / Max", which Render Axis Scale does not change) kept the Subtitles
            -- button's full width and covered the right arrow - a tap there went to Go.  The
            -- arrows sit further apart and Go is a little wider now.
            local gs = 0.42
            jump_go.mProps["Render Axis Scale"] = Vector(gs, 0.85, 1)
            local orig = AgentFind("ui_menu_gameplay_buttonSubtitles")   -- (the original's box: this may run again)
            local mn, mx = orig and AgentGetProperty(orig, "Extents Min"), orig and AgentGetProperty(orig, "Extents Max")
            if mn and mx then
              jump_go.mProps["Extents Min"] = Vector(mn.x * gs, mn.y * 0.85, mn.z)
              jump_go.mProps["Extents Max"] = Vector(mx.x * gs, mx.y * 0.85, mx.z)
            end
          end
        end
      end
      local function jump_show()
        -- (the place's name alone: "Go To: Voodoo Lady" ran under the left arrow)
        if jump_label and places[PortJumpPlace] then jump_label.mProps[kText] = places[PortJumpPlace][1] end
        if jump_go then jump_go.mProps[kText] = "Go" end
      end
      local function jump_step(d)
        PortJumpPlace = (PortJumpPlace - 1 + d) % #places + 1
      end
      local function jump_go_now()
        local script = places[PortJumpPlace][2]
        ThreadStart(function()
          if Menu_Close then Menu_Close() end
          if Hints_MessageOff then Hints_MessageOff() end
          Game_EndScene(script)
        end)
      end
      -- the port's "Resolution" row (the Vita: res_name given): Full / Performance, from the next
      -- start - a copy of the Depth of Field row's label and button, on the left under FPS Counter
      -- (the page's free corner: the FPS Counter row at -1.80, Frame Rate at -3.65 on the right)
      local res2_label, res2_button
      local gfx = AgentFind("ui_menu_graphics_parent")
      if res_name and gfx then
        local rp = AgentFind("ui_menu_graphics_resolutionParent")
        local rx = rp and AgentGetPos(rp).x or -2.75
        local res2_parent = clone("ui_menu_graphics_resolution2Parent", "ui_menu_graphics_resolutionParent", gfx, rx, -3.65)
        if res2_parent then
          res2_label = clone("ui_menu_graphics_textResolution2", "ui_menu_graphics_textResolution", res2_parent, nil, 0)
          res2_button = clone("ui_menu_graphics_buttonResolution2", "ui_menu_graphics_buttonFullScreen", res2_parent, 1.34, -0.80)
        end
      end
      local function res_show()
        if res2_label and res2_button then
          local b, l = res_name()
          res2_button.mProps[kText] = b
          res2_label.mProps[kText] = l
        end
      end
      local show0 = show
      show = function() show0() jump_show() res_show() end
      local pad_row, pad_cross, pad_pressing = nil, nil, false   -- (the d-pad's row, its Cross: below)
      local enter, click = menu.Enter, menu.OnMouseL
      if enter then
        menu.Enter = function(self, ...)
          local r = {enter(self, ...)}
          pad_row = nil
          show()
          return unpack(r)
        end
      end
      if click then
        menu.OnMouseL = function(self, event, ...)
          local a = event and event.agent
          if a ~= nil and (a == down or a == up) then
            rate_step(a == up and 1 or -1)
            show()
            return
          end
          if a ~= nil and dof_button and a == dof_button then
            dof_toggle()
            show()
            return
          end
          if a ~= nil and toggle and a == toggle then
            counter_toggle()
            show()
            return
          end
          if a ~= nil and res2_button and a == res2_button then
            res_toggle()
            show()
            return
          end
          if a ~= nil and jump_down and (a == jump_down or a == jump_up) then
            jump_step(a == jump_up and 1 or -1)
            show()
            return
          end
          if a ~= nil and jump_go and a == jump_go then
            jump_go_now()
            return
          end
          if a == nil and pad_cross then   -- (Cross: Enter -> Menu_OnMouseL with no agent)
            if pad_cross(self) then return end
          end
          if a ~= nil and not pad_pressing then pad_row = nil end   -- (a tap: the d-pad's row forgotten)
          local r = {click(self, event, ...)}
          show()
          return unpack(r)
        end
      end
      -- the d-pad (the Vita's, sent as the arrow keys: Menu_OnButtonUp / Down / Left / Right call
      -- the current menu's own handlers, which the settings menu does not have): Up / Down go
      -- through the page's rows - its title (the page arrows) and each setting, in their order on
      -- screen - marked with the menu's own selection arrow; Left / Right turn the pages on the
      -- title, step a setting with arrows, switch an On / Off one; Cross switches an On / Off one,
      -- or turns to the next page on the title.
      local arrow = AgentFind("ui_menu_arrowSelect")
      local function A(n) return AgentFind("ui_menu_" .. n) end
      local pages = {
        {parent = A("gameplay_parent"), rows = {
          {parent = A("gameplay_hintsParent"), down = A("gameplay_buttonHintsDown"), up = A("gameplay_buttonHintsUp")},
          {parent = A("gameplay_subtitlesParent"), press = A("gameplay_buttonSubtitles")},
          {parent = A("gameplay_popUpTextParent"), press = A("gameplay_buttonPopUpText")},
          {parent = A("gameplay_jumpParent"), down = A("gameplay_buttonJumpDown"), up = A("gameplay_buttonJumpUp"), press = A("gameplay_buttonJumpGo")}}},
        {parent = A("audio_parent"), rows = {
          {parent = A("audiolevel_musicParent"), down = A("audio_buttonMusicDown"), up = A("audio_buttonMusicUp")},
          {parent = A("audiolevel_voiceParent"), down = A("audio_buttonVoiceDown"), up = A("audio_buttonVoiceUp")},
          {parent = A("audiolevel_soundsParent"), down = A("audio_buttonSoundsDown"), up = A("audio_buttonSoundsUp")}}},
        {parent = A("graphics_parent"), rows = {
          {parent = A("graphics_resolutionParent"), press = A("graphics_buttonApply")},
          {parent = A("graphics_fullScreenParent"), press = A("graphics_buttonFullScreen")},
          {parent = A("graphics_resolution2Parent"), press = A("graphics_buttonResolution2")},
          {parent = A("graphics_qualityParent"), down = A("graphics_buttonQualityDown"), up = A("graphics_buttonQualityUp")}}}}
      -- (the title row marked left of its "previous page" arrow, the arrow agent moved off its usual
      -- place there and put back for the settings' rows)
      local title = {parent = A("settings_buttonPrevious"), down = A("settings_buttonPrevious"), up = A("settings_buttonNext"), page = true}
      local arrow_home = arrow and AgentGetPos(arrow)
      local function rows_now()   -- the shown page's rows, title first, then top to bottom, left to right
        for _, p in ipairs(pages) do
          if p.parent and not AgentIsHidden(p.parent) then
            local list = {}
            for _, r in ipairs(p.rows) do
              if r.parent and not AgentIsHidden(r.parent) then table.insert(list, r) end
            end
            table.sort(list, function(x, y)
              local px, py = AgentGetWorldPos(x.parent), AgentGetWorldPos(y.parent)
              if math.abs(px.y - py.y) > 0.2 then return px.y > py.y end
              return px.x < py.x
            end)
            table.insert(list, 1, title)
            return list
          end
        end
        return {title}
      end
      local function mark(r)
        if arrow and r and r.parent then
          AgentAttach(arrow, r.parent, false)
          if arrow_home then AgentSetPos(arrow, arrow_home) end
          if r.page then
            local p = AgentGetWorldPos(r.parent)
            AgentSetWorldPos(arrow, Vector(p.x - 0.45, p.y, p.z))
          end
          AgentHide(arrow, false)
        end
      end
      local function press(self, agent)
        if not agent then return end
        pad_pressing = true
        self:OnMouseL({agent = agent})
        pad_pressing = false
      end
      local function current(list)
        for i, r in ipairs(list) do if r == pad_row then return i end end
        return nil
      end
      local function move(self, d)
        local list = rows_now()
        local i = current(list)
        if not i then i = d > 0 and math.min(2, #list) or #list
        else i = (i - 1 + d) % #list + 1 end
        pad_row = list[i]
        mark(pad_row)
      end
      local function side(self, d)
        local list = rows_now()
        if not current(list) then move(self, 1) return end
        local r = pad_row
        if r.down and r.up then press(self, d > 0 and r.up or r.down)   -- (a row with both: the arrows step, Cross presses)
        elseif r.press then press(self, r.press)
        else press(self, d > 0 and r.up or r.down) end
        if r.page then pad_row = title end
        mark(pad_row)
      end
      pad_cross = function(self)
        local list = rows_now()
        if not current(list) then return false end
        if pad_row.press then press(self, pad_row.press)
        elseif pad_row.page then press(self, pad_row.up) end
        mark(pad_row)
        return true
      end
      menu.OnButtonUp = function(self) move(self, -1) end
      menu.OnButtonDown = function(self) move(self, 1) end
      menu.OnButtonLeft = function(self) side(self, -1) end
      menu.OnButtonRight = function(self) side(self, 1) end
      show()
      return menu
    end
  end
  return unpack(results)
end
)LUA";

// (Lua) text_char_at(agent, x, y): the byte (0-based) of the agent's text under viewport (x, y), or -1
int lua_text_char_at(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    const float x = (float)luaL_optnumber(L, 2, -1), y = (float)luaL_optnumber(L, 3, 0.5);
    ScriptManager *m = ScriptManager::of(L);
    const int i = a && m ? text_char_at(m->world(), a, x, y) : -1;
    lua_settop(L, 0);
    lua_pushinteger(L, i);
    return 1;
}

// (Lua) whether a language database is in the data: lang_exists("french.langdb")
int lua_lang_exists(lua_State *L) {
    const char *n = lua_tostring(L, 1);
    ScriptManager *m = ScriptManager::of(L);
    bool ok = n && m && dialog_system(*m).store.language_db(lower(n)) != nullptr;
    if (ok && lower(n).rfind("russian", 0) == 0 && !fonts_have_cyrillic()) ok = false;   // (no Cyrillic letters)
    lua_settop(L, 0);
    lua_pushboolean(L, ok);
    return 1;
}

// The main menu (menumain.lua) for the d-pad: the PC game's scripts add its six buttons
// (Buttons_Add) but never link them as a column (Buttons_SetVertical, which the New Game / Quit
// pages and the dialog boxes do for their rows) - on the PC the mouse's roll-over picks one. With
// the Vita's d-pad (sent as the arrow keys: Menu_OnButtonDown -> Buttons_OnDown) nothing was
// selected, so Cross (Enter -> Menu_OnMouseL -> Buttons_GetSelected) chose nothing. Linked here,
// round (the last's down is the first); Down / Up with none selected starts at the first / last,
// hidden buttons skipped by the game's own Button:OnDown / OnUp.
// Also the language (the languages as a choice on the title screen): the PC
// data has english / french / german / russian.langdb (full translations, the voices English for
// all - a line's voice is its id's, whatever the language). The iPad's menu puts flags for its
// languages on the plank under the menu (ui_menu_item05 + ui_menu_flagEN / flagDE, menumain.lua's
// SetLanguage: LanguageSetDatabase); the PC's plank is the same button, empty. Here it shows the
// language's name and a press (tap, click, Cross) steps to the next: LanguageSetDatabase, the
// preferences saved (the choice is the preference "Game Language Database", kept with them).
// Russian only with the port's Cyrillic letters compiled in (render/font.h: the game's fonts have
// none - its text would show as accented Latin).
const char kMainHook[] = R"LUA(
local chunk, lang_exists, lang_names, char_at = ...
return function(...)
  local results = {chunk(...)}
  local make = MenuMain
  if type(make) == "function" then
    MenuMain = function(scene)
      local menu = make(scene)
      if type(menu) == "table" and type(menu.GetButtons) == "function" and type(Buttons_SetVertical) == "function" then
        local buttons = menu:GetButtons()
        if type(buttons) == "table" and buttons[1] ~= nil then Buttons_SetVertical(buttons, true) end
      end
      local plank = AgentFind("ui_menu_item05")
      local langs = {}
      -- (the third: the language's flag in the fonts, render/font.h kFlagFirst; as flags, not names)
      for _, l in ipairs({{"english", "English", 0}, {"french", "Fran\231ais", 1}, {"german", "Deutsch", 2},
                          {"russian", "\208\243\241\241\234\232\233", 3}}) do   -- (Russian: Windows-1251)
        if lang_exists(l[1] .. ".langdb") then table.insert(langs, l) end
      end
      if type(menu) ~= "table" or not plank or #langs < 2 or type(LanguageGetCurLanguage) ~= "function" then return menu end
      local function current()
        local cur = string.lower(tostring(LanguageGetCurLanguage()))
        for i, l in ipairs(langs) do if l[1] == cur then return i end end
        return 1
      end
      -- (the PC's plank is not "Game Selectable": no roll-over, the d-pad skipped it - the iPad's is)
      plank.mProps[kGameSelectable] = true
      -- every language's flag in a row, the chosen one bright, the others faded (as the iPad's);
      -- TOMI_LANG_NAMES=1 (lang_names): the chosen language's name, as before
      local function show()
        local cur = current()
        if lang_names then plank.mProps[kText] = langs[cur][2] return end
        -- (two rows of flags on the plank)
        local s = ""
        local per_row = math.ceil(#langs / 2)
        for i, l in ipairs(langs) do
          if i > 1 then s = s .. ((i - 1) % per_row == 0 and "\n" or "  ") end
          s = s .. string.char(16 + l[3] + (i == cur and 0 or 4))
        end
        -- (the rows closer than the plank's text lines - Text Leading 0.75 - and lifted: both on the
        -- plank, clear of the skull below it)
        AgentSetProperty(plank, "Text Leading", 0.8)
        AgentSetProperty(plank, "Text Offset", Vector(0, 0.14, 0))
        plank.mProps[kText] = s
      end
      -- a tap or click on a flag chooses its language; Cross (and a press off the flags) the next
      local function step(to)
        local nxt = to or langs[current() % #langs + 1]
        if to and to == langs[current()] then return end
        LanguageSetDatabase(nxt[1] .. ".langdb")
        if type(Save) == "function" and type(GetPreferences) == "function" then Save(GetPreferences()) end
        show()
      end
      local enter, click = menu.Enter, menu.OnMouseL
      if enter then
        menu.Enter = function(self, ...)
          local r = {enter(self, ...)}
          show()
          return unpack(r)
        end
      end
      if click then
        menu.OnMouseL = function(self, event, ...)
          local buttons = type(self.GetButtons) == "function" and self:GetButtons() or nil
          local sel = buttons and Buttons_GetSelected(buttons)
          local on_plank = event and event.agent ~= nil and event.agent == plank
          if (buttons and sel ~= nil and sel == buttons[5]) or on_plank then
            local to
            if on_plank and not lang_names and type(event.x) == "number" then
              local i = char_at(plank, event.x, event.y)   -- (0-based byte of the flag under the tap, or -1)
              if i >= 0 then
                local text, k = tostring(plank.mProps[kText] or ""), 0
                for j = 1, i + 1 do local c = string.sub(text, j, j) if c ~= " " and c ~= "\n" then k = k + 1 end end
                to = langs[k]
              end
            end
            step(to)
            return
          end
          return click(self, event, ...)
        end
      end
      show()
      return menu
    end
  end
  return unpack(results)
end
)LUA";

// A game loaded next to one of the jungle's four idols (flotsamjungleday.lua): the idol did not answer any more.
// Which idol the place has is kept by the scripts in a variable of their own, set when Guybrush walks in
// (FlotsamJungleDay_<1..4> -> FlotsamJungleDay_SetIdolSelectables({idol, its three wheels}, solved)). No save game
// holds a script's variables, and after loading (the last place = this place) the place's script goes straight to
// FlotsamJungleDay_EnterScene: FlotsamJungleDay_EnterIdol then fails ("bad argument #1 to 'pairs'") until he leaves
// the place and comes back. From the calls the game's scripts make it looks like the original's own fault (not
// tried in the real game). Here the same call is made before EnterScene when the place's script has not made it.
// TOMI_NO_IDOL_FIX=1: as before.
const char kIdolHook[] = R"LUA(
local chunk = ...
return function(...)
  local results = {chunk(...)}
  local set, enter = FlotsamJungleDay_SetIdolSelectables, FlotsamJungleDay_EnterScene
  if type(set) == "function" and type(enter) == "function" then
    local done = false
    FlotsamJungleDay_SetIdolSelectables = function(...) done = true return set(...) end
    FlotsamJungleDay_EnterScene = function(...)
      if not done then
        for i, letter in ipairs({"A", "B", "C", "D"}) do
          local idol, wheel = "obj_idolMerfolk" .. letter, "obj_idol" .. i .. "Spin"
          if AgentExists(wheel .. "1") then   -- (the first place has all four idols, but only its own idol's wheels)
            FlotsamJungleDay_SetIdolSelectables({idol, wheel .. "1", wheel .. "2", wheel .. "3"}, LogicGet("bIdol" .. i .. "Solved") == true)
            break
          end
        end
      end
      return enter(...)
    end
  end
  return unpack(results)
end
)LUA";

// The hotspot key (F4; the Vita's L): the game darkens the picture but the usable objects
// (selectiondimmer.lua, the PC's fx_dimselection). That was found pointless; the port shows
// instead the name of every usable object on screen, as the game's pop-up text names one under the
// cursor (Game_GetPopUpText): a copy of ui_subtitle_popUp per object, kept at the object's selection
// point (AgentGetSelectionScreenPos) every frame while the key is held, hidden on release. On the island's
// map: the names of the places one can go to (2026-12-24). PortDimHotspots = true (Lua): the game's
// darkening, as before; PortMapLabels = false: nothing on the map.
const char kDimmerHook[] = R"LUA(
local chunk = ...
return function(...)
  local results = {chunk(...)}
  local show = SelectionDimmer_Show
  if type(show) == "function" then
    local labels, thread = {}, nil
    local function hide_all() for _, l in ipairs(labels) do AgentHide(l, true) end end
    local function label(n, src)
      local l = labels[n]
      if l then return l end
      local name = "port_hotspotLabel" .. n
      l = AgentFind(name)
      if not l then
        AgentCreate(name, AgentGetProperties(src), Vector(0, 0, 0), Vector(0, 0, 0), AgentGetScene(src))
        l = AgentFind(name)
      end
      labels[n] = l
      return l
    end
    SelectionDimmer_Show = function(on, ...)
      if PortDimHotspots then return show(on, ...) end
      if thread then ThreadKill(thread) thread = nil end
      hide_all()
      if not on then return end
      thread = ThreadStart(function()
        local src = AgentFind("ui_subtitle_popUp")
        if not src then return end
        -- (a label's size on screen, estimated from its letters: about 1 % of the width each,
        -- a line 3.5 % of the height; kept inside the screen, pushed down a line past another)
        local cw, lh = 0.0101, 0.036
        while true do
          local items = {}
          -- on a map: the places one can go to, named as Map_OnRollOn names the one under
          -- the cursor (DialogGetText("ui_map", its "Map Location - Text Name")); the location behind
          -- the map is left alone (2026-12-24: no label text showed when L was clicked on
          -- the map). The key reaches here through map.imap: input.cpp. Chapter 2 has two sea maps of other
          -- names (2026-12-27: L showed no names of the islands there)
          local map_scene = nil
          if PortMapLabels ~= false and Game_GetMode and eModeMap and Game_GetMode() == eModeMap and SceneFind then
            map_scene = SceneFind("ui_map.scene") or SceneFind("ui_mapGulfMelange.scene") or SceneFind("ui_mapIslandsJerkbait.scene")
          end
          local agents = not map_scene and SceneGetAgents(Game_GetScene()) or nil
          if map_scene then
            for _, a in pairs(SceneGetAgents(map_scene) or {}) do
              local p = a.mProps
              local tn, from = p and p["Map Location - Text Name"], "ui_map"
              -- (chapter 5's map: no such name, its Map_OnRollOn takes the saved games' name of the place)
              if p and (not tn or tn == "") and p["Map Location - Script"] then tn, from = p["Map Location - Script"], "ui_saveload" end
              if tn and tn ~= "" and p[kGameSelectable] and not AgentIsHidden(a) and AgentIsOnScreen(a) then
                local text = DialogGetText(from, tn)
                local pos = AgentGetSelectionScreenPos(a)
                if type(text) == "string" and text ~= "" and pos then
                  table.insert(items, {text = text, x = pos.x, y = pos.y, w = string.len(text) * cw})
                end
              end
            end
          end
          if agents then
            for _, a in pairs(agents) do
              local p = a.mProps
              if p and p[kGameSelectable] and not AgentIsHidden(a) and AgentIsOnScreen(a) then
                local text = Game_GetPopUpText and Game_GetPopUpText(a)
                local pos = AgentGetSelectionScreenPos(a)
                if type(text) == "string" and text ~= "" and pos then
                  table.insert(items, {text = text, x = pos.x, y = pos.y, w = string.len(text) * cw})
                end
              end
            end
          end
          table.sort(items, function(u, v) return u.y < v.y end)
          local placed = {}
          for i, it in ipairs(items) do
            local half = it.w * 0.5
            it.x = math.max(0.01 + half, math.min(0.99 - half, it.x))
            it.y = math.max(0.03, math.min(0.97, it.y))
            for _ = 1, 12 do   -- (at most 12 lines down)
              local moved = false
              for _, q in ipairs(placed) do
                if math.abs(it.x - q.x) < (half + q.w * 0.5) and math.abs(it.y - q.y) < lh * 0.99 then
                  it.y = q.y + lh
                  moved = true
                end
              end
              if not moved then break end
            end
            if it.y > 0.97 then it.y = 0.97 end
            table.insert(placed, it)
            local l = label(i, src)
            if l then
              l.mProps[kText] = it.text
              AgentSetWorldPosFromScreenPos(l, Vector(it.x, it.y, 0))
              AgentHide(l, false)
            end
          end
          for i = #items + 1, #labels do AgentHide(labels[i], true) end
          Yield()
        end
      end)
    end
  end
  return unpack(results)
end
)LUA";

}  // namespace

int frame_rate_choice() { return g_choice.load(std::memory_order_relaxed); }

const char *frame_rate_name(int choice) {
    return choice == kFrameRateAuto ? "Auto" : choice == kFrameRate30 ? "30" : "60";
}

void frame_rate_choose(int choice, bool remember) {
    if (choice != kFrameRateAuto && choice != kFrameRate30) choice = kFrameRate60;
    g_choice.store(choice, std::memory_order_relaxed);
    if (!remember) return;
    const char *text = choice == kFrameRateAuto ? "auto\n" : choice == kFrameRate30 ? "30\n" : "60\n";
    if (plat_save_write_async(kFile, text, strlen(text)) != 0)
        plat_log(PLAT_LOG_WARN, "frame rate: cannot write %s to %s", kFile, plat_save_root());
    plat_log(PLAT_LOG_INFO, "frame rate: %s (Settings, remembered)", frame_rate_name(choice));
}

void frame_rate_load(int fallback) {
    size_t size = 0;
    void *data = plat_save_read(kFile, &size);
    int choice = fallback;
    if (data) {
        choice = parse(std::string((const char *)data, size), fallback);
        plat_free(data);
    }
    frame_rate_choose(choice, false);
}

bool fps_counter_shown() { return g_counter.load(std::memory_order_relaxed); }

void fps_counter_choose(bool on, bool remember) {
    g_counter.store(on, std::memory_order_relaxed);
    if (remember) write_on_off(kCounterFile, "fps counter", on);
}

void fps_counter_load(bool fallback) { fps_counter_choose(read_on_off(kCounterFile, fallback), false); }

bool depth_of_field_chosen() { return g_dof.load(std::memory_order_relaxed); }

void depth_of_field_choose(bool on, bool remember) {
    g_dof.store(on, std::memory_order_relaxed);
    if (remember) write_on_off(kDofFile, "depth of field", on);
}

void depth_of_field_load(bool fallback) { depth_of_field_choose(read_on_off(kDofFile, fallback), false); }

void port_menu_wrap(lua_State *L, const char *filename) {
    std::string n = lower(filename ? filename : "");
    const size_t slash = n.find_last_of("/\\");
    if (slash != std::string::npos) n = n.substr(slash + 1);
    if ((n != "menusettings.lua" && n != "menumain.lua" && n != "selectiondimmer.lua" && n != "flotsamjungleday.lua") || !lua_isfunction(L, -1)) return;
    if (n == "flotsamjungleday.lua") {
        if (getenv("TOMI_NO_IDOL_FIX")) return;
        if (luaL_loadbuffer(L, kIdolHook, sizeof kIdolHook - 1, "=port_idols") != 0) {
            plat_log(PLAT_LOG_WARN, "port_idols: %s", lua_tostring(L, -1));
            lua_pop(L, 1);
            return;
        }
        lua_pushvalue(L, -2);   // the game's chunk
        if (lua_pcall(L, 1, 1, 0) != 0) {
            plat_log(PLAT_LOG_WARN, "port_idols: %s", lua_tostring(L, -1));
            lua_pop(L, 1);
            return;
        }
        lua_replace(L, -2);
        return;
    }
    if (getenv("TOMI_NO_PORT_MENU")) return;   // (tests: the game's menu as it is)
    if (n == "menumain.lua" || n == "selectiondimmer.lua") {
        const bool main = n == "menumain.lua";
        if (luaL_loadbuffer(L, main ? kMainHook : kDimmerHook, main ? sizeof kMainHook - 1 : sizeof kDimmerHook - 1,
                            main ? "=port_menu_main" : "=port_dimmer") != 0) {
            plat_log(PLAT_LOG_WARN, "port_menu: %s", lua_tostring(L, -1));
            lua_pop(L, 1);
            return;
        }
        lua_pushvalue(L, -2);   // the game's chunk
        lua_pushcfunction(L, lua_lang_exists);
        lua_pushboolean(L, getenv("TOMI_LANG_NAMES") != nullptr);
        lua_pushcfunction(L, lua_text_char_at);
        if (lua_pcall(L, 4, 1, 0) != 0) {
            plat_log(PLAT_LOG_WARN, "port_menu: %s", lua_tostring(L, -1));
            lua_pop(L, 1);
            return;
        }
        lua_replace(L, -2);
        return;
    }
    if (luaL_loadbuffer(L, kHook, sizeof kHook - 1, "=port_menu") != 0) {
        plat_log(PLAT_LOG_WARN, "port_menu: %s", lua_tostring(L, -1));
        lua_pop(L, 1);
        return;
    }
    lua_pushvalue(L, -2);   // the game's chunk
    lua_pushcfunction(L, lua_rate_name);
    lua_pushcfunction(L, lua_rate_step);
    lua_pushcfunction(L, lua_counter_name);
    lua_pushcfunction(L, lua_counter_toggle);
    lua_pushcfunction(L, lua_dof_name);
    lua_pushcfunction(L, lua_dof_toggle);
    lua_pushcfunction(L, lua_script_exists);
    if (res_row_available()) {
        lua_pushcfunction(L, lua_res_name);
        lua_pushcfunction(L, lua_res_toggle);
    } else {
        lua_pushnil(L);
        lua_pushnil(L);
    }
    if (lua_pcall(L, 10, 1, 0) != 0) {
        plat_log(PLAT_LOG_WARN, "port_menu: %s", lua_tostring(L, -1));
        lua_pop(L, 1);
        return;
    }
    lua_replace(L, -2);     // the wrapper in the chunk's place
}

}  // namespace tt
