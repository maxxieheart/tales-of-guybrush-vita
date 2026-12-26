// The scripts' questions about a text agent's layout (iPad luaTextGetLineHeight 0x3a6084 ->
// RenderObject_Text::GetLineHeight 0x232300; luaTextGetNumLines). Used by scroll.lua: the save /
// load menu's "story so far" scrolls by lines (Scroll_AddAgent(agent, TextGetLineHeight(agent) /
// 164.87, 4); Scroll: TextGetNumLines(agent) against the lines per page).
#include <string>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}
#include "dialog/dialog_manager.h"
#include "props/property_set.h"
#include "render/font.h"
#include "render/text_layout.h"
#include "resource.h"
#include "scene/world.h"
#include "script/script_manager.h"
#include "script/script_value.h"

namespace tt {

std::string dialog_item_text(ScriptManager &m, const std::string &dlg, const std::string &item);

namespace {

ScriptManager &sm(lua_State *L) { return *ScriptManager::of(L); }

const PropertySetKey *key(World &w, Agent *a, const char *name) {
    return a && a->props ? a->props->find(crc64(name), w.props()) : nullptr;
}
float key_float(World &w, Agent *a, const char *name, float dflt) {
    const PropertySetKey *k = key(w, a, name);
    return k ? (float)k->value.f : dflt;
}
const FontData *agent_font(World &w, Agent *a) {
    const PropertySetKey *k = key(w, a, "Text Font");
    return k && !k->value.s.empty() ? load_font(w.resources(), k->value.s) : nullptr;
}

// TextGetLineHeight(agent): the font's mHeight x "Text Leading" (+0x4f4) - font pixels, not
// scaled; 0 for an agent without a font
int TextGetLineHeight(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    lua_settop(L, 0);
    World &w = sm(L).world();
    const FontData *f = agent_font(w, a);
    lua_pushnumber(L, f ? f->height * key_float(w, a, "Text Leading", 1) : 0.0f);
    return 1;
}

// TextGetNumLines(agent): the lines its text takes, as drawn (render/text_layout.h): "Text String",
// or the dialog resource's item ("Text Dialog File" / "Text Dialog Text Resource"); 0 without a
// font or text
int TextGetNumLines(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    lua_settop(L, 0);
    ScriptManager &m = sm(L);
    World &w = m.world();
    const FontData *f = agent_font(w, a);
    std::string text;
    if (const PropertySetKey *k = key(w, a, "Text String")) text = k->value.s;
    if (text.empty()) {
        const PropertySetKey *kd = key(w, a, "Text Dialog File"), *ki = key(w, a, "Text Dialog Text Resource");
        if (kd && ki && !kd->value.s.empty() && !ki->value.s.empty()) text = dialog_item_text(m, kd->value.s, ki->value.s);
    }
    int n = 0;
    if (f && !text.empty()) {
        const float width = key_float(w, a, "Text Width", 0) * 100.0f / f->font_scale;
        n = (int)text_lines(*f, text, key_float(w, a, "Text Kerning", 1), width).size();
    }
    lua_pushnumber(L, n);
    return 1;
}

// TextAdvancePage(agent) (luaTextAdvancePage 0x3a73a0 -> RenderObject_Text::AdvanceDisplayPage
// 0x232b0c): the text's line jumps on - its controller to where the next page starts (the page's
// first character over the text, of the line's time less 0.75 s, as the pages follow it:
// SubtitleSystem::display_progress), or on the last page to the line's end. Subtitle_OnMouseR
// calls it in dialog mode: the right mouse button (the Vita's Circle) skips a spoken line. True
// when it moved one.
int TextAdvancePage(lua_State *L) {
    Agent *a = agent_arg(L, 1);
    lua_settop(L, 0);
    ScriptManager &m = sm(L);
    World &w = m.world();
    SubtitleSystem &subs = dialog_system(m).subtitles;
    SubtitleSystem::Subtitle *s = a ? subs.by_display_agent(a->name) : nullptr;
    Controller *c = s ? w.find_controller(s->controller) : nullptr;
    if (!s || !c || s->block_len <= 0) { lua_pushboolean(L, 0); return 1; }
    float target = s->block_len;   // (the last page: the end)
    const PropertySetKey *km = key(w, a, "Text Max Lines To Display");
    const int max_lines = km ? (int)km->value.i : 0;
    const FontData *f = agent_font(w, a);
    std::string text;
    if (const PropertySetKey *k = key(w, a, "Text String")) text = k->value.s;
    if (f && max_lines > 0 && !text.empty() && s->block_len > 0.75f) {
        const float width = key_float(w, a, "Text Width", 0) * 100.0f / f->font_scale;
        const auto lines = text_lines(*f, text, key_float(w, a, "Text Kerning", 1), width);
        const size_t npages = (lines.size() + (size_t)max_lines - 1) / (size_t)max_lines;
        const float p = subs.display_progress(a->name);
        size_t page = 0;
        for (size_t k = 1; k < npages; k++)
            if ((float)lines[k * (size_t)max_lines].first / (float)text.size() <= p) page = k;
        if (page + 1 < npages)
            target = (float)lines[(page + 1) * (size_t)max_lines].first / (float)text.size() * (s->block_len - 0.75f);
    }
    float t = c->time + (target - s->local);
    if (c->length > 0 && t > c->length) t = c->length;
    if (t > c->time) c->time = t;
    lua_pushboolean(L, 1);
    return 1;
}

}  // namespace

const ApiFunction kApiText[] = {
    {"TextGetLineHeight", TextGetLineHeight},
    {"TextGetNumLines", TextGetNumLines},
    {"TextAdvancePage", TextAdvancePage},
    {nullptr, nullptr},
};

}  // namespace tt
